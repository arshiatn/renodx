/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_TERRAIN_JOIN_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_TERRAIN_JOIN_HLSLI_

// The terrain's material at a ray hit (R-2386, W8): the sums that rt_terrain_bake.hpp drew from above, read at the hit's
// world place, and the game's own join of them (rigidterrain's ps30_terrain_to_gbuffer_*), line by line from its listings.
//
// Nothing is bound here. The includer defines TERRAIN_INPUTS, a struct's name (fxc has no templates, and the test compiles
// this with it), whose methods read its own bindings:
//   float4 Constant(uint buffer, uint index);           a register of the game's constants, TERRAIN_CONSTANTS_*
//   float4 Sample(uint map, float3 place, float level); TERRAIN_MAP_*, with the game's sampler; z: an array's slice
//   float4 Load(uint map, uint2 texel);                 its largest mip
//   float2 Size(uint map);                              its largest mip's texels
//   float4 SampleSum(uint sum, float3 place);           linear, clamped; z: the level
//   float4 Level(uint level);                           rt_terrain_bake.hpp's Level
//   float ShroudSight(float2 uv);                       TERRAIN_MAP_SHROUD, clamped, its largest mip; 1: no map

#include "../rt_material_forms.h"
#include "./rt_shroud.hlsli"

// rt_terrain_bake.hpp's JOIN_*.
#define TERRAIN_JOIN_FULL           0u  // 4EF8E3EA
#define TERRAIN_JOIN_INFIELD        1u  // 03D1BE47
#define TERRAIN_JOIN_LOW            2u  // C219B2B6
#define TERRAIN_JOIN_PAGES          3u  // F300474D
#define TERRAIN_JOIN_GLOBAL_BLEND   4u  // 7A90748A
#define TERRAIN_JOIN_GLOBAL_MESH    5u  // C4631712
#define TERRAIN_JOIN_FORM           7u
#define TERRAIN_JOIN_RAIN_CONSTANTS 8u  // the TDD mod's twin of a form: its rain, its far maps' and its snow's edge differ

#define TERRAIN_CONSTANTS_CAMERA         0u  // camera_VS_PS
#define TERRAIN_CONSTANTS_WEATHER        1u  // weather_shared
#define TERRAIN_CONSTANTS_HEIGHT         2u  // vs_height_map_cb
#define TERRAIN_CONSTANTS_SURFACE        3u  // ps_height_map_cb
#define TERRAIN_CONSTANTS_ARRAY          4u  // ps_texture_array_cb
#define TERRAIN_CONSTANTS_MAPPING        5u  // ps_mapping_array
#define TERRAIN_CONSTANTS_GLOBAL_MAPPING 6u  // ps_global_blend_mapping_array
#define TERRAIN_CONSTANTS_SHROUD         7u  // shroud_PS

#define TERRAIN_MAP_FAR_DIFFUSE    0u
#define TERRAIN_MAP_FAR_NORMAL     1u
#define TERRAIN_MAP_INFIELD_DIFFUSE 2u
#define TERRAIN_MAP_INFIELD_NORMAL 3u
#define TERRAIN_MAP_MASK           4u
#define TERRAIN_MAP_MIDDLE_COLOUR  5u
#define TERRAIN_MAP_MIDDLE_NORMAL  6u
#define TERRAIN_MAP_NEAR_COLOUR    7u
#define TERRAIN_MAP_SNOW_NORMALS   8u
#define TERRAIN_MAP_DIFFUSE_ARRAY  9u
#define TERRAIN_MAP_NORMAL_ARRAY   10u
#define TERRAIN_MAP_LOW_NORMAL     11u
#define TERRAIN_MAP_GLOBAL_BLEND   GROUND_MAP_GLOBAL_BLEND
#define TERRAIN_MAP_SHROUD         GROUND_MAP_SHROUD

