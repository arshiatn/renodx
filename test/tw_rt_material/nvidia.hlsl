/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// nvidia_tests.cpp's shaders: rt_material.hlsli's NVIDIA forms beside NVIDIA's own functions, from the maintainer's local copies
// of RTXPT and Donut (never in this repository).
#define ENABLE_METAL_ROUGH_RECONSTRUCTION 1
#include "PathTracer/Config.h"
#include "donut/shaders/scene_material.hlsli"
#include "PathTracer/Utils/TexLODHelpers.hlsli"
#include "PathTracer/Utils/TextureSampler.hlsli"
#include "PathTracer/BSDFs/BxDF.hlsli"
#include "PathTracer/Surface/ShadingData.hlsli"

#include "../../src/games/twattila/dlaa_helper/rt_hit_textures.hlsli"

#include "../../src/games/twattila/rt_material_forms.h"

// No maps but the colour maps, one texel all over, another at the finest level and one at LEAF_LEVEL.
static float4 test_texel = 0.f;
static float4 test_finest = 0.f;
static float4 test_leaf = 0.f;
static const float LEAF_LEVEL = 7.f;
struct TestInputs {
  float4 Sample(uint map, float3 place, float unit_level);
  float4 BlendScale(uint index) { return 0.f; }
  float4 BlendConstant(uint index) { return 0.f; }
  float ShroudSight(float2 uv) { return 1.f; }
};
#define MATERIAL_INPUTS TestInputs
#if !defined(MATERIAL_FILE)
#define MATERIAL_FILE "../../src/games/twattila/dlaa_helper/rt_material.hlsli"
#endif
#include MATERIAL_FILE  // or nvidia_tests.cpp's copy of it with a planted fault

float4 TestInputs::Sample(uint map, float3 place, float unit_level) {
  if (map != MATERIAL_MAP_DIFFUSE && map != MATERIAL_MAP_BURNT) return 0.f;
  return unit_level == MATERIAL_FINEST ? test_finest : unit_level == LEAF_LEVEL ? test_leaf : test_texel;
}

cbuffer Test : register(b0) {
  uint test_seed;
  uint2 test_display;
  uint2 test_render;
  float test_bias;  // nvidia_tests.cpp's: RTXPT's own, computed there as its Sample.cpp does
};
SamplerState test_sampler : register(s0);
Texture2D<float4> test_texture : register(t0);  // the game's whole texture
RWStructuredBuffer<float> test_results : register(u0);

uint Pcg(inout uint state) {
  state = state * 747796405u + 2891336453u;
  const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
  return (word >> 22u) ^ word;
}
float Random(inout uint state) { return float(Pcg(state) >> 8u) / 16777216.f; }
float3 Random3(inout uint state) {
  const float x = Random(state);
  const float y = Random(state);
  return float3(x, y, Random(state));
}
uint Start(uint id) {
  uint state = id * 7919u + test_seed;
  Pcg(state);
  return state;
}
float3 Sphere(inout uint state) {
  const float z = 2.f * Random(state) - 1.f;
  const float angle = 6.2831853f * Random(state);
  return float3(sqrt(1.f - z * z) * float2(cos(angle), sin(angle)), z);
}
float Largest(float3 a, float3 b) {
  const float3 off = abs(a - b);
  return max(off.r, max(off.g, off.b));
}

// NVIDIA's material of a specular-gloss one. The two lobes: Donut's diffuseAlbedo and specularF0 (scene_material.hlsli:182-183), the matte one over
// 1 - F0 (at most 0.04), which the coupling of the two lobes takes off again. The metalness: Donut's. The base colour: the conversion that Donut's
// is copied from (glTF's example babylon.pbrUtilities.js ConvertToMetallicRoughness, MIT, Copyright (c) 2016-2017 Gary Hsu: the shine less the
// dielectric's part, both over the metalness); Donut's copy lost that pair of brackets (:115). `gloss`: as the texture stores it
// (RTXPT PathTracerSurfaceBridgeDonut.hlsli:115).
MaterialSurface NvidiaSurface(float3 diffuse, float3 specular, float gloss) {
  MaterialSurface surface;
  float3 donuts_base;
  ConvertSpecularGlossToMetalRough(diffuse, specular, donuts_base, surface.metalness);
  const float strength = max(specular.r, max(specular.g, specular.b));
  surface.diffuse = saturate(diffuse * (1.f - strength) / (1.f - min(strength, 0.04f)));
  surface.f0 = specular;
  const float3 from_diffuse = diffuse * ((1.f - strength) / (1.f - 0.04f) / max(1.f - surface.metalness, 1e-6f));
  const float3 from_specular = (specular - 0.04f * (1.f - surface.metalness)) * (1.f / max(surface.metalness, 1e-6f));
  surface.base_colour = saturate(lerp(from_diffuse, from_specular, surface.metalness * surface.metalness));
  surface.roughness = 1.f - gloss;
  return surface;
}

