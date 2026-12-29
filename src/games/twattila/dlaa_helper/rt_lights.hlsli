/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// 64-bit Attila: only where NVIDIA's torch light has no room, or can not run (rt_core.hpp TorchStandIn) [OURS OP-040].
// The local lights' shadows' declarations (rt_lights.cs_6_5.hlsl had them): the mask and the kept bits, the rays'
// counts, LightRayReaches, the lights near a tile. Includers: rt_lights (the hybrid) and rt_pt_primary (the unified path
// tracing mode), after rt_scene.hlsli, rt_camera.hlsli and rt_light_tiles.hlsli; rt_lights_pixel.hlsli is main's body that uses them.
// Deviation (U2, ours + why): new files, not in the design's list (A13.3): rt_light_tiles.hlsli is included by the DI
// passes, so resources declared there would enter their DXIL; these keep every DI header's bytes.
// Included where rt_lights declared them (after rt_light_tiles.hlsli): DXC numbers the UAV ranges in declaration order,
// so their place keeps the hybrid's bytes (W0).

RWTexture2D<uint> light_mask : register(u22);
RWTexture2D<uint> light_history[2] : register(u32);  // the bits kept over frames

#include "./rt_light_point.hlsli"
#if defined(LIGHTS_DI) || defined(PT_PRIMARY)
#include "./rt_seen_cloth.hlsli"
Texture2D<float4> guide_normals : register(t12);  // a: with GUIDE_SHEET
// path_flags in a trace: guide_normals hold this frame's marks, for the torches' picks (the paths' PATH_REUSE_PARITY: another request's word).
static const uint PATH_TORCH_SHEETS = 4096u;
#endif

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
// its sphere (light_size; LightPoint, as the DI passes), picked by `pixel` and `index` (rt_scene.hlsli DIM_LIGHT_DISK's).
// `face`: the pixel's drawn triangle; with one `from` is its place (rt_scene.hlsli RayStart).
bool LightRayReaches(uint light, float3 from, bool soft, uint2 pixel, uint index, DrawnFace face) {
  float3 light_point = lights[light].xyz;
  if (soft) {
    float chance;
    light_point = LightPoint(from, light_point, light_size,
                             float2(Random(uint4(pixel, frame, DIM_LIGHT_DISK + index)), Random(uint4(pixel, frame, DIM_LIGHT_DISK + index + 1u))),
                             LightReal(light), chance);
  }
  const float3 to_light = light_point - from;
  const float light_distance = length(to_light);
  if (UnderLitFace(face, to_light / light_distance)) return false;
  const float3 start = LightRayStart(from, face, to_light / light_distance);
  const float3 to_point = light_point - start;  // aimed again from where the ray leaves
  const float reach = length(to_point);
  return !OCCLUDED_KIND_A_FROM(start, to_point / max(reach, 1e-6f), RayBegin(face, SHADE_RAY_OFFSET),
                               any(face.normal != 0.f) ? PlaceReach(reach, SHADE_RAY_OFFSET) : VisibilityReach(reach, SHADE_RAY_OFFSET), NO_GRASS_SMOKE);
}

// The lights near a tile (a group): the box round its pixels' places, then each light once against it, so that a pixel measures its
// distance to those alone and not to all 128 [src: Olsson, Billeter, Assarsson 2012, Clustered Deferred and Forward Shading, 3.2: the
// box of a cluster's own samples, a min and a max over them; AMD TiledLighting11 8ee93c04f (MIT) TilingCommonHeader.h:320-321 the
// lights shared out among the group's threads]. No bit depends on it: the pixel's own test stays.
// The box grows by the most a pixel's rays can start off its place, for its test is made there [NV: RTXDI-Library b67f61c
// Include/Rtxdi/LightSampling/PresamplingFunctions.hlsli:197, ReGIR.h:134-138: a light cell's radius grows by the most a surface's
// place is moved when the cell is read]: START_PAST_REACH and at most 3 SurfaceOffset (RayOrigin, StartPast, exact normals' PastHidden).
// [OURS OP-396: the numbers: a fourth SurfaceOffset and a thousandth of the reach (TileNear), far more than float32 loses.]
groupshared int tile_low[3];    // the box's corners as InOrder's numbers
groupshared int tile_high[3];
groupshared uint tile_near[4];  // the lights near it (128 bits)

// float32's bits as integers in the floats' order, and back: its own inverse. A NaN lies past the infinities, and then only adds lights
// (max and min take the number of the two).
int3 InOrder(int3 bits) { return bits ^ ((bits >> 31) & 0x7FFFFFFF); }

void TileBoxClear(uint index) {
  if (index < 3u) {
    tile_low[index] = 0x7F800000;           // InOrder(infinity)
    tile_high[index] = asint(0x807FFFFFu);  // InOrder(-infinity)
  }
  if (index < 4u) tile_near[index] = 0u;
}

// A surface pixel's place (StartPlace's) into the box: the wave's own first, then its first lane's into the group's [NV: RTXPT 303b408a
// Rtxpt/Shaders/Libraries/LightsBaker/LightsBaker.hlsl:387-392; floats as whole numbers: RTXMG 5895f73
// rtxmg/hiz/shaders/zbuffer_minmax.hlsl:16, :53-54, where the group's first thread alone writes, one wave of its eight: not taken].
// As InOrder's numbers in the wave too: a float min could take the other lanes' places away with a NaN.
void TileBoxHold(float4 start_place) {
  const float growth = 4.f * SurfaceOffset(StartDistance(start_place)) + (((path_flags & PATH_START_PAST) != 0u) ? START_PAST_REACH : 0.f);
  const int3 low = WaveActiveMin(InOrder(asint(start_place.xyz - growth)));
  const int3 high = WaveActiveMax(InOrder(asint(start_place.xyz + growth)));
  if (WaveIsFirstLane()) {
    InterlockedMin(tile_low[0], low.x);
    InterlockedMin(tile_low[1], low.y);
    InterlockedMin(tile_low[2], low.z);
    InterlockedMax(tile_high[0], high.x);
    InterlockedMax(tile_high[1], high.y);
    InterlockedMax(tile_high[2], high.z);
  }
}

// Every thread asks two lights (`index` and `index` + 64), as TileList's; by squares [NV: Donut-Samples d766a7697
// examples/work_graphs/lighting.hlsli PointInSpotLight].
void TileNear(uint index, uint count) {
  const float3 low = asfloat(InOrder(int3(tile_low[0], tile_low[1], tile_low[2])));
  const float3 high = asfloat(InOrder(int3(tile_high[0], tile_high[1], tile_high[2])));
  [unroll]
  for (uint pair = 0u; pair < 2u; ++pair) {
    const uint light = index + (pair * 64u);
    if (light >= count) continue;
    const float4 place = lights[light];
    const float3 away = place.xyz - min(max(place.xyz, low), high);
    const float reach = place.w * 1.001f;
    if (dot(away, away) <= reach * reach) InterlockedOr(tile_near[light >> 5u], 1u << (light & 31u));
  }
}
