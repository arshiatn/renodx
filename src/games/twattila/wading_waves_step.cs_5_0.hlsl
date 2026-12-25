/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One step of the waves of wading units (wading_waves.hlsli: RTX Remix's, with NVIDIA's MIT notice there).
#include "./wading_waves.hlsli"

Texture2D<float2> state_before : register(t0);  // height, velocity
Texture2D<float> pushes : register(t1);         // this frame's, added up
RWTexture2D<float2> state_after : register(u0);
RWTexture2D<float4> shown : register(u1);

// The texel of a cell; the side is a power of two (wading_waves.hpp).
int2 Wrap(int2 value) {
  return value & (size - 1);
}

// Cells outside the current window have no data, cells outside the last one still hold what it left behind.
bool IsInside(int2 cell, int2 window) {
  return all(cell - window >= 0) && all(cell - window < size);
}

float HeightAt(int2 cell) {
  return (IsInside(cell, origin) && IsInside(cell, old_origin)) ? state_before.Load(int3(Wrap(cell), 0)).x : 0.f;
}

[numthreads(16, 16, 1)]
void main(uint2 texel : SV_DispatchThreadID) {
  // The cell of the world this texel holds in the window; one that was outside the last window starts flat.
  const int2 cell = origin + Wrap(int2(texel) - origin);
  const float2 state = IsInside(cell, old_origin) ? state_before.Load(int3(texel, 0)) : 0.f;
  const float left = HeightAt(cell + int2(-1, 0));
  const float right = HeightAt(cell + int2(1, 0));
  const float down = HeightAt(cell + int2(0, -1));
  const float up = HeightAt(cell + int2(0, 1));

  // The state before this pass, as its display output. The slope is water_sim_surface.slangh waterSimSlopes', the weight waterSimSample's.
  if (write_shown != 0u) {
    const float2 slope = float2(right - left, up - down) * (0.5f / cell_size);
    const float2 from_centre = abs(float2(cell) + 0.5f - centre);
    const float weight = 1.f - smoothstep(0.3f * size, 0.44f * size, max(from_centre.x, from_centre.y));
    shown[texel] = float4(slope, weight, state.x);
  }

  const float laplacian = left + right + down + up - 4.f * state.x;
  float velocity = (state.y + wave_coefficient * laplacian) * velocity_keep;
  // The wave equation keeps the mean height, so the surface is pulled back to rest separately.
  float height = (state.x + advance * velocity) * height_keep;

  // Absorbed near the window's border, so the waves don't wrap around.
  const int2 from_edge = min(cell - origin, origin + size - 1 - cell);
  const float absorb = advance > 0.f ? lerp(0.85f, 1.f, smoothstep(0.f, float(size) / 16.f, float(min(from_edge.x, from_edge.y)))) : 1.f;
  velocity *= absorb;
  height *= absorb;

  if (has_pushes != 0u) velocity += pushes.Load(int3(cell - origin, 0));

  // A cell held at the limit stops there, otherwise its velocity would keep it pinned.
  const float held = clamp(height, -max_height, max_height);
  if (held != height) velocity = 0.f;
  state_after[texel] = float2(held, velocity);
}