// 16 numbers a material: how far each part is off, the controls, whether the share of metal has Donut's own bits, the game's own weight, and a
// metal-rough material there and back, a half metal whose shine has a colour and that one's control.
[numthreads(64, 1, 1)]
void Convert(uint3 id : SV_DispatchThreadID) {
  uint state = Start(id.x);
  const float3 diffuse = Random3(state) * ((id.x & 1u) != 0u ? 1.f : 0.3f);
  const float3 specular = Random3(state) * ((id.x & 6u) == 0u ? 0.06f : (id.x & 6u) == 2u ? 0.3f : 1.f);
  const float gloss = Random(state);
  // Ours gets what the game's sRGB view reads of it.
  const float gloss_read = (gloss <= 0.04045f) ? (gloss / 12.92f) : pow((gloss + 0.055f) / 1.055f, 2.4f);
  const MaterialSurface nvidia = NvidiaSurface(diffuse, specular, gloss);
  const float strength = max(specular.r, max(specular.g, specular.b));
  const float kept = 1.f - strength;
  const MaterialSurface ours = MaterialConvert(diffuse, kept, specular, gloss_read);
  const uint at = id.x * 16u;
  // Under 0.04 glTF knows no shine: the thing's own F0 stands for it, and the colour stays whole.
  test_results[at] = Largest(ours.base_colour, (strength < 0.04f) ? diffuse : nvidia.base_colour);
  test_results[at + 1u] = abs(ours.metalness - nvidia.metalness);
  test_results[at + 2u] = Largest(ours.diffuse, nvidia.diffuse);
  test_results[at + 3u] = Largest(ours.f0, nvidia.f0);
  test_results[at + 4u] = abs(ours.roughness - nvidia.roughness);
  // The game's: the weight is its reflectance alone, the shine's colour takes nothing [NV: MDL-SDK libbsdf.cpp:6315-6344 weighted_layer].
  MaterialDecoded decoded = (MaterialDecoded)0;
  decoded.colour = diffuse;
  decoded.specular = 0.1f * specular;
  decoded.reflectance = 0.3f;
  decoded.gloss = gloss_read;
  const MaterialSurface game = MaterialSurfaceOf(MATERIAL_KIND_RIGID, decoded);
  const float3 game_matte = diffuse * (0.7f / (1.f - 0.03f * strength));
  test_results[at + 5u] = max(max(Largest(game.base_colour, game_matte), Largest(game.diffuse, game_matte)), Largest(game.f0, 0.03f * specular));
  // CONTROLS: the energy taken off once more; no floor of 0.04 under the metalness.
  test_results[at + 6u] = Largest(ours.diffuse * (1.f - max(ours.f0.r, max(ours.f0.g, ours.f0.b))), nvidia.diffuse);
  const float bright = GetPerceivedBrightness(specular);
  test_results[at + 7u] = abs(saturate(bright / max(bright + GetPerceivedBrightness(diffuse) * kept, 1e-6f)) - nvidia.metalness);
  // The gilded wall: what the hybrid would lose with the unified's diffuse.
  const MaterialSurface gilded = MaterialConvert(0.1f, 0.4f, 0.6f, 0.5f);
  const MaterialSurface nvidia_gilded = NvidiaSurface(0.1f, 0.6f, 0.5f);
  test_results[at + 8u] = Largest(gilded.base_colour, nvidia_gilded.base_colour);
  test_results[at + 9u] = Largest(gilded.diffuse, nvidia_gilded.base_colour) / nvidia_gilded.base_colour.r;
  test_results[at + 10u] = (asuint(MaterialMetalness(MaterialBrightness(diffuse) * kept, MaterialBrightness(specular))) == asuint(nvidia.metalness)) ? 0.f : 1.f;
  // CONTROL: by the whole colour, as if nothing were taken off.
  test_results[at + 11u] = abs(MaterialMetalness(MaterialBrightness(diffuse), MaterialBrightness(specular)) - nvidia.metalness);
  // Donut's own way from metal-rough (:119-127), and back by ours.
  const float grey = 0.1f + 0.9f * Random(state);
  const float metalness = Random(state);
  float3 there;
  float3 shine;
  ConvertMetalRoughToSpecularGloss(grey, metalness, there, shine);
  const MaterialSurface back = MaterialConvert(there, 1.f - shine.r, shine, gloss_read);
  test_results[at + 12u] = Largest(back.base_colour, grey);
  test_results[at + 13u] = abs(back.metalness - metalness);
  // A coloured shine from F0 0.04 up: the same matte light handed to glTF's line as its diffuse. CONTROL: the weight 1 - the largest F0.
  decoded.specular = specular;
  decoded.reflectance = 0.5f;
  const MaterialSurface coloured = MaterialSurfaceOf(MATERIAL_KIND_RIGID, decoded);
  const MaterialSurface nvidia_coloured = NvidiaSurface(diffuse * (0.5f / (1.f - 0.5f * strength)), 0.5f * specular, gloss);
  const bool half_metal = 0.5f * strength >= 0.04f;
  // Skin keeps its colour whole beside a grey F0 of 0.5: glTF's line of that matte light.
  const float skin_off = Largest(MaterialSurfaceOf(MATERIAL_KIND_UNIT | MATERIAL_SKIN, decoded).base_colour, NvidiaSurface(2.f * diffuse, 0.5f, gloss).base_colour);
  test_results[at + 14u] = max(skin_off, half_metal ? max(Largest(coloured.base_colour, nvidia_coloured.base_colour), abs(coloured.metalness - nvidia_coloured.metalness)) : 0.f);
  test_results[at + 15u] = half_metal ? Largest(MaterialConvert(diffuse, 1.f - 0.5f * strength, 0.5f * specular, gloss_read).base_colour, nvidia_coloured.base_colour) : 0.f;
}

