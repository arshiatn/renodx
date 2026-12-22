/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The torches' light surface read and their light written, for the DI passes (rt_di_surface.hlsli, rt_di_shade.hlsl) and the
// denoiser's finish (rt_nrd_finish.hlsl, on NRD's own bindings): no resource here.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_STORE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_STORE_HLSLI_

#include "../tw_point_light.hlsli"

// The game's point-light surface at a pixel from its light surface texel (bridge v32 rt_light_surface).
TwPointLightSurface DiLightSurface(uint4 texel, float3 position) {
  TwPointLightSurface surface;
  surface.channel_1 = float4(texel.x & 0xFFu, (texel.x >> 8u) & 0xFFu, (texel.x >> 16u) & 0xFFu, texel.x >> 24u) / 255.f;
  surface.channel_2 = float4(texel.y & 0xFFu, (texel.y >> 8u) & 0xFFu, (texel.y >> 16u) & 0xFFu, texel.y >> 24u) / 255.f;
  surface.channel_3 = float4(texel.z & 0xFFu, (texel.z >> 8u) & 0xFFu, (texel.z >> 16u) & 0xFFu, texel.z >> 24u) / 255.f;
  surface.position = position;
  surface.model = texel.w & 0xFFu;
  return surface;
}

// guard inert: NaN or infinite light to 0, light past the half floats' largest clamped there (none in a normal frame:
// DiLight's colours at 0 and up, B2); proof pdf_1127-S6 (4K census: 0 of 68.65 M DI pixel-frames at 29 lights, 0 at
// 128 and under a pan, its control fired on 64.0 M; a select of a few ALU ops); no one-frame trace counts it.
float3 DiKept(float3 light) { return all(isfinite(light)) ? min(light, 65504.f) : 0.f; }

// Kept light as its texture stores it nearest. src: spec:dxspecs@ba0b51c:d3d/archive/D3D11_3_FunctionalSpec.htm:617 a store
// into a smaller float format rounds toward zero.
// ours: half the texture format's ULP at the value's binade added first, so the store rounds to nearest (the binade
// at least 2^-14, both formats' smallest normal: 0 stays 0): round-to-zero into R11G11B10's 6 / 6 / 5 mantissa bits
// lost ~0.58 % of DI's luminance (DI-interior E against the bits 0.9933 -> 0.9986, review pdi4cr_ M2 C5), into
// R16G16B16A16's 10 ~0.04 %.
// src: spec:dxspecs@ba0b51c:d3d/archive/D3D11_3_FunctionalSpec.htm:553 each texture's mantissa bits: R11G11B10's 6 /
// 6 / 5, else R16G16B16A16's 10 (IEEE half).
float3 DiRounded(float3 kept, bool r11g11b10) {
  return kept + 0.5f * exp2(floor(log2(max(kept, exp2(-14.f))))) * exp2(-(r11g11b10 ? float3(6.f, 6.f, 5.f) : 10.f));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_DI_STORE_HLSLI_
