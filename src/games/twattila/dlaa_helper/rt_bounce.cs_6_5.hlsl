/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ray-traced Light Bounce (dlaa_helper/rt_d3d12.hpp Bounce; the addon's light_bounce.hpp): for each texel of the
// bounce (one per bounce_scale x bounce_scale render pixels) cosine-weighted rays from its surface into the scene the
// addon captured; a ray's hit gives the light the prepared light holds where the camera sees that same surface (its
// pixel's world position within a few centimetres of the hit), else nothing (off screen, behind something, or the sky:
// as the screen-space trace, which this replaces). Out: the light arriving (rgb), the texel's distance from the camera
// (alpha; 0: the sky), as light_bounce_trace writes it, so the Light Bounce's resolve, denoiser and apply follow.
// World units: metres, y up.
// [OURS: the Light Bounce row's Rays step, a lower step the player can choose (the row is off by default, and the Path
// Tracing preset picks its Path Tracing step, rt_path.cs_6_5.hlsl). NVIDIA's form is path tracing with the lights sampled
// at each vertex (NV: RTXPT Rtxpt\Shaders\PathTracer\PathTracerHandleHit.hlsli:443 HandleNEE).]
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_bounce.h -Vn RT_BOUNCE; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_BOUNCE_OMM.
#include "./rt_scene.hlsli"
#include "../rt_battle_fog.hlsli"
#include "../rt_leg_fog.hlsli"  // LEG_FOG_TEXEL

Texture2D<float3> light : register(t9);     // the prepared light (the bounce's texels)
TextureCubeArray<float3> fog_sky : register(t34);  // the cube the game's fog reads (rt_path.hlsli; null: none sent)
RWTexture2D<float4> bounce : register(u9);
RWTexture2D<float> nrd_hit_distance : register(u44);  // NRD_BOUNCE: the rays' mean, compressed (HIT_DISTANCE_WORLD: world units)

cbuffer Bounce : register(b2) {
  float4 view_projection[4];  // the camera's registers: clip = (dot(position, [0]), ...)
  uint bounce_width;
  uint bounce_height;
  uint bounce_scale;
  uint bounce_padding;
};

cbuffer Paths : register(b3) {  // rt_camera.hlsli's: its flags (PATH_REFLECT_FOG alone), its eye and what this frame's picture is moved by
  float4 paths_before_flags[8];
  uint3 paths_bounce;
  uint path_flags;
  float4 paths_before_eye[7];
  float4 eye;
  float4 paths_steps[2];
  float4 picture_jitter;  // zw: pixels x view depth
  float4 paths_last_jitter;
  float4 picture_words;  // xy: pixels
};

#include "./rt_start_place.hlsli"

static const uint PATH_REFLECT_FOG = 16384u;  // rt_path.hlsli's

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  const int2 pixel = min(int2(id.xy * bounce_scale + bounce_scale / 2u), int2(width, height) - 1);
  const float4 position = positions[pixel];
  if (position.w <= 0.f) {
    bounce[id.xy] = 0.f;
    return;
  }
  float3 normal;
  const bool drawn = FaceNormal(pixel, normal);
  if (!drawn) {
    normal = SurfaceNormalBy(pixel, int2(width, height), position, LoadNeighbours(pixel), view_projection, sun[uint2(1, 0)].xyz);
  }
  const float4 start_place = StartPlace(position);
  // From the drawn place itself where the draw gave it (BounceRayTMin's source), elsewhere BounceOrigin's.
  const bool at_place = drawn && !OnTracedGround(start_place);
  const float3 origin = at_place ? position.xyz : BounceOrigin(start_place, normal, Planar(pixel, position, normal), view_projection[1], view_projection[3]);
  const float units = (eye.w != 0.f) ? eye.w : 1.f;  // a metre's (rt_camera.hlsli UnitsPerMetre)
  const float begin = at_place ? units * BounceRayTMin(position.w / units) : 0.f;
  const uint rays = max(ambient_rays, 1u);
  if (geo_normals[pixel] == TEXEL_FLAT_SOLDIER && (flags & CARDS_MET) != 0u) start_card = SoldierCardAt(position, position.xyz - sun[uint2(1, 0)].xyz);
  // NRD's hit distance (NRD_BOUNCE; R-1820, R-2808): each ray's compressed, a miss 2, then their mean [NV: NRD 8f54396
  // README.md:333-373], at this texel's surface (rt_scene.hlsli ReblurCompressed). The rays end nowhere, as NVIDIA's: a hit
  // past the Light Bounce Range gives its distance and no light. HIT_DISTANCE_WORLD (rt_bounce_far, for AMD FSR Ray
  // Regeneration, whose hit distance is the ray's length and 65504 for a miss, ffx_denoiser.h indirectDiffuseRadianceInput):
  // the mean in world units, a miss the range.
#if !defined(HIT_DISTANCE_WORLD)
  const float hit_scale = ReblurRequestHitNormalization(position.xyz, view_projection[3]);
#endif
  // Attila's battle fog on each ray's way, as on the paths' first part (rt_path.hlsli FogBetween, R-2673). Its curve reads heights:
  // places from the map's origin. Texel 9's w is Warhammer III's mark.
  const float4 fog = sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)];
  const bool hazy = (path_flags & PATH_REFLECT_FOG) != 0u && sun[uint2(LEG_FOG_TEXEL, 0)].w == 0.f && fog.w == BATTLE_FOG_MARK;
  const float3 map = (eye.w != 0.f) ? eye.xyz : 0.f;
  float3 arriving = 0.f;
  float hit_sum = 0.f;
  [loop]
  for (uint index = 0; index < rays; ++index) {
#if defined(NRD_SAMPLER_ARMS)
    // R-1931's Light Bounce site in this mode too (rt_nrd_sampler.hlsli): under REBLUR its arm's pair, else today's
    // [OURS: the design names rt_path.hlsli's paths; this mode is a player's setting too (ATN 12-16: every setting)].
    const float2 bounce_pair = NrdLanePoint(NRD_SITE_BOUNCE, 0u, (flags & NRD_BOUNCE) != 0u, id.xy, uint2(bounce_width, bounce_height), index, rays,
                                            DIM_BOUNCE_DIRECTION + index * 2u,
                                            float2(Random(uint4(id.xy, frame, DIM_BOUNCE_DIRECTION + index * 2u)),
                                                   Random(uint4(id.xy, frame, DIM_BOUNCE_DIRECTION + index * 2u + 1u))));
    const float3 direction = CosineDirection(normal, bounce_pair.x, bounce_pair.y);
#else
    const float3 direction = CosineDirection(normal, Random(uint4(id.xy, frame, DIM_BOUNCE_DIRECTION + index * 2u)),
                                             Random(uint4(id.xy, frame, DIM_BOUNCE_DIRECTION + index * 2u + 1u)));
#endif
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = begin;
#if !defined(HIT_DISTANCE_WORLD)
    ray.TMax = ((flags & NRD_BOUNCE) != 0u) ? NRD_RAY_REACH : ambient_range;
    TRACE_SURFACE(query, ray)
    hit_sum += ReblurCompressed((query.CommittedStatus() != COMMITTED_NOTHING) ? query.CommittedRayT() : 1e30f, hit_scale);
#else
    ray.TMax = ambient_range;
    TRACE_SURFACE(query, ray)
    hit_sum += (query.CommittedStatus() != COMMITTED_NOTHING) ? query.CommittedRayT() : ambient_range;
#endif
    if (query.CommittedStatus() == COMMITTED_NOTHING || query.CommittedRayT() > ambient_range) continue;
    const float4 hit = float4(origin + direction * query.CommittedRayT(), 1.f);
    // The haze's own light comes from every hit in reach, seen on the screen or not [NV: dx12_forest_ray_tracing
    // raytrace_beauty_gi.rgen.hlsl:1191-1206: before what the hit itself sends is asked].
    float left = 1.f;
    if (hazy) {
      const float4 way = BattleFogOnWay(sun[uint2(BATTLE_FOG_TEXEL, 0)], sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)], fog, map + sun[uint2(1, 0)].xyz,
                                        map + origin, map + hit.xyz, fog_sky, alpha_sampler);
      arriving += way.rgb;
      left = way.w;
    }
    const float4 clip = float4(dot(hit, view_projection[0]), dot(hit, view_projection[1]), dot(hit, view_projection[2]),
                               dot(hit, view_projection[3]));
    if (clip.w <= 0.f) continue;
    // The picture's own shift too (rt_camera.hlsli PictureShift).
    const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f + (picture_words.xy + picture_jitter.zw / clip.w) / float2(width, height);
    if (any(uv < 0.f) || any(uv >= 1.f)) continue;
    const uint2 hit_pixel = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
    const float4 seen = positions[hit_pixel];
    if (seen.w <= 0.f || distance(seen.xyz, hit.xyz) > 0.05f + 0.020004122f * seen.w) continue;
    arriving += light[min(hit_pixel / bounce_scale, uint2(bounce_width, bounce_height) - 1u)] * left;
  }
#if defined(NRD_HIT_TRACE)
  // Lab only (as rt_path.hlsli's): the bounce's w = REBLUR's input hit distance.
  bounce[id.xy] = float4(arriving / rays, hit_sum / rays);
#else
  bounce[id.xy] = float4(arriving / rays, distance(position.xyz, sun[uint2(1, 0)].xyz));
#endif
  if ((flags & NRD_BOUNCE) != 0u) nrd_hit_distance[id.xy] = hit_sum / rays;
}
