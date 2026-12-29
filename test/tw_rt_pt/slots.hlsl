/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One unit a build, for slots.hpp. SLOTS_LIGHT: a point of a lone sheet a pixel, met from either side in turn, and what its material sends
// on the view of the sun and the lamps by the module's bridge, by the helper's own paths and by the exact picture, beside what each light
// would give a white surface turned to it. SLOTS_DENSITY: what the library is told of a draw's chance beside a polished surface's mirror, a
// direction a pixel, without a ray; with SLOTS_SKY the picked sky's part, a leaving ray's and a kept path's there (sky_pick.hpp M). SLOTS_PATH: the light one ray of the helper's paths brings to a pixel's surface. SLOTS_PROBE (with
// PATH_PROBE): the cone's width where the light probe's first ray, 5 cm long, reads its hit's material.
#define CONTROL_REF_SEEN_TORCH_T2  // of the exact picture only a path's own hit is asked here
#define SLOT_FORM_ASKED
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_reference.hlsli"

RWStructuredBuffer<float4> picture_rows : register(u204);

#if defined(SLOTS_LIGHT)
// Every light of the list and the sun, each a light sample with its shadow ray.
float BridgeLight(RAB_Surface surface, float2 uv) {
  float3 light = 0.f;
  [loop]
  for (uint number = 0u; number <= listed_lights; ++number) {
    const RAB_LightSample light_sample = RAB_SamplePolymorphicLight(RAB_LoadLightInfo((number == listed_lights) ? PT_SUN_LIGHT : number, false), surface, uv);
    const float3 sent = RAB_GetReflectedBsdfRadianceForSurface(RAB_LightSamplePosition(light_sample), light_sample.radiance, surface);
    if (any(sent > 0.f) && RAB_GetConservativeVisibility(surface, light_sample)) light += sent;
  }
  return Luminance(light);
}
#endif
#if defined(SLOTS_LIGHT) || defined(SLOTS_DENSITY)
// The room's material met along `view`, as RAB_PathTrace makes a hit's surface; its place is still to come.
RAB_Surface RoomSurface(float3 place, float3 face, float3 view, out MaterialSlot slot) {
  slot_unified = room_unified;
  HitMaterial material;
  RoomMaterial(place, face, material);
  slot = SlotOf(material, room_record, view);
  RAB_Surface surface = RAB_EmptySurface();
  surface.position = place;
  surface.normal = slot.normal;
  surface.face_normal = face;
  surface.view_direction = view;
  surface.transmittance = slot.through;
  surface.albedo = slot.base;
  surface.specular_f0 = slot.f0;
  surface.roughness = slot.roughness;
  surface.slot = PtSlotWord(slot, material.opacity);
  return surface;
}
#endif

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(width, height))) return;
  fade_pixel = pixel;
  const uint first = (pixel.y * width + pixel.x) * 4u;
  picture_rows[first] = 0.f;
  RTXDI_RandomSamplerState random = RTXDI_InitRandomSampler(pixel, frame, 7u);
#if defined(SLOTS_DENSITY)
  // Column by column from 0.04 to 0.1 radians off the mirror, the rows all the way round it.
  const float off = lerp(0.04f, 0.1f, (float)pixel.x / (float)(width - 1u));
  const float turn = 6.28318531f * (float)pixel.y / (float)height;
  const float3 view = normalize(float3(1.f, 0.6f, 0.f));
  const float3x3 round_mirror = Basis(normalize(float3(1.f, -0.6f, 0.f)));
  const float3 direction = normalize(mul(float3(sin(off) * cos(turn), sin(off) * sin(turn), cos(off)), round_mirror));
  MaterialSlot slot;
  const RAB_Surface surface = RoomSurface(0.f, float3(1.f, 0.f, 0.f), view, slot);
  picture_rows[first] = float4(1.f, RAB_SurfaceEvaluateBrdfPdf(surface, direction), 0.f, 0.f);
  picture_rows[first + 1u] = float4(direction, 0.f);