// 12 distances x 3 slopes: what a hit reads through the table, RTXPT's own read, the level asked for, the controls' reads. The
// texture's every mip holds its own number, so a read is its level.
struct LevelCell {
  float width;
  float3 ray;
  float3 face;
  float3 shaded;
  float3 corners[3];
  float2 uvs[3];
};
LevelCell MakeCell(uint index) {
  LevelCell cell;
  const float slope = float3(0.f, 60.f, 84.f)[index % 3u] * 0.0174532925f;
  const float distance_to_hit = 0.5f * exp2(1.3f * float(index / 3u));  // to 10 km: past the last mip
  cell.width = distance_to_hit * 0.0006f;
  cell.face = normalize(float3(0.3f, 0.9f, -0.2f));
  const float3 side = normalize(cross(cell.face, float3(0.f, 0.f, 1.f)));
  cell.ray = -(cos(slope) * cell.face + sin(slope) * side);
  cell.shaded = normalize(cell.face + 0.9f * side);
  const float3 other = cross(side, cell.face);
  cell.corners[0] = float3(3.f, 5.f, 7.f);
  cell.corners[1] = cell.corners[0] + 2.1f * side + 0.2f * other;
  cell.corners[2] = cell.corners[0] + 0.3f * side + 1.4f * other;
  cell.uvs[0] = float2(0.2f, 0.1f);
  cell.uvs[1] = float2(1.3f, 0.2f);
  cell.uvs[2] = float2(0.1f, 0.9f);
  return cell;
}
float Read(uint id, float unit_level) {
  float4 value = -1.f;
  ReadHitTexture(id, test_sampler, float2(0.37f, 0.61f), unit_level, value);
  return value.r;
}

