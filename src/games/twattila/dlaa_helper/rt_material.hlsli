/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The game's material at a ray hit (R-2386): the values its G-buffer writer would have stored there (MaterialDecode), then
// NVIDIA's form of them (MaterialSurfaceOf), the texture level a ray reads (MaterialUnitLevel) and the rough shine
// (../material_shine.hlsli). [NV: RTXPT, Rtxpt/Shaders; Donut, include/donut/shaders] RTXPT's methods are written new here (its files'
// licence does not allow a copy under this file's); the conversion is glTF's (MIT,
// docs/licenses/GLTF_SPECULAR_GLOSSINESS_LICENSE.txt).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_HLSLI_

#include "../material_shine.hlsli"
#include "../rr_specular.hlsli"
#include "../rt_material_forms.h"
#include "./rt_fire_weight.hlsli"
#include "./rt_shroud.hlsli"

// Nothing is bound here. The includer defines MATERIAL_INPUTS, a struct's name (fxc has no templates, and the test compiles
// this with it), before it includes this file, and the struct's methods after it. They read its own bindings:
//   float4 Sample(uint map, float3 place, float unit_level);  MATERIAL_MAP_* through MaterialSampler, wrapped or clamped as the
//                                           game's own sampler does; place.z: an array's slice, for MaterialTexture; unit_level:
//                                           MaterialUnitLevel of the UV this map is read at, for MaterialLimitLevel
//                                           (MATERIAL_FINEST: its finest). Where there is nothing to read: MaterialMissing
//   float4 BlendScale(uint index);          a register of the texture-blend families' constants: texture_scale,
//   float4 BlendConstant(uint index);       texture_blend_PS
//   float ShroudSight(float2 uv);           the campaign's fog of war (s_shroud), clamped, its largest mip; 1: no map

// The frame's: they change under a placement that stays (never kept with a draw).
struct MaterialFrame {
  float3 camera;
  float time;  // the game's seconds
  float2 wind;
  float snow;
  bool rain;
  float rain_gloss;  // TDD's
  float rain_specular;
  float grass_fade;  // 1 / Grass Height Distance - 1 (../grass_fade.hpp)
  Shroud shroud;
};

// The draw's (rt_material.hpp's constants).
struct MaterialDraw {
  bool unlit;
  bool dissolves;
  bool untextured;
  float2 tile_interval;
  float4 decal_rect;
  float3 faction[4];
  float3 tints[3];  // trees
  float3 cloth_front;
  float3 cloth_back;
  float sail_scale;
  float gamma;
  float campaign_tree_fade;
  float grass_far_addition;
  float2 grass_far_scale;
  float4 grass_middle;         // g_mid_distance_details
  float2 grass_middle_normal;  // its slope, its strength
  float3 grass_near;           // g_near_distance_details
  float2 grass_alpha;          // g_alpha
  float3 tree_camera;          // MATERIAL_CAMERA_CUT: g_billboard_cull_camera_position,
  float2 tree_range;           // g_billboard_cull_distance_begin and _end
};

// What the game's pixel shader reads at the point (rt_material_inputs.hpp).
struct MaterialPoint {
  float3 place;
  float4 uv;       // two UVs; zw in the families with one: numbers of their own
  float4 colour;   // the vertex colour or four numbers
  float3 normal;   // the game's three vectors, not unit ones: a normal map's z, x and y
  float3 across;
  float3 along;
  float4 instance[4];
  // The includer's: MaterialUnitLevel of the first UV, the second (MATERIAL_TILED_DIRT, MATERIAL_SECOND_COLOUR) and the world's xz. A map read at one times
  // a scale is as much coarser as the scale's log2 (RTXPT's triangle value is that of the UV a texture is read at
  // [NV: TexLODHelpers.hlsli:146-160], and the game's own derivatives are too).
  float level;
  float second_level;
  float world_level;
  float leaf_level;  // of the first UV, where a leaf's thickness is read (MaterialLeafAlpha)
};

struct MaterialDecoded {
  float3 colour;    // linear, what the game's lights read (skin's too)
  float alpha;      // against MaterialCutOff; without the dissolve's pattern
  float opacity;    // how thick a leaf is (MaterialLeafAlpha), before burn, pattern and fade; 1 where nothing is a leaf
  float3 normal;    // unit; as the game stores it, not turned to the ray
  float gloss;
  float3 specular;  // skin: its three mask channels
  float reflectance;
  float fade;       // the instance's opacity; it is in the alpha already, but where the draw
  bool dissolves;   // dissolves: there the game cuts by its screen pattern, fade - pattern x (1 - fade), and the alpha is 1
  uint fire_form;   // FireWeight's (FIRE_NONE: no glow) and
  FireInputs fire;  // what it reads
#if defined(SEE_THROUGH)
  float layer_alpha;  // a leaf's or a blade's as the game mixes it, without burn, pattern and fade
  float layer_left;   // under 0: the game's cuts take it out there
#endif
};

static const float3 MATERIAL_LUMINANCE = float3(0.2126f, 0.7152f, 0.0722f);
static const float MATERIAL_CODE = 1.f / 255.f;

// A colour is divided by its alpha as the game does, but a hit reads both at the cone's level, where holes and leaf are mixed: near
// 0 the quotient is white or no number. Under it MaterialColour reads the finest level; behind that the guard is for a ray without an
// alpha test, or a texture whose finest level is not on the card. [NV: NRD-Sample a4f1be9 RaytracingShared.hlsli:208 divides the same
// way, guarded against 0 alone (MathLib PositiveRcp); it has no finest level to fall back on.]
static const float MATERIAL_LEAST_ALPHA = 4.f / 255.f;

static const float MATERIAL_FINEST = -100.f;  // no texture is this large

float MaterialLog2(float x) { return log2(clamp(x, 1.175494351e-38f, 3.402823466e+38f)); }

// `level` of a map read at the UV x `scale`.
float MaterialScaledLevel(float level, float2 scale) { return level + 0.5f * MaterialLog2(abs(scale.x * scale.y)); }

float MaterialSmooth(float t) { return t * t * (3.f - 2.f * t); }

// A normal map's texel: x in the alpha, y in the green.
float3 MaterialMapNormal(float4 texel) {
  const float2 xy = (texel.wy + 0.5f * MATERIAL_CODE) * 2.f - 1.f;
  return float3(xy, sqrt(max(1.f - dot(xy, xy), 0.f)));
}

// ---- The words a hit keeps -> the pixel shader's inputs

struct MaterialWords {
  uint4 low[3];  // a corner's 8 words
  uint4 high[3];
  uint4 instance[4];
  float4 rows[3];      // Turn::ROWS_BESIDE: the copy's own rows
  float3x3 placement;  // Turn::BY_ROWS: from the kept positions' space to the world
};

// normalize() that keeps a zero vector [NV: Donut DonutGeometryHelpers.hlsli:61-65 SafeNormalize]: some of the game's corners have one for a
// tangent (28 of 98,718 trunk triangles).
float3 MaterialUnit(float3 v) { return v * rsqrt(max(1.175494351e-38f, dot(v, v))); }

float3 MaterialCodes(uint word) {
  return float3(uint3(word, word >> 8u, word >> 16u) & 0xFFu) * (2.f * MATERIAL_CODE) - 1.f;
}

float3 MaterialDirection(uint word) {
  const float2 p = float2(int2(word << 16u, word) >> 16) / 32767.f;
  const float z = 1.f - abs(p.x) - abs(p.y);
  const float fold = max(-z, 0.f);
  return MaterialUnit(float3(p.x + (p.x >= 0.f ? -fold : fold), p.y + (p.y >= 0.f ? -fold : fold), z));
}

float2 MaterialHalves(uint word) { return f16tof32(uint2(word, word >> 16u)); }

