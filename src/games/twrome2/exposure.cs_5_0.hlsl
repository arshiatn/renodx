/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The exposure an upscaler gets with the lit scene (DLSS's preset K, XeSS), as Attila's (twattila/exposure.cs_5_0.hlsl, with
// NVIDIA's and Intel's words for it): 1 / (white - black), the scale tone_mapper.hlsli ToneMapperHdr multiplies that scene by.
// Rome II keeps its points as {log10 black, black, log10 white, white}: t0 (60373D72's 1x1 texture), or unbound the constant tone
// mappers' own constants (b0).
Texture2D<float4> t_points : register(t0);
RWTexture2D<float> t_rw_exposure : register(u0);

cbuffer constant_tone_mapping : register(b0)
{
  float4 g_constant_points;
}

[numthreads(1, 1, 1)]
void main()
{
  uint2 size;  // 0: no texture bound
  t_points.GetDimensions(size.x, size.y);
  const float2 points = ((size.x != 0u) ? t_points.Load(int3(0, 0, 0)) : g_constant_points).yw;
  t_rw_exposure[uint2(0, 0)] = 1.f / max(points.y - points.x, 1e-6f);  // the tone mapper's own floor
}
