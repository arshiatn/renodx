/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// RT AO at Half Resolution (NVIDIA)'s trace (rt_ao_half.hlsli; R-1994 4.3): one thread per half texel, at the trace pixel
// it stands for (P(h)) [NV: RTAOTrace.hlsl:46-53], the share of its cosine-weighted rays that escape within the AO range
// [NV: :68-93, TMax the radius, accept-first] into ao_raw, that pixel's view z into ao_view_z (sky: 1 and 0 [NV: :55-60]).
// AO_TRUTH (RENODX_TW_TEST_AO_FORM=truth, tests): every trace pixel its own texel (P the identity), the share into
// `ambient` (section 9's truth TN). Ours where RTXPT's scene is not this one:
//   leaves alpha-tested [NV: RTXPT PathTracerBridgeDonut.hlsli:127-129]; grass inside Grass Shadow Range: at Every Ray as everything else, else
//            only within GRASS_AMBIENT_RANGE [OURS OP-267: rt_trace's rule];
//   smoke never occludes (SceneRays) [OURS OP-077: the scene's smoke has a structure of its own];
//   [OURS OP-637: only where the draw gave no triangle] the start: where the draw gave its triangle the drawn place, left by vk_lod_clusters' offsetRay (rt_scene.hlsli RayStart), a solid's ray
//            under that triangle blocked and counted, as RTXPT's, which meets it (:80-93); elsewhere StartPast(RayOrigin(...))
//            (CONTROL_AO_HALF_START_NV: RTXPT's position + normal x 0.01 m, :44, :82);
//   [OURS-5] the normal: the G-buffer's where the request carries this frame's guides [NV: :66], else the depth's
//            (CONTROL_AO_HALF_DEPTH_NORMAL: always the depth's), turned to the side the camera sees as RTXPT's is (NrdNormal);
//   [OURS-6] the hash: the helper's Random (pcg4d), white per texel and frame, lanes (h, frame, DIM_AO_HALF + 2r (+ 1));
//   [OURS-7] the basis: CosineDirection's;
//   [OURS-8] `ambient_rays` rays a texel (the Rays row; RTXPT 1).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_ao_half.h -Vn RT_AO_HALF; with -T cs_6_9 -D OPACITY_MICROMAPS -Vn RT_AO_HALF_OMM.
// A plain .hlsl: the add-on's CMake glob builds every *.cs_6_5.hlsl here.
#include "./rt_ao_half.hlsli"
#include "./rt_nrd_normal.hlsli"

static const uint DIM_AO_HALF = 45u << 12;  // rt_scene.hlsli's DIM_* (45: reserved there for it): ray x 2 + 0 / 1

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  const bool truth = (ao_form & AO_TRUTH) != 0u;
  if (id.x >= (truth ? width : half_width) || id.y >= (truth ? height : half_height)) return;
  const uint2 pixel = truth ? id.xy : HalfToFull(id.xy);
  const float4 position = positions[pixel];
  if (position.w <= 0.f) {
    if (truth) {
      ambient[pixel] = 1.f;
    } else {
      ao_raw[id.xy] = 1.f;
      ao_view_z[AoNow()][id.xy] = 0.f;
    }
    return;
  }
  SceneRayFlags();
  const bool near_grass = grass_shadow_range <= 0.f || position.w <= grass_shadow_range;
  const float3 depth_normal = SurfaceNormal(int2(pixel), position);
#if defined(CONTROL_AO_HALF_DEPTH_NORMAL)
  const float3 normal = depth_normal;
#else
  // t12 read only where the request bound it (AO_GUIDES): a real branch, no speculated load.
  float3 guide = (float3)0.f;
  [branch]
  if ((ao_form & AO_GUIDES) != 0u) {
    guide = guide_normals[pixel].xyz;
  }
  const float3 normal = NrdNormal(guide, depth_normal, sun[uint2(1, 0)].xyz - position.xyz);
#endif
#if defined(CONTROL_AO_HALF_START_NV)
  const float3 origin = position.xyz + normal * 0.01f;
  const DrawnFace face = NO_DRAWN_FACE;
#else
  const float4 start_place = StartPlace(position);
  DrawnFace face = DrawnFaceAt(int2(pixel), start_place);
  KnowSoldier(face);
  start_card = face.soldier - 1u;
  float3 origin;
  if (any(face.normal != 0.f)) {
    origin = PastHidden(start_place);
  } else {
    origin = StartPast(RayOrigin(start_place, normal, Planar(int2(pixel), position, normal)), start_place);
  }
#endif
  const uint instances = near_grass ? SceneRays() : SOLID_THINGS;
  uint escaped = 0u;
  bool card_asked = false;
  bool card = false;
  [loop]
  for (uint ray = 0u; ray < ambient_rays; ++ray) {
    const float3 direction = CosineDirection(normal, Random(uint4(id.xy, frame, DIM_AO_HALF + ray * 2u)), Random(uint4(id.xy, frame, DIM_AO_HALF + ray * 2u + 1u)));
    // A leaf's or a blade's ray starts on the side of the card it points to [NV: dx12_forest_ray_tracing
    // raytrace_beauty_gi.rgen.hlsl:472-473], else the card blocks half of an upright blade's rays, whose normal is the ground's.
    // Every other ray as RTXPT's, from the one start, traced also where it points below the depth's plane (RTAOTrace.hlsl:80-93):
    // what no card is found at (a sail, grass past Grass Ray Tracing Range) is not dark for it.
    // Where the draw named the plant no ray asks for the card, and a solid's ray under its own triangle is blocked by it: no ray, it counts.
    if (UnderFace(face, direction)) continue;
    float3 start = RayStart(origin, face, direction);
#if !defined(MUTANT_AO_HALF_ONE_START)
    if (all(face.normal == 0.f) && dot(depth_normal, direction) < 0.f) {
      if (!card_asked) {
        card_asked = true;
        card = ShowsCard(position, LEAVES | GRASS | GRASS_STILL);
      }
      if (card) start = position.xyz + (position.xyz - RayOrigin(position, depth_normal, Planar(int2(pixel), position, depth_normal)));
    }
#endif
    RayDesc ao_ray;
    ao_ray.Origin = start;
    ao_ray.Direction = direction;
    ao_ray.TMin = RayBegin(face, AMBIENT_RAY_TMIN);
    ao_ray.TMax = ambient_range;
    OCCLUDED_REACHING(ao_query, ao_ray, instances)
    if (ao_query.CommittedStatus() == COMMITTED_NOTHING
        && !(near_grass && !GrassInEveryRay() && Occluded(start, direction, min(ambient_range, GRASS_AMBIENT_RANGE), GRASS_STILL, ao_ray.TMin))) {
      ++escaped;
    }
  }
  if (truth) {
    ambient[pixel] = (float)escaped / ambient_rays;
    return;
  }
  ao_raw[id.xy] = (float)escaped / ambient_rays;
  ao_view_z[AoNow()][id.xy] = ViewZ(position.xyz);
}