// A corner's three vectors in the world, the way each family's Turn says (rt_material_inputs.hpp).
void MaterialVectors(uint kind, uint4 low, uint4 high, MaterialWords words, out float3 vectors[3]) {
  const uint3 packed = high.yzw;
  vectors = (float3[3])0;
  uint i;
  if (kind == MATERIAL_KIND_RIGID || kind == MATERIAL_KIND_BLEND) {
    float4 rows[3] = (float4[3])0;
    for (i = 0u; i < 3u; ++i) rows[i] = (kind == MATERIAL_KIND_RIGID) ? words.rows[i] : asfloat(words.instance[1u + i]);
    for (i = 0u; i < 3u; ++i) {
      const float3 v = MaterialCodes(packed[i]);
      vectors[i] = MaterialUnit(float3(dot(rows[0].xyz, v), dot(rows[1].xyz, v), dot(rows[2].xyz, v)));
    }
  } else if (kind == MATERIAL_KIND_BRANCH || kind == MATERIAL_KIND_LEAF) {
    const uint2 halves[3] = {low.yz, uint2(low.w, high.x), high.yz};
    for (i = 0u; i < 3u; ++i) {
      const float4 v = float4(MaterialHalves(halves[i].x), MaterialHalves(halves[i].y));
      vectors[i] = float3(dot(asfloat(words.instance[1]), v), dot(asfloat(words.instance[2]), v), dot(asfloat(words.instance[3]), v));
    }
  } else if (kind == MATERIAL_KIND_UNIT || kind == MATERIAL_KIND_SAIL) {
    const uint3 lengths = uint3(low.z & 0x1FFFFFu, (low.z >> 21u) | ((low.w & 0x3FFu) << 11u), low.w >> 10u) & 0x1FFFFFu;
    for (i = 0u; i < 3u; ++i) {
      const bool kept = i == 0u || kind == MATERIAL_KIND_UNIT;
      vectors[i] = kept ? mul(words.placement, MaterialDirection(packed[i]) * asfloat(lengths[i] << 10u)) : 0.f;
    }
  } else if (kind == MATERIAL_KIND_ROPE) {
    for (i = 0u; i < 3u; ++i) vectors[i] = MaterialUnit(mul(words.placement, MaterialDirection(packed[i])));
  } else if (kind == MATERIAL_KIND_CAMPAIGN_TREE) {
    vectors[0] = MaterialCodes(packed.x);
    for (i = 1u; i < 3u; ++i) {
      const float3 v = MaterialCodes(packed[i]);
      vectors[i] = MaterialUnit(asfloat(words.instance[0].xyz) * v.x + asfloat(words.instance[1].xyz) * v.y + asfloat(words.instance[2].xyz) * v.z);
    }
  } else {
    vectors[0] = mul(words.placement, asfloat(packed));
    vectors[1] = 0.f;
    vectors[2] = 0.f;
    if (kind == MATERIAL_KIND_GRASS) {
      // The blades' shrink out again (Turn::GRASS).
      const float shrink = asfloat(low.z) / asfloat(words.instance[0].y) - 1.f;
      vectors[0] = MaterialUnit(vectors[0] + shrink * dot(asfloat(words.instance[2].xyz), vectors[0]) * asfloat(words.instance[1].xyz));
    }
  }
}

// `weights`: the hit's barycentrics, the three corners'.
MaterialPoint MaterialUnpack(uint form, MaterialWords words, float3 weights, float3 place) {
  const uint kind = form & MATERIAL_KIND;
  MaterialPoint hit = (MaterialPoint)0;
  hit.place = place;
  for (uint i = 0u; i < 4u; ++i) hit.instance[i] = asfloat(words.instance[i]);
  for (uint corner = 0u; corner < 3u; ++corner) {
    const uint4 low = words.low[corner];
    const uint4 high = words.high[corner];
    float4 uv = asfloat(low);
    float4 colour = float4(uint4(high.x, high.x >> 8u, high.x >> 16u, high.x >> 24u) & 0xFFu) * MATERIAL_CODE;
    if (kind == MATERIAL_KIND_BRANCH || kind == MATERIAL_KIND_LEAF) {
      uv = float4(MaterialHalves(low.x), MaterialHalves(high.w));
    } else if (kind == MATERIAL_KIND_UNIT || kind == MATERIAL_KIND_GRASS) {
      uv.zw = asfloat(high.x);
    } else if (kind == MATERIAL_KIND_SAIL) {
      uv.zw = asfloat(low.w);
      colour = float4(asfloat(high.xzw), 1.f);
    } else if (kind == MATERIAL_KIND_IMPOSTER) {
      uv.zw = asfloat(high.zw);
      colour = asfloat(uint4(low.zw, high.xy));
    } else if (kind == MATERIAL_KIND_BILLBOARD) {
      colour = asfloat(high);
    }
    hit.uv += weights[corner] * uv;
    hit.colour += weights[corner] * colour;
    if (kind != MATERIAL_KIND_IMPOSTER && kind != MATERIAL_KIND_BILLBOARD) {
      float3 vectors[3];
      MaterialVectors(kind, low, high, words, vectors);
      hit.normal += weights[corner] * vectors[0];
      hit.across += weights[corner] * vectors[1];
      hit.along += weights[corner] * vectors[2];
    }
  }
  if (kind == MATERIAL_KIND_BILLBOARD) hit.normal = float3(hit.colour.z, 0.f, hit.colour.w);  // its card's front, for MaterialTurnNormals
  return hit;
}

// ---- The layers
// A layer whose factor is known to be 0 before its reads is not read: a test of the factor before the reads it multiplies [NV:
// Stephenson and Rangan, PGZ, CC 2021, sections 2.1, 3 and 4.2 with its footnote 2; theirs votes over the wave as its other side is a
// second copy of the code, here it is empty]. Still read: a burning cloth's damage map, a decal's normal. The picture is the same to
// the bit where the compiler does not rearrange sums, but for a snow normal's second normalize.

float MaterialCutOff(uint form);

// A colour map of a form. The ray was stopped by the finest level, where the hit is solid; the hit's own level can be see-through
// there: most of the game's cut-outs have one bit of alpha and are black in their holes. Under the cut-off such a map's colour is freed
// of its holes, divided by its alpha [NV: NRD-Sample a4f1be9 RaytracingShared.hlsli:205-208, "Correct handling of BC1 with
// pre-multiplied alpha"]; the hit is solid, so its alpha is 1. (The solid texels of 189 of 190 plant maps hold the mean of the solid ones they cover,
// without the holes' black.) The finest level is read [OURS OP-132; RTXPT's IntroSample reads every colour there (IntroCommon.hlsli:
// 66-70)] where NVIDIA's form has no colour or a wrong one:
// where the level holds nothing but a hole (hers is black there); in a map that is not BC1, whose holes have a colour of their own
// (a division makes some of the game's grass 4 times too bright); in a burnt map, which the game never divides by its own alpha and
// whose alpha says how far a leaf is gone; on a flag or burning cloth, whose points burn in their turn by the alpha itself. Not for
// sails and the units without a clip: this map does not cut them.
float4 MaterialColour(MATERIAL_INPUTS inputs, uint form, uint map, float2 uv, float level) {
  const uint kind = form & MATERIAL_KIND;
  const float4 texel = inputs.Sample(map, float3(uv, 0.f), level);
  if (texel.a >= MaterialCutOff(form) || kind == MATERIAL_KIND_SAIL || (kind == MATERIAL_KIND_UNIT && (form & MATERIAL_NO_CLIP) != 0u)) return texel;
  if (map == MATERIAL_MAP_DIFFUSE && (form & MATERIAL_BLACK_HOLES) != 0u && (form & MATERIAL_WIND) == 0u && texel.a >= MATERIAL_LEAST_ALPHA) {
    return float4(texel.rgb / texel.a, 1.f);
  }
  return inputs.Sample(map, float3(uv, 0.f), MATERIAL_FINEST);
}

#if defined(SEE_THROUGH)
// What is left of a grass blade that a camera at the ray's start sees edge-on, by its triangle's normal against the pattern at a scale of its own
// (0F7F49E2 and its family); under 0: the game leaves it out of its picture.
float MaterialBladeLeft(MATERIAL_INPUTS inputs, MaterialPoint hit, float3 face, float3 ray) {
  return saturate(2.f * abs(dot(face, ray))) - inputs.Sample(MATERIAL_MAP_DISSOLVE, float3(hit.uv.xy * 20.f, 0.f), MaterialScaledLevel(hit.level, 20.f)).x;
}
#endif

// The kinds that let light through as a leaf does (rt_material_slot.hlsli).
bool MaterialIsLeaf(uint kind) {
  return kind == MATERIAL_KIND_LEAF || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_BILLBOARD || kind == MATERIAL_KIND_CAMPAIGN_PLANT
         || kind == MATERIAL_KIND_CAMPAIGN_TREE;
}

// How thick a leaf is: its colour texture's alpha as it is read, under the cut-off as over it [NV: dx12_forest_ray_tracing 86e32b7
// shaders/renderer/raytrace_beauty_gi.rgen.hlsl:542-547, shaders/nvpro/pbr_mat_eval.h:576]. MaterialColour's alpha is no thickness: under
// the cut-off its 1 says that the hit is solid.
float MaterialLeafAlpha(MATERIAL_INPUTS inputs, MaterialPoint hit, float2 uv) { return inputs.Sample(MATERIAL_MAP_DIFFUSE, float3(uv, 0.f), hit.leaf_level).a; }

// The game's fire over a colour and its alpha, in FireWeight's words. `fire_form`: which of its UVs.
float4 MaterialBurn(MATERIAL_INPUTS inputs, uint fire_form, float4 colour, float2 uv, float level, float burn, float time, inout FireInputs fire) {
  [branch] if (burn == 0.f) return colour;  // FireWeight's glow is 0 then
  [branch] if (burn == 0.f) return colour;  // FireWeight reads none of `fire` then
  const float2 fire_uv = FireUv(fire_form, uv);
  const float fire_level = MaterialScaledLevel(level, FireUv(fire_form, 1.f));
  fire.still = inputs.Sample(MATERIAL_MAP_FIRE, float3(fire_uv, 0.f), fire_level).zw;
  fire.scroll = inputs.Sample(MATERIAL_MAP_FIRE, float3(fire_uv + float2(0.f, FIRE_SCROLL * time), 0.f), fire_level).x;
  fire.burn = burn;
  const float dark = saturate(1.f - 15.f * dot(colour.rgb, MATERIAL_LUMINANCE));
  const float embers = min(10.f * pow(max(fire.still.x, 0.f), 1.8f), 1.f);
  const float4 soot = float4((0.25f * fire.still.x).xxx, 1.f);
  const float4 glow = float4(2.f * (0.2f + saturate(5.f * fire.scroll) * float3(0.53f, 0.07f, -0.12f)), 2.f);
  const float covered = burn * min(pow(max(1.f - fire.still.y, 0.f), burn), 1.f);
  colour = lerp(colour, lerp(soot, glow, 0.5f * (dark + embers)), covered);
  return lerp(colour, soot, max(burn - 0.025f, 0.f));
}

