/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's REBLUR_TemporalAccumulation.cs.hlsl as it is (NRD, included, no line of it here) for one NRD_SIGNAL and NRD_MODE, but that its
// history of whole numbers is read by four loads. It gathers from that R16_UINT texture, and D3D11 has gather4 for no UINT format [Microsoft:
// "Format Support for Direct3D Feature Level 11.0 Hardware", "Shader gather4"; ID3D11Device::CheckFormatSupport]: a driver may answer
// anything. AMD cards up to GFX8 (RX 500) gather whole numbers half a texel off; only a compiler that knows it cures that [Mesa 8b3940659
// src/amd/compiler/instruction_selection/aco_select_nir.cpp:106, :329].

#define NRD_INTERNAL
#include "NRD.hlsli"
#include "ml.hlsli"

#include "REBLUR_Config.hlsli"

// NRD's list of what the pass binds, first with that texture under a name of ours, then (from her own file) without a declaration.
#define gPrev_InternalData whole_history
#include "REBLUR_TemporalAccumulation.resources.hlsli"
#undef gPrev_InternalData
#undef NRD_CONSTANTS_START
#undef NRD_CONSTANT
#undef NRD_CONSTANTS_END
#undef NRD_SAMPLER
#undef NRD_INPUT
#undef NRD_OUTPUT
#define NRD_CONSTANTS_START(name)
#define NRD_CONSTANT(type, name)
#define NRD_CONSTANTS_END
#define NRD_SAMPLER(type, name, reg, binding)
#define NRD_INPUT(type, data, name, reg, binding, policy)
#define NRD_OUTPUT(type, data, name, reg, binding, policy)

// Under NRD's name for the texture: its gather's four texels in the gather's order, each held in the texture, as the sampler clamps.
struct WholeHistory {
  uint4 GatherRed(SamplerState nearest_clamp, float2 uv, int2 offset) {
    float2 size;
    whole_history.GetDimensions(size.x, size.y);
    const float2 first = floor((uv * size) - 0.5) + offset;
    const int2 low = int2(clamp(first, 0.0, size - 1.0));
    const int2 high = int2(clamp(first + 1.0, 0.0, size - 1.0));
    return uint4(whole_history.Load(int3(low.x, high.y, 0)), whole_history.Load(int3(high, 0)), whole_history.Load(int3(high.x, low.y, 0)), whole_history.Load(int3(low, 0)));
  }
  uint4 GatherRed(SamplerState nearest_clamp, float2 uv) { return GatherRed(nearest_clamp, uv, int2(0, 0)); }
};
static WholeHistory gPrev_InternalData;

#include "REBLUR_TemporalAccumulation.cs.hlsl"