#if defined(SLOTS_SKY)
  const RAB_LightSample picked = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(PT_PICKED_SKY, false), surface, EnvSquare(direction));
  picture_rows[first + 2u] = float4(Luminance(picked.radiance) * 3.14159265f * picked.share, Luminance(PtLeavingSky(surface, direction, SlotDensity(slot, view, direction))),
                                    Luminance(EnvEval(direction, 0.f)), EnvPdf(direction));
  // A kept path that left this way, asked for this surface: its target over the surface's own answer is the light that its ray brings. The map and
  // the chance by the direction that the kept vertex gives back, which may lie in the texel beside.
  const float3 vertex = GlobalPlace(EyePlace(RAB_GetSurfaceWorldPos(surface) + RAB_DISTANT_LIGHT_DISTANCE * direction));
  const float3 again = PtSkyVertexDirection(vertex, surface);
  picture_rows[first + 3u] = float4(Luminance(RAB_GetPTSampleTargetPdfForSurface(vertex, 0.f, surface)) * 3.14159265f / Luminance(SlotValue(slot, view, again)),
                                    Luminance(EnvEval(again, 0.f)), EnvPdf(again), 0.f);
#endif
#elif defined(SLOTS_LIGHT)
  const float2 at = (float2(pixel) + 0.5f) / float2(width, height);
  const float side = ((pixel.x & 1u) != 0u) ? 1.f : -1.f;
  RayDesc ray;
  ray.Origin = float3(0.5f * side, 0.05f + 1.1f * at.y, -3.9f + 11.8f * at.x);  // picture.hpp's sheet: x 0, 1.2 m high, z -4 to 8
  ray.Direction = float3(-side, 1e-6f, 1e-6f);  // no literal zeros: the driver refuses such a pipeline (tw_sharc_update/reader.hlsl)
  ray.TMin = 0.f;
  ray.TMax = 1.f;
  TRACE_SURFACE(query, ray)
  if (query.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return;
  const SurfacePoint hit = HitSurfacePoint(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedPrimitiveIndex(), query.CommittedTriangleBarycentrics(), query.CommittedObjectToWorld3x4(), ray.Direction);
  const float3 view = normalize(float3(side, 0.35f, 0.25f));
  MaterialSlot slot;
  RAB_Surface surface = RoomSurface(hit.position, hit.face_normal, view, slot);
  surface.origin = LeavingOrigin(hit.position, hit.face_normal, hit.error_scale);
  surface.behind = LeavingOrigin(hit.position, -hit.face_normal, hit.error_scale);
  float3 sent = 0.f;
  uint overflow = 0u;
  [loop]
  for (uint number = 0u; number < room_samples; ++number) {
    const float u = RTXDI_GetNextRandom(random);
    const float2 uv = float2(u, RTXDI_GetNextRandom(random));
    sent.x += BridgeLight(surface, uv);
    sent.y += Luminance(UnseenLight(surface.origin, surface.behind, slot, view, uint4(pixel, (frame * 64u) + number, DIM_PATH_LIGHTS)));
    sent.z += Luminance(RefEmitted(hit, slot, view, false, uv, overflow));
  }
  picture_rows[first] = float4(1.f, side, hit.position.y, hit.position.z);
  picture_rows[first + 1u] = float4(sent / (float)room_samples, 0.f);
  float4 arriving = 0.f;
  for (uint lamp = 0u; lamp < min(listed_lights, 3u); ++lamp) {
    float3 direction;
    float light_distance;
    arriving[lamp] = Luminance(ListedLightArriving(lamp, surface.origin, normalize(lights_all[lamp].place.xyz - surface.origin), direction, light_distance));
  }
  if (sun[uint2(0, 0)].w != 0.f) arriving.w = Luminance(light_kept[1].rgb);
  picture_rows[first + 2u] = arriving;
#elif defined(SLOTS_PROBE)
  ProbeTexel(pixel);
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  picture_rows[first] = float4(room_first_width, surface.view_depth, distance(room_first_place, surface.position), 0.f);
#else
  const RAB_Surface surface = RAB_GetGBufferSurface(int2(pixel), false);
  if (!RAB_IsSurfaceValid(surface)) return;
  const float u = RTXDI_GetNextRandom(random);
  const float3 direction = CosineDirection(surface.normal, u, RTXDI_GetNextRandom(random));
  float first_distance;
  float3 first_normal;
  picture_rows[first] = float4(PathRadiance(RayStart(surface.origin, surface.face, direction), direction, 1.0e4f, RayBegin(surface.face, PATH_RAY_TMIN), 1.f, pixel, 1u, false,
                                            SHORT_GO_ON(false) first_distance, first_normal), 1.f);
#endif
}
