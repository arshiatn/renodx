/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// rt_di_composite for torch light that came in its two parts (dlaa_bridge.h RT_DI_PARTS, torch_di.hpp State::parts_frame): the matte light x the
// pixel's matte colour + the shine [NV: RTXDI FullSample fdbd9b3 CompositingPass.hlsl:98-106; RTX Remix a437ee8 composite.comp.slang], the colour
// from the same light surface the helper lit. Blend, draw and what it leaves out as there.
#define TW_POINT_LIGHT_PARTS
#include "./dlaa_helper/rt_di_store.hlsli"

Texture2D<float3> di_light[2] : register(t40);     // [0] the matte light, [1] the shine (rt_di_shade.hlsl DiStoreParts)
Texture2D<uint4> light_surface : register(t42);    // rt_light_surface.cs_5_0.hlsl's, of this frame

float4 main(float4 position : SV_Position) : SV_Target0 {
  const int3 texel = int3(position.xy, 0);
  return float4(di_light[0].Load(texel) * TwPointLightMatteColour(DiLightSurface(light_surface.Load(texel), 0.f)) + di_light[1].Load(texel), 0.f);
}