[numthreads(36, 1, 1)]
void Level(uint3 id : SV_DispatchThreadID) {
  const LevelCell cell = MakeCell(id.x);
  const float3 edges[2] = {cell.corners[1] - cell.corners[0], cell.corners[2] - cell.corners[0]};
  const float2 uv_edges[2] = {cell.uvs[1] - cell.uvs[0], cell.uvs[2] - cell.uvs[0]};
  uint width;
  uint height;
  uint mips;
  test_texture.GetDimensions(0, width, height, mips);
  const float2 size = float2(width, height);

  // RTXPT's: its triangle's value, its cone, its sampler (PathTracerBridgeDonut.hlsli:68-91), a texture's own part as its
  // MaterialsBaker.cpp:515-516 packs it.
  const float3x3 identity = float3x3(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f);
  const RayCone cone = RayCone::make(cell.width, 0.f);
  const float lambda = cone.computeLOD(computeRayConeTriangleLODValue(cell.corners, cell.uvs, identity), cell.ray, cell.face, true) + test_bias;
  const float nvidia = ExplicitRayConesLodTextureSampler::make(lambda).sampleTexture(test_texture, test_sampler, float2(0.37f, 0.61f), uint(log2(size.x * size.y) + 0.5f), mips).r;

  const float bias = MaterialLevelBias(test_display, test_render);
  const float unit_level = MaterialUnitLevel(cell.width, cell.ray, cell.face, edges, uv_edges, bias);
  const float shaded = MaterialUnitLevel(cell.width, cell.ray, cell.shaded, edges, uv_edges, bias);
  const uint at = id.x * 9u;
  test_results[at] = nvidia;
  test_results[at + 1u] = Read(1u, MaterialLimitLevel(unit_level, size, mips));
  test_results[at + 2u] = lambda + 0.5f * log2(size.x * size.y);
  // CONTROLS: a row with the held texture's size and mips where the game's belong (row 2); no bias; the finest level; no limit;
  // no DLSS term; the shaded normal.
  const uint held = hit_texture_table[1].first_mip;
  test_results[at + 3u] = Read(2u, MaterialLimitLevel(unit_level, size / float(1u << held), mips - held));
  test_results[at + 4u] = Read(1u, MaterialLimitLevel(unit_level - bias, size, mips));
  test_results[at + 5u] = Read(1u, -100.f);
  test_results[at + 6u] = Read(1u, unit_level);
  test_results[at + 7u] = Read(1u, MaterialLimitLevel(unit_level - bias - 1.f, size, mips));
  test_results[at + 8u] = Read(1u, MaterialLimitLevel(shaded, size, mips));
}

// 12 distances x 3 slopes x 5 maps read at another UV than the material's first: UV x 1, 4, 10 and 50 (dirt, dissolve, rain) and
// the world's xz x 0.07 (snow). RTXPT's level of that UV, ours, and the CONTROL, one level for all maps.
[numthreads(36, 1, 1)]
void ScaledLevel(uint3 id : SV_DispatchThreadID) {
  static const float SCALES[5] = {1.f, 4.f, 10.f, 50.f, 0.07f};
  const float3x3 identity = float3x3(1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f);
  const LevelCell cell = MakeCell(id.x);
  const float3 edges[2] = {cell.corners[1] - cell.corners[0], cell.corners[2] - cell.corners[0]};
  const float2 uv_edges[2] = {cell.uvs[1] - cell.uvs[0], cell.uvs[2] - cell.uvs[0]};
  const float2 world_edges[2] = {edges[0].xz, edges[1].xz};
  const float first = MaterialUnitLevel(cell.width, cell.ray, cell.face, edges, uv_edges, 0.f);
  const float world = MaterialUnitLevel(cell.width, cell.ray, cell.face, edges, world_edges, 0.f);
  const RayCone cone = RayCone::make(cell.width, 0.f);
  for (uint k = 0u; k < 5u; ++k) {
    float2 uvs[3];
    for (uint i = 0u; i < 3u; ++i) uvs[i] = SCALES[k] * (k < 4u ? cell.uvs[i] : cell.corners[i].xz);
    const float nvidia = cone.computeLOD(computeRayConeTriangleLODValue(cell.corners, uvs, identity), cell.ray, cell.face, true);
    test_results[id.x * 10u + k] = MaterialScaledLevel(k < 4u ? first : world, SCALES[k]) - nvidia;
    test_results[id.x * 10u + 5u + k] = first - nvidia;
  }
}

