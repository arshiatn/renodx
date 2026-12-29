/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Light Bounce's first direction by NVIDIA's even numbers under Ray Reconstruction (R-2569) [NV: RTXPT 303b408, 1.9.0,
// Rtxpt\Shaders\PathTracer\Utils\SampleGenerators.hlsli and what it includes, compiled unmodified from a local copy (NVIDIA RTX SDKs
// License; not part of this file)]. This software contains source code provided by NVIDIA Corporation.
// Before it: `frame` and CosineDirection (rt_scene.hlsli). Build: -I <RTXPT>\Rtxpt\Shaders.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRST_RAY_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRST_RAY_HLSLI_

#include "PathTracer/Utils/SampleGenerators.hlsli"
#include "PathTracer/Utils/Math/MathHelpers.hlsli"
#pragma pack_matrix(column_major)  // the includer's own matrices, as rt_neeat.hlsli

// The two numbers of a pixel's first ray: Sobol numbers, scrambled for each pixel, over the frames [NV: PathTracerHandleHit.hlsli:186-194,
// StatelessSampleGenerators.hlsli:38-48, :153-181; the frame Sample.cpp:2185, :2258]. Vertex 1: the surface the screen shows.
float2 FirstRayNumbers(uint2 pixel) {
#if defined(NOISE_SEED_TERM)
  const uint index = (frame + noise_seed) & 8191u;
#else
  const uint index = frame & 8191u;
#endif
  return SampleSequenceGenerator::Generate(2u, SampleGeneratorVertexBase::make(pixel, 1u, index), SampleGeneratorEffectSeed::ScatterBSDF).xy;
}

// Their direction around `normal`, cosine-weighted, by RTXPT's map [NV: MathHelpers.hlsli:305-334, BxDF.hlsli:78]: CosineDirection's
// gives other directions for the same numbers.
float3 FirstRayDirection(float3 normal, float2 numbers) {
  float chance;
  const float3 local = sample_cosine_hemisphere_concentric(numbers, chance);
  const float3 tangent = CosineDirection(normal, 1.f, 0.f);  // flat on the surface: the frame's first axis
  return normalize(tangent * local.x + cross(normal, tangent) * local.y + normal * local.z);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRST_RAY_HLSLI_
