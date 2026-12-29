/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the walls of tw_rr_forget and tw_rr_shine_factor share: the inputs' planes (tw_rr_library.hpp Plane), a pixel's place on the wall,
// its random numbers, its depth. Lengths on the wall are output pixels (3840 x 2160), whatever the render size.
#ifndef TEST_TW_RR_WALL_HLSLI_
#define TEST_TW_RR_WALL_HLSLI_

RWTexture2D<float4> color : register(u0);
RWTexture2D<float> depth : register(u1);
RWTexture2D<float2> motion : register(u2);
RWTexture2D<float3> diffuse_albedo : register(u3);
RWTexture2D<float3> specular_albedo : register(u4);
RWTexture2D<float4> normals : register(u5);
RWTexture2D<unorm float> roughness : register(u6);
RWTexture2D<float> extra : register(u7);

static const float PI = 3.14159265f;
static const float OUTPUT_WIDTH = 3840.f;
static const float2 CELL = float2(960.f, 1080.f);  // 4 x 2 cells, a square in the middle of each
static const float HALF_SQUARE = 192.f;

// Where the pixel's one sample lies: `jitter` moves the picture (x right, y down), so what the pixel's middle shows stood that much before it.
float2 WallPlace(uint2 pixel, uint width, float2 jitter) { return (pixel + 0.5f - jitter) * (OUTPUT_WIDTH / width); }

// The square round `place`, 1 to 8 by rows (0: the wall beside them), and the place from its middle.
uint SquareAt(float2 place, out float2 inside) {
  const float2 cell = floor(place / CELL);
  inside = place - (cell + 0.5f) * CELL;
  if (any(abs(inside) >= HALF_SQUARE) || any(cell < 0.f) || cell.x > 3.f || cell.y > 1.f) return 0u;
  return uint(cell.y) * 4u + uint(cell.x) + 1u;
}

// PCG3D [Jarzynski and Olano 2020, Hash Functions for GPU Rendering]: three numbers in [0, 1) of a pixel, a frame and a seed.
float3 Random(uint2 pixel, uint frame, uint seed, uint draw) {
  uint3 v = uint3(pixel.x | (pixel.y << 16), frame, (seed << 8) | draw) * 1664525u + 1013904223u;
  v.x += v.y * v.z;
  v.y += v.z * v.x;
  v.z += v.x * v.y;
  v ^= v >> 16;
  v.x += v.y * v.z;
  v.y += v.z * v.x;
  v.z += v.x * v.y;
  return (v >> 8) / 16777216.f;
}

// The light of one ray: an exponential draw of mean 1, cut at 8 (mean 1 - exp(-8)).
float OneRay(float random) { return min(-log(1.f - random), 8.f); }

// D3D's depth of a flat thing `distance` metres before the camera, near 0.1, far 10000 (tw_rr_library.hpp).
float HardwareDepth(float distance) { return (10000.f / (10000.f - 0.1f)) * (1.f - 0.1f / distance); }

#endif  // TEST_TW_RR_WALL_HLSLI_