// rt_terrain_bake.hpp's BLEND_*.
#define TERRAIN_BLEND_NONE      0u
#define TERRAIN_BLEND_ADD       1u
#define TERRAIN_BLEND_ALPHA_ADD 2u
#define TERRAIN_BLEND_ALPHA     3u
#define TERRAIN_BLEND_UNKNOWN   4u
#define TERRAIN_BLENDS_UNKNOWN  0x24924u  // all six parts: no material draw came for the rock
#define TERRAIN_NO_LAYER        0xFFFFFFFFu  // rt_terrain_bake.hpp's NO_LAYER: 78D5A2EC was not drawn

static const uint TERRAIN_LEVELS = 8u;
static const float TERRAIN_ARRAY_BIAS = -0.66f;

// What the game's draws add up: colour, normal, gloss (x reflectance, y gloss, z how much of the mask's grass and paths shows,
// w how much of the middle detail), each with its weight where it has one.
struct TerrainSums {
  float4 colour;
  float4 normal;
  float4 gloss;
};

struct TerrainMaterial {
  float3 colour;       // linear
  float3 base_colour;  // as the G-buffer holds it: its root
  float3 normal;
  float gloss;
  float reflectance;
  float3 specular;  // the G-buffer's third target
};

struct TerrainHit {
  float3 world;
  float footprint;  // the width of the ray's cone on the surface, in metres
};

// A world place in a level's texture. The one place that knows how rt_terrain_bake.hpp's DrawIntoLevels lays a level out.
float2 TerrainLevelPlace(float4 level, float2 place) {
  return 0.5f + (float2(0.5f, -0.5f * level.w) * (place - level.xy) / level.z);
}

// The sums at a world place, from the level that its distance from the camera falls into [REF: dxvk-remix surface_interaction.slangh:714-723];
// past the last one's square, or where the frame has no levels (half width 0): none.
TerrainSums ReadTerrainSums(TERRAIN_INPUTS inputs, float2 place) {
  TerrainSums sums = (TerrainSums)0;
  float4 level = inputs.Level(0u);
  if (level.z <= 0.f) return sums;
#ifdef TERRAIN_TEST_LEVEL_BY_SQUARE
  // [OURS] Only the test's arm: the finest level whose square holds the place.
  uint index = 0u;
  for (uint next = 1u; next < TERRAIN_LEVELS && any(abs(place - level.xy) > level.z) && inputs.Level(next).z > 0.f; ++next) {
    index = next;
    level = inputs.Level(next);
  }
#else
  float offset = length(place - level.xy) / level.z;
  uint index = (offset > 1.f ? min((uint)ceil(log2(offset)), TERRAIN_LEVELS - 1u) : 0u);
  while (index > 0u && inputs.Level(index).z <= 0.f) {
    --index;  // to the last that the frame has
  }
  level = inputs.Level(index);
#endif
  float2 uv = TerrainLevelPlace(level, place);
  if (any(uv < 0.f) || any(uv > 1.f)) return sums;
  sums.colour = inputs.SampleSum(0u, float3(uv, index));
  sums.normal = inputs.SampleSum(1u, float3(uv, index));
  sums.gloss = inputs.SampleSum(2u, float3(uv, index));
  return sums;
}

float3 TerrainBlend(uint blend, float3 below, float3 above, float alpha) {
  switch (blend) {
    case TERRAIN_BLEND_ADD:       return below + above;
    case TERRAIN_BLEND_ALPHA_ADD: return below + (above * alpha);
    case TERRAIN_BLEND_ALPHA:     return (below * (1.f - alpha)) + (above * alpha);
    default:                      return above;
  }
}

float4 TerrainBlendTarget(uint blends, float4 below, float4 above) {
  return float4(TerrainBlend(blends & 7u, below.rgb, above.rgb, above.a),
                TerrainBlend((blends >> 3u) & 7u, below.aaa, above.aaa, above.a).x);
}