// Which of FireWeight's forms a draw's material burns by and the instance's burn, as the decoders below hand them to MaterialBurn, for who
// must know before a point is decoded (rt_fire_inputs.hlsli). Grass burns without a glow (FIRE_NONE).
uint MaterialFire(uint form, uint4 instance[4], out float burn) {
  burn = 0.f;
  switch (form & MATERIAL_KIND) {
    case MATERIAL_KIND_RIGID:
    case MATERIAL_KIND_UNIT:
      if ((form & MATERIAL_WIND) != 0u) {
        burn = asfloat(instance[2].z);
        return FIRE_CLOTH;
      }
      if ((form & (MATERIAL_FIRE | MATERIAL_BLOOD)) != MATERIAL_FIRE) return FIRE_NONE;
      burn = asfloat(((form & MATERIAL_KIND) == MATERIAL_KIND_UNIT) ? instance[1].z : instance[2].x);
      return FIRE_MESH;
    case MATERIAL_KIND_BRANCH:
    case MATERIAL_KIND_LEAF:
      burn = asfloat(instance[0].z);
      return ((form & MATERIAL_KIND) == MATERIAL_KIND_LEAF) ? FIRE_LEAF : FIRE_BRANCH;
    case MATERIAL_KIND_ROPE:
      burn = asfloat(instance[0].x);
      return FIRE_ROPE;
    default:
      return FIRE_NONE;
  }
}

// Two scrolling normal maps (flags and burning cloth in the wind).
float3 MaterialWindNormal(MATERIAL_INPUTS inputs, float2 uv, float level, float time) {
  const float first = 1.f + 0.5f * sin(0.67f * time) * sin(1.5f * time) * sin(0.2f * time);
  const float second = 1.f + 0.5f * sin(0.87f * time) * sin(2.5f * time) * sin(0.3f * time);
  const float3 a = MaterialMapNormal(inputs.Sample(MATERIAL_MAP_WIND_0, float3(uv + 0.2f * (0.8f * time + 0.8f * first), 0.f), level));
  const float3 b = MaterialMapNormal(inputs.Sample(MATERIAL_MAP_WIND_1, float3(uv + float2(0.5f, 0.2f) * (0.2f * time + 0.5f * second), 0.f), level));
  return MaterialUnit(a + float3(0.4f * second * b.xy, b.z));
}

// How thick TDD's snow lies on everything, before a surface's own part.
float MaterialTddSnow(float snow) { return 0.415f + 0.09f * snow * (2.f - snow); }

float MaterialSnowDepth(float squared) { return 4.f * saturate(squared - 0.8f) + 0.2f * min(1.25f * squared, 1.f); }

// The two scales of the snow's own normals, 0.0005 and 0.07 a metre.
float3 MaterialSnowNormal(MATERIAL_INPUTS inputs, MaterialPoint hit, float scale) {
  return MaterialMapNormal(inputs.Sample(MATERIAL_MAP_SNOW_NORMALS, float3(hit.place.xz * scale, 0.f), MaterialScaledLevel(hit.world_level, scale)));
}

// How much of the point is under snow. `tangent_y`, `upright`: TDD's (the normal map's y; the mesh's own normal, 0 to 1).
float MaterialSnowCover(MATERIAL_INPUTS inputs, uint form, MaterialFrame frame, MaterialPoint hit, float3 normal, float tangent_y, float upright) {
  const bool tdd = (form & MATERIAL_TDD_WEATHER) != 0u;
  if (tdd && (form & MATERIAL_KIND) != MATERIAL_KIND_GRASS) {
    const float snow = MaterialTddSnow(frame.snow);
    const float lit = 0.53f + 0.1f * tangent_y;
    return saturate(30.f * (0.5f * MaterialSnowDepth(snow * snow) + 3.f * snow * min(lit, 1.f - lit) * (2.f - snow) * upright - 1.f));
  }
  const float3 bent = MaterialUnit(normal + 0.1f * MaterialSnowNormal(inputs, hit, 0.0005f).xzy);
  const float facing = saturate(-dot(MaterialUnit(float3(frame.wind.x, -1.f, frame.wind.y)), bent));
  const float cover = saturate(200.f * (facing - (1.f - 0.7f * MaterialSnowDepth(frame.snow * frame.snow))));
  return tdd ? cover : MaterialSmooth(cover);  // TDD's grass: the game's own cover with a straight edge
}

float3 MaterialSnowDetail(MATERIAL_INPUTS inputs, MaterialFrame frame, MaterialPoint hit) {
  return MaterialUnit(MaterialSnowNormal(inputs, hit, 0.07f) + 2.f * length(frame.wind) * MaterialSnowNormal(inputs, hit, 0.0005f));
}

// The campaign's fog of war (MATERIAL_SHROUD).
float3 MaterialShroud(MATERIAL_INPUTS inputs, uint form, MaterialFrame frame, float3 place, float3 colour) {
  [branch] if ((form & MATERIAL_SHROUD) == 0u || !frame.shroud.enabled) return colour;
  const float2 uv = ShroudPlace(frame.shroud, place.xz);
  return ShroudColour(uv, inputs.ShroudSight(uv), colour);
}

// The campaign's highlight of a chosen army and its grey of a passed one.
float3 MaterialCampaign(float3 colour, float highlight, float grey) {
  colour = saturate(lerp(colour, 0.2f + 5.f * colour, highlight));
  return lerp(colour, dot(colour, MATERIAL_LUMINANCE).xxx, grey);
}

float3 MaterialTint(float3 tints[3], float where) {
  return (where < 0.5f) ? lerp(tints[0], tints[1], 2.f * where) : lerp(tints[1], tints[2], 2.f * (where - 0.5f));
}

// ---- The families

