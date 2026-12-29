/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What a surface that a ray met sends back of the light from one direction, by its material: the one place where a hit's f x cosine is
// written (R-2386, R-2749). Every light sample of a hit, every next ray and every joint of a path takes it from here, so that all see one
// material [NV: RTXDI FullSample RtxdiApplicationBridge\RAB_LightSampling.hlsli:79-85]. rt_path.hlsli includes it in the builds with
// RT_HIT_MATERIALS alone. After NVIDIA's methods, written new (RTXPT's licence allows no copy): RTXPT's solid, the forest's leaf; the join is OURS.
//
// Light in the helper is E / pi, what a white matte surface sends back. So a hit's factor is pi x f x cosine: SlotValue. Nobody multiplies by
// a colour, a cosine or a share of light that goes through after it.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_SLOT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_SLOT_HLSLI_

#include "../material_shine.hlsli"

// Whether a hit answers as the unified path tracer's: the matte colour and the shine beside it, which share the light. Else plain, as NVIDIA's
// TEACHING sample for a game's own picture beside rays: the base colour whole and no shine [NV: RTXPT IntroSample\IntroHitLighting.hlsli:37,
// :114, :117]. For the light cache that is NVIDIA's production text too (path tracing performance paper, Table 3). For the paths, the
// reflections and ReSTIR PT without the shine's code it is a step: RTXDI FullSample, RTXPT, RTX Remix and NRD-Sample light such a hit with
// its shine (R-2386). The reference stands for either (SLOT_FORM_ASKED). HITS_SHINE: the hybrid's paths with that step, so far in tests alone.
#if defined(SLOT_FORM_ASKED)
static bool slot_unified = false;
#elif (defined(UNIFIED_PT) && !defined(PT_MATTE)) || defined(HITS_SHINE)
static const bool slot_unified = true;
#else
static const bool slot_unified = false;
#endif

static const uint SLOT_NONE = 0u;
static const uint SLOT_SOLID = 1u;
static const uint SLOT_LEAF = 2u;   // light goes through by NVIDIA's lobe of a forest's leaves
static const uint SLOT_SHEET = 3u;  // cloth, sails and flags: a share goes through, by the cosine

struct MaterialSlot {
  float3 base;    // the matte colour: the base colour (plain) or the diffuse one (unified)
  float3 front;   // all the matte light sent back to the front: the base, a sheet's less what goes through
  float3 back;    // all that goes through
  float behind;   // the chance that a matte draw goes to the back
  float matte;    // the chance of the matte draw; 1 in the plain form
  float through;  // a sheet's share that goes through; 0 for the others
  uint kind;
  bool plain;     // a surface without a material of the game's: plain in either form
  float3 normal;  // shading
  float3 face;    // the triangle's
  float3 f0;
  float roughness;
  bool mirror;  // the shine is one direction
#if defined(LOBE_SHARES)
  MaterialSplit split;  // how the two share the light; 0 in the plain form
#endif
};

// A leaf's lobe on its far side, the light head on 1, a quarter at the rim; x its cosine / pi it holds all the light (1.1: twice the integral
// of mix(0.25, 1, x^1.5)) [NV: dx12_forest_ray_tracing 86e32b7 shaders\renderer\raytrace_beauty_gi.rgen.hlsl:536-551, :705-714].
static const float SLOT_LEAF_WHOLE = 1.1f;
float SlotBackShape(uint kind, float cosine) {
  return (kind == SLOT_LEAF) ? (lerp(0.25f, 1.f, pow(cosine, 1.5f)) * (1.f / SLOT_LEAF_WHOLE)) : cosine;
}

