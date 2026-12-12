/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_FLOAT_GRID_HLSLI_
#define SRC_GAMES_TWATTILA_FLOAT_GRID_HLSLI_

// A value put on the grid of a small float format before a typed store or a blend, which rounds toward zero (D3D11.3
// 3.2.2, D3D11_3_FunctionalSpec.htm:617; measured on the RTX 5090, d_f16_audit_1212 section 1) and so takes half a unit
// off on average. `bits`: the format's fraction bits per channel (10 f16, 6 float11, 5 float10; all three have the
// exponent bias 15 and the smallest normal 2^-14, D3D11.3 3.1.6). Exact power-of-two scaling (R-1808's form): the value
// times 1 / ulp is an integer on the grid, so round() / ceil() pick the grid value and the store keeps it. A value at
// 65536 or more, inf and NaN pass through to the store's saturation. Sign-aware (the unit from |v|; round() is
// symmetric).
// FloatGridRound: to nearest, ties to even (round() compiles to round_ne). [OURS: IEEE's default; NVIDIA's software
// packers round half up (RTXPT FormatConversion.hlsli :305-317), which in a 2 x 2 mean of grid values (one in four an
// exact tie) adds +0.125 ULP a level; d_f16_audit_1212 4.]
// FloatGridUp: up to the grid (the Light Bounce apply's source, light_bounce_apply.hlsli BounceRoundedAdd).
#define FLOAT_GRID_FUNCTIONS(T)                                                                    \
  T FloatGridUlp(T v, T bits) {                                                                    \
    return asfloat(asuint(max(abs(v), exp2(-14.f))) & 0x7F800000u) * exp2(-bits);                \
  }                                                                                                \
  T FloatGridRound(T v, T bits) {                                                                  \
    const T ulp = FloatGridUlp(v, bits);                                                           \
    return (abs(v) < 65536.f) ? round(v * asfloat(0x7F000000u - asuint(ulp))) * ulp : v;          \
  }                                                                                                \
  T FloatGridUp(T v, T bits) {                                                                     \
    const T ulp = FloatGridUlp(v, bits);                                                           \
    return (abs(v) < 65536.f) ? ceil(v * asfloat(0x7F000000u - asuint(ulp))) * ulp : v;           \
  }

FLOAT_GRID_FUNCTIONS(float)
FLOAT_GRID_FUNCTIONS(float3)
FLOAT_GRID_FUNCTIONS(float4)

#undef FLOAT_GRID_FUNCTIONS

// The fraction bits of R11G11B10_FLOAT's channels and of f16.
static const float3 FLOAT_GRID_R11G11B10 = float3(6.f, 6.f, 5.f);
static const float FLOAT_GRID_HALF = 10.f;

#endif  // SRC_GAMES_TWATTILA_FLOAT_GRID_HLSLI_