// Rigid objects, rocks and units: one chain of layers, their numbers in other places of the instance's words.
MaterialDecoded MaterialDecodeObject(MATERIAL_INPUTS inputs, uint form, MaterialDraw draw, MaterialFrame frame, MaterialPoint hit) {
  const bool unit = (form & MATERIAL_KIND) == MATERIAL_KIND_UNIT;
  const float2 uv = hit.uv.xy;
  const float2 dirt_offset = unit ? hit.instance[0].xy : hit.instance[1].yz;
  const float blood = unit ? hit.instance[1].w : hit.instance[2].w;
  const float highlight = unit ? hit.instance[1].x : hit.instance[2].y;
  const float grey = unit ? hit.instance[1].y : hit.instance[2].z;
  const bool untextured = draw.untextured && !unit;
  float burn = unit ? hit.instance[1].z : hit.instance[2].x;

  MaterialDecoded decoded = (MaterialDecoded)0;
  decoded.fade = 1.f;
  const float4 diffuse = MaterialColour(inputs, form, MATERIAL_MAP_DIFFUSE, uv, hit.level);
  float3 colour = diffuse.rgb;
  float alpha = diffuse.a;
  const bool unlit = (form & MATERIAL_UNLIT) != 0u;
  if (!unit) {
    // (The game also divides the colour by the pattern's alpha there, 0.5 to 1: a dissolving wall is up to 2 x brighter in the
    // picture. Taken as 1.)
    decoded.dissolves = draw.dissolves;
    if (draw.dissolves || !(draw.unlit || unlit)) decoded.fade = floor(hit.instance[0].w) * 0.001f;
    alpha = draw.dissolves ? 1.f : alpha * decoded.fade;
    if (untextured && !unlit) {
      colour = hit.colour.rgb;
      alpha = hit.colour.a;
      decoded.dissolves = false;
    }
  }
  decoded.alpha = ((form & MATERIAL_NO_CLIP) != 0u) ? 1.f : alpha;
  if (unlit) {
    decoded.colour = diffuse.rgb * diffuse.rgb;
    decoded.normal = MaterialUnit(hit.normal);
    return decoded;
  }
  if ((form & MATERIAL_DIVIDES) != 0u) colour /= max(alpha, MATERIAL_LEAST_ALPHA);

  const float3 mask = ((form & MATERIAL_FACTION) != 0u) ? inputs.Sample(MATERIAL_MAP_COLOUR_MASK, float3(uv, 0.f), hit.level).rgb : 0.f;
  for (uint i = 0u; i < 3u && (form & MATERIAL_FACTION) != 0u; ++i) {
    // An instance's own colour (w: which of the three it takes) in the faction's place, white in the other two's.
    float3 tint = draw.faction[i];
    if ((form & MATERIAL_BODY) == 0u) {
      const float4 own = hit.instance[3];
      tint = lerp(tint, (own.w == float(i + 1u)) ? own.rgb : 1.f, saturate(own.w));
    }
    colour = lerp(colour, colour * tint, mask[i]);
  }

  const float4 gloss_map = inputs.Sample(MATERIAL_MAP_GLOSS, float3(uv, 0.f), hit.level);
  float gloss = gloss_map.x;
  float reflectance = gloss_map.y;
  if ((form & MATERIAL_VERTEX_GLOSS) != 0u) {
    gloss = hit.colour.a;
    reflectance = hit.colour.a;
  }
  float3 specular = inputs.Sample(MATERIAL_MAP_SPECULAR, float3(uv, 0.f), hit.level).rgb;
  float3 tangent = untextured ? hit.normal : MaterialMapNormal(inputs.Sample(MATERIAL_MAP_NORMAL, float3(uv, 0.f), hit.level));

  if ((form & MATERIAL_DECAL) != 0u) {
    const float2 rectangle = draw.decal_rect.zw - draw.decal_rect.xy;
    const float2 place = (uv - draw.decal_rect.xy) / rectangle;
    const float decal_level = MaterialScaledLevel(hit.level, 1.f / rectangle);
    if (all(place >= 0.f) && all(place <= 1.f)) {
      const bool sliced = (form & MATERIAL_DECAL_ARRAY) != 0u;
      const float3 at = float3(place, !sliced ? 0.f : unit ? hit.instance[0].z : hit.instance[1].x);
      const float4 decal = inputs.Sample(sliced ? MATERIAL_MAP_DECAL_DIFFUSES : MATERIAL_MAP_DECAL_DIFFUSE, at, decal_level)
                           * inputs.Sample(MATERIAL_MAP_DECAL_MASK, float3(uv, 0.f), hit.level).w;
      colour = decal.rgb + colour * (1.f - decal.a);
      specular = lerp(specular, decal.rgb, decal.a);
      reflectance *= 1.f - 0.5f * decal.a;
      tangent = lerp(tangent, MaterialMapNormal(inputs.Sample(sliced ? MATERIAL_MAP_DECAL_NORMALS : MATERIAL_MAP_DECAL_NORMAL, at, decal_level)), decal.a);
    }
  }
  const float2 tiled = uv * draw.tile_interval;
  const float tiled_level = MaterialScaledLevel(hit.level, draw.tile_interval);
  const bool samples = (form & MATERIAL_SAMPLES) != 0u;
  if ((form & MATERIAL_DIRT) != 0u) {
    const float4 dirt = inputs.Sample(MATERIAL_MAP_DIRT, float3(dirt_offset + tiled, 0.f), tiled_level);
    const float dirt_mask = inputs.Sample(MATERIAL_MAP_DIRT_MASK, float3(uv, 0.f), hit.level).w;
    colour = lerp(colour, float3(0.03f, 0.025f, 0.02f), dirt_mask * dirt.w);
    specular *= 1.f - 0.99f * dirt_mask * dirt.w;
    tangent = MaterialUnit(float3(tangent.xy + dirt_mask * (2.f * dirt.xy - 1.f), tangent.z));
  }
  if ((form & MATERIAL_TILED_DIRT) != 0u) {
    const float4 detail = inputs.Sample(MATERIAL_MAP_DETAIL, float3(tiled, 0.f), tiled_level);
    const float clean = inputs.Sample(MATERIAL_MAP_ALPHA_MASK, float3(hit.uv.zw, 0.f), hit.second_level).x;
    colour *= lerp(detail.rgb, 1.f, saturate(clean * lerp(1.f, detail.w, clean)));
  }
  // As the game does (8F8DCCC5, C547A3BA): over the faction colours, under the fire, whose glow lies where the colour is dark, and the snow.
  // Whatever map the draw has bound, painted dirt or baked shade: the picture's colour has it too. [NV: RTX Remix puts a ground's layers into one
  // colour as the game does and leaves out what stands on a list, empty by default, for the picture and the rays alike: dxvk-remix a437ee8
  // documentation/TerrainSystem.md:3, d3d9_device.cpp:7293-7316, rtx_options.h:167.] A map that is known to be baked shade is no colour in NVIDIA's
  // path tracers [NV: RTXPT PathTracerSurfaceBridgeDonut.hlsli:143-150, switched off; vk_gltf_renderer ec55fd4 bsdf_core.h.slang:45]: that list is R-2412's.
  if ((form & MATERIAL_SECOND_COLOUR) != 0u) colour *= inputs.Sample(MATERIAL_MAP_SECOND_COLOUR, float3(hit.uv.zw, 0.f), hit.second_level).rgb;
  if ((form & MATERIAL_WIND) != 0u) {
    // Burning cloth: its damage, then each of its points burns in its turn, from the alpha's low end.
    const float damage = hit.instance[2].y;
    const float4 damaged = inputs.Sample(MATERIAL_MAP_DAMAGED, float3(uv, 0.f), hit.level);
    colour *= lerp(1.f, damaged.rgb, damage);
    burn = hit.instance[2].z;
    const float left = diffuse.a - (1.7f * burn - 0.7f);
    decoded.fire_form = FIRE_CLOTH;
    decoded.fire.alpha = diffuse.a;
    decoded.fire.colour = colour;
    const float4 burnt = MaterialBurn(inputs, FIRE_CLOTH, float4(colour, diffuse.a), uv, hit.level, 1.f - MaterialSmooth(saturate(left / 0.7f)), frame.time, decoded.fire);
    colour = burnt.rgb;
    if (samples) decoded.alpha = burnt.a;
    if (damaged.a < damage || left < 0.f) decoded.alpha = 0.f;
    decoded.fire.burn = burn;
    tangent = MaterialUnit(tangent + MaterialWindNormal(inputs, uv, hit.level, frame.time));
  } else if ((form & MATERIAL_BLOOD) != 0u) {
    float wet = 0.f;
    [branch] if (blood > 0.f) {
      wet = saturate(0.9f * blood - (1.f - inputs.Sample(MATERIAL_MAP_BLOOD, float3(dirt_offset + 0.75f * tiled, 0.f), MaterialScaledLevel(tiled_level, 0.75f)).w));
    }
    if (wet > 0.f) {
      const float dry = (1.f - wet) * (1.f - wet);
      const bool dark = saturate(dot(colour, MATERIAL_LUMINANCE)) < 0.225f;
      colour = float3(dark ? 0.3f * colour.r : 0.24f * (1.f - 0.6f * (1.f - dry)), 0.f, 0.f);
      gloss = 0.8f;
      reflectance = 0.02f;
      specular = float3(1.f, 0.8f, 0.8f);
      if (samples && !dark) decoded.alpha = 1.f;
    }
    // A cut limb's side.
    if (unit && hit.uv.z < hit.instance[2].x) decoded.alpha = 0.f;
  } else if ((form & MATERIAL_FIRE) != 0u) {
    decoded.fire_form = FIRE_MESH;
    decoded.fire.alpha = diffuse.a;
    decoded.fire.colour = colour;
    const float4 burnt = MaterialBurn(inputs, FIRE_MESH, float4(colour, diffuse.a), uv, hit.level, burn, frame.time, decoded.fire);
    colour = burnt.rgb;
    if (samples) decoded.alpha = burnt.a;
  }

  const float3 normal = MaterialUnit(hit.normal);
  const float3 across = MaterialUnit(hit.across);
  const float3 along = MaterialUnit(hit.along);
  float3 world = untextured ? tangent : MaterialUnit(across * tangent.x + along * tangent.y + normal * tangent.z);
  if ((form & MATERIAL_RAIN) != 0u && frame.rain) {
    if ((form & MATERIAL_TDD_WEATHER) != 0u) {
      gloss += 0.3f * frame.rain_gloss;
      reflectance += 0.2f * frame.rain_gloss;
      specular += 0.3f * frame.rain_specular;
    } else {
      // Drops on level ground, runs on the rest.
      const bool level = world.y > 0.99f;
      const float run = (level ? -0.7f : -0.1f) * frame.time;
      const float2 at = uv * (level ? 50.f : 2.5f) + float2(-0.7f, 0.66f) * run;
      gloss += 0.3f;
      reflectance += 0.2f;
      specular += 0.6f * inputs.Sample(MATERIAL_MAP_FIRE, float3(at, 0.f), MaterialScaledLevel(hit.level, level ? 50.f : 2.5f)).x;
    }
  }
  if ((form & MATERIAL_SNOW) != 0u && hit.instance[1].w > 0.f && frame.snow > 0.f) {
    const float cover = MaterialSnowCover(inputs, form, frame, hit, world, tangent.y, untextured ? 0.f : saturate(4.f * normal.y));
    [branch] if (cover > 0.f) {
      const float3 detail = MaterialSnowDetail(inputs, frame, hit);
      gloss = lerp(gloss, 0.f, cover);
      reflectance = lerp(reflectance, 0.2f, cover);
      colour = lerp(colour, 0.4f, cover);
      specular = lerp(specular, 1.f, cover);
      world = MaterialUnit(lerp(world, across * detail.x + along * detail.y + normal * detail.z, min(cover, 1.f - world.y)));
    }
  }

  colour = MaterialShroud(inputs, form, frame, hit.place, colour);  // over the snow, under the campaign's colours

  if ((form & MATERIAL_BODY) != 0u && (form & MATERIAL_FACTION) != 0u) colour = lerp(colour, draw.faction[3], hit.instance[1].w);
  if (unit && (form & MATERIAL_BODY) == 0u) {
    colour = lerp(colour, dot(colour, MATERIAL_LUMINANCE).xxx, grey);
    colour = MaterialCampaign(colour, highlight, 0.f);
  } else {
    colour = MaterialCampaign(colour, highlight, grey);
  }
  reflectance *= (1.f - highlight) * (1.f - grey);
  if ((form & MATERIAL_SKIN) != 0u) {
    specular = inputs.Sample(MATERIAL_MAP_SKIN_MASK, float3(uv, 0.f), hit.level).rgb;
  } else {
    specular = lerp(specular, dot(specular, MATERIAL_LUMINANCE).xxx, grey);
  }
  decoded.colour = colour;
  decoded.normal = MaterialUnit(world);
  decoded.gloss = gloss;
  decoded.reflectance = reflectance;
  decoded.specular = specular;
  return decoded;
}