// `opacity`: how thick the leaf is (rt_material.hlsli MaterialLeafAlpha); `leaf_light`: how strong a leaf's far side is (Light Through Leaves; her 0.38
// [NV: renderer_scene.cpp:721] is the row's default); `view`: toward where the ray came from. The normals are turned to it.
MaterialSlot MakeSlot(uint kind, bool plain, float3 base, float3 f0, float roughness, float opacity, float through, float leaf_light,
                      MaterialNormals normals, float3 view) {
  MaterialSlot slot;
  slot.base = base;
  slot.front = base * (1.f - through);
  slot.back = base * through;
  slot.through = through;
  slot.kind = kind;
  slot.plain = plain;
  slot.normal = normals.shading;
  slot.face = normals.face;
  slot.f0 = f0;
  slot.roughness = roughness;
  // Under 0.04 a mirror [NV: RTXPT BSDFs\BxDF.hlsli:53-54; FullSample RAB_Surface.hlsli:362-367], by the roughness itself, as the first surfaces.
  slot.mirror = slot_unified && !plain && roughness < 0.04f;
  if (kind == SLOT_LEAF) {
    // [NV: raytrace_beauty_gi.rgen.hlsl:705-714] Her lobe has no cosine and no 1 / pi: that is why a pi stands here.
    const float3 sent = base * float3(0.85f, 1.35f, 0.45f) * (leaf_light * lerp(1.5f, 0.3f, opacity * opacity) * (3.14159265f * SLOT_LEAF_WHOLE));
    // Never more than arrives, each colour alone: a leaf's front and back are one material, and the light cache feeds itself
    // [NV: MDL-SDK libbsdf.cpp:9381-9712 color_clamped_mix, the front first].
#if defined(MUTANT_SLOT_LEAF_UNBOUND)
    slot.back = sent;  // tests only
#else
    slot.back = sent * min(max(1.f - base, 0.f) / max(sent, 1e-6f), 1.f);
#endif
#if defined(MUTANT_SLOT_LEAF_PI)
    slot.back *= 1.f / 3.14159265f;  // tests only
#endif
  }
  const float to_front = Luminance(slot.front);
  const float to_back = Luminance(slot.back);
  const float both = to_front + to_back;
#if defined(MUTANT_SLOT_BLACK)
  slot.behind = to_back / both;  // tests only: a black texel, 0 / 0. Ask SlotDraw itself: a path ends at such a weight, the cache keeps whole numbers
#else
  slot.behind = (both < 1e-7f) ? 0.f : (to_back / both);
#endif
  slot.matte = 1.f;
  if (slot_unified && !plain) {
    // [NV: FullSample RAB_Surface.hlsli:102-108; both sides count: RTXPT BSDFs\BxDF.hlsli:767-789]
    const float all = both + Luminance(MaterialShineFresnel(f0, saturate(dot(slot.normal, view))));
    if (all >= 1e-7f) slot.matte = both / all;
  }
#if defined(LOBE_SHARES)
  slot.split = (MaterialSplit)0;
  if (slot_unified && !plain) {
    slot.split = MaterialSplitOf(MaterialBrightness(base) * (1.f - MATERIAL_DIELECTRIC), f0, roughness, LobeShares(saturate(dot(slot.normal, view)), roughness * roughness));
  }
#endif
  return slot;
}

// Frostbite's matte lobe over Lambert's [NV: RTXPT BSDFs\BxDF.hlsli:159-210; Lagarde and de Rousiers 2014, 3.1.3]. Only test builds take it (MATTE_FORM 2).
float SlotFrostbite(float roughness, float n_dot_v, float n_dot_l, float l_dot_h) {
  if (min(n_dot_v, n_dot_l) < 1e-6f) return 0.f;
  const float bias = 0.5f * roughness;
  const float grazing = bias + (2.f * roughness * l_dot_h * l_dot_h) - 1.f;
  // Head on a cosine can round to a hair over 1, and pow of a number under 0 is no number [NV: RTXPT BSDFs\Fresnel.hlsli:22-30].
  const float light_scatter = 1.f + (grazing * pow(max(1.f - n_dot_l, 0.f), 5.f));
  const float view_scatter = 1.f + (grazing * pow(max(1.f - n_dot_v, 0.f), 5.f));
  return light_scatter * view_scatter * lerp(1.f, 1.f / 1.51f, roughness);
}

// Its matte part alone, as it is beside the shine: the shine is neither drawn nor counted.
void SlotWithoutShine(inout MaterialSlot slot) {
  slot.matte = 1.f;
  slot.mirror = true;
}

