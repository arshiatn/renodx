/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli): what the three passes of their denoiser (ffx_dnsr\) read alike.
#ifndef SRC_GAMES_TWATTILA_SSR_AMD_DENOISE_HLSLI_
#define SRC_GAMES_TWATTILA_SSR_AMD_DENOISE_HLSLI_

#include "./ssr_amd.hlsli"

Texture2D<float> t_roughness : register(t0);
Texture2D<uint> t_tiles : register(t1);  // ssr_amd_classify.cs
SamplerState s_linear : register(s0);

float FFX_DNSR_Reflections_LoadRoughness(int2 pixel) { return t_roughness.Load(int3(pixel, 0)); }
float3 DecodeNormal(float3 encoded) { return normalize(2.f * encoded - 1.f); }

#endif  // SRC_GAMES_TWATTILA_SSR_AMD_DENOISE_HLSLI_
