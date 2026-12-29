/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// How strongly a point of a burning surface glows: the game's own fire formula, from its G-buffer shaders (066ED02C and the
// other forms below: every one of Attila's and its TDD mod's that reads a fire map). Read by the fire passes (rt_fire_lights.hlsl)
// and at the hit of a path's ray. It is a weight without a colour: how bright a fire is, its point light says.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_WEIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_WEIGHT_HLSLI_

// The formula's forms. All have the same glow; they differ in the fire map's UV and in the colour and the burn it takes.
static const uint FIRE_NONE = 0u;    // no fire map, or it is read as rain noise alone (05EB66BA, 0069F57A); grass (39F985CD)
static const uint FIRE_MESH = 1u;    // 066ED02C, 09498A96, TDD's 0056B78C (burn v8.x); units 1AC349E1, 20C2F9F5 (v8.z)
static const uint FIRE_BRANCH = 2u;  // 1018EC96, TDD's 109870CB (v3.z)
static const uint FIRE_LEAF = 3u;    // 75F9138C, EFA58B76, TDD's 613FCA73, D0A0255A (v2.w); without their tint and crown occlusion
static const uint FIRE_ROPE = 4u;    // 48582FE0 (v1.w)
static const uint FIRE_CLOTH = 5u;   // 11EF5BB2 as weightedcloth (v10.y)

// dlaa_bridge.h RT_LIGHT_OF_FIRE, a bit of a listed light's kind: the game hung this light's fire on a mesh.
static const uint TORCH_OF_FIRE = 128u;

// What the formula reads at a point, or its means over a triangle.
struct FireInputs {
  // The material's linear colour before the fire: faction colours, dirt and damage in it, and the rigid meshes' maps divided by
  // their alpha, as their shaders do. FIRE_BRANCH, FIRE_LEAF: the map as it is.
  float3 colour;
  float alpha;    // the colour map's (FIRE_LEAF, FIRE_CLOTH)
  float3 burnt;   // the burnt colour map (FIRE_BRANCH, FIRE_LEAF)
  float2 still;   // the fire map's z and w at FireUv
  float scroll;   // the fire map's x at FireUv + (0, FIRE_SCROLL x time)
  float burn;     // the instance's
};

static const float FIRE_SCROLL = 0.05f;  // the fire map's UV a second

// The fire map's UV; linear, so it turns a footprint of `uv` into the fire map's too.
float2 FireUv(uint form, float2 uv) {
  if (form == FIRE_ROPE) return uv.yx * float2(0.03f, 0.06f);
  if (form == FIRE_BRANCH || form == FIRE_LEAF) return uv * 0.6f;
  return uv * float2(1.2f, 1.5f);
}

// The luminance of what the shader adds for its glow, (0.53, 0.07, -0.12) x the scrolling map x the rest; its negative blue
// counts as none. 0 to FIRE_BRIGHTEST (a burnt-out surface no longer glows).
float FireWeight(uint form, FireInputs inputs) {
  static const float3 LUMINANCE = float3(0.2126f, 0.7152f, 0.0722f);
  float3 colour = inputs.colour;
  float burn = inputs.burn;
  if (form == FIRE_BRANCH || form == FIRE_LEAF) {
    colour = lerp(colour, inputs.burnt, burn);
    if (form == FIRE_LEAF && inputs.alpha > 0.f) colour /= inputs.alpha;
  } else if (form == FIRE_CLOTH) {
    // Cloth burns from its alpha's low end, each point in its turn.
    burn = 1.f - smoothstep(0.f, 0.7f, inputs.alpha - (burn * 1.7f - 0.7f));
  }
  if (form == FIRE_NONE || !(burn > 0.f)) return 0.f;
  const float dark = saturate(1.f - 15.f * dot(colour, LUMINANCE));
  const float embers = min(10.f * pow(max(inputs.still.x, 0.f), 1.8f), 1.f);
  const float covered = min(pow(max(1.f - inputs.still.y, 0.f), burn), 1.f) * burn;
  const float glow = saturate(5.f * inputs.scroll) * dot(max(float3(0.53f, 0.07f, -0.12f), 0.f), LUMINANCE);
  return saturate((dark + embers) * glow * covered * (1.f - max(burn - 0.025f, 0.f)));
}

// The burn's factor in FireWeight, the same at every point of a surface: a mean without it changes slowly (rt_fire_lights
// FIRE_AREA). Cloth has none, each of its points burns in its turn. Not positive past the burn's end.
float FireBurnFactor(uint form, float burn) { return (form == FIRE_CLOTH) ? 1.f : burn * (1.f - max(burn - 0.025f, 0.f)); }

static const float FIRE_BRIGHTEST = 0.0855f;  // on a black material with full embers at a burn of 0.5125

// The part of a torch's light that its fire's triangles give at path hits is FireReach(W) x the mean of FireAlight over W; the
// torch itself gives the rest there (rt_fire_lights FIRE_TWIN). [OURS: RTXPT's emitters have no torch beside them. Shares, no
// switch: each rises from 0, and the light at hits changes with who gives it.]
// By size, `area` = W, m2 of area x weight over all its triangles: all from 0.2 m2 of the brightest glow on, the disk of 0.25 m
// radius that the torch's own shadows already have (rt_lights.hlsli). On less, the whole light would be a smaller and brighter
// lamp than the torch it replaces.
float FireReach(float area) { return min(area / (0.2f * FIRE_BRIGHTEST), 1.f); }

// By burn: the glow's own rise and fall, burn x (1.025 - burn) above, as a part of its peak and without the 2.5 % that are left
// at its end. A torch the game draws in a burnt-out house, or in one that has just caught, stays the torch the artist put there:
// by size alone 35 m2 of black wall would take its light.
float FireAlight(float burn) { return saturate(4.f * burn * (1.f - burn)); }

// A burning placement's radiance is FireWeight x this RGB scale: its point lights' own light, shared out. As three halves in
// 1/64: a strong light over a small fire passes a half's largest number. The list uses the same rounded value as the hits.
static const float FIRE_SCALE_UNIT = 64.f;

float3 FireUnpackScale(uint2 packed) {
  return f16tof32(uint3(packed.x, packed.x >> 16u, packed.y)) * FIRE_SCALE_UNIT;
}

uint2 FirePackScale(float3 scale) {
  const uint3 halves = f32tof16(min(scale / FIRE_SCALE_UNIT, 65504.f));
  return uint2(halves.x | (halves.y << 16u), halves.z);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_WEIGHT_HLSLI_
