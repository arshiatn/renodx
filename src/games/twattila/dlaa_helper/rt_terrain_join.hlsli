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
//   float SumSize();                                    a level's texels a side

// rt_terrain_bake.hpp's JOIN_*.
#define TERRAIN_JOIN_FULL           0u  // 4EF8E3EA
#define TERRAIN_JOIN_INFIELD        1u  // 03D1BE47
#define TERRAIN_JOIN_LOW            2u  // C219B2B6
#define TERRAIN_JOIN_PAGES          3u  // F300474D
#define TERRAIN_JOIN_GLOBAL_BLEND   4u  // 7A90748A
#define TERRAIN_JOIN_GLOBAL_MESH    5u  // C4631712
#define TERRAIN_JOIN_FORM           7u
#define TERRAIN_JOIN_RAIN_CONSTANTS 8u

#define TERRAIN_CONSTANTS_CAMERA         0u  // camera_VS_PS
#define TERRAIN_CONSTANTS_WEATHER        1u  // weather_shared
#define TERRAIN_CONSTANTS_HEIGHT         2u  // vs_height_map_cb
#define TERRAIN_CONSTANTS_SURFACE        3u  // ps_height_map_cb
#define TERRAIN_CONSTANTS_ARRAY          4u  // ps_texture_array_cb
#define TERRAIN_CONSTANTS_MAPPING        5u  // ps_mapping_array
#define TERRAIN_CONSTANTS_GLOBAL_MAPPING 6u  // ps_global_blend_mapping_array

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
#define TERRAIN_MAP_GLOBAL_BLEND   12u

// rt_terrain_bake.hpp's BLEND_*.
#define TERRAIN_BLEND_NONE      0u
#define TERRAIN_BLEND_ADD       1u
#define TERRAIN_BLEND_ALPHA_ADD 2u
#define TERRAIN_BLEND_ALPHA     3u
#define TERRAIN_BLEND_UNKNOWN   4u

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

// The sums at a world place, from the finest level that holds it with half a texel to its border; past the last: none.
TerrainSums ReadTerrainSums(TERRAIN_INPUTS inputs, float2 place) {
  TerrainSums sums = (TerrainSums)0;
  float border = 0.5f / inputs.SumSize();
  for (uint index = 0u; index < TERRAIN_LEVELS; ++index) {
    float2 uv = TerrainLevelPlace(inputs.Level(index), place);
    if (all(uv >= border) && all(uv <= 1.f - border)) {
      sums.colour = inputs.SampleSum(0u, float3(uv, index));
      sums.normal = inputs.SampleSum(1u, float3(uv, index));
      sums.gloss = inputs.SampleSum(2u, float3(uv, index));
      break;
    }
  }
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

struct TerrainFar {
  float2 place;
  float mip;
  float4 diffuse;
  float4 normal_texel;
};

TerrainFar ReadTerrainFar(TERRAIN_INPUTS inputs, TerrainHit hit) {
  float2 metres = inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 3u).xy * inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 4u).w;
  TerrainFar far;
  far.place = (hit.world.xz / metres * float2(1.f, -1.f)) + inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 7u).x;
  far.diffuse = inputs.Sample(TERRAIN_MAP_FAR_DIFFUSE, float3(far.place, 0.f), TerrainMip(inputs, TERRAIN_MAP_FAR_DIFFUSE, metres.x, hit.footprint));
  far.normal_texel = inputs.Sample(TERRAIN_MAP_FAR_NORMAL, float3(far.place, 0.f), TerrainMip(inputs, TERRAIN_MAP_FAR_NORMAL, metres.x, hit.footprint));
  far.mip = TerrainMip(inputs, TERRAIN_MAP_MASK, metres.x, hit.footprint);
  return far;
}

// The far normal map as the forms without layers read it: x and z in red and blue.
float3 TerrainFarNormal(float4 texel) {
  float2 xz = (texel.xz * 2.f) - 1.f;
  return float3(xz.x, sqrt(max(0.f, 1.f - dot(xz, xz))), xz.y);
}

// The two painted layers of the mask (grass, paths), each a run of four slices of the diffuse array that the mask's value walks
// through.
float3 AddTerrainMask(TERRAIN_INPUTS inputs, TerrainHit hit, TerrainFar far, float amount, float3 colour) {
  float2 mask = inputs.Sample(TERRAIN_MAP_MASK, float3(far.place, 0.f), far.mip).yx;
  float2 steps = saturate((mask - 0.25f) * 1.333334f) * 3.f;
  uint2 layers = (uint2)inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 4u).zy;
  for (uint index = 0u; index < 2u; ++index) {
    if (mask[index] == 0.f) continue;
    float mapping = inputs.Constant(TERRAIN_CONSTANTS_MAPPING, layers[index]).x;
    float metres = inputs.Constant(TERRAIN_CONSTANTS_ARRAY, (uint)mapping + 1u).x;
    float slice = trunc((mapping * 4.f) + steps[index]);
    float mip = TerrainMip(inputs, TERRAIN_MAP_DIFFUSE_ARRAY, metres, hit.footprint) + TERRAIN_ARRAY_BIAS;
    float2 place = hit.world.xz / metres;
    float4 layer = lerp(inputs.Sample(TERRAIN_MAP_DIFFUSE_ARRAY, float3(place, slice), mip),
                        inputs.Sample(TERRAIN_MAP_DIFFUSE_ARRAY, float3(place, slice + 1.f), mip), frac(steps[index]));
    colour = lerp(colour, layer.rgb, amount * layer.a);
  }
  return colour;
}

