/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's own samplers for tests.cpp: what they draw and the chance they claim for it, one sampler (CASE_*) a build. The
// files are the helper's, unchanged (rt_rtxdi_pt_bridge.hlsli brings rt_path and rt_camera); a fault's build takes a changed
// copy of one (*_FILE). lobe_cap.hlsli: ReflectPixel's own lines for the bounded cap, cut out by tests.cpp.
// Method: NVIDIA Falcor 2 (Apache-2.0) slang/falcor2/utils/chi2.slang (a target: sample and pdf over a domain) and
// tests/python/render/scattering_tests.slang (weight, density, the density asked again from the direction).
#if !defined(SCENE_FILE)
#define SCENE_FILE "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"
#endif
#if !defined(POINT_FILE)
#define POINT_FILE "../../src/games/twattila/dlaa_helper/rt_light_point.hlsli"
#endif
#if !defined(BRIDGE_FILE)
#define BRIDGE_FILE "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"
#endif
#if !defined(GI_FILE)
#define GI_FILE "../../src/games/twattila/dlaa_helper/rt_gi_bridge.hlsli"
#endif
#if !defined(SLOT_FILE)
#define SLOT_FILE "../../src/games/twattila/dlaa_helper/rt_material_slot.hlsli"
#endif
#if defined(SHINE_FILE)
#include SHINE_FILE
#endif
#if !defined(CASE_SUN) && !defined(CASE_LAMP)
#define FADE_NUMBER_KEPT  // as rt_gi_bridge.hlsli and rt_rtxdi_pt_bridge.hlsli, which come behind the scene here
#endif
#include SCENE_FILE
#if defined(CASE_BOUNCE)
#include GI_FILE
#elif defined(CASE_SUN)
#include "../../src/games/twattila/dlaa_helper/rt_camera.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_sun.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_sun_light.hlsli"
#elif defined(CASE_LAMP)
#include "../../src/games/twattila/torch_falloff.hlsli"
#include POINT_FILE
#else
#define PT_REACH bounce_range
#define PT_EYE GlobalPlace(Camera())
#define PT_MINIMUM_THROUGHPUT 0.f
#define PT_ROULETTE_CONTINUE 1.f
#define PT_FIRST_SKY false
#define PT_AMBIENT_SKY false
#define PT_SKY_READ false
#define PT_SHINE_ON false
#define PT_GUIDE_F0(pixel) float3(0.f, 0.f, 0.f)
#define PT_MIRROR_BOUNCES 0u
#define PT_TORCH_TRIES 4u
#include BRIDGE_FILE
#endif
#if defined(CASE_SLOT)
struct MaterialNormals {  // rt_material.hlsli's
  float3 face;
  float3 shading;
};
#define SLOT_FORM_ASKED
#include SLOT_FILE
#endif

struct Drawn {
  float3 place;     // the direction; a lamp's point; x: the number of the lamp picked, or 1 for a path that goes on
  float chance;     // claimed by the draw itself; below 0: nothing drawn
  float weight;     // value / chance (scattering_tests.slang:45)
  float again;      // the chance asked again from the direction, where another function answers (BOUNCE)
  float2 side;      // SLOT: the chance of the lobe drawn; 1: a mirror's one direction
  float value;      // SLOT: what a light sample from that direction gets, over pi (SlotValue; the plain form's draws do not ask it)
};

RWStructuredBuffer<Drawn> draws : register(u0, space9);
RWStructuredBuffer<float> claims : register(u1, space9);
StructuredBuffer<float4> points : register(t0, space9);  // ClaimMain's directions

cbuffer Case : register(b0, space9) {
  float3 axis;     // the normal, or where the lamp stands from the surface at 0
  float a;         // a leaf's share, the lobe's alpha, the lamp's radius
  float3 view;     // the lobe's, in its own frame
  uint seed;
  uint count;
  bool real_light;
  bool whole_cap;  // the lobe without the bounded cap: Own ReSTIR's reservoirs, LobeDensity, hosts without the environment
#if defined(CASE_SLOT)  // MakeSlot's
  float3 slot_base;
  uint slot_kind;
  float3 slot_f0;
  float slot_roughness;
  float3 slot_face;
  float slot_opacity;
  float slot_through;
  float slot_leaf_light;
  bool slot_with_shine;  // the unified path tracer's form
  bool slot_plain;       // a hit without a material
#endif
};

// Numbers of the test's own, no two draws' alike; 24 bits, as Random's.
float2 White(uint index, uint pair) {
  return float2(Pcg4d(uint4(index, seed, pair, 0x7C5Bu)).xy >> 8) * (1.f / 16777216.f);
}

#if defined(CASE_BOUNCE)
// The Light Bounce's surface at the middle of tests.cpp's 5 x 5 positions, a plane: its normal as TexelSurface takes it.
float3 DrawnNormal() {
  return PixelNormal(uint2(2u, 2u), positions[uint2(2, 2)]);
}
#elif defined(CASE_LEAF)
RAB_Surface Leaf() {
  RAB_Surface surface = (RAB_Surface)0;
  surface.normal = axis;
  surface.transmittance = a;
  return surface;
}
#elif defined(CASE_SLOT)
MaterialSlot HitSlot() {
  MaterialNormals normals;
  normals.face = slot_face;
  normals.shading = axis;
  slot_unified = slot_with_shine;
  return MakeSlot(slot_kind, slot_plain, slot_base, slot_f0, slot_roughness, slot_opacity, slot_through, slot_leaf_light, normals, view);
}
#elif defined(CASE_LOBE)
#include "lobe_cap.hlsli"  // void LobeCap(view_local, n_dot_v, alpha, bounded, out cap_k, out cap_share)
#endif