// A draw's own targets over the sums below it, as its blend state (rt_terrain_bake.hpp's ReadBlends) puts them there: a rock's,
// the whole-map layer's. A part that is not known replaces what is below: the draw's own colour and normal alone.
TerrainSums AddTerrainTargets(TerrainSums below, TerrainSums above, uint blends) {
  TerrainSums sums;
  sums.colour = TerrainBlendTarget(blends, below.colour, above.colour);
  sums.normal = TerrainBlendTarget(blends >> 6u, below.normal, above.normal);
  sums.gloss = TerrainBlendTarget(blends >> 12u, below.gloss, above.gloss);
  return sums;
}

// The mip level that a pixel as wide as the hit's footprint would take of a map that repeats every `metres`: a hit has no
// derivatives.
float TerrainMip(TERRAIN_INPUTS inputs, uint map, float metres, float footprint) {
  float2 size = inputs.Size(map);
  return log2(max(footprint * max(size.x, size.y) / metres, 1e-6f));
}

// A normal map's two channels in alpha and green; the third is the length left.
float3 TerrainNormal(float4 texel) {
  float2 xz = ((texel.wy + 0.001961f) * 2.f) - 1.f;
  return float3(xz.x, sqrt(max(0.f, 1.f - dot(xz, xz))), xz.y);
}

float TerrainSmooth(float x) {
  return x * x * (3.f - (2.f * x));
}

// A hit's place in the far maps and the mask, which lie over the whole map.
float2 TerrainMapPlace(TERRAIN_INPUTS inputs, TerrainHit hit) {
  float2 metres = inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 3u).xy * inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 4u).w;
  return (hit.world.xz / metres * float2(1.f, -1.f)) + inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 7u).x;
}

// One of them there; the longer side's metres give its level.
float4 ReadTerrainMap(TERRAIN_INPUTS inputs, TerrainHit hit, uint map) {
  float2 metres = inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 3u).xy * inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 4u).w;
  return inputs.Sample(map, float3(TerrainMapPlace(inputs, hit), 0.f), TerrainMip(inputs, map, max(metres.x, metres.y), hit.footprint));
}

// The far normal map as the forms without layers read it: x and z in red and blue.
float3 TerrainFarNormal(float4 texel) {
  float2 xz = (texel.xz * 2.f) - 1.f;
  return float3(xz.x, sqrt(max(0.f, 1.f - dot(xz, xz))), xz.y);
}

// A painted layer (grass, paths): a run of four slices of the diffuse array that the mask's value walks through, `step` 0 to 3.
float4 ReadTerrainPaint(TERRAIN_INPUTS inputs, TerrainHit hit, uint layer, float step) {
  float mapping = inputs.Constant(TERRAIN_CONSTANTS_MAPPING, layer).x;
  float metres = inputs.Constant(TERRAIN_CONSTANTS_ARRAY, (uint)mapping + 1u).x;
  float slice = trunc((mapping * 4.f) + step);
  float mip = TerrainMip(inputs, TERRAIN_MAP_DIFFUSE_ARRAY, metres, hit.footprint) + TERRAIN_ARRAY_BIAS;
  float2 place = hit.world.xz / metres;
  float share = frac(step);
  float4 paint = inputs.Sample(TERRAIN_MAP_DIFFUSE_ARRAY, float3(place, slice), mip);
  [branch] if (share != 0.f) {
    paint = lerp(paint, inputs.Sample(TERRAIN_MAP_DIFFUSE_ARRAY, float3(place, slice + 1.f), mip), share);
  }
  return paint;
}

// The mask's two painted layers.
float3 AddTerrainMask(TERRAIN_INPUTS inputs, TerrainHit hit, float amount, float3 colour) {
  [branch] if (amount == 0.f) return colour;  // a factor of 0 before its reads, as rt_material.hlsli's layers
  float2 mask = ReadTerrainMap(inputs, hit, TERRAIN_MAP_MASK).yx;
  float2 steps = saturate((mask - 0.25f) * 1.333334f) * 3.f;
  uint2 layers = (uint2)inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 4u).zy;
  for (uint index = 0u; index < 2u; ++index) {
    if (mask[index] == 0.f) continue;
    float4 layer = ReadTerrainPaint(inputs, hit, layers[index], steps[index]);
    colour = lerp(colour, layer.rgb, amount * layer.a);
  }
  return colour;
}

