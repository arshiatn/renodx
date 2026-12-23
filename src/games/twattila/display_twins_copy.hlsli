/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// display_twins.hpp's copies: a box of the source over a box of the target (the viewport), each pixel its nearest texel
// (DLSS Programming Guide 310.9.16, "nearest upsampling of gbuffer data for post processing shaders that require it") or
// linear; the same size: texel for texel. Included with DISPLAY_TWINS_DEPTH for the depth a draw tests against.
Texture2D<float4> t_source : register(t0);
SamplerState s_linear : register(s0);
cbuffer copy_settings : register(b0) {
  float2 g_source_origin;  // c0
  float2 g_source_size;
  float2 g_target_origin;  // c1
  float2 g_target_size;
  uint g_linear;           // c2
  uint g_finite;           // values that are not finite become 0
}

float4 Source(float2 position) {
  const float2 at = g_source_origin + (position - g_target_origin) * (g_source_size / g_target_size);
  float4 value;
  if (g_linear != 0) {
    float2 size;
    t_source.GetDimensions(size.x, size.y);
    value = t_source.SampleLevel(s_linear, at / size, 0.f);
  } else {
    // As near to two texels (every third pixel at 2/3): the later one, whichever way the division rounds. 1/512 is half of
    // the step a sampler's texel positions have in D3D11 (8 bits below the texel).
    value = t_source.Load(int3(at + (1.f / 512.f), 0));
  }
  // The exponent's bits: isfinite may be left out by the compiler.
  if (g_finite != 0 && any((asuint(value.rgb) & 0x7F800000u) == 0x7F800000u)) value.rgb = 0.f;
  return value;
}

#ifdef DISPLAY_TWINS_DEPTH
float main(float4 position : SV_Position0) : SV_Depth { return Source(position.xy).x; }
#else
float4 main(float4 position : SV_Position0) : SV_Target0 { return Source(position.xy); }
#endif