// The detail maps at middle distance: more with the distance, their normal less on slopes. `amount`: the layers' share.
void AddTerrainMiddle(TERRAIN_INPUTS inputs, TerrainHit hit, float distance, float amount, inout float3 colour, inout float3 normal) {
  float4 details = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 0u);
  float4 slope = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 2u);
  float3 place = float3(hit.world.xz / details.y, 0.f);
  float detail = inputs.Sample(TERRAIN_MAP_MIDDLE_COLOUR, place, TerrainMip(inputs, TERRAIN_MAP_MIDDLE_COLOUR, details.y, hit.footprint)).x;
  float4 texel = inputs.Sample(TERRAIN_MAP_MIDDLE_NORMAL, place, TerrainMip(inputs, TERRAIN_MAP_MIDDLE_NORMAL, details.y, hit.footprint));
  float2 bump = ((texel.wy + 0.001961f) * 2.f) - 1.f;
  amount *= saturate(distance / details.x);
  colour = lerp(colour, colour * detail, amount * details.w);
  float flat_share = 1.f - TerrainSmooth(saturate((normal.y - slope.y) / (1.f - slope.y)));
  normal.xz += amount * flat_share * slope.x * bump;
}

// The game's snow, on the sides that face the wind.
void AddTerrainSnow(TERRAIN_INPUTS inputs, TerrainHit hit, inout TerrainMaterial material) {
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
  float amount = TerrainSmooth(saturate((facing - (1.f - (0.7f * depth))) * 200.f));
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

// 78D5A2EC's targets at a hit: the layer under all others where the game draws one. It takes its place from the camera's ray, so the
// bake can't draw it from above; AddTerrainTargets puts it there by its own blend state, before the join.
TerrainSums ReadTerrainGlobalLayer(TERRAIN_INPUTS inputs, TerrainHit hit) {
  TerrainFar far = ReadTerrainFar(inputs, hit);
  TerrainSums sums = (TerrainSums)0;
  float3 colour;
  float3 normal;
  ReadTerrainGlobalBlend(inputs, hit, colour, normal);
  sums.colour = float4(saturate(AddTerrainMask(inputs, hit, far, 1.f, colour)), 1.f);
  sums.normal = float4(normal, 1.f);
  return sums;
}

// The game's join. The shroud (the player's sight) is left out: a hit is lit, not seen.
TerrainMaterial JoinTerrain(TERRAIN_INPUTS inputs, uint join, TerrainSums sums, TerrainHit hit) {
  uint form = join & TERRAIN_JOIN_FORM;
  float3 from_eye = hit.world - inputs.Constant(TERRAIN_CONSTANTS_CAMERA, 0u).xyz;
  float distance = length(from_eye);
  TerrainMaterial material = (TerrainMaterial)0;
  material.specular = 1.f;
  TerrainFar far = ReadTerrainFar(inputs, hit);
  // [OURS] Nothing drawn here: the far maps at the hit's own place, all the way. The game's division would give black, and the
  // camera's draws never show such a place, so it has no form for it.
  bool is_empty = sums.colour.w == 0.f;

  if (form == TERRAIN_JOIN_GLOBAL_MESH) {
    ReadTerrainGlobalBlend(inputs, hit, material.colour, material.normal);
    float brightness = lerp(0.7f, 1.f, saturate(dot(material.colour.xy, 0.5f)));
    float amount = saturate((saturate(dot(far.diffuse.xy, 0.5f)) - 0.25f) * 3.f);
    material.colour = lerp(material.colour, far.diffuse.rgb * far.diffuse.rgb * brightness, amount);
    material.normal = lerp(material.normal, TerrainFarNormal(far.normal_texel), amount);
    material.colour = AddTerrainMask(inputs, hit, far, 1.f, material.colour);
    material.specular = 0.f;
  } else if (form == TERRAIN_JOIN_LOW || (form == TERRAIN_JOIN_INFIELD && is_empty)) {
    material.normal = TerrainFarNormal(far.normal_texel);
    material.colour = AddTerrainMask(inputs, hit, far, far.normal_texel.w, far.diffuse.rgb * far.diffuse.rgb);
  } else if (form == TERRAIN_JOIN_INFIELD) {
    float2 infield = inputs.Constant(TERRAIN_CONSTANTS_HEIGHT, 3u).zw;
    float4 offsets = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 7u);
    float3 place = float3((hit.world.xz / infield * float2(1.f, -1.f)) + offsets.x, 0.f);
    float3 near_colour = inputs.Sample(TERRAIN_MAP_INFIELD_DIFFUSE, place, TerrainMip(inputs, TERRAIN_MAP_INFIELD_DIFFUSE, infield.x, hit.footprint)).rgb;
    float3 near_normal = TerrainFarNormal(
        inputs.Sample(TERRAIN_MAP_INFIELD_NORMAL, place, TerrainMip(inputs, TERRAIN_MAP_INFIELD_NORMAL, infield.x, hit.footprint)));
    float2 edge = (infield * 0.5f) - offsets.z;
    float2 outside = saturate((abs(hit.world.xz) - edge) / ((infield * 0.5f) - edge));
    float amount = max(TerrainSmooth(outside.x), TerrainSmooth(outside.y));
    material.colour = lerp(near_colour * near_colour, far.diffuse.rgb * far.diffuse.rgb, amount);
    material.normal = lerp(near_normal, TerrainFarNormal(far.normal_texel), amount);
    material.colour = AddTerrainMask(inputs, hit, far, sums.gloss.z / (sums.colour.w + 0.001f), material.colour);
    AddTerrainMiddle(inputs, hit, distance, 1.f, material.colour, material.normal);
    float4 details = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 1u);
    float detail = inputs.Sample(TERRAIN_MAP_NEAR_COLOUR, float3(hit.world.xz / details.y, 0.f),
                                 TerrainMip(inputs, TERRAIN_MAP_NEAR_COLOUR, details.y, hit.footprint)).x;
    material.colour = lerp(material.colour, material.colour * detail, (1.f - saturate(distance / details.x)) * details.z);
  } else {
    // The pages' form has whole values, not sums.
    float weight = (form == TERRAIN_JOIN_PAGES ? 1.f : sums.colour.w + 0.001f);
    material.colour = sums.colour.rgb / weight;
    material.normal = sums.normal.xyz / weight;
    float4 gloss = sums.gloss / weight;
    float middle = gloss.w;
    float mask = gloss.z;
    float2 reflectance_gloss = gloss.xy * saturate(dot(material.colour, float3(0.2126f, 0.7152f, 0.0722f)));
    // Rocks and custom tiles weigh 10 and stay as they are.
    if (form != TERRAIN_JOIN_PAGES && sums.colour.w < 9.f) {
      float3 far_colour = far.diffuse.rgb * far.diffuse.rgb;
      float3 far_normal = TerrainNormal(far.normal_texel).xzy * float3(1.f, 1.f, -1.f);
      float2 range = inputs.Constant(TERRAIN_CONSTANTS_SURFACE, 5u).yz;
      float amount = distance;
      if (form == TERRAIN_JOIN_GLOBAL_BLEND) {
        // By the depth along the view, not the distance (inv_view's third column).
        amount = dot(from_eye, float3(inputs.Constant(TERRAIN_CONSTANTS_CAMERA, 13u).z, inputs.Constant(TERRAIN_CONSTANTS_CAMERA, 14u).z,
                                      inputs.Constant(TERRAIN_CONSTANTS_CAMERA, 15u).z));
      }
      amount = TerrainSmooth(saturate((amount - range.x) / (range.y - range.x)));
      if (form == TERRAIN_JOIN_GLOBAL_BLEND) {
        amount *= min(dot(far_colour, 10.f), 1.f);
      }
      if (is_empty) {
        amount = 1.f;
      }
      material.colour = lerp(material.colour, far_colour, amount);
      material.normal = lerp(material.normal, far_normal, amount);
      middle *= 1.f - amount;
      reflectance_gloss *= 1.f - amount;
      mask = lerp(mask, far.diffuse.a * far.diffuse.a, amount);
    }
    material.colour = AddTerrainMask(inputs, hit, far, mask, material.colour);
    AddTerrainMiddle(inputs, hit, distance, saturate(middle), material.colour, material.normal);
    material.reflectance = reflectance_gloss.x;
    material.gloss = reflectance_gloss.y;
  }

  material.normal = normalize(material.normal);
  if (form != TERRAIN_JOIN_GLOBAL_MESH) {
    bool is_raining = asuint(inputs.Constant(TERRAIN_CONSTANTS_WEATHER, 1u).y) == 1u;
    if ((join & TERRAIN_JOIN_RAIN_CONSTANTS) != 0u) {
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
    AddTerrainSnow(inputs, hit, material);
  }
  material.colour = saturate(material.colour);
  material.base_colour = sqrt(material.colour);
  material.gloss = saturate(material.gloss);
  material.reflectance = saturate(material.reflectance);
  material.specular = saturate(material.specular);
  return material;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_TERRAIN_JOIN_HLSLI_