// The chance the shipped code claims for a direction (over solid angle).
float Claim(float3 direction) {
#if defined(CASE_COSINE)
  return max(dot(axis, direction), 0.f) / 3.14159265f;  // what its callers count on: no function of its own
#elif defined(CASE_BOUNCE)
  // The lobe ReSTIR GI weighs the direction by, its normal through the texel's packed surface.
  return GiLobe(GiSurface(positions[uint2(2, 2)], PackGiSurface(DrawnNormal(), 1.f, 1.f, 0.f), NO_DRAWN_FACE, false), direction).x;
#elif defined(CASE_LEAF)
  return RAB_SurfaceEvaluateBrdfPdf(Leaf(), direction);
#elif defined(CASE_SLOT)
  return SlotDensity(HitSlot(), view, direction);
#elif defined(CASE_LOBE)
  if (direction.z <= 0.f) return 0.f;
  float cap_k, cap_share;
  LobeCap(view, view.z, a, !whole_cap, cap_k, cap_share);
  return GgxReflectionDensity(view.z, saturate(normalize(view + direction).z), a) / cap_share;
#else
  return 0.f;
#endif
}

[numthreads(64, 1, 1)]
void DrawMain(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint index = (group.y * 1024u + group.x) * 64u + thread;
  if (index >= count) return;
  Drawn drawn = (Drawn)0;
  const float2 random = White(index, 0u);
#if defined(CASE_COSINE)
  drawn.place = CosineDirection(axis, random.x, random.y);
  drawn.chance = Claim(drawn.place);
  drawn.weight = 1.f;
#elif defined(CASE_BOUNCE)
  // PathTraceTexel's first ray with its own two numbers. The chance is written again here: PathTraceTexel's W (pi over the cosine) stands
  // inside it, no test can call it.
  const float3 normal = DrawnNormal();
  const uint2 texel = uint2(index & 4095u, index >> 12);
  drawn.place = CosineDirection(normal, Random(uint4(texel, seed, DIM_FIRST_DIRECTION)), Random(uint4(texel, seed, DIM_FIRST_DIRECTION + 1u)));
  drawn.chance = max(dot(normal, drawn.place), 0.f) / 3.14159265f;
  drawn.weight = 1.f;
  drawn.again = Claim(drawn.place);
#elif defined(CASE_LEAF)
  RTXDI_RandomSamplerState rng = RTXDI_InitRandomSampler(uint2(index & 4095u, index >> 12), seed, 0u);
  if (!RAB_SurfaceImportanceSampleBrdf(Leaf(), rng, drawn.place)) drawn.chance = -1.f;
  else drawn.chance = Claim(drawn.place);
  drawn.weight = 1.f;
#elif defined(CASE_LOBE)
  float cap_k, cap_share;
  LobeCap(view, view.z, a, !whole_cap, cap_k, cap_share);
  const float3x3 basis = float3x3(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f);
  drawn.place = GgxDirection(basis, view, view, a, random, cap_k);
  drawn.chance = (drawn.place.z > 0.f) ? Claim(drawn.place) : -1.f;  // below the horizon: counted with nothing (rt_path.hlsli)
  drawn.weight = (drawn.place.z > 0.f) ? GgxSampleWeight(view.z, drawn.place.z, a) * cap_share : 0.f;
#elif defined(CASE_SLOT)
  bool mirrored;
  const float3 kept = SlotDraw(HitSlot(), view, float3(random, White(index, 1u).x), drawn.place, drawn.chance, drawn.side.x, mirrored);
  drawn.weight = Luminance(kept);
  drawn.side.y = mirrored ? 1.f : 0.f;
  drawn.again = Claim(drawn.place);
  drawn.value = Luminance(SlotValue(HitSlot(), view, drawn.place)) * (1.f / 3.14159265f);
  // Counted with nothing: the shine's draws under the horizon or flat on it. A mirror's has no density: tests.cpp judges it by its share.
  if (!mirrored && !any(kept) && (drawn.chance == 0.f || (drawn.chance == 1.f && drawn.again != 1.f))) drawn.chance = -1.f;
#elif defined(CASE_SUN)
  drawn.place = SunLightPoint(sun[uint2(0, 0)].xyz, random);
  drawn.chance = 1.f;
  drawn.weight = 1.f;
#elif defined(CASE_LAMP)
  drawn.place = LightPoint(0.f, axis, a, random, real_light, drawn.chance);
  drawn.weight = 1.f;
#elif defined(CASE_PICK)
  float total;
  const LightPick pick = PickLocalLight(0.f, axis, random.x, total);
  drawn.place.x = pick.index;
  drawn.chance = (pick.weight > 0.f) ? pick.weight / total : -1.f;
  drawn.weight = total;
#elif defined(CASE_ROULETTE)
  float boost;
  drawn.place.x = RouletteEnds(a, 3u, uint2(index & 4095u, index >> 12), 0u, boost) ? 0.f : 1.f;
  drawn.chance = 1.f / boost;
  drawn.weight = boost;
#endif
  draws[index] = drawn;
}

[numthreads(64, 1, 1)]
void ClaimMain(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
  const uint index = (group.y * 1024u + group.x) * 64u + thread;
  if (index < count) claims[index] = Claim(points[index].xyz);
}
