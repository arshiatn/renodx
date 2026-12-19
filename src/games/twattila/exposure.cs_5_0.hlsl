/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The exposure an upscaler gets with the lit scene (anti_aliasing.hpp: DLSS's preset K, XeSS): the scale the game's tone
// mapper multiplies that scene by, 1 / (white - black) of its black and white points (tone_mapper.hlsli ToneMapperHdr), in
// a 1x1 texture [NV: DLSS Programming Guide 310.9.16 3.9 "ExposureTexture", 3.10 the preferred method; XeSS-SR developer
// guide, the exposure scale texture]. [OURS: without the black point: NVIDIA's parameter is a multiplier alone.]
// The points: t0 (a 1x1 texture, xy), or unbound the constant tone mapper's own constants (b0).
Texture2D<float4> t_points : register(t0);
RWTexture2D<float> t_rw_exposure : register(u0);

cbuffer constant_tone_mapping : register(b0)
{
  float2 g_constant_points;  // black, white
}

[numthreads(1, 1, 1)]
void main()
{
  uint2 size;  // 0: no texture bound
  t_points.GetDimensions(size.x, size.y);
  const float2 points = (size.x != 0u) ? t_points.Load(int3(0, 0, 0)).xy : g_constant_points;
  t_rw_exposure[uint2(0, 0)] = 1.f / max(points.y - points.x, 1e-6f);  // the tone mapper's own floor
}