// Branches and leaves: a burnt colour map, the fire, then weather of their own. Not here: The Dawnless Days' leaves within
// g_leaf_cull_distance of the camera, which only the picture leaves out.
MaterialDecoded MaterialDecodeTree(MATERIAL_INPUTS inputs, uint form, MaterialDraw draw, MaterialFrame frame, MaterialPoint hit) {
  const bool leaf = (form & MATERIAL_KIND) == MATERIAL_KIND_LEAF;
  const float2 uv = hit.uv.xy;
  const float burn = hit.instance[0].z;
  const float4 diffuse = MaterialColour(inputs, form, MATERIAL_MAP_DIFFUSE, uv, hit.level);
  float4 burnt = diffuse;
  [branch] if (burn != 0.f) burnt = MaterialColour(inputs, form, MATERIAL_MAP_BURNT, uv, hit.level);
  MaterialDecoded decoded = (MaterialDecoded)0;
  decoded.fade = 1.f;
  decoded.fire_form = leaf ? FIRE_LEAF : FIRE_BRANCH;
  decoded.opacity = leaf ? MaterialLeafAlpha(inputs, hit, uv) : 1.f;
  decoded.fire.colour = diffuse.rgb;
  decoded.fire.alpha = diffuse.a;
  decoded.fire.burnt = burnt.rgb;
  float4 colour = float4(lerp(diffuse.rgb, burnt.rgb, burn), lerp(diffuse.a, burnt.a, leaf ? saturate(burn) : burn));
  if (leaf) {
    const float pattern = inputs.Sample(MATERIAL_MAP_DISSOLVE, float3(uv * 10.f, 0.f), MaterialScaledLevel(hit.level, 10.f)).x;
    const float fade = hit.instance[0].y;
    const float opacity = saturate(colour.a);
    decoded.alpha = min(opacity * pattern - (0.05f + burn * burn), opacity - fade * saturate(pattern + fade) - 0.5f) + 0.5f;
    colour.rgb /= max(diffuse.a, MATERIAL_LEAST_ALPHA);
#if defined(SEE_THROUGH)
    decoded.layer_alpha = inputs.Sample(MATERIAL_MAP_DIFFUSE, float3(uv, 0.f), hit.level).a;  // not `diffuse`: under the cut-off that is the finest level's
    decoded.layer_left = 0.5f - (fade * saturate(pattern + fade));
#endif
  }
  colour = MaterialBurn(inputs, decoded.fire_form, colour, uv, hit.level, burn, frame.time, decoded.fire);
  if (!leaf) decoded.alpha = colour.a;

  const float4 gloss_map = inputs.Sample(MATERIAL_MAP_GLOSS, float3(uv, 0.f), hit.level);
  decoded.gloss = gloss_map.x;
  decoded.reflectance = gloss_map.y;
  decoded.specular = inputs.Sample(MATERIAL_MAP_SPECULAR, float3(uv, 0.f), hit.level).rgb;
  const float3 tangent = MaterialMapNormal(inputs.Sample(MATERIAL_MAP_NORMAL, float3(uv, 0.f), hit.level));
  const float3 normal = MaterialUnit(hit.normal);
  const float3 across = MaterialUnit(hit.across);
  const float3 along = MaterialUnit(hit.along);
  float3 world = MaterialUnit(across * tangent.x + along * tangent.y + normal * tangent.z);
  // How far out of the crown the leaf hangs. The game darkens its snow with it too, TDD does not.
  const float open = leaf ? max(1.f - pow(max(1.f - lerp(1.f, hit.uv.z, 0.7f), 0.f), 1.5f), 0.f) : 1.f;
  const bool tdd = (form & MATERIAL_TDD_WEATHER) != 0u;
  if (leaf) {
    world = MaterialUnit(lerp(world, float3(0.f, 1.f, 0.f), 0.65f));
    colour.rgb *= MaterialTint(draw.tints, hit.instance[0].x);
    if (frame.rain) {
      decoded.gloss = 0.32f * pow(open, 1.9f);
      decoded.reflectance = 0.6f * lerp(colour.g, 0.8f, 0.3f);
      decoded.specular = 0.068f * pow(open, 1.9f);
    }
  } else if (frame.rain) {
    const float wet_gloss = tdd ? frame.rain_gloss : 1.f;
    decoded.gloss = lerp(decoded.gloss, 0.25f, wet_gloss);
    decoded.reflectance = lerp(decoded.reflectance, 0.125f, wet_gloss);
    decoded.specular = lerp(decoded.specular, 0.25f, tdd ? frame.rain_specular : 1.f);
  }
  if (tdd) colour.rgb *= open;
  if (frame.snow > 0.f) {
    const float cover = MaterialSnowCover(inputs, form, frame, hit, world, tangent.y, leaf ? 1.f : saturate(4.f * normal.y));
    [branch] if (cover > 0.f) {
      const float3 detail = MaterialSnowDetail(inputs, frame, hit);
      decoded.gloss = lerp(decoded.gloss, 0.f, cover);
      decoded.reflectance = lerp(decoded.reflectance, 0.2f, cover);
      colour.rgb = lerp(colour.rgb, 0.4f, cover);
      decoded.specular = lerp(decoded.specular, 1.f, cover);
      world = MaterialUnit(lerp(world, across * detail.x + along * detail.y + normal * detail.z, min((leaf ? 0.7f : 1.f) * cover, 1.f - world.y)));
    }
  }
  if (!tdd) colour.rgb *= open;
  decoded.colour = colour.rgb;
  decoded.normal = world;
  return decoded;
}

// Grass: its writer stores blend weights where others store gloss and reflectance, so it has none of its own.
// Not here: the cut of cards that the camera sees edge-on (campaign plants and trees have it too); it is the picture's view, not a
// ray's.
// Nor g_clip_bias (grass_PS, byte 40), which one depth pre-pass adds to its cut (125A0DD5) and its colour pass does not: 0 while rays run.
MaterialDecoded MaterialDecodeGrass(MATERIAL_INPUTS inputs, uint form, MaterialDraw draw, MaterialFrame frame, MaterialPoint hit) {
  const float2 uv = hit.uv.xy;
  const float burn = saturate(hit.instance[0].x);
  const float4 diffuse = MaterialColour(inputs, form, MATERIAL_MAP_DIFFUSE, uv, hit.level);
  float4 burnt = diffuse;
  [branch] if (burn != 0.f) burnt = MaterialColour(inputs, form, MATERIAL_MAP_BURNT, uv, hit.level);
  MaterialDecoded decoded = (MaterialDecoded)0;
  decoded.fade = 1.f;
  decoded.specular = 1.f;
  decoded.opacity = MaterialLeafAlpha(inputs, hit, uv);
  float3 colour = lerp(diffuse.rgb, burnt.rgb, burn);
  const float opacity = saturate(lerp(diffuse.a, burnt.a, burn));
  const float pattern = lerp(inputs.Sample(MATERIAL_MAP_DISSOLVE, float3(uv * 100.f, 0.f), MaterialScaledLevel(hit.level, 100.f)).x, 1.1f, burn);
  decoded.alpha = min(opacity * pattern - (0.01f + burn * burn), opacity - 0.5f) + 0.5f;
#if defined(SEE_THROUGH)
  decoded.layer_alpha = inputs.Sample(MATERIAL_MAP_DIFFUSE, float3(uv, 0.f), hit.level).a;
  // `opacity` again, of the level that the game mixes: MaterialColour's is the finest one's under the cut-off.
  float mixed = decoded.layer_alpha;
  [branch] if (burn != 0.f) mixed = saturate(lerp(mixed, inputs.Sample(MATERIAL_MAP_BURNT, float3(uv, 0.f), hit.level).a, burn));
  decoded.layer_left = min(mixed * pattern - (0.01f + burn * burn), mixed - 0.5f);
#endif
  colour /= max(diffuse.a, MATERIAL_LEAST_ALPHA);
  FireInputs unused = (FireInputs)0;  // no fire light from grass (FIRE_NONE)
  colour = MaterialBurn(inputs, FIRE_BRANCH, float4(colour, 1.f), uv, hit.level, burn, frame.time, unused).rgb;

  // The ground's own details and far map: grass takes the ground's colour with the distance.
  const float distance_to_camera = length(hit.place - frame.camera);
  const float middle = saturate(distance_to_camera / draw.grass_middle.x);
  const float3 middle_place = float3(hit.place.xz / draw.grass_middle.y, 0.f);
  const float middle_level = MaterialScaledLevel(hit.world_level, 1.f / draw.grass_middle.y);
  const float3 near_place = float3(hit.place.xz / draw.grass_near.y, 0.f);
  colour = lerp(colour, colour * inputs.Sample(MATERIAL_MAP_MIDDLE_COLOUR, middle_place, middle_level).x, middle * draw.grass_middle.w);
  const float near_share = (1.f - saturate(distance_to_camera / draw.grass_near.x)) * draw.grass_near.z;
  [branch] if (near_share != 0.f) {
    colour = lerp(colour, colour * inputs.Sample(MATERIAL_MAP_NEAR_COLOUR, near_place, MaterialScaledLevel(hit.world_level, 1.f / draw.grass_near.y)).x, near_share);
  }
  const float3 far_place = float3(0.5f + float2(hit.place.x, -hit.place.z) / draw.grass_far_scale, 0.f);
  const float3 ground = inputs.Sample(MATERIAL_MAP_FAR_DIFFUSE, far_place, MaterialScaledLevel(hit.world_level, 1.f / draw.grass_far_scale)).rgb;
  colour = lerp(colour, ground * ground, saturate(1.f - hit.uv.z + draw.grass_far_addition));
  // The game lays the blade over the ground it stands on, in the G-buffer and so on the colours' roots: what stays of the blade. (It keeps
  // the whole blade where the terrain behind its pixel is far away; a ray's hit has no such pixel.)
  const float blade = saturate(hit.uv.z * draw.grass_alpha.x + draw.grass_alpha.y) * (1.f - saturate(distance_to_camera * 0.01f * (1.f + frame.grass_fade)));
  const float3 laid = lerp(ground, min(sqrt(max(colour, 0.f)), 1.f), blade);
  colour = laid * laid;

  float3 world = hit.normal;
  const float slope = MaterialSmooth(saturate((world.y - draw.grass_middle_normal.x) / (1.f - draw.grass_middle_normal.x)));
  world.xz += MaterialMapNormal(inputs.Sample(MATERIAL_MAP_MIDDLE_NORMAL, middle_place, middle_level)).xy * draw.grass_middle_normal.y * middle * (1.f - slope);
  if (frame.snow > 0.f) {
    const float cover = MaterialSnowCover(inputs, form, frame, hit, world, world.y, 1.f);
    [branch] if (cover > 0.f) {
      colour = lerp(colour, 0.4f, cover);
      world = lerp(world, MaterialSnowDetail(inputs, frame, hit).xzy, min(0.7f * cover, 1.f - world.y));
    }
  }
  decoded.colour = colour;
  decoded.normal = MaterialUnit(world);
  return decoded;
}

