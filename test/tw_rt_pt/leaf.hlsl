/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One unit a build, for leaf.hpp. LEAF_SAMPLES: a point of HangSheet's sheet a pixel, seen from either side in turn, the light its front
// or back gives of the sun or the lamps by the module's bridge, by the helper's own paths (and its light cache) and by the exact picture,
// each beside a solid surface's there and beside one's turned to the back, what a path of the exact picture's route form and one of the
// helper's bring from there, how many of 64 draws pass through, and whether the camera sees the point. LEAF_NUMBERS: how many random numbers a whole path took.
// LEAF_FIRST: a path's first segment beside the ray that was traced.
#define CONTROL_REF_SEEN_TORCH_T2  // of the exact picture only a path's own hit is asked here
#if defined(LEAF_SAMPLES)
#define LAB_PATH_END_NO_SEGMENT  // with no bounce (leaf.hpp) RefRouteIncoming ends with its first surface's own light
#endif
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_reference.hlsli"
#include "Rtxdi/PT/InitialSampling.hlsli"

RWStructuredBuffer<float4> picture_rows : register(u204);

#if defined(LEAF_SAMPLES)
float SumOf(float3 light) { return light.r + light.g + light.b; }

// Every light of the list and the sun, each a light sample with its shadow ray.
float BridgeLight(RAB_Surface surface) {
  float3 light = 0.f;
  [loop]
  for (uint number = 0u; number <= listed_lights; ++number) {
    const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(RAB_LoadLightInfo((number == listed_lights) ? PT_SUN_LIGHT : number, false), surface, 0.5f);
    const float3 sent = RAB_GetReflectedBsdfRadianceForSurface(RAB_LightSamplePosition(light_sample), light_sample.radiance, surface);
    if (any(sent > 0.f) && RAB_GetConservativeVisibility(surface, light_sample)) light += sent;
  }
  return SumOf(light);
}
float PathsLight(RAB_Surface surface, uint2 pixel) {
  return SumOf(UnseenLight(surface.origin, surface.behind, surface.normal, surface.albedo, surface.transmittance, uint4(pixel, 1u, DIM_PATH_LIGHTS)));
}
float ExactLight(SurfacePoint hit, RAB_Surface surface, uint record) {
  uint overflow = 0u;
  hit.face_normal = surface.face_normal;
  return SumOf(RefEmitted(hit, surface.normal, SCENE_RECORD(record).z >> 16, surface.albedo, false, 0.5f, overflow));
}
// The surface a ray meets, its own base colour taken out for `surface`'s: the same light whether the camera sees it or not.
float RouteLight(RayDesc ray, RAB_Surface surface, uint2 pixel) {
  uint overflow = 0u;
  const float3 came = RefRouteIncoming(ray.Origin, ray.Direction, ray.Direction, ray.TMax, pixel, 0u, overflow);
  return SumOf(came / HitColour(surface.position, surface.normal) * surface.albedo);
}
// The same by the helper's own path (with no bounce it ends there and teaches the light cache nothing).
float PathLight(RayDesc ray, RAB_Surface surface, uint2 pixel) {
#if defined(PATH_FIREFLY)
  path_start = NO_PATH.cone;
#endif
  float first_distance;
  float3 first_normal;
  const float3 came = PathRadiance(ray.Origin, ray.Direction, ray.TMax, 0.f, 1.f, pixel, 0u, true, SHORT_GO_ON(false) first_distance, first_normal);
  return SumOf(came / HitColour(surface.position, surface.normal) * surface.albedo);
}
#endif

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(width, height))) return;
  const uint first = (pixel.y * width + pixel.x) * 4u;
  picture_rows[first] = 0.f;
#if defined(LEAF_SAMPLES)
  const float2 at = (float2(pixel) + 0.5f) / float2(width, height);
  const float side = ((pixel.x & 1u) != 0u) ? 1.f : -1.f;
  RayDesc ray;
  ray.Origin = float3(0.5f * side, 0.05f + 1.1f * at.y, -3.9f + 11.8f * at.x);  // picture.hpp's sheet: x 0, 1.2 m high, z -4 to 8
  ray.Direction = float3(-side, 1e-6f, 1e-6f);  // no literal zeros: the driver refuses such a pipeline (tw_sharc_update/reader.hlsl)
  ray.TMin = 0.f;
  ray.TMax = 1.f;
  TRACE_SURFACE(query, ray)
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return;
  const uint record = query.CommittedInstanceID() + query.CommittedGeometryIndex();
  const SurfacePoint hit = HitSurfacePoint(record, query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), ray.Direction);
  RAB_Surface sheet = RAB_EmptySurface();
  sheet.position = hit.position;
  sheet.origin = LeavingOrigin(hit.position, hit.face_normal, hit.error_scale);
  sheet.behind = LeavingOrigin(hit.position, -hit.face_normal, hit.error_scale);
  sheet.normal = hit.face_normal;
  sheet.face_normal = hit.face_normal;
  sheet.view_direction = -ray.Direction;
  sheet.albedo = 0.5f;
  sheet.transmittance = SurfaceTransmittance(SCENE_RECORD(record).z >> 16);
  // The same place of a solid thing, and of one turned to the back.
  RAB_Surface solid = sheet;
  solid.transmittance = 0.f;
  RAB_Surface turned = solid;
  turned.origin = sheet.behind;
  turned.behind = sheet.origin;
  turned.normal = -sheet.normal;
  turned.face_normal = -sheet.normal;
  const bool sun_behind = sun[uint2(0, 0)].w != 0.f && dot(sheet.normal, sun[uint2(0, 0)].xyz) < 0.f;
  RTXDI_RandomSamplerState random = RTXDI_InitRandomSampler(pixel, 1u, 7u);
  uint through = 0u;
  [loop]
  for (uint number = 0u; number < 64u; ++number) {
    float3 direction;
    RAB_SurfaceImportanceSampleBrdf(sheet, random, direction);
    if (dot(direction, sheet.normal) < 0.f) ++through;
  }
