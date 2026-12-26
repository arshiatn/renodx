/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's roughnesses of a gloss, by the shaders' own functions. RR_SPECULAR_FILE: rr_specular.hlsli or a faulty copy, first,
// so its include guard keeps the shipped one out; SSR_NVIDIA_FILE the same.
#include RR_SPECULAR_FILE
#include SSR_NVIDIA_FILE

#include "../../src/games/twattila/rt_material_forms.h"

struct TestInputs {
  float4 Sample(uint map, float3 place, float unit_level) { return 0.f; }
  float4 BlendScale(uint index) { return 0.f; }
  float4 BlendConstant(uint index) { return 0.f; }
  float ShroudSight(float2 uv) { return 1.f; }
};
#define MATERIAL_INPUTS TestInputs
#include "../../src/games/twattila/dlaa_helper/rt_material.hlsli"

StructuredBuffer<float> test_glosses : register(t0);
RWStructuredBuffer<float> test_results : register(u0);  // tests.cpp Row

[numthreads(1, 1, 1)]
void main(uint id : SV_DispatchThreadID) {
  const float gloss = test_glosses[id];
  MaterialDecoded decoded = (MaterialDecoded)0;
  decoded.colour = 0.3f;
  decoded.specular = 0.5f;
  decoded.reflectance = 0.6f;
  decoded.gloss = gloss;
  test_results[id * 12u] = GlossRoughness(gloss);
  test_results[id * 12u + 1u] = SsrNvidiaRoughness(gloss, 0.f);
  test_results[id * 12u + 2u] = SsrNvidiaRoughness(gloss, 4.f / 255.f);
  test_results[id * 12u + 3u] = MaterialSurfaceOf(MATERIAL_KIND_RIGID, decoded).roughness;
  test_results[id * 12u + 4u] = MaterialSurfaceOf(MATERIAL_KIND_UNIT | MATERIAL_SKIN, decoded).roughness;
  decoded.gloss = 0.3f;  // what MaterialDecode gives both
  test_results[id * 12u + 5u] = MaterialSurfaceOf(MATERIAL_KIND_FLOOR, decoded).roughness;
  test_results[id * 12u + 6u] = MaterialSurfaceOf(MATERIAL_KIND_GRASS, decoded).roughness;
  test_results[id * 12u + 7u] = 0.f;
  // The same numbers taken for roughnesses.
  test_results[id * 12u + 8u] = ReflectAlphaOf(gloss, true);
  test_results[id * 12u + 9u] = ReflectAlphaOf(gloss, false);
  test_results[id * 12u + 10u] = ReflectsAsMirror(gloss, true) ? 1.f : 0.f;
  test_results[id * 12u + 11u] = ReflectsAsMirror(gloss, false) ? 1.f : 0.f;
}
