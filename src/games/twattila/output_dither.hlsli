#ifndef SRC_TWATTILA_OUTPUT_DITHER_HLSLI_
#define SRC_TWATTILA_OUTPUT_DITHER_HLSLI_

// NVIDIA's static dither, vk_forest_ray_tracing (shaders/postprocess/compositing.comp.glsl:453-478), in HLSL, its noise apart from
// its ramp. Copyright (c) 2024-2026 NVIDIA CORPORATION & AFFILIATES. SPDX-License-Identifier: Apache-2.0. The pattern stands still
// on the screen, as NVIDIA's: a moving one crawls, and DLSS and frame generation would see changes where nothing moved.
uint DitherHash(uint3 value) {
  uint hash = value.x * 0x9E3779B9u ^ value.y * 0x85EBCA6Bu ^ value.z * 0xC2B2AE35u;
  hash ^= hash >> 15;
  hash *= 0x2545F491u;
  hash ^= hash >> 13;
  hash *= 0x9E3779B1u;
  hash ^= hash >> 16;
  return hash;
}

float3 DitherNoise3(uint2 pixel, uint noise_set) {
  return float3(DitherHash(uint3(pixel, noise_set * 3u)), DitherHash(uint3(pixel, noise_set * 3u + 1u)),
                DitherHash(uint3(pixel, noise_set * 3u + 2u)))
         * (1.f / 4294967296.f);
}

// Triangular noise in -1 to 1 for each colour, in units of one step of what it is added in front of.
float3 DitherTriangle(uint2 pixel) {
  return DitherNoise3(pixel, 0u) - DitherNoise3(pixel, 1u);
}

// The same in units of one 8-bit code of `display_color` (encoded as the display takes it), faded out within one code of 0 and 1:
// black and white stay exact.
float3 OutputDither(uint2 pixel, float3 display_color) {
  return DitherTriangle(pixel) * saturate(min(display_color, 1.f - display_color) * 255.f);
}

// NVIDIA's dither in front of a store into an 8-bit picture, nvpro_core2 (nvshaders/tonemap_functions.h.slang:430-456, ae972e7; on by
// default there), in HLSL, changed by us: the store's own rounding is done here too, for a chain with more bits than its display (two
// roundings in a row would move the mean) [as libplacebo's dithering.c, floor(scale * color + bias) / scale]. Copyright (c) 2022-2026
// NVIDIA CORPORATION. SPDX-License-Identifier: Apache-2.0.
// `signal`: 0 to 1, encoded as the display takes it. One noise for the three colours, the same in every frame.
float3 DitheredStore8Bit(uint2 pixel, float3 signal) {
  float noise = frac(dot(float2(pixel), float2(0.245122331f, 0.430159704f)));  // the R2 sequence
  noise = 0.5f - (2.f * abs(noise - 0.5f));                                    // uniform in -0.5 to 0.5
  const float triangular = sign(noise) * (1.f - sqrt(1.f - (2.f * abs(noise))));
  const bool3 beside_an_end = (signal < 0.5f / 255.f) || (signal > 1.f - (0.5f / 255.f));
  // The very middle of two codes, where Direct3D's store may go either way, goes to the nearer end: black stays black, white white
  // [Direct3D 11.3, FLOAT -> UNORM: 0.6 of a step is allowed; libplacebo keeps black by a clamp].
  const float3 half_code = (signal < 0.5f) ? 0.4995f : 0.5f;
  signal += (beside_an_end ? noise : triangular) / 255.f;
  return floor((saturate(signal) * 255.f) + half_code) / 255.f;
}

#endif  // SRC_TWATTILA_OUTPUT_DITHER_HLSLI_