// SlotValue's two lobes. A mirror's shine is not here: it is no light sample's direction (SlotDraw).
void SlotParts(MaterialSlot slot, float3 view, float3 light, out float3 matte, out float3 shine) {
  matte = 0.f;
  shine = 0.f;
  const float n_dot_l = dot(slot.normal, light);
  if (n_dot_l <= 0.f) {
    matte = slot.back * SlotBackShape(slot.kind, saturate(-n_dot_l));
#if defined(LOBE_SHARES)
    // A leaf's too: every lobe on the far side keeps what the Fresnel at the view lets through [NV: vk_gltf_renderer 2026.12
    // bsdf.h.slang:453-454, :648-655].
    if (slot_unified && !slot.plain) matte *= MaterialMatteBehind(slot.split, saturate(dot(slot.normal, view)));
#endif
    return;
  }
  // Between the two planes no light comes or goes: the ray would meet its own triangle [NV: FullSample RAB_Surface.hlsli:310-317]. Through a
  // leaf or a sheet it comes from there.
  if (slot.kind == SLOT_SOLID && dot(slot.face, light) <= 0.f) return;
  matte = slot.front * n_dot_l;
  if (!slot_unified || slot.plain) {
#if defined(MUTANT_SLOT_PLAIN_FROSTBITE)
    matte *= SlotFrostbite(slot.roughness, dot(slot.normal, view), saturate(n_dot_l), saturate(dot(light, normalize(view + light))));  // tests only
#endif
    return;
  }
#if defined(LOBE_SHARES)
  // [NV: vk_gltf_renderer 2026.12 bsdf.h.slang:533-547], as a first surface (rt_rtxdi_pt_bridge.hlsli PtMatteValue).
#if MATTE_FORM == 2
  matte *= SlotFrostbite(slot.roughness, dot(slot.normal, view), saturate(n_dot_l), saturate(dot(light, normalize(view + light))));
#else
  const float alpha = slot.roughness * slot.roughness;
  matte *= MaterialMatteFront(slot.split, LobeShares(saturate(n_dot_l), alpha), slot.base, alpha, slot.normal, view, light);
#endif
  if (slot.mirror) return;
  const float3x3 basis = Basis(slot.normal);
  shine = MaterialShineSplit(mul(basis, view), mul(basis, light), slot.roughness * slot.roughness, slot.f0, slot.split);
#else
  matte *= SlotFrostbite(slot.roughness, dot(slot.normal, view), saturate(n_dot_l), saturate(dot(light, normalize(view + light))));
  if (slot.mirror) return;
  const float3x3 basis = Basis(slot.normal);
  shine = MaterialShine(mul(basis, view), mul(basis, light), slot.roughness * slot.roughness, slot.f0);
#endif
#if !defined(MUTANT_SLOT_SHINE_PI)
  shine *= 3.14159265f;  // MaterialShine is f x cosine
#endif
}

// pi x f x cosine toward `view` of the light from `light`.
float3 SlotValue(MaterialSlot slot, float3 view, float3 light) {
  float3 matte;
  float3 shine;
  SlotParts(slot, view, light, matte, shine);
  return matte + shine;
}

// SlotDraw's chance of `light` a unit of solid angle. A mirror's one direction counts 0: what a joint of ReSTIR PT asks must be finite there,
// so the bridge asks it of a slot that is none.
float SlotDensity(MaterialSlot slot, float3 view, float3 light) {
  const float n_dot_l = dot(slot.normal, light);
#if defined(MUTANT_SLOT_DENSITY_WHOLE)
  const float2 sides = 1.f;  // tests only: without the odds of the sides
#else
  const float2 sides = float2(1.f - slot.behind, slot.behind);
#endif
  if (n_dot_l <= 0.f) return slot.matte * sides.y * SlotBackShape(slot.kind, saturate(-n_dot_l)) * (1.f / 3.14159265f);
  const float cosine_density = slot.matte * sides.x * n_dot_l * (1.f / 3.14159265f);
  if (!slot_unified || slot.plain || slot.mirror) return cosine_density;
  const float3x3 basis = Basis(slot.normal);
  return cosine_density + ((1.f - slot.matte) * MaterialShineDensity(mul(basis, view), mul(basis, light), slot.roughness * slot.roughness));
}