// A far tree's card: two of its atlas's four views, by the pattern each point takes one of.
MaterialDecoded MaterialDecodeBillboard(MATERIAL_INPUTS inputs, uint form, MaterialDraw draw, MaterialFrame frame, MaterialPoint hit) {
  const bool tdd = (form & MATERIAL_TDD_WEATHER) != 0u;
  const float pattern = inputs.Sample(MATERIAL_MAP_DISSOLVE, float3(hit.uv.xy * 10.f, 0.f), MaterialScaledLevel(hit.level, 10.f)).x;
  const float view = 0.25f * hit.uv.z;
  float2 at = hit.uv.xy + float2(view, 0.f);
  if (pattern < hit.uv.w) at.x = hit.uv.x + (tdd ? frac(view + 0.255f) : view + 0.25f);
  const float burn = tdd ? ((pattern < hit.instance[0].w) ? 1.f : 0.f) : hit.instance[0].w;
  float4 colour = MaterialColour(inputs, form, MATERIAL_MAP_DIFFUSE, at, hit.level);
  [branch] if (burn != 0.f) colour = lerp(colour, MaterialColour(inputs, form, MATERIAL_MAP_BURNT, at, hit.level), burn);
  const float3 bent = 2.f * inputs.Sample(MATERIAL_MAP_TREE_NORMALS, float3(at, 0.f), hit.level).xyz - 1.f;
  MaterialDecoded decoded = (MaterialDecoded)0;
  decoded.fade = 1.f;
  decoded.specular = 1.f;
  decoded.opacity = MaterialLeafAlpha(inputs, hit, at);
  decoded.alpha = min(pattern - hit.instance[0].z, colour.a - 0.5f) + 0.5f;
  // Where the camera is near the tree itself stands. (The game's distance is to the point that the atlas pushes out of the card, a
  // crown's radius off at most.)
  const float away = length(hit.place - draw.tree_camera);
  if ((form & MATERIAL_CAMERA_CUT) != 0u && away <= draw.tree_range.y) {
    const float whole = (away - draw.tree_range.x) / (draw.tree_range.y - draw.tree_range.x);
    if (whole + inputs.Sample(MATERIAL_MAP_DISSOLVE, float3(hit.uv.xy, 0.f), hit.level).x < 1.f) decoded.alpha = 0.f;
  }
  decoded.colour = colour.rgb / max(colour.a, MATERIAL_LEAST_ALPHA) * MaterialTint(draw.tints, hit.instance[0].y);
  const float3 world = float3(bent.z * hit.colour.z - bent.x * hit.colour.x, -bent.y, bent.z * hit.colour.w - bent.x * hit.colour.y);
  decoded.normal = MaterialUnit(world);
  if (frame.snow > 0.f) {
    float cover;
    if (tdd) {
      const float snow = MaterialTddSnow(frame.snow);
      const float grain = frac(world.x - 2.f * bent.y);
      const float lit = 0.53f + 0.1f * (grain * (1.f - grain) - 0.16f);
      cover = saturate(30.f * (0.5f * MaterialSnowDepth(snow * snow) + 3.f * snow * (1.f - lit) * (2.f - snow) - 1.f));
    } else {
      cover = MaterialSnowCover(inputs, form, frame, hit, MaterialUnit(world + float3(0.f, 0.1f, 0.f)), 0.f, 1.f);
    }
    decoded.colour = lerp(decoded.colour, 0.4f, cover);
    decoded.reflectance = 0.2f * cover;
  }
  return decoded;
}

// The campaign's borders and panels: eight textures over each other. Their writer lights its colour itself by a sun of its own
// and stores no normal: the decode gives that colour, and the normal its light reads.
MaterialDecoded MaterialDecodeBlend(MATERIAL_INPUTS inputs, uint form, MaterialFrame frame, MaterialPoint hit) {
  const float2 uv = hit.uv.xy;
  // The wind moves every texture's place; its normal lies over the map's as a picture stores one, 0 to 1.
  float2 wind = 0.f;
  float3 over = float3(0.f, 0.f, 1.f);
  if ((form & MATERIAL_WIND) != 0u) {
    const float3 ripple = MaterialWindNormal(inputs, uv, hit.level, frame.time + inputs.BlendScale(8u).x);
    wind = 0.02f * hit.colour.w * hit.colour.x * ripple.xy;
    over = lerp(over, 0.5f * ripple + 0.5f, hit.colour.w);
  }
  float3 colour = 0.f;
  float opacity = 1.f;
  for (uint i = 0u; i < 8u; ++i) {
    // Each texture's own frame, (UV - offset) / scale, as the vertex shader hands it out.
    const float4 frame_of = inputs.BlendScale(i);
    const float2 at = (uv - frame_of.xy) / frame_of.zw + wind;
    const bool inside = all(at >= 0.f) && all(at <= 1.f);
    const float4 texel = inside ? inputs.Sample(MATERIAL_MAP_BLEND_0 + i, float3(frame_of.xy + at * frame_of.zw, 0.f), hit.level) : float4(1.f, 1.f, 1.f, 0.f);
    const uint alpha_word = 47u + i;
    const float global_alpha = inputs.BlendConstant(alpha_word >> 2u)[alpha_word & 3u];
    opacity *= max(1.f - global_alpha, texel.a);
    const float3 layer = texel.rgb * inputs.BlendConstant(4u + i).rgb;
    if (i == 0u) {
      colour = layer;
      continue;
    }
    const float4 heights = inputs.BlendConstant(i >> 1u);
    const float2 height = ((i & 1u) == 0u) ? heights.xy : heights.zw;
    const uint vertical_word = 55u + i;
    const bool vertical = inputs.BlendConstant(vertical_word >> 2u)[vertical_word & 3u] != 0.f;
    const float share = ((vertical ? uv.y : uv.x) < 1.f - height.y) ? 0.f : height.x * max(global_alpha, texel.a);
    colour = layer * share + colour * (1.f - share);
  }
  const float3 tangent = MaterialUnit(over + MaterialMapNormal(inputs.Sample(MATERIAL_MAP_NORMAL, float3(uv + wind, 0.f), hit.level)));
  const float3 world = MaterialUnit(hit.across) * tangent.x + MaterialUnit(hit.along) * tangent.y + MaterialUnit(hit.normal) * tangent.z;
  const float3 sun = -inputs.BlendConstant(16u).xyz;
  const float shine = 0.05f * pow(abs(dot(world, MaterialUnit(sun + MaterialUnit(frame.camera - hit.place)))), 5.f);
  const float3 stored = saturate(shine + MaterialCampaign(colour, hit.instance[0].x, hit.instance[0].y) * (0.2f + saturate(dot(world, sun))));
  MaterialDecoded decoded = (MaterialDecoded)0;
  decoded.fade = 1.f;
  decoded.alpha = opacity;
  decoded.colour = stored * stored;
  decoded.normal = MaterialUnit(world);
  return decoded;
}

