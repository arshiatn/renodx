/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reflection pass's light buffer as R16G16B16A16F (Warhammer III's march 3AC630DF reads it so, Pharaoh's backward_ssr
// 9A55B7F2 too) into the helper's light for the rays' hits (R11G11B10F), over the traced render size alone (rt_core.hpp
// Reflections' `light_buffer`, Host::light_copy).
Texture2D<float4> light : register(t0);
RWTexture2D<float3> copy : register(u0);
cbuffer constants : register(b0) {
  uint2 traced_size;
};

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  if (any(id.xy >= traced_size)) return;
  const float3 value = max(light[id.xy].rgb, 0.f);
  // src: D3D11.3 functional spec (DirectX-Specs ba0b51c d3d/archive/D3D11_3_FunctionalSpec.htm:617, 3.2.2) a store into a
  // smaller float format rounds toward zero, and an over-range value stores the largest finite one; :553 (3.1.6)
  // R11G11B10's 6 / 6 / 5 fraction bits, 2^-14 its smallest normal. The plain store biased reflections -0.5 % (R -0.33 /
  // G -0.50 / B -1.21 %, watera3_1210 a4 STORAGE ROW, R-1808).
  // src: dlaa_helper/rt_di_shade.hlsl DiStore rounds its R11G11B10 store to nearest the same way (the format's ULP at the
  // value's binade). ours: ties to even (round_ne), not up: this copy's input is a half, on a tie for 1 in 16 R / G and
  // 1 in 32 B values; the binade and its reciprocal from the exponent bits (exact powers of two), so the value lands on
  // the format's grid here and the store keeps it exactly. Over-range values (inf too) stay as the store treats them.
  const float3 step = asfloat(asuint(max(value, exp2(-14.f))) & 0x7F800000u) * exp2(-float3(6.f, 6.f, 5.f));
  copy[id.xy] = (value < 65536.f) ? round(value * asfloat(0x7F000000u - asuint(step))) * step : value;
}