// The detail maps at middle distance: more with the distance, their normal less on slopes. `amount`: the layers' share.
void AddTerrainMiddle(TERRAIN_INPUTS inputs, TerrainHit hit, float distance, float amount, inout float3 colour, inout float3 normal) {
  float4 details = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 0u);
  amount *= saturate(distance / details.x);
  [branch] if (amount == 0.f) return;
  float4 slope = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 2u);
  float3 place = float3(hit.world.xz / details.y, 0.f);
  float detail = inputs.Sample(TERRAIN_MAP_MIDDLE_COLOUR, place, TerrainMip(inputs, TERRAIN_MAP_MIDDLE_COLOUR, details.y, hit.footprint)).x;
  float4 texel = inputs.Sample(TERRAIN_MAP_MIDDLE_NORMAL, place, TerrainMip(inputs, TERRAIN_MAP_MIDDLE_NORMAL, details.y, hit.footprint));
  float2 bump = ((texel.wy + 0.001961f) * 2.f) - 1.f;
  colour = lerp(colour, colour * detail, amount * details.w);
  float flat_share = 1.f - TerrainSmooth(saturate((normal.y - slope.y) / (1.f - slope.y)));
  normal.xz += amount * flat_share * slope.x * bump;
}

// The game's snow, on the sides that face the wind. `has_hard_edge`: the TDD mod's, straight across its edge.
void AddTerrainSnow(TERRAIN_INPUTS inputs, TerrainHit hit, bool has_hard_edge, inout TerrainMaterial material) {
  float4 weather = inputs.Constant(TERRAIN_CONSTANTS_WEATHER, 1u);
  float2 wind = inputs.Constant(TERRAIN_CONSTANTS_WEATHER, 0u).xy;
  float snow = weather.x;
  if (asuint(inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 7u).w) != 0u || snow <= 0.f) return;
  static const float WIDE = 0.0005f;
  static const float FINE = 0.07f;
  float3 wide = TerrainNormal(inputs.Sample(TERRAIN_MAP_SNOW_NORMALS, float3(hit.world.xz * WIDE, 0.f),
                                            TerrainMip(inputs, TERRAIN_MAP_SNOW_NORMALS, 1.f / WIDE, hit.footprint)));
  float3 fine = TerrainNormal(inputs.Sample(TERRAIN_MAP_SNOW_NORMALS, float3(hit.world.xz * FINE, 0.f),
                                            TerrainMip(inputs, TERRAIN_MAP_SNOW_NORMALS, 1.f / FINE, hit.footprint)));
  float facing = saturate(dot(-normalize(float3(wind.x, -1.f, wind.y)), normalize((wide * 0.1f) + material.normal)));
  float depth = (min(snow * snow * 1.25f, 1.f) * 0.2f) + (saturate((snow * snow) - 0.8f) * 4.f);
  float amount = saturate((facing - (1.f - (0.7f * depth))) * 200.f);
  if (!has_hard_edge) {
    amount = TerrainSmooth(amount);
  }
  material.gloss *= 1.f - amount;
  material.reflectance = lerp(material.reflectance, 0.2f, amount);
  material.colour = lerp(material.colour, 0.4f, amount);
  material.specular = lerp(material.specular, 1.f, amount);
  float3 bump = normalize(fine + (wide * 2.f * length(wind)));
  material.normal = normalize(lerp(material.normal, bump, min(1.f - material.normal.y, amount * 0.3f)));
}