// 5 kinds that divide a colour by its alpha, hit where both are one code: the largest of the colour (the plain quotient, the
// CONTROL, is 1); then 8 normal maps that are not on the card: how far off straight up.
[numthreads(13, 1, 1)]
void Guards(uint3 id : SV_DispatchThreadID) {
  static const uint FORMS[5] = {MATERIAL_KIND_RIGID | MATERIAL_DIVIDES, MATERIAL_KIND_LEAF, MATERIAL_KIND_GRASS, MATERIAL_KIND_BILLBOARD, MATERIAL_KIND_CAMPAIGN_PLANT};
  static const uint NORMALS[8] = {MATERIAL_MAP_NORMAL, MATERIAL_MAP_DECAL_NORMAL, MATERIAL_MAP_DECAL_NORMALS, MATERIAL_MAP_SNOW_NORMALS,
                                  MATERIAL_MAP_TREE_NORMALS, MATERIAL_MAP_WIND_0, MATERIAL_MAP_WIND_1, MATERIAL_MAP_MIDDLE_NORMAL};
  if (id.x >= 5u) {
    test_results[id.x] = Largest(MaterialMapNormal(MaterialMissing(NORMALS[id.x - 5u], true, 0.f)), float3(0.f, 0.f, 1.f));
    return;
  }
  const uint form = FORMS[id.x] | MATERIAL_CUTS;
  MaterialDraw draw = (MaterialDraw)0;
  for (uint i = 0u; i < 3u; ++i) draw.tints[i] = 1.f;
  draw.grass_middle = float4(100.f, 1.f, 0.f, 0.f);
  draw.grass_near = float3(100.f, 1.f, 0.f);
  draw.grass_far_scale = 100.f;
  draw.grass_alpha = float2(0.f, 1.f);
  MaterialPoint hit = (MaterialPoint)0;
  hit.uv.z = 1.f;
  hit.normal = float3(0.f, 1.f, 0.f);
  hit.across = float3(1.f, 0.f, 0.f);
  hit.along = float3(0.f, 0.f, 1.f);
  if (id.x == 0u) hit.instance[0].w = 1000.5f;  // its fade
  TestInputs inputs;
  test_texel = MATERIAL_CODE;
  test_finest = MATERIAL_CODE;
  const float3 colour = MaterialDecode(inputs, form, draw, (MaterialFrame)0, hit).colour;
  test_results[id.x] = any(isnan(colour)) ? 1e9f : max(colour.r, max(colour.g, colour.b));
}

// A mesh whose shader divides by its alpha and a leaf, solid where the finest level says it, hit at a level that is empty and black
// there. 2 numbers a hit: how far off the finest level's colour; the CONTROL's, the texel of the hit's level.
[numthreads(2, 1, 1)]
void CutOut(uint3 id : SV_DispatchThreadID) {
  test_finest = float4(0.2f, 0.4f, 0.6f, 1.f);
  MaterialDraw draw = (MaterialDraw)0;
  for (uint i = 0u; i < 3u; ++i) draw.tints[i] = 1.f;
  MaterialPoint hit = (MaterialPoint)0;
  hit.uv.z = 1.f;
  hit.normal = float3(0.f, 1.f, 0.f);
  hit.across = float3(1.f, 0.f, 0.f);
  hit.along = float3(0.f, 0.f, 1.f);
  hit.level = 3.f;
  if (id.x == 0u) hit.instance[0].w = 1000.5f;  // its fade
  TestInputs inputs;
  const uint form = MATERIAL_CUTS | MATERIAL_BLACK_HOLES | (id.x == 0u ? (MATERIAL_KIND_RIGID | MATERIAL_DIVIDES) : MATERIAL_KIND_LEAF);
  const float3 colour = MaterialDecode(inputs, form, draw, (MaterialFrame)0, hit).colour;
  test_results[id.x * 2u] = any(isnan(colour)) ? 1e9f : Largest(colour, test_finest.rgb);
  test_results[id.x * 2u + 1u] = Largest(test_texel.rgb, test_finest.rgb);
}

