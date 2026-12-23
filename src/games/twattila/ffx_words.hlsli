/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The words of the FidelityFX SDK's ffx_core that its SSSR and its reflections denoiser use (ffx_sssr\, ffx_dnsr\), in Shader
// Model 5: the float path, no wave intrinsics.
#ifndef SRC_GAMES_TWATTILA_FFX_WORDS_HLSLI_
#define SRC_GAMES_TWATTILA_FFX_WORDS_HLSLI_

#define FFX_HLSL 1
#define FFX_HALF 0
#define FFX_SSSR_OPTION_INVERTED_DEPTH 1  // 1 near, 0 far, as AMD's own sample runs [SDK 1.1.4 cauldronconfig.json]
#define FFX_SSSR_NO_WAVE_OPS
#define FfxBoolean bool
#define FfxFloat32 float
#define FfxFloat32x2 float2
#define FfxFloat32x3 float3
#define FfxFloat32x4 float4
#define FfxFloat32Mat4 float4x4
#define FfxInt32 int
#define FfxInt32x2 int2
#define FfxInt32x3 int3
#define FfxUInt32 uint
#define FfxUInt32x2 uint2
#define FfxUInt32x3 uint3
#define FFX_PARAMETER_OUT out
#define FFX_PARAMETER_INOUT inout
#define FFX_GROUPSHARED groupshared
#define FFX_GROUP_MEMORY_BARRIER GroupMemoryBarrierWithGroupSync()
#define FFX_ATOMIC_ADD(x, y) InterlockedAdd(x, y)
#define FFX_SELECT(condition, a, b) ((condition) ? (a) : (b))
#define FFX_MODULO(a, b) fmod(a, b)
// AMD multiplies matrix x column; the game's matrices take rows.
#ifndef FFX_MATRIX_MULTIPLY
#define FFX_MATRIX_MULTIPLY(m, v) mul(v, m)
#endif
#define ffxLerp(a, b, t) lerp(a, b, t)
#define ffxFract(x) frac(x)
#define ffxRsqrt(x) rsqrt(x)
#define ffxReciprocal(x) rcp(x)
#define ffxAsUInt32(x) asuint(x)
#define ffxF32ToF16(x) f32tof16(x)
#define ffxRemapForWaveReduction(index) uint2((index) % 8u, (index) / 8u)
#define ffxWaveActiveCountBits(x) 1u  // no waves
#define GetDenoiserTile(group) 0u  // the headers' own entry points, not called

#endif  // SRC_GAMES_TWATTILA_FFX_WORDS_HLSLI_