// The ground of the whole map from its blend texture's four nearest layers (78D5A2EC, and C4631712 below its far maps).
void ReadTerrainGlobalBlend(TERRAIN_INPUTS inputs, TerrainHit hit, out float3 colour, out float3 normal) {
  float2 map_place = hit.world.xz / inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 3u).xy;
  float2 texel = float2(map_place.x, 1.f - map_place.y) * inputs.Size(TERRAIN_MAP_GLOBAL_BLEND);
  float2 corner = trunc(texel);
  float2 share = frac(texel);
  float4 weights = float4((1.f - share.x) * (1.f - share.y), share.x * (1.f - share.y), (1.f - share.x) * share.y, share.x * share.y);
  float metres = 0.f;
  float2 bump = 0.f;
  colour = 0.f;
  for (uint index = 0u; index < 4u; ++index) {
    uint layer = (uint)(inputs.Load(TERRAIN_MAP_GLOBAL_BLEND, (uint2)(corner + float2(index & 1u, index >> 1u))).x * 255.f);
    float slice = inputs.Constant(TERRAIN_CONSTANTS_GLOBAL_MAPPING, layer).x;
    // The first corner's scale for all four, as the game has it.
    if (index == 0u) {
      metres = inputs.Constant(TERRAIN_CONSTANTS_ARRAY, (uint)(slice * 0.25f) + 1u).x;
    }
    float3 place = float3(hit.world.xz / metres, slice);
    colour += weights[index] * inputs.Sample(TERRAIN_MAP_DIFFUSE_ARRAY, place, TerrainMip(inputs, TERRAIN_MAP_DIFFUSE_ARRAY, metres, hit.footprint)).rgb;
    bump += weights[index] * inputs.Sample(TERRAIN_MAP_NORMAL_ARRAY, place, TerrainMip(inputs, TERRAIN_MAP_NORMAL_ARRAY, metres, hit.footprint)).wy;
  }
  float3 scales = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 4u).xyz;
  float3 low = TerrainNormal(inputs.Sample(TERRAIN_MAP_LOW_NORMAL, float3(map_place * float2(1.f, -1.f), 0.f),
                                           TerrainMip(inputs, TERRAIN_MAP_LOW_NORMAL, inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 3u).x, hit.footprint)));
  low = normalize(low * float3(scales.x, 1.f, scales.x));
  float3 detail = normalize(TerrainNormal(float4(0.f, bump.y, 0.f, bump.x)) * float3(scales.y, 1.f, scales.y));
  normal = normalize(float3(low.x + detail.x, low.y, low.z + detail.z));
}

// 78D5A2EC under the ground's sums, where the game drew it (`blends`: its blend state, or TERRAIN_NO_LAYER). It takes its place from
// the camera's ray, so the bake can't draw it from above. Its own state puts it over nothing, the game's first draw into the sums;
// the boxes and tiles add to that, whatever that state is. The game draws the rocks before the boxes; all of them add, so a hit's rock
// may come after this (AddTerrainTargets).
TerrainSums AddTerrainGlobalLayer(TERRAIN_INPUTS inputs, TerrainHit hit, uint blends, TerrainSums sums) {
  if (blends == TERRAIN_NO_LAYER) return sums;
  float3 colour;
  float3 normal;
  ReadTerrainGlobalBlend(inputs, hit, colour, normal);
  TerrainSums layer = (TerrainSums)0;
  layer.colour = float4(saturate(AddTerrainMask(inputs, hit, 1.f, colour)), 1.f);
  layer.normal = float4(normal, 1.f);
  layer = AddTerrainTargets((TerrainSums)0, layer, blends);
  sums.colour += layer.colour;
  sums.normal += layer.normal;
  sums.gloss += layer.gloss;
  return sums;
}