// Hit where the level is part hole: its texel is (.05, .1, .15, .25), black mixed in by the filter, the finest level's another colour.
// Rows 0 to 3, a BC1 map: a mesh that divides, a leaf, a branch, a campaign plant: the texel's colour over its alpha. Then what keeps the finest
// level: 4 a leaf whose map is not BC1, 5 a burning cloth, 6 a leaf half burnt, whose burnt map alone is under the cut-off there.
[numthreads(7, 1, 1)]
void PartHole(uint3 id : SV_DispatchThreadID) {
  static const uint FORMS[7] = {MATERIAL_KIND_RIGID | MATERIAL_DIVIDES | MATERIAL_BLACK_HOLES, MATERIAL_KIND_LEAF | MATERIAL_BLACK_HOLES,
                                MATERIAL_KIND_BRANCH | MATERIAL_BLACK_HOLES, MATERIAL_KIND_CAMPAIGN_PLANT | MATERIAL_BLACK_HOLES,
                                MATERIAL_KIND_LEAF, MATERIAL_KIND_UNIT | MATERIAL_WIND | MATERIAL_BLACK_HOLES, MATERIAL_KIND_LEAF | MATERIAL_BLACK_HOLES};
  test_texel = float4(0.05f, 0.1f, 0.15f, 0.25f);
  test_finest = float4(0.6f, 0.3f, 0.1f, 1.f);
  TestInputs inputs;
  const float4 got = MaterialColour(inputs, FORMS[id.x] | MATERIAL_CUTS, id.x == 6u ? MATERIAL_MAP_BURNT : MATERIAL_MAP_DIFFUSE, 0.f, 3.f);
  const float4 want = (id.x < 4u) ? float4(0.2f, 0.4f, 0.6f, 1.f) : test_finest;
  test_results[id.x] = any(isnan(got)) ? 1e9f : max(Largest(got.rgb, want.rgb), abs(got.a - want.a));
}

// How thick a leaf is: the alpha at its own level, .6, whether the hit's level is under the cut-off (even rows, .25) or over it (.75). Five
// plants, then a branch, which is none (1). 2 numbers a row: how far off; the CONTROL's, the alpha of the hit's colour.
[numthreads(12, 1, 1)]
void LeafAlpha(uint3 id : SV_DispatchThreadID) {
  static const uint KINDS[6] = {MATERIAL_KIND_LEAF, MATERIAL_KIND_GRASS, MATERIAL_KIND_BILLBOARD, MATERIAL_KIND_CAMPAIGN_PLANT, MATERIAL_KIND_CAMPAIGN_TREE,
                                MATERIAL_KIND_BRANCH};
  const uint form = KINDS[id.x >> 1u] | MATERIAL_CUTS | MATERIAL_BLACK_HOLES;
  test_texel = float4(0.05f, 0.1f, 0.15f, (id.x & 1u) == 0u ? 0.25f : 0.75f);
  test_finest = float4(0.2f, 0.4f, 0.6f, 1.f);
  test_leaf = float4(0.1f, 0.2f, 0.3f, 0.6f);
  MaterialPoint hit = (MaterialPoint)0;
  hit.normal = float3(0.f, 1.f, 0.f);
  hit.across = float3(1.f, 0.f, 0.f);
  hit.along = float3(0.f, 0.f, 1.f);
  hit.level = 3.f;
  hit.leaf_level = LEAF_LEVEL;
  TestInputs inputs;
  const float want = id.x < 10u ? test_leaf.a : 1.f;
  test_results[id.x * 2u] = abs(MaterialDecode(inputs, form, (MaterialDraw)0, (MaterialFrame)0, hit).opacity - want);
  test_results[id.x * 2u + 1u] = abs(MaterialColour(inputs, form, MATERIAL_MAP_DIFFUSE, 0.f, hit.level).a - want);
}

float3 Hemisphere(inout uint state) {
  float3 direction = Sphere(state);
  direction.z = max(abs(direction.z), 0.001f);
  return normalize(direction);
}

SpecularReflectionMicrofacet NvidiaShine(float alpha, float3 f0) {
  SpecularReflectionMicrofacet lobe;
  lobe.albedo = f0;
  lobe.alpha = alpha;
  lobe.activeLobes = 0xFFu;
  return lobe;
}

