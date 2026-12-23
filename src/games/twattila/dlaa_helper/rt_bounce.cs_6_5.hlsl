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

Texture2D<float3> light : register(t9);     // the prepared light (the bounce's texels)
RWTexture2D<float4> bounce : register(u9);
RWTexture2D<float> nrd_hit_distance : register(u44);  // NRD_BOUNCE: the rays' mean, metres

cbuffer Bounce : register(b2) {
  float4 view_projection[4];  // the camera's registers: clip = (dot(position, [0]), ...)
  uint bounce_width;
  uint bounce_height;
  uint bounce_scale;
  uint bounce_padding;
};

cbuffer Paths : register(b3) {  // rt_camera.hlsli's, its eye alone
  float4 paths_before_eye[16];
  float4 eye;
};

#include "./rt_start_place.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= bounce_width || id.y >= bounce_height) return;
  const int2 pixel = min(int2(id.xy * bounce_scale + bounce_scale / 2u), int2(width, height) - 1);
  const float4 position = positions[pixel];
  if (position.w <= 0.f) {
    bounce[id.xy] = 0.f;
    return;
  }
  const float3 normal = SurfaceNormalBy(pixel, int2(width, height), position, LoadNeighbours(pixel), view_projection, sun[uint2(1, 0)].xyz);
  const float3 origin = BounceOrigin(StartPlace(position), normal, Planar(pixel, position, normal), view_projection[1], view_projection[3]);
  const uint rays = max(ambient_rays, 1u);
  // NRD's hit distance (NRD_BOUNCE; #57, R-1820, swd_1211 B2: the default since 12-11, D-25 G2b's form): each ray
  // clamped at f and a miss counted as f, f = REBLUR's normalization at roughness 1 at this texel's surface
  // (rt_scene.hlsli ReblurHitNormalization; the front's decode, rt_nrd_front.hlsl) [NV: NRD README.md:333-373 +
  // NRD-Sample TraceOpaque.cs.hlsl:741-778: each path's hitT normalized, then averaged; NRD.hlsli:55-58: "normalized
  // hit distance is AO", an open ray is 1]. [OURS: clamped in metres at f and the mean stored, not the normalized mean:
  // f is one value a texel, so mean(min(t, f)) / f = mean(min(t, f) / f), NRD's order in real arithmetic, up to R16F's
  // rounding (nrd_hit_distance stays metres for NRD_HIT_TRACE and the front's one normalization). And the rays end at
  // the Light Bounce Range (TMax below), NRD's are unbounded (NRD-Sample TraceOpaque.cs.hlsl:252): where the range < f
  // (viewZ > (range - 3) / 0.1: 30 m at a 6 m range, 470 m at 50 m) a hit in (range, f) reads as a miss, 1; such a ray
  // brings no light either.] CONTROL_NRD_HIT_UNCLAMPED (rt_bounce_far, for AMD FSR Ray
  // Regeneration, whose hit distance is the ray's length and 65504 for a miss, ffx_denoiser.h indirectDiffuseRadianceInput;
  // today's before 12-11, ATN 12-04's eye order): a miss counts ambient_range and hits past f are kept. NRD_HIT_CLAMP (the old lab define)
  // no longer changes this file. rt_path.hlsli's paths: L3 (swd_1211).
#if !defined(CONTROL_NRD_HIT_UNCLAMPED)
  const float hit_range = ReblurHitNormalization(position.xyz, view_projection[3]);
#endif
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
    ray.TMin = 0.f;
    ray.TMax = ambient_range;
    TRACE_SURFACE(query, ray)
#if !defined(CONTROL_NRD_HIT_UNCLAMPED)
    hit_sum += (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? min(query.CommittedRayT(), hit_range) : hit_range;
#else
    hit_sum += (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? query.CommittedRayT() : ambient_range;
#endif
    if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) continue;
    const float4 hit = float4(origin + direction * query.CommittedRayT(), 1.f);
    const float4 clip = float4(dot(hit, view_projection[0]), dot(hit, view_projection[1]), dot(hit, view_projection[2]),
                               dot(hit, view_projection[3]));
    if (clip.w <= 0.f) continue;
    const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
    if (any(uv < 0.f) || any(uv >= 1.f)) continue;
    const uint2 hit_pixel = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
    const float4 seen = positions[hit_pixel];
    if (seen.w <= 0.f || distance(seen.xyz, hit.xyz) > 0.05f + 0.020004122f * seen.w) continue;
    arriving += light[min(hit_pixel / bounce_scale, uint2(bounce_width, bounce_height) - 1u)];
  }
#if defined(NRD_HIT_TRACE)
  // Lab only (as rt_path.hlsli's): the bounce's w = REBLUR's input hit distance (each ray clamped at f, unless
  // CONTROL_NRD_HIT_UNCLAMPED), for T1.
  bounce[id.xy] = float4(arriving / rays, hit_sum / rays);
#else
  bounce[id.xy] = float4(arriving / rays, distance(position.xyz, sun[uint2(1, 0)].xyz));
#endif
  if ((flags & NRD_BOUNCE) != 0u) nrd_hit_distance[id.xy] = hit_sum / rays;
}
