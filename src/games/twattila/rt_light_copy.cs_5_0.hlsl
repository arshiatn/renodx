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
  // src: D3D11.3 3.2.2 (D3D11_3_FunctionalSpec.htm:617) the store rounds toward zero and saturates over-range values to
  // the largest finite one; 3.1.6 (:553) R11G11B10's 6 / 6 / 5 fraction bits, 2^-14 its smallest normal.
  // ours, as dlaa_helper/rt_di_shade.hlsl DiStore but ties to even (a half input ties often): the value is put on the
  // format's grid by round_ne (exact power-of-two scaling), so the store keeps it; a value rounded up to 65536 and inf
  // rely on the store's saturation / inf.
  const float3 ulp = asfloat(asuint(max(value, exp2(-14.f))) & 0x7F800000u) * exp2(-float3(6.f, 6.f, 5.f));
  copy[id.xy] = (value < 65536.f) ? round(value * asfloat(0x7F000000u - asuint(ulp))) * ulp : value;
}
