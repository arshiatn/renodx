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

#endif  // SRC_TWATTILA_OUTPUT_DITHER_HLSLI_
