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
#define FLOAT_GRID_FUNCTIONS(T)                                                                    \
  T FloatGridUlp(T v, T bits) {                                                                    \
    return asfloat(asuint(max(abs(v), exp2(-14.f))) & 0x7F800000u) * exp2(-bits);                \
  }                                                                                                \
  T FloatGridRound(T v, T bits) {                                                                  \
    const T ulp = FloatGridUlp(v, bits);                                                           \
    return (abs(v) < 65536.f) ? round(v * asfloat(0x7F000000u - asuint(ulp))) * ulp : v;          \
  }

FLOAT_GRID_FUNCTIONS(float)
FLOAT_GRID_FUNCTIONS(float3)
FLOAT_GRID_FUNCTIONS(float4)

#undef FLOAT_GRID_FUNCTIONS

// The fraction bits of R11G11B10_FLOAT's channels and of f16.
static const float3 FLOAT_GRID_R11G11B10 = float3(6.f, 6.f, 5.f);
static const float FLOAT_GRID_HALF = 10.f;

// A Light Bounce history's RGBA16F store (the resolves, the trace's Checkerboard texels; d_f16_audit_1212 D2): to nearest
// even, as the helper's X11 histories (StoredHalf). Stored toward zero each frame, a history blended with the share a of
// the new frame settles 0.5 ULP / a low: -10 ULP (-0.7%) at a = 0.05. [OURS: NRD keeps plain f16 histories; X11's form
// here.] CONTROL_BOUNCE_HISTORY_RAW (tests only): the plain store.
#if defined(CONTROL_BOUNCE_HISTORY_RAW)
#define BounceHistoryStored(value) (value)
#else
#define BounceHistoryStored(value) FloatGridRound(value, FLOAT_GRID_HALF)
#endif

// CONTROL_BOUNCE_APPLY_PRECISE (test builds only: B5-c's re-run and tw_apply_round; it makes every FloatGridAddSource
// caller's sum precise, Divinity 1 / 2's own applies too, whose `added` stays plain): the bounce apply's `added` and
// FloatGridAddSource's sum precise (D3D11.3 22.19.2), so D5 adds bit for bit the `added` that B5-c's check draw writes
// alone: fxc marks every operation they depend on precise, so no compile may fuse or reorder them its own way. The two
// draws' `added` split on 12-13 by round_apply: D5's round_apply 1 draw against the round_apply 0 draws. The raw arm,
// with D5's blend, R11G11B10F target and one target like the game's, followed the check draw, so blend and format were
// not it. The cause is an inference (no other recorded input differed): the driver's native code for the round_apply 1
// path in that start. Players' builds have no `precise`: the bounce apply's fusion barrier (max() on `added`,
// light_bounce_apply.hlsli, [OURS] there) makes fxc compile mul -> max -> add, no mad of its last product into D5's sum.
// Cost of `precise` at 4K (the apply pass, D5 on): plain 0.278 -> 0.334 ms (+0.0554 ms, +19.9 %), SH 0.587 -> 0.670 ms
// (+0.083 ms, +14.1 %); MSAA not timed.
#if defined(CONTROL_BOUNCE_APPLY_PRECISE)
#define BOUNCE_APPLY_PRECISE precise
#else
#define BOUNCE_APPLY_PRECISE
#endif

// The largest finite values of R11G11B10_FLOAT's channels (float11 65024, float10 64512).
static const float3 FLOAT_GRID_R11G11B10_LARGEST = float3(65024.f, 65024.f, 64512.f);

// What an apply adds (ONE / ONE) into an R11G11B10F target holding `light` so the blender stores light + `added` to
// nearest on its grid (d_f16_audit_1212 D5) [OURS: no blend's output rounding can be set from a shader and no NVIDIA SDK
// has a form for it; the step up is derived from the RTX 5090's measured blender, Q1b / Q1c]. The blender takes the
// source to f16 toward zero, adds, and stores the sum toward zero, so most of a small added light's last unit is lost.
// Here the sum t to nearest on the target's grid (a t of 65536 taken as the format's largest value, as a saturating store
// would: else an f16 sum of 65536 is inf where the plain add stays finite), then t - light up to the f16 grid: light +
// that lies in [t, t + 1 f16 ULP of t), which every blender mode stores as t (Q1c F5; tw_float_grid's C2). t - light is
// exact in f32 up to 2^-24 of t, which the blender's sum to f16 absorbs. Exact only for `added` >= 0 (every apply's:
// albedo x bounce x strength) and with the true light: the host's copy right after the target's last write. A light or
// a step past the format's range (inf, NaN): the plain add.
float3 FloatGridAddSource(float3 light, float3 added) {
  BOUNCE_APPLY_PRECISE const float3 sum = light + added;
  const float3 rounded = FloatGridRound(sum, FLOAT_GRID_R11G11B10);
  const float3 sum_step = ((rounded == 65536.f) ? FLOAT_GRID_R11G11B10_LARGEST : rounded) - light;
  const float3 ulp = FloatGridUlp(sum_step, FLOAT_GRID_HALF);
  const float3 stepped = (abs(sum_step) < 65536.f) ? ceil(sum_step * asfloat(0x7F000000u - asuint(ulp))) * ulp : added;
  return (light < 65536.f) ? stepped : added;
}

#endif  // SRC_GAMES_TWATTILA_FLOAT_GRID_HLSLI_
