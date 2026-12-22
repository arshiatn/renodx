/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// pixel_coverage.hpp MaskSteps: numbers a game's pixel shader works out from the constants of its draw, worked out here (rt_vertices: a
// mask's UV; rt_atlas: its cut-off).
static const uint MAX_REGISTERS = 6u;
static const uint MAX_STEPS = 40u;

// `steps`: two a texel from `first` on, each its operation, left step << 8, right step << 16, and a number's bits; `constants`: the
// registers from `first_constant` on.
void TakeSteps(Buffer<uint4> steps, uint first, uint count, Buffer<uint4> constants, uint first_constant, out float values[MAX_STEPS])
{
  values = (float[MAX_STEPS])0;
  [loop]
  for (uint index = 0u; index < min(count, MAX_STEPS); ++index) {
    const uint4 pair = steps[first + index / 2u];
    const uint2 step = (index & 1u) != 0u ? pair.zw : pair.xy;
    const uint2 from = (step.xx >> uint2(8u, 16u)) & 0xFFu;
    const float left = values[min(from.x, MAX_STEPS - 1u)];
    const float right = values[min(from.y, MAX_STEPS - 1u)];
    float value = asfloat(step.y);
    switch (step.x & 0xFFu) {
      case 1u: value = asfloat(constants[first_constant + from.x / 4u][from.x & 3u]); break;
      case 2u: value = left + right; break;
      case 3u: value = left * right; break;
      case 4u: value = left / right; break;
      case 5u: value = min(left, right); break;
      case 6u: value = max(left, right); break;
      case 7u: value = frac(left); break;
      case 8u: value = round(left); break;
      case 9u: value = floor(left); break;
      case 10u: value = sin(left); break;
      case 11u: value = cos(left); break;
      default: break;
    }
    values[index] = value;
  }
}
