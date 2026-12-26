/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_STORED_FLOAT_HLSLI_
#define SRC_GAMES_TWATTILA_STORED_FLOAT_HLSLI_

// Values as a small float format holds them, for a typed store, which cuts toward zero (D3D11.3 3.2.2,
// D3D11_3_FunctionalSpec.htm:617; measured on the RTX 5090). For FXC SM5 (the add-on) and DXC SM6 (the helper).
#if defined(__hlsl_dx_compiler)
#define STORED_FLOAT_SELECT(condition, yes, no) select(condition, yes, no)
#else
#define STORED_FLOAT_SELECT(condition, yes, no) ((condition) ? (yes) : (no))
#endif

// The nearest half-precision value, ties to the even one (IEEE 754-2019 4.3.1 roundTiesToEven); NaN, infinity and what is
// past 65504 stay as they are (D3D's store makes 65504 of the last, D3D11.3 3.2.2). Up to 65504 a store of the result into
// a 16-bit float loses nothing, whatever its own rounding. [OURS OP-429, ATN 12-17 (R-970, cf367f70a): NVIDIA does no rounding of
// her own, her values take the plain conversion, and f32tof16 and typed stores cut off: SHARC SharcCommon.h:349-352, RTXPT
// Packing.hlsli:222-237, RTXDI PT/Reservoir.hlsli:273, NRD's stores. Here that cut is a dark bias. Measured on the 5090
// (pdi5_'s f16store 11-26; tw_rt_open_sky part 5: 4096 of 4096 stores of k + 0.75 read back k): the cut. Calculated from
// it: an average kept over frames stops 0.5 to 1 half step / blend share low, AO's 0.12 to 0.24 %, the torch ratio's 0.3
// to 1.2 % (fidelity rt_core.md B3); one frame's value half a step. Her form for the textures: CONTROL_F16_STORE_RAW. Her averages
// of a share alone (ambient occlusion) do round, by their UNORM formats (D3D11.3 3.2.3.6): RTXPT AORenderer.cpp:198, NRD
// 4.18.0 Reblur.cpp:36 (4.18.1, the one built in, has a half there, as its hit distances go to 2); the add-on's hold the
// distance beside it, which no UNORM takes. Her light does not (4.18.1 Reblur.cpp:34, REBLUR_TemporalAccumulation.cs.hlsl:987). Her one
// cure of an average that a coarse format stops, RTXGI-DDGI ProbeBlendingCS.hlsl's least step of 1 / 1024 while it gets darker,
// is for a probe that stays too bright: with this cut it settles lower still.]
float4 NearestHalf(float4 value) {
  const uint4 bits = asuint(value);
  const uint4 magnitude = bits & 0x7FFFFFFFu;
  return STORED_FLOAT_SELECT(magnitude < 0x38800000u, round(value * 16777216.f) * 5.9604645e-8f,
                STORED_FLOAT_SELECT(magnitude <= 0x477FE000u, asfloat((bits + 0x0FFFu + ((bits >> 13) & 1u)) & 0xFFFFE000u), value));
}

// A light as R11G11B10_FLOAT holds it, to the nearest step, halves up, at most 64512 [NV: Falcor 2 packing.slang:271-287
// pack_r11g11b10, RTXPT FormatConversion.hlsli:305-317 packR11G11B10; both from Microsoft's MiniEngine
// PixelPacking_R11G11B10.hlsli]: her packer's bits as a value, for a typed target, which then stores it exactly.
float3 NearestR11G11B10(float3 light) {
  return f16tof32((f32tof16(clamp(light, 0.f, asfloat(0x477C0000u))) + uint3(8u, 8u, 16u)) & uint3(0xFFF0u, 0xFFF0u, 0xFFE0u));
}

#endif  // SRC_GAMES_TWATTILA_STORED_FLOAT_HLSLI_