// 4 numbers a pair: the value's and the chance's difference (of the value where it is over 1), the direction's from the same
// random numbers, 1 where both give light.
[numthreads(64, 1, 1)]
void Shine(uint3 id : SV_DispatchThreadID) {
  uint state = Start(id.x);
  const float3 view = Hemisphere(state);
  const float roughness = lerp(0.05f, 1.f, Random(state));
  const float alpha = max(roughness * roughness, kMinGGXAlpha);
  // From F0 0.02 up, where the far end is RTXPT's 1; one pair in 64 with F0 0, which sends nothing (MaterialShineFresnel).
  const bool dull = (id.x & 63u) == 63u;
  const float3 f0 = dull ? 0.f : lerp(0.02f, 1.f, Random3(state));
  // Half of the pairs near the mirrored direction, where a smooth surface's light is.
  float3 light = Hemisphere(state);
  if ((id.x & 1u) != 0u) light = normalize(float3(-view.xy, view.z) + 0.6f * alpha * Sphere(state));
  light.z = max(abs(light.z), 0.001f);
  light = normalize(light);
  SpecularReflectionMicrofacet lobe = NvidiaShine(alpha, f0);
  const float3 value = dull ? 0.f : lobe.eval(view, light);
  const float chance = lobe.evalPdf(view, light);
  const uint at = id.x * 4u;
  test_results[at] = Largest(MaterialShine(view, light, alpha, f0), value) / max(max(value.r, max(value.g, value.b)), 1.f);
  test_results[at + 1u] = abs(MaterialShineDensity(view, light, alpha) - chance) / max(chance, 1.f);
  const float2 random = float2(Random(state), Random(state));
  float3 nvidia_light;
  float nvidia_chance;
  float3 weight;
  uint picked;
  float picked_chance;
  const bool drawn = lobe.sample(view, nvidia_light, nvidia_chance, weight, picked, picked_chance, float3(random, 0.f));
  const float3 our_light = MaterialShineDirection(view, alpha, random);
  test_results[at + 2u] = drawn ? Largest(our_light, nvidia_light) : 0.f;
  test_results[at + 3u] = (min(chance, max(value.r, max(value.g, value.b))) > 0.f && drawn) ? 1.f : 0.f;
}

// A white furnace: 64 views x 3 roughnesses, each 256 threads of 4,096 directions; 4 means a thread: ours, RTXPT's, then the
// controls: without the factor for the second bounce, and with the unbounded sampler's chance.
[numthreads(64, 1, 1)]
void Furnace(uint3 id : SV_DispatchThreadID) {
  const uint cell = id.x / 256u;
  const float cosine = (float(cell % 64u) + 0.5f) / 64.f;
  const float roughness = float3(0.5f, 0.75f, 1.f)[cell / 64u];
  const float alpha = roughness * roughness;
  const float3 view = float3(sqrt(1.f - cosine * cosine), 0.f, cosine);
  uint state = Start(id.x);
  SpecularReflectionMicrofacet lobe = NvidiaShine(alpha, 1.f);
  float4 sum = 0.f;
  for (uint i = 0u; i < 4096u; ++i) {
    const float2 random = float2(Random(state), Random(state));
    const float3 light = MaterialShineDirection(view, alpha, random);
    const float value = MaterialShine(view, light, alpha, 1.f).r;
    if (value > 0.f) {
      sum.x += value / MaterialShineDensity(view, light, alpha);
      sum.z += value / MaterialShineBounces(alpha, view.z, 1.f).r / MaterialShineDensity(view, light, alpha);
      sum.w += value / evalPdfGGX_VNDF(alpha, view, normalize(view + light));
    }
    float3 nvidia_light;
    float nvidia_chance;
    float3 weight;
    uint picked;
    float picked_chance;
    if (lobe.sample(view, nvidia_light, nvidia_chance, weight, picked, picked_chance, float3(random, 0.f))) sum.y += weight.r;
  }
  for (uint k = 0u; k < 4u; ++k) test_results[id.x * 4u + k] = sum[k] / 4096.f;
}

