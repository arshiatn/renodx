/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's probe: the helper's NearestHalf and StoredHalf (dlaa_helper/rt_scene.hlsli), four values a texel: their bits,
// the half f32tof16 packs from them, and a typed R16G16B16A16_FLOAT store.
#include "../../src/games/twattila/dlaa_helper/rt_scene.hlsli"

struct Result {
  uint4 nearest;  // NearestHalf's float
  uint4 packed;   // f32tof16 of it
};
StructuredBuffer<uint4> values : register(t0, space9);
RWStructuredBuffer<Result> results : register(u0, space9);
RWTexture2D<float4> stored : register(u1, space9);

#if defined(FAULT_ONE_HIGH)
// Planted: every result one half too high.
#define NEAREST(value) asfloat(asuint(NearestHalf(value)) + 0x2000u)
#define STORED(value) NEAREST(value)
#elif defined(FAULT_TIES_LOW)
// Planted: the function before R-2408's step W0a, a tie keeps the truncated half.
float TiesLow(float value) {
  const uint truncated = f32tof16(value);
  if ((truncated & 0x7FFFu) >= 0x7BFFu) return f16tof32(truncated);
  const float magnitude = abs(value);
  const bool above = magnitude - abs(f16tof32(truncated)) > abs(f16tof32(truncated + 1u)) - magnitude;
  return f16tof32(above ? truncated + 1u : truncated);
}
#define NEAREST(value) float4(TiesLow(value.x), TiesLow(value.y), TiesLow(value.z), TiesLow(value.w))
#define STORED(value) NEAREST(value)
#else
#define NEAREST(value) NearestHalf(value)
#define STORED(value) StoredHalf(value)
#endif

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint width, height;
  stored.GetDimensions(width, height);
  if (id.x >= width || id.y >= height) return;
  const uint index = id.y * width + id.x;
  const float4 value = asfloat(values[index]);
  results[index].nearest = asuint(NEAREST(value));
  results[index].packed = f32tof16(NEAREST(value));
  stored[id.xy] = STORED(value);
}
