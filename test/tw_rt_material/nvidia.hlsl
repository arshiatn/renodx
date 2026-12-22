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

struct NoInputs {
  float4 Sample(uint map, float3 place) { return 0.f; }
  float4 BlendScale(uint index) { return 0.f; }
  float4 BlendConstant(uint index) { return 0.f; }
};
#define MATERIAL_INPUTS NoInputs
#include "../../src/games/twattila/dlaa_helper/rt_material.hlsli"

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

// RTXPT's material of a specular-gloss one: Donut's conversion, then what its path tracer makes of it
// (PathTracerSurfaceBridgeDonut.hlsli:447-456, its default index of refraction 1.5).
MaterialSurface NvidiaSurface(float3 diffuse, float3 specular, float gloss) {
  MaterialSurface surface;
  float3 base;
  float metalness;
  ConvertSpecularGlossToMetalRough(diffuse, specular, base, metalness);
  surface.base_colour = base;
  surface.metalness = metalness;
  surface.diffuse = lerp(base, 0.f, metalness);
  const float f = (1.5f - 1.f) / (1.5f + 1.f);
  surface.f0 = lerp((f * f).xxx, base, metalness);
  surface.roughness = 1.f - gloss;
  return surface;
}

// 10 numbers a material: how far each part is off, whether the hybrid's colour has Donut's own bits, the two controls.
[numthreads(64, 1, 1)]
void Convert(uint3 id : SV_DispatchThreadID) {
  uint state = Start(id.x);
  const float3 diffuse = Random3(state) * ((id.x & 1u) != 0u ? 1.f : 0.3f);
  const float3 specular = Random3(state) * ((id.x & 6u) == 0u ? 0.06f : (id.x & 6u) == 2u ? 0.3f : 1.f);
  const float gloss = Random(state);
  const MaterialSurface nvidia = NvidiaSurface(diffuse, specular, gloss);
  const MaterialSurface ours = MaterialConvert(diffuse, specular, gloss);
  const uint at = id.x * 10u;
  test_results[at] = Largest(ours.base_colour, nvidia.base_colour);
  test_results[at + 1u] = abs(ours.metalness - nvidia.metalness);
  test_results[at + 2u] = Largest(ours.diffuse, nvidia.diffuse);
  test_results[at + 3u] = Largest(ours.f0, nvidia.f0);
  test_results[at + 4u] = abs(ours.roughness - nvidia.roughness);
  MaterialDecoded decoded = (MaterialDecoded)0;
  decoded.colour = diffuse;
  decoded.specular = specular;
  decoded.reflectance = 1.f;
  decoded.gloss = gloss;
  test_results[at + 5u] = all(asuint(MaterialSurfaceOf(MATERIAL_KIND_RIGID, decoded).base_colour) == asuint(nvidia.base_colour)) ? 0.f : 1.f;
  // CONTROLS: the energy taken off once more; no floor of 0.04 under the metalness.
  test_results[at + 6u] = Largest(ours.diffuse * (1.f - max(ours.f0.r, max(ours.f0.g, ours.f0.b))), nvidia.diffuse);
  const float strength = 1.f - max(specular.r, max(specular.g, specular.b));
  const float bright = GetPerceivedBrightness(specular);
  const float loose_metalness = saturate(bright / max(bright + GetPerceivedBrightness(diffuse) * strength, 1e-6f));
  test_results[at + 7u] = Largest(lerp(0.f, nvidia.base_colour, loose_metalness), nvidia.f0);
  // The gilded wall: what the hybrid would lose with the unified's diffuse.
  const MaterialSurface gilded = MaterialConvert(0.1f, 0.6f, 0.5f);
  const MaterialSurface nvidia_gilded = NvidiaSurface(0.1f, 0.6f, 0.5f);
  test_results[at + 8u] = Largest(gilded.base_colour, nvidia_gilded.base_colour);
  test_results[at + 9u] = Largest(gilded.diffuse, nvidia_gilded.base_colour) / nvidia_gilded.base_colour.r;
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
  const float3 f0 = Random3(state);
  // Half of the pairs near the mirrored direction, where a smooth surface's light is.
  float3 light = Hemisphere(state);
  if ((id.x & 1u) != 0u) light = normalize(float3(-view.xy, view.z) + 0.6f * alpha * Sphere(state));
  light.z = max(abs(light.z), 0.001f);
  light = normalize(light);
  SpecularReflectionMicrofacet lobe = NvidiaShine(alpha, f0);
  const float3 value = lobe.eval(view, light);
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

  const MaterialNormals ours = MaterialTurnNormals(flat_normal, shading, ray);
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