// Cloth, sails, ropes, imposters, campaign plants and trees: a colour map and little more.
MaterialDecoded MaterialDecodeSimple(MATERIAL_INPUTS inputs, uint form, MaterialDraw draw, MaterialFrame frame, MaterialPoint hit) {
  const uint kind = form & MATERIAL_KIND;
  const float2 uv = hit.uv.xy;
  const float4 diffuse = MaterialColour(inputs, form, MATERIAL_MAP_DIFFUSE, uv, hit.level);
  MaterialDecoded decoded = (MaterialDecoded)0;
  decoded.fade = 1.f;
  decoded.alpha = diffuse.a;
  decoded.opacity = MaterialIsLeaf(kind) ? MaterialLeafAlpha(inputs, hit, uv) : 1.f;
  decoded.colour = diffuse.rgb;
  decoded.normal = MaterialUnit(hit.normal);
  decoded.specular = 1.f;
  if (kind == MATERIAL_KIND_CLOTH) {
    decoded.gloss = 0.1f;
    if (any(draw.cloth_front != draw.cloth_back)) decoded.colour = lerp(draw.cloth_back, draw.cloth_front, diffuse.r);
  } else if (kind == MATERIAL_KIND_SAIL) {
    decoded.alpha = inputs.Sample(MATERIAL_MAP_ALPHA, float3((uv.x + hit.uv.z) * draw.sail_scale, uv.y, 0.f), MaterialScaledLevel(hit.level, float2(draw.sail_scale, 1.f))).x;
    decoded.colour *= hit.colour.rgb;
    decoded.specular = (form & MATERIAL_SYMBOL) != 0u ? 1.f : 0.f;
  } else if (kind == MATERIAL_KIND_ROPE) {
    // Round across its width.
    const float side = 2.f * uv.x - 1.f;
    const float3 round = sqrt(max(1.f - side * side, 0.f)) * hit.normal + side * hit.across;
    const float4 bent = 2.f * inputs.Sample(MATERIAL_MAP_NORMAL, float3(uv, 0.f), hit.level) - 1.f;
    decoded.normal = MaterialUnit(hit.along * bent.x - cross(hit.along, round) * bent.w + round * bent.z);
    decoded.fire_form = FIRE_ROPE;
    decoded.fire.alpha = diffuse.a;
    decoded.fire.colour = diffuse.rgb;
    decoded.colour = MaterialBurn(inputs, FIRE_ROPE, float4(diffuse.rgb, 1.f), uv, hit.level, hit.instance[0].x, frame.time, decoded.fire).rgb;
  } else if (kind == MATERIAL_KIND_IMPOSTER) {
    // It stores the picture's view direction for a normal: the hit takes its card's own (rt_material_inputs.hpp).
    decoded.normal = 0.f;
    decoded.colour = MaterialCampaign(lerp(diffuse.rgb, pow(saturate(hit.colour.rgb), draw.gamma), hit.colour.a), hit.uv.z, hit.uv.w);
  } else if (kind == MATERIAL_KIND_CAMPAIGN_PLANT) {
    decoded.colour = MaterialShroud(inputs, form, frame, hit.place, decoded.colour / max(diffuse.a, MATERIAL_LEAST_ALPHA));
    decoded.specular = 0.f;
  } else {
    const float pattern = pow(inputs.Sample(MATERIAL_MAP_DISSOLVE, float3(uv * 10.001f, 0.f), MaterialScaledLevel(hit.level, 10.001f)).x, 2.2f);
    decoded.alpha = diffuse.a * pattern - length(hit.place - frame.camera) * draw.campaign_tree_fade + 0.5f;
    const float3 tangent = MaterialMapNormal(inputs.Sample(MATERIAL_MAP_NORMAL, float3(uv, 0.f), hit.level));
    decoded.normal = MaterialUnit(MaterialUnit(hit.across) * tangent.x + MaterialUnit(hit.along) * tangent.y + decoded.normal * tangent.z);
  }
  return decoded;
}

// What the game's G-buffer writer stores at the point, as the game's lights read it.
MaterialDecoded MaterialDecode(MATERIAL_INPUTS inputs, uint form, MaterialDraw draw, MaterialFrame frame, MaterialPoint hit) {
  MaterialDecoded decoded;
  switch (form & MATERIAL_KIND) {
    case MATERIAL_KIND_FLOOR:
      // Remix's legacy default [NV: rtx_materials.h:609-640], in RTXPT's metal-rough words (MaterialSurfaceOf).
      decoded = (MaterialDecoded)0;
      decoded.fade = 1.f;
      decoded.colour = inputs.Sample(MATERIAL_MAP_DIFFUSE, float3(hit.uv.xy, 0.f), hit.level).rgb;
      decoded.alpha = 1.f;
      decoded.gloss = 0.3f;
      decoded.normal = 0.f;
      break;
    case MATERIAL_KIND_RIGID:
    case MATERIAL_KIND_ROCK:
    case MATERIAL_KIND_UNIT:
      decoded = MaterialDecodeObject(inputs, form, draw, frame, hit);
      break;
    case MATERIAL_KIND_BRANCH:
    case MATERIAL_KIND_LEAF:
      decoded = MaterialDecodeTree(inputs, form, draw, frame, hit);
      break;
    case MATERIAL_KIND_GRASS:
      decoded = MaterialDecodeGrass(inputs, form, draw, frame, hit);
      break;
    case MATERIAL_KIND_BILLBOARD:
      decoded = MaterialDecodeBillboard(inputs, form, draw, frame, hit);
      break;
    case MATERIAL_KIND_BLEND:
      decoded = MaterialDecodeBlend(inputs, form, frame, hit);
      break;
    default:
      decoded = MaterialDecodeSimple(inputs, form, draw, frame, hit);
      break;
  }
  decoded.colour = saturate(decoded.colour);
  decoded.gloss = saturate(decoded.gloss);
  decoded.specular = saturate(decoded.specular);
  decoded.reflectance = saturate(decoded.reflectance);
  return decoded;
}

// The alpha a hit is cut under, one a material [NV: Donut's alphaCutoff]: the one the game's writer tests against. The writers
// of its MSAA rows cover samples by their alpha: theirs is that of the same material without MSAA. Nothing is under it for a
// writer that cuts nothing.
float MaterialCutOff(uint form) {
  if ((form & MATERIAL_CUTS) == 0u) return -3.402823466e+38f;
  switch (form & MATERIAL_KIND) {
    case MATERIAL_KIND_UNIT:
    case MATERIAL_KIND_CLOTH:
    case MATERIAL_KIND_SAIL:     return 128.f * MATERIAL_CODE;
    case MATERIAL_KIND_ROPE:     return 84.f * MATERIAL_CODE;
    case MATERIAL_KIND_IMPOSTER: return 96.f * MATERIAL_CODE;
    default:                     return 0.5f;
  }
}

// ---- NVIDIA's form of the material

struct MaterialSurface {
  float3 base_colour;  // the hybrid's slot takes it whole (IntroSample's takes its base colour whole [NV: MaterialEvalSimplified.hlsli:
                       // 47-76]; that it is the conversion's is the design check 9, M1)
  float metalness;
  float3 diffuse;      // the unified's: the matte colour over 1 - its F0 (at most MATERIAL_DIELECTRIC), beside its shine
  float3 f0;
  float roughness;
};

// The game's material -> the surface's. `kept`: the share of the colour that its matte light keeps, 1 - reflectance, as in the game's own lights
// (tw_point_light.hlsli TwPointLightMatteColour): the strength of the shine alone, not its colour [NV: MDL-SDK a3df206 libbsdf.cpp:6315-6344
// weighted_layer]. Skin keeps all of it, the game's way [OURS OP-450]. `specular`: its F0, however small.
MaterialSurface MaterialConvert(float3 diffuse, float kept, float3 specular, float gloss) {
  static const float EPSILON = 1e-6f;
  const float matte = kept / (1.f - min(max(specular.r, max(specular.g, specular.b)), MATERIAL_DIELECTRIC));
  MaterialSurface surface;
  // The two lobes straight, no detour over a metalness [NV: Donut scene_material.hlsli:182-183; RTXDI FullSample RAB_PathTracer.hlsli:256-257;
  // Falcor 2 gltf_specgloss_bsdf.slang:39-41].
  surface.diffuse = saturate(diffuse * matte);
  surface.f0 = specular;
  // One colour for who takes no shine (plain slots, the light cache): glTF's own conversion (babylon.pbrUtilities.js ConvertToMetallicRoughness,
  // MIT, Copyright (c) 2016-2017 Gary Hsu), with the brackets that Donut's copy of it lost [NV: scene_material.hlsli:106-117]. A half metal's
  // shine is in it. An F0 under MATERIAL_DIELECTRIC is itself and its shine not in the colour, by glTF's newer conversion (KHR_materials_specular,
  // "Specular-glossiness materials"; its lobes: [NV: nvpro_core2 bsdf_functions.h.slang:312, :340]). [OURS OP-666: the two are joined at 0.04,
  // where both divide by 0.96: the newer one alone leaves a half metal's shine out of the one colour.]
  surface.metalness = MaterialMetalness(MaterialBrightness(diffuse) * kept, MaterialBrightness(specular));
  const float3 from_diffuse = diffuse * (matte / max(1.f - surface.metalness, EPSILON));
  const float3 from_specular = (specular - MATERIAL_DIELECTRIC * (1.f - surface.metalness)) / max(surface.metalness, EPSILON);
  surface.base_colour = saturate(lerp(from_diffuse, from_specular, surface.metalness * surface.metalness));
  surface.roughness = GlossRoughness(gloss);
  return surface;
}