// The campaign's fog of war as the game's join draw has it (off in a battle).
Shroud ReadShroud(TERRAIN_INPUTS inputs) {
  Shroud shroud;
  shroud.enabled = inputs.Constant(TERRAIN_CONSTANTS_SHROUD, 0u).x > 0.5f;
  shroud.bounds = inputs.Constant(TERRAIN_CONSTANTS_SHROUD, 1u);
  shroud.inset = inputs.Constant(TERRAIN_CONSTANTS_SHROUD, 4u).xy;
  return shroud;
}

float3 AddTerrainShroud(TERRAIN_INPUTS inputs, TerrainHit hit, float3 colour) {
  Shroud shroud = ReadShroud(inputs);
  [branch] if (!shroud.enabled) return colour;
  float2 uv = ShroudPlace(shroud, hit.world.xz);
  return ShroudColour(uv, inputs.ShroudSight(uv), colour);
}

// The sea floor's own material (rigidterrain's ps_sea_geom, 11866356 and 331434C5), its texture read at the hit as every surface's outside
// the baker is [REF: dxvk-remix a437ee8 rtx_context.cpp:3012-3066]: its shader writes a finished pixel, no sums. In place of ReadTerrainSums
// and JoinTerrain. False: its constants are not there.
bool ReadTerrainSeaFloor(TERRAIN_INPUTS inputs, TerrainHit hit, out TerrainMaterial material) {
  material = (TerrainMaterial)0;
  float2 index = inputs.Constant(TERRAIN_CONSTANTS_ARRAY, 404u).xy;  // g_sea_texture_index
  float slice = (index.x * 4.f) + index.y;
  if (slice < 0.f) return false;  // the bed's own draw, whose number it is, has not been seen (rt_material_table.hpp TakeGround)
  float metres = inputs.Constant(TERRAIN_CONSTANTS_ARRAY, (uint)(slice * 0.25f) + 1u).x;
  if (!(metres > 0.f)) return false;
  float mip = TerrainMip(inputs, TERRAIN_MAP_DIFFUSE_ARRAY, metres, hit.footprint) + TERRAIN_ARRAY_BIAS;
  material.colour = saturate(AddTerrainShroud(inputs, hit, inputs.Sample(TERRAIN_MAP_DIFFUSE_ARRAY, float3(hit.world.xz / metres, slice), mip).rgb));
  material.base_colour = sqrt(material.colour);
  material.normal = float3(0.f, 1.f, 0.f);
  material.specular = 1.f;
  return true;
}