// The next direction: the lobe, the side and the direction by three numbers, whatever the material, so that a path walked again over another
// one finds its later numbers in place [NV: FullSample RAB_Surface.hlsli:343-381]. Gives what the path keeps of the light from there,
// SlotValue over pi x `density`; 0: nothing comes from there, the path ends. `side_share`: the chance of the lobe drawn; `mirrored`: a
// mirror's one direction, density 1.
// A leaf's far side is drawn by its own lobe, a constant (5 / 11 of it) and a power [OURS OP-477: dx12_forest_ray_tracing, whose lobe it is,
// draws a cosine; the same mean].
float3 SlotDraw(MaterialSlot slot, float3 view, float3 random, out float3 direction, out float density, out float side_share, out bool mirrored) {
  density = 1.f;
  mirrored = false;
  if (slot_unified && random.x >= slot.matte) {
    side_share = 1.f - slot.matte;
    if (slot.mirror) {
      mirrored = true;
      direction = reflect(-view, slot.normal);
      const bool sent = dot(direction, slot.normal) > 0.f && dot(direction, slot.face) > 0.f;
      return sent ? (MaterialShineFresnel(slot.f0, saturate(dot(slot.normal, view))) / side_share) : 0.f;
    }
    const float3x3 basis = Basis(slot.normal);
    direction = mul(MaterialShineDirection(mul(basis, view), slot.roughness * slot.roughness, random.yz), basis);
    if (dot(direction, slot.normal) <= 0.f) return 0.f;
  } else {
    float opened = saturate(random.x / slot.matte);
    const bool to_back = opened < slot.behind;
    side_share = slot.matte * (to_back ? slot.behind : (1.f - slot.behind));
    if (to_back && slot.kind == SLOT_LEAF) {
      opened /= slot.behind;
#if defined(MUTANT_SLOT_LEAF_HALF)
      const float even = 0.5f;  // tests only
#else
      const float even = 5.f / 11.f;
#endif
      const float cosine = (opened < even) ? random.y : pow(random.y, 0.4f);
      const float side = sqrt(saturate(1.f - (cosine * cosine)));
      const float angle = 6.2831853f * random.z;
      direction = mul(float3(side * cos(angle), side * sin(angle), cosine), Basis(-slot.normal));
    } else {
      direction = CosineDirection(to_back ? -slot.normal : slot.normal, random.y, random.z);
    }
    if (!slot_unified || slot.plain) {
      // The plain lobes are drawn as they are: what is kept is a side's whole light over its odds.
      density = SlotDensity(slot, view, direction);
      if (to_back) return slot.back / slot.behind;
      // precise, in a value of its own: else dxc 1.9.2609.5 marks one of its two copies of this dot product exact or not by chance, and the same
      // file gives other bytes from one compile to the next.
      precise const float face_side = dot(direction, slot.face);
      return (slot.kind == SLOT_SOLID && face_side <= 0.f) ? 0.f : (slot.front / (1.f - slot.behind));
    }
  }
  density = SlotDensity(slot, view, direction);
  return (density > 0.f) ? (SlotValue(slot, view, direction) / (3.14159265f * density)) : 0.f;
}

// The normal that says on which side of a hit a ray leaves it, a light's and the path's next one: the shading normal [NV: RTXPT
// PathTracerNEE.hlsli:173-189], a leaf's its triangle's. The game bends a leaf's normal far off its triangle, toward the sky: by that one the
// ray would start on the wrong side and meet its own leaf [NV: dx12_forest_ray_tracing 86e32b7 shaders\renderer\raytrace_beauty_gi.rgen.hlsl
// :465-472, :531, :735, whose leaf this is; the next ray: vk_gltf_renderer shaders\gltf_pathtrace.slang:788-789].
float3 SlotSide(uint kind, float3 normal, float3 face) {
#if defined(MUTANT_SLOT_LEAF_SIDE)
  return normal;  // tests only
#else
  return (kind == SLOT_LEAF) ? face : normal;
#endif
}

// Whether a ray along `direction` leaves the hit from behind it. Not by the record's share: grass has none, and its own back would lie in its
// shadow. Never a solid: a torch of the Game's Look gives its centre's light while its ray goes to a point of its sphere, so a lamp close to a
// wall has points behind it, which a ray from inside the wall would reach.
bool SlotBehind(uint kind, float3 normal, float3 face, float3 direction) {
#if !defined(MUTANT_SLOT_SOLID_BEHIND)  // tests only
  if (kind == SLOT_SOLID) return false;
#endif
  return dot(direction, SlotSide(kind, normal, face)) <= 0.f;
}

// Where a ray toward `light` leaves the hit: from its `front` or from `behind` it.
float3 SlotStart(MaterialSlot slot, float3 light, float3 front, float3 behind) {
#if defined(MUTANT_SLOT_START_FRONT)
  return front;  // tests only
#else
  return SlotBehind(slot.kind, slot.normal, slot.face, light) ? behind : front;
#endif
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_SLOT_HLSLI_