#if defined(MUTANT_LEAF_WHOLE_FRONT)
  const uint sheet_record = 0u;  // the exact picture has no such define: the ground's record, which lets nothing through
#else
  const uint sheet_record = record;
#endif
  uint2 seen_at;
  picture_rows[first] = float4(1.f, sun_behind ? 1.f : 0.f, float(through), SeenNow(hit.position, hit.face_normal, seen_at) ? 1.f : 0.f);
  picture_rows[first + 1u] = float4(BridgeLight(sheet), BridgeLight(solid), BridgeLight(turned), side);
  picture_rows[first + 2u] = float4(PathsLight(sheet, pixel), PathsLight(solid, pixel), PathsLight(turned, pixel), PathLight(ray, sheet, pixel));
  picture_rows[first + 3u] = float4(ExactLight(hit, sheet, sheet_record), ExactLight(hit, solid, 0u), ExactLight(hit, turned, 0u), RouteLight(ray, sheet, pixel));
#else
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (!RAB_IsSurfaceValid(surface)) return;
  RTXDI_PathTracerRandomContext random = RTXDI_InitializePathTracerRandomContext(
      pixel, g_Const.runtime.frameIndex, RTXDI_PT_GENERATE_INITIAL_SAMPLES_RANDOM_SEED, RTXDI_PT_GENERATE_INITIAL_SAMPLES_REPLAY_RANDOM_SEED);
  const uint first_number = random.replayRandomSamplerState.index;
  RTXDI_PTInitialSamplingRuntimeParameters runtime = RTXDI_EmptyPTInitialSamplingRuntimeParameters();
  PT_SET_EYES(runtime)
  RTXDI_PTInitialSamplingParameters sampling = g_Const.restirPT.initialSampling;
#if defined(LEAF_FIRST)
  sampling.maxBounceDepth = 2u;  // the first ray alone: a path's surfaces count from 2 (PathTracerState.hlsli:158)
#endif
  RTXDI_PathTracerContext<RTXDI_InitialSamplingPathTracerContext> context =
      RTXDI_InitializePathTracerContext<RTXDI_InitialSamplingPathTracerContext>(GetPTContextParams(sampling, runtime, g_Const.restirPT.reconnection), surface, random);
  RTXDI_RandomSamplerState drawn_from = random.replayRandomSamplerState;
  const uint first_depth = context.GetBounceDepth();
  RAB_PathTracerUserData user_data = (RAB_PathTracerUserData)0;
  RAB_PathTracerUserDataSetPathType(user_data, RTXDI_PTPathTraceInvocationType_Initial);
  RAB_PathTrace(context, random, user_data);
#if defined(LEAF_NUMBERS)
  // One draw at every depth the walk came to. The reconnection's limits take four numbers before the first (PathReconnectibility.hlsli:48-49).
  const uint surfaces = min(context.GetBounceDepth(), context.GetMaxPathBounce()) - first_depth + 1u;
  picture_rows[first] = float4(1.f, float(surfaces), float(random.replayRandomSamplerState.index - first_number), 0.f);
#elif defined(LEAF_FIRST)
  RayDesc ray;
  ray.Origin = surface.origin;
  RAB_SurfaceImportanceSampleBrdf(surface, drawn_from, ray.Direction);
  ray.TMin = 0.f;
  ray.TMax = PT_REACH;
  TRACE_SURFACE(query, ray)
  const float told = context.GetTraceResult().hit_distance;  // 0: no ray left (no base colour, or under the least throughput)
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT || !(told > 0.f)) return;
  const float3 turned = context.GetContinuationRay().Direction - ray.Direction;
  picture_rows[first] = float4(1.f, query.CommittedRayT() / surface.view_depth, abs(told / query.CommittedRayT() - 1.f), 0.5f * dot(turned, turned));
#endif
#endif
}