// The game's join. `join`: a frame's (rt_terrain_bake.hpp's FrameOutput); a frame that drew none has no terrain material to ask for. Each
// form reads only the maps its shader binds.
TerrainMaterial JoinTerrain(TERRAIN_INPUTS inputs, uint join, TerrainSums sums, TerrainHit hit) {
  uint form = join & TERRAIN_JOIN_FORM;
  bool is_tdd = (join & TERRAIN_JOIN_RAIN_CONSTANTS) != 0u;
  float3 from_eye = hit.world - inputs.Constant(TERRAIN_CONSTANTS_CAMERA, 0u).xyz;
  float distance = length(from_eye);
  TerrainMaterial material = (TerrainMaterial)0;
  material.specular = 1.f;
  // Nothing drawn here: behind the camera, past the last level, a frame without levels. The game's camera never shows such a place, and
  // the division gives black there and a normal of no length; what takes its place is said at each form.
  bool is_empty = sums.colour.w == 0.f;

  if (form == TERRAIN_JOIN_GLOBAL_MESH) {
    float3 far_colour = ReadTerrainMap(inputs, hit, TERRAIN_MAP_FAR_DIFFUSE).rgb;
    ReadTerrainGlobalBlend(inputs, hit, material.colour, material.normal);
    float brightness = lerp(0.7f, 1.f, saturate(dot(material.colour.xy, 0.5f)));
    float amount = saturate((saturate(dot(far_colour.xy, 0.5f)) - 0.25f) * 3.f);
    material.colour = lerp(material.colour, far_colour * far_colour * brightness, amount);
    material.normal = lerp(material.normal, TerrainFarNormal(ReadTerrainMap(inputs, hit, TERRAIN_MAP_FAR_NORMAL)), amount);
    material.colour = AddTerrainMask(inputs, hit, 1.f, material.colour);
    material.specular = 0.f;
  } else if (form == TERRAIN_JOIN_LOW) {
    float3 far_colour = ReadTerrainMap(inputs, hit, TERRAIN_MAP_FAR_DIFFUSE).rgb;
    float4 far_normal = ReadTerrainMap(inputs, hit, TERRAIN_MAP_FAR_NORMAL);
    material.normal = TerrainFarNormal(far_normal);
    material.colour = AddTerrainMask(inputs, hit, far_normal.w, far_colour * far_colour);
  } else if (form == TERRAIN_JOIN_INFIELD) {
    // Nothing drawn: the game's own form too. Only the mask's share comes from the sums, and 0 / 0.001 leaves the mask out.
    float2 infield = inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 3u).zw;
    float4 offsets = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 7u);
    float3 place = float3((hit.world.xz / infield * float2(1.f, -1.f)) + offsets.x, 0.f);
    float3 near_colour = inputs.Sample(TERRAIN_MAP_INFIELD_DIFFUSE, place, TerrainMip(inputs, TERRAIN_MAP_INFIELD_DIFFUSE, infield.x, hit.footprint)).rgb;
    float3 near_normal = TerrainFarNormal(
        inputs.Sample(TERRAIN_MAP_INFIELD_NORMAL, place, TerrainMip(inputs, TERRAIN_MAP_INFIELD_NORMAL, infield.x, hit.footprint)));
    float2 edge = (infield * 0.5f) - offsets.z;
    float2 outside = saturate((abs(hit.world.xz) - edge) / ((infield * 0.5f) - edge));
    float amount = max(TerrainSmooth(outside.x), TerrainSmooth(outside.y));
    material.colour = near_colour * near_colour;
    material.normal = near_normal;
    [branch] if (amount != 0.f) {
      float3 far_colour = ReadTerrainMap(inputs, hit, TERRAIN_MAP_FAR_DIFFUSE).rgb;
      material.colour = lerp(material.colour, far_colour * far_colour, amount);
      material.normal = lerp(material.normal, TerrainFarNormal(ReadTerrainMap(inputs, hit, TERRAIN_MAP_FAR_NORMAL)), amount);
    }
    material.colour = AddTerrainMask(inputs, hit, sums.gloss.z / (sums.colour.w + 0.001f), material.colour);
    AddTerrainMiddle(inputs, hit, distance, 1.f, material.colour, material.normal);
    float4 details = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 1u);
    float near_share = (1.f - saturate(distance / details.x)) * details.z;
    [branch] if (near_share != 0.f) {
      float detail = inputs.Sample(TERRAIN_MAP_NEAR_COLOUR, float3(hit.world.xz / details.y, 0.f),
                                   TerrainMip(inputs, TERRAIN_MAP_NEAR_COLOUR, details.y, hit.footprint)).x;
      material.colour = lerp(material.colour, material.colour * detail, near_share);
    }
  } else {
    // The pages' form has whole values, not sums.
    float weight = (form == TERRAIN_JOIN_PAGES ? 1.f : sums.colour.w + 0.001f);
    material.colour = sums.colour.rgb / weight;
    material.normal = sums.normal.xyz / weight;
    float4 gloss = sums.gloss / weight;
    float middle = gloss.w;
    float mask = gloss.z;
    float2 reflectance_gloss = gloss.xy * saturate(dot(material.colour, float3(0.2126f, 0.7152f, 0.0722f)));
    if (form == TERRAIN_JOIN_PAGES) {
      if (is_empty) {
        // [OURS] This form binds no map of the whole ground, so nothing of the game's says what lies here: level ground of the map's
        // first painted layer, with the mask's paint and the detail maps as far as they go.
        material.colour = ReadTerrainPaint(inputs, hit, (uint)inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 4u).y, 0.f).rgb;
        material.normal = float3(0.f, 1.f, 0.f);
        mask = 1.f;
        middle = 1.f;
      }
    } else if (sums.colour.w < 9.f) {
      // Rocks and custom tiles weigh 10 and stay as they are.
      float2 range = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 5u).yz;
      float amount = distance;
      if (is_tdd) {
        // The TDD mod's go by the depth along the view, not the distance (inv_view's third column).
        amount = dot(from_eye, float3(inputs.Constant(TERRAIN_CONSTANTS_CAMERA, 13u).z, inputs.Constant(TERRAIN_CONSTANTS_CAMERA, 14u).z,
                                      inputs.Constant(TERRAIN_CONSTANTS_CAMERA, 15u).z));
      }
      amount = TerrainSmooth(saturate((amount - range.x) / (range.y - range.x)));
      [branch] if (amount != 0.f || is_empty) {
        float4 far_diffuse = ReadTerrainMap(inputs, hit, TERRAIN_MAP_FAR_DIFFUSE);
        float3 far_colour = far_diffuse.rgb * far_diffuse.rgb;
        float3 far_normal = TerrainNormal(ReadTerrainMap(inputs, hit, TERRAIN_MAP_FAR_NORMAL)).xzy * float3(1.f, 1.f, -1.f);
        if (form == TERRAIN_JOIN_GLOBAL_BLEND) {
          amount *= min(dot(far_colour, 10.f), 1.f);
        }
        if (is_empty) {
          // [OURS] The far maps all the way, at any distance: the game's own form of this place from farther off.
          amount = 1.f;
        }
        material.colour = lerp(material.colour, far_colour, amount);
        material.normal = lerp(material.normal, far_normal, amount);
        middle *= 1.f - amount;
        reflectance_gloss *= 1.f - amount;
        mask = lerp(mask, far_diffuse.a * far_diffuse.a, amount);
      }
    }
    material.colour = AddTerrainMask(inputs, hit, mask, material.colour);
    AddTerrainMiddle(inputs, hit, distance, saturate(middle), material.colour, material.normal);
    material.reflectance = reflectance_gloss.x;
    material.gloss = reflectance_gloss.y;
  }

  // Under the snow, in every form. A custom tile of the sums has it already, and the game puts it on again.
  material.colour = AddTerrainShroud(inputs, hit, material.colour);

  // Normals that add up to nothing (two layers' that point apart) have no direction: up.
  float normal_square = dot(material.normal, material.normal);
  material.normal = (normal_square > 1e-12f ? material.normal / sqrt(normal_square) : float3(0.f, 1.f, 0.f));
  if (form != TERRAIN_JOIN_GLOBAL_MESH) {
    bool is_raining = asuint(inputs.Constant(TERRAIN_CONSTANTS_WEATHER, 1u).y) == 1u;
    if (is_tdd) {
      // g_rain_terrain_specular_glosiness, .._strength, .._reflectivity
      float2 rain = inputs.Constant(TERRAIN_CONSTANTS_WEATHER, 2u).zw;
      float reflectivity = inputs.Constant(TERRAIN_CONSTANTS_WEATHER, 3u).x;
      material.specular = 0.5f;
      if (is_raining) {
        material.gloss += rain.x * 0.85f;
        material.reflectance += reflectivity * 0.1f;
        material.specular = 0.5f + rain.y;
      }
    } else if (is_raining) {
      material.gloss += 0.45f;
      material.reflectance += 0.005f;
    }
    AddTerrainSnow(inputs, hit, is_tdd, material);
  }
  material.colour = saturate(material.colour);
  material.base_colour = sqrt(material.colour);
  material.gloss = saturate(material.gloss);
  material.reflectance = saturate(material.reflectance);
  material.specular = saturate(material.specular);
  return material;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_TERRAIN_JOIN_HLSLI_