// Meshes whose normals lie on either side of their triangles (cards, copies captured mirrored). 2 numbers a hit: the shading
// normal's distance from RTXPT's, which turns each corner's to the triangle's side first (DonutGeometryHelpers.hlsli:67-70,
// :207-212); the CONTROL's, the side by the winding alone.
struct MeshHit {
  float3 face;
  float3 mesh;    // the corners' normals between them
  float3 turned;  // the same, each on the triangle's side
  float3 ray;
};
MeshHit MakeMeshHit(uint index) {
  uint state = Start(index);
  MeshHit hit;
  const float3 a = 4.f * Sphere(state);
  const float3 b = 4.f * Sphere(state);
  hit.face = normalize(cross(a, b));
  const float own = (index & 1u) != 0u ? 1.f : -1.f;
  float3 weights = Random3(state) + 0.01f;
  weights /= weights.x + weights.y + weights.z;
  hit.mesh = 0.f;
  hit.turned = 0.f;
  for (uint i = 0u; i < 3u; ++i) {
    const float bend = 0.5f * Random(state);
    const float3 corner = normalize(own * hit.face + bend * Sphere(state));
    hit.mesh += weights[i] * corner;
    hit.turned += weights[i] * (dot(corner, hit.face) >= 0.f ? corner : -corner);
  }
  hit.ray = Sphere(state);
  return hit;
}

[numthreads(64, 1, 1)]
void MeshNormals(uint3 id : SV_DispatchThreadID) {
  const MeshHit hit = MakeMeshHit(id.x);
  ShadingData nvidia = ShadingData::make();
  nvidia.V = -hit.ray;
  nvidia.N = dot(-hit.ray, hit.face) >= 0.f ? normalize(hit.turned) : -normalize(hit.turned);
  nvidia.AdjustShadingNormalAndComputeTangentSpace(true, true);
  test_results[id.x * 2u] = Largest(MaterialTurnNormals(hit.face, hit.mesh, normalize(hit.mesh), hit.ray).shading, nvidia.N);
  test_results[id.x * 2u + 1u] = Largest(MaterialTurnNormals(hit.face, hit.face, normalize(hit.mesh), hit.ray).shading, nvidia.N);
}

// 6 numbers a hit: the face normal looks at the ray (0: it does), the shading normal's distance from RTXPT's, the starts of a
// reflected and of a transmitted ray on the wrong side, the control's (a start along the shading normal), RTXPT's face normal.
[numthreads(64, 1, 1)]
void Normals(uint3 id : SV_DispatchThreadID) {
  uint state = Start(id.x);
  const float3 a = 4.f * Sphere(state);
  const float3 b = 4.f * Sphere(state);
  const float3 flat_normal = normalize(cross(a, b));
  const float3 shading = normalize(flat_normal + 1.4f * Random(state) * Sphere(state));
  const float3 ray = Sphere(state);
  const float3 place = 60.f * Sphere(state);

  ShadingData nvidia = ShadingData::make();
  const bool front = dot(-ray, flat_normal) >= 0.f;
  nvidia.posW = place;
  nvidia.V = -ray;
  nvidia.frontFacing = front;
  nvidia.faceNCorrected = front ? flat_normal : -flat_normal;
  nvidia.N = front ? shading : -shading;
  nvidia.AdjustShadingNormalAndComputeTangentSpace(true, true);

  const MaterialNormals ours = MaterialTurnNormals(flat_normal, flat_normal, shading, ray);
  // RTXPT's own start, 100 of its small steps out so that a float shows the side.
  const float scale = 100.f * max(abs(place.x), max(abs(place.y), abs(place.z)));
  const float3 to_side = -ray;
  const float ray_side = sign(dot(flat_normal, to_side));
  const float3 reflected = ComputeRayOrigin(place, ours.face, scale) - place;
  const float3 transmitted = ComputeRayOrigin(place, -ours.face, scale) - place;
  const float3 along_shading = ComputeRayOrigin(place, ours.shading, scale) - place;
  const uint at = id.x * 6u;
  test_results[at] = dot(ours.face, ray) <= 0.f ? 0.f : 1.f;
  test_results[at + 1u] = Largest(ours.shading, nvidia.N);
  test_results[at + 2u] = ray_side * dot(reflected, flat_normal) > 0.f ? 0.f : 1.f;
  test_results[at + 3u] = ray_side * dot(transmitted, flat_normal) < 0.f ? 0.f : 1.f;
  test_results[at + 4u] = ray_side * dot(along_shading, flat_normal) > 0.f ? 0.f : 1.f;
  test_results[at + 5u] = Largest(ours.face, nvidia.faceNCorrected);
}