// The game's F0, reflectance x specular colour; skin's is its reflectance, grey (aa_rr_guides.cs_5_0.hlsl). Grass and the floor decode to 0.
float3 MaterialF0(uint form, MaterialDecoded decoded) {
  return decoded.reflectance * (((form & MATERIAL_SKIN) != 0u) ? (float3)1.f : decoded.specular);
}

MaterialSurface MaterialSurfaceOf(uint form, MaterialDecoded decoded) {
  if ((form & MATERIAL_KIND) == MATERIAL_KIND_FLOOR) {
    // A material nobody knows: Remix's legacy roughness 0.7 (its gloss, 0.3, is 1 - it) and metalness 0.1 [NV: rtx_materials.h:631-638].
    MaterialSurface surface;
    surface.base_colour = decoded.colour;
    surface.metalness = 0.1f;
    surface.diffuse = surface.base_colour * (1.f - surface.metalness);
    surface.f0 = lerp(MATERIAL_DIELECTRIC, surface.base_colour, surface.metalness);
    surface.roughness = 1.f - decoded.gloss;
    return surface;
  }
  return MaterialConvert(decoded.colour, ((form & MATERIAL_SKIN) != 0u) ? 1.f : (1.f - decoded.reflectance), MaterialF0(form, decoded), decoded.gloss);
}

// ---- Which normal does what
// The triangle's own normal, turned to the ray: SHaRC's key, the start of every ray, which side a light stands on, the cone,
// plane checks [NV: PathTracerSHaRC.hlsli:223]. The shading normal: the slot's n.l, the frame the next direction is drawn in,
// the light picker's surface. The next ray starts on the side its lobe leaves to: +face for a reflection, -face for a
// transmission [NV: PathTracerHandleHit.hlsli:75, ShadingData.hlsli:132].
struct MaterialNormals {
  float3 face;
  float3 shading;
};

// `face`: the triangle's, of either sign; `mesh`: MaterialPoint's normal, the mesh's own, as the thing is placed; `shading`: MaterialDecoded's (0: none);
// `ray`: the direction it was hit from. The side of the triangle that the mesh's normal lies on is the surface's front, whatever
// the winding says: seen from the other one the shading normal turns round [NV: RTXPT turns each corner's normal to the
// triangle's side, then all of them to the ray, DonutGeometryHelpers.hlsli:207-212, PathTracerSurfaceBridgeDonut.hlsli:360-365;
// Remix the same, surface_interaction.slangh:281-282]. A shading normal that faces away from the view is pulled back towards it
// [NV: ShadingData.hlsli:225-229].
// Leaves, grass and far trees turn whole like all others, as NVIDIA's do (dx12_forest_ray_tracing, raytrace_forest_utils.h); what shines
// through them is a lobe of its own [NV: RTXPT's DiffuseTransmissionLambert, BxDF.hlsli:214-237; the forest sample's backlight,
// raytrace_beauty_gi.rgen.hlsl:692-717]: the wiring must give them one, or the side away from the sun is black.
MaterialNormals MaterialTurnNormals(float3 face, float3 mesh, float3 shading, float3 ray) {
  static const float EARLIER = 0.05f;
  MaterialNormals normals;
  normals.face = dot(face, ray) <= 0.f ? face : -face;
  normals.shading = all(shading == 0.f) ? normals.face : dot(mesh, normals.face) < 0.f ? -shading : shading;
  const float away = (max(-EARLIER, dot(ray, normals.shading) + 1e-4f) + EARLIER) / (1.f + EARLIER);
  normals.shading = MaterialUnit(normals.shading - away * ray);
  return normals;
}

// ---- A texture, its sampler and its level

// Of a texture's word in a material's record (MATERIAL_TEXTURE_NUMBER): which of the MATERIAL_SAMPLERS pairs of address modes reads it,
// the game's own sampler's (a hit's: rt_scene.hlsli SAMPLE_ADDRESSED) [NV: Remix keeps the game's sampler,
// rtx_scene_manager.cpp:2104-2126].
uint MaterialSampler(uint texture_word) { return (texture_word >> MATERIAL_ADDRESS_SHIFT) & (MATERIAL_SAMPLERS - 1u); }

// Its number at a slice, D3D's rule: rounded, held to the array's last layer (each layer has a number of its own, one after the
// other). 0: the game binds nothing; MATERIAL_TEXTURE_NUMBER: it does, but the card has no copy of it.
uint MaterialTexture(uint texture_word, float slice) {
  const uint number = texture_word & MATERIAL_TEXTURE_NUMBER;
  if (number == 0u || number == MATERIAL_TEXTURE_NUMBER) return number;
  return number + min(uint(round(max(slice, 0.f))), max(texture_word >> MATERIAL_LAYERS_SHIFT, 1u) - 1u);
}

// What a map reads where there is nothing to read. The game binds nothing (not `bound`): 0, as D3D reads it, but 1 for the
// dissolve's pattern: grass drawn after its depth pre-pass binds none, the pre-pass has cut it. The card has no copy, or none yet:
// what leaves the map's layer out. `stand_in`: the surface's colour as a hit without textures has it. [OURS: these are the roles
// of the game's textures.]
float4 MaterialMissing(uint map, bool bound, float3 stand_in) {
  if (map == MATERIAL_MAP_DISSOLVE) return 1.f;
  if (!bound) return 0.f;
  switch (map) {
    case MATERIAL_MAP_DIFFUSE:
    case MATERIAL_MAP_BURNT:         return float4(stand_in, 1.f);
    case MATERIAL_MAP_FAR_DIFFUSE:   return float4(sqrt(stand_in), 1.f);  // the grass squares it
    case MATERIAL_MAP_NORMAL:
    case MATERIAL_MAP_DECAL_NORMAL:
    case MATERIAL_MAP_DECAL_NORMALS:
    case MATERIAL_MAP_SNOW_NORMALS:
    case MATERIAL_MAP_TREE_NORMALS:
    case MATERIAL_MAP_WIND_0:
    case MATERIAL_MAP_WIND_1:
    case MATERIAL_MAP_MIDDLE_NORMAL: return float4(127.f, 127.f, 255.f, 127.f) * MATERIAL_CODE;  // straight up (MaterialMapNormal)
    case MATERIAL_MAP_DIRT:          return float4(0.5f, 0.5f, 0.f, 0.f);
    case MATERIAL_MAP_ALPHA_MASK:
    case MATERIAL_MAP_DETAIL:
    case MATERIAL_MAP_ALPHA:
    case MATERIAL_MAP_DAMAGED:
    case MATERIAL_MAP_MIDDLE_COLOUR:
    case MATERIAL_MAP_NEAR_COLOUR:   return 1.f;
    // (A texture blend's: as outside of its frame.)
    default: return (map >= MATERIAL_MAP_BLEND_0 && map < MATERIAL_MAP_BLEND_0 + 8u) ? float4(1.f, 1.f, 1.f, 0.f) : 0.f;
  }
}

// RTXPT's ray cones [NV: TexLODHelpers.hlsli:114-160]: the level a texture of 1 x 1 texel would be read at, for all textures of
// the material. `width`: the cone's at the hit; `face`: the FLAT normal (the triangle is where the texels lie), with more detail
// on slopes [NV: PathTracerSurfaceBridgeDonut.hlsli:336]; `bias`: MaterialLevelBias; `edges`, `uv_edges`: the triangle's two
// from its first corner, in the world and in the texture.
float MaterialUnitLevel(float width, float3 ray, float3 face, float3 edges[2], float2 uv_edges[2], float bias) {
  const float texels = abs(uv_edges[0].x * uv_edges[1].y - uv_edges[1].x * uv_edges[0].y);
  return 0.5f * MaterialLog2(texels / length(cross(edges[0], edges[1]))) + MaterialLog2(abs(width) / sqrt(abs(dot(ray, face)))) + bias;
}

// RTXPT's -1 ("as small as possible without reducing performance") and its DLSS term [NV: SampleUI.h:238, Sample.cpp:2254-2257].
// SHaRC's training pass adds 1 [NV: SharcIntegration.h:59].
float MaterialLevelBias(uint2 display, uint2 render) {
  return -1.f - log2(sqrt((float(display.x) * float(display.y)) / (float(render.x) * float(render.y))));
}

// `unit_level` for one texture: never past its 16 x 16 mip [NV: TextureSampler.hlsli:108-116]. `size`, `mips`: the GAME's texture's,
// never those of the part of it that is on the card.
float MaterialLimitLevel(float unit_level, float2 size, uint mips) {
  const float own = 0.5f * log2(size.x * size.y);
  return min(unit_level + own, max(float(mips) - 5.f, 0.f)) - own;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_MATERIAL_HLSLI_
