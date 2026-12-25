/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The local lights' shadows' declarations (rt_lights.cs_6_5.hlsl had them): the mask and the kept bits, the rays'
// counts, LightRayReaches. Includers: rt_lights (the hybrid) and rt_pt_primary (the unified path tracing mode), after
// rt_scene.hlsli, rt_camera.hlsli and rt_light_tiles.hlsli; rt_lights_pixel.hlsli is main's body that uses them.
// Deviation (U2, ours + why): new files, not in the design's list (A13.3): rt_light_tiles.hlsli is included by the DI
// passes, so resources declared there would enter their DXIL; these keep every DI header's bytes.
// Included where rt_lights declared them (after rt_light_tiles.hlsli): DXC numbers the UAV ranges in declaration order,
// so their place keeps the hybrid's bytes (W0).

RWTexture2D<uint> light_mask : register(u22);
RWTexture2D<uint> light_history[2] : register(u32);  // the bits kept over frames

#include "./rt_light_point.hlsli"

static const uint LIGHT_RAYS_ALWAYS = 4u;  // the list's first, traced every frame
static const uint LIGHT_RAYS_TURNS = 4u;   // and the others' a frame
static const uint LIGHT_IMPORTANCE_RAYS = 2u;
// Torch and Fire Shadows from the Light Bounce: a pixel's texels' ratios further apart than this hold a shadow's edge or a
// shadow narrower than a texel (a crack's): their blend lit the shadowed side; it gets its own bits (LIGHTS_RATIO_BITS).
static const float RATIO_SPREAD = 0.1f;
// The spread's rays at most this many a pixel (the bits' with Importance: 2 a pixel and their kept bits; 4 lights at every
// pixel cost 2.6 ms at 4K against the bits' 1.9).
static const uint RATIO_SPREAD_LIGHTS = 3u;

// What a light for its shadow alone (LIGHT_SHADOW_ONLY; its colour is 0) gives a surface by its brightness, all around it.
float3 ShadowOnlyArriving(uint light, float3 surface, float3 normal, out float3 direction, out float light_distance) {
  LIGHT_ARRIVING(lights[light], light_colours[light].www, LightLinear(light))
}

// The importance picks' weight of light `light`, within reach of a pixel at `origin`: what it gives the pixel's plane where that
// is known and faces it. Elsewhere (a corner, crack or edge, a light behind the plane) the game's own normal can take it from
// any side, so its light without an angle, as RTXDI weighs a light for a place without a normal: with the angle its weight was
// 0, it was never picked and its kept bit never changed.
// [NV: RTXDI Doc\RtxdiApplicationBridge.md:154 RAB_GetLightTargetPdfForVolume; FullSample PolymorphicLight.hlsli:266-275.]
// A light for its shadow alone by its brightness, all around it. [OURS OP-428: RTXDI weighs a spot light 0 where its cone surely
// misses (FullSample PolymorphicLight.hlsli:268, LightShaping.hlsli:133); the cone is in the game's instance but not in the bridge
// yet. Until then any weight above 0 is right in the mean: NV: Doc\RtxdiApplicationBridge.md:152.]
float PickWeight(uint light, float3 origin, float3 normal, bool planar) {
  const float3 to_light = lights[light].xyz - origin;
  const float3 facing = (planar && dot(to_light, normal) > 0.f) ? normal : normalize(to_light);
  float3 direction;
  float light_distance;
  if ((LightKind(light) & LIGHT_SHADOW_ONLY) != 0u) return Luminance(ShadowOnlyArriving(light, origin, facing, direction, light_distance));
  return Luminance(LightArriving(light, origin, facing, direction, light_distance));
}

// Whether a ray from `from` reaches local light `light` (it ends at VisibilityReach); `soft`: to a point of
// its sphere (light_size; LightPoint, as the DI passes), picked by `pixel` and `index` (rt_scene.hlsli DIM_LIGHT_DISK's). Kind A
// (D-3 O-2, R-710): OCCLUDED_KIND_A.
bool LightRayReaches(uint light, float3 from, bool soft, uint2 pixel, uint index) {
  float3 light_point = lights[light].xyz;
  if (soft) {
    float chance;
    light_point = LightPoint(from, light_point, light_size,
                             float2(Random(uint4(pixel, frame, DIM_LIGHT_DISK + index)), Random(uint4(pixel, frame, DIM_LIGHT_DISK + index + 1u))),
                             LightReal(light), chance);
  }
  const float3 to_light = light_point - from;
  const float light_distance = length(to_light);
  return !OCCLUDED_KIND_A(from, to_light / light_distance, VisibilityReach(light_distance, SHADE_RAY_OFFSET), NO_GRASS_SMOKE);
}
