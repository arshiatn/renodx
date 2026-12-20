/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The body of pcss.hlsli's PcssShadow, included there once a kind of shadow map (no include guard), between the macros that
// read it: PCSS_COMPARE(uv) the comparison with tc.z there, PCSS_DEPTH(texel) the depth it holds.
{
  float blocker_depth = 0.f;
  float blockers = 0.f;
  [loop]
  for (uint index = 0u; index < PCSS_BLOCKER_SAMPLES; ++index)
  {
    const float2 texel = floor(tc.xy * map_size + PcssVogelDisk(index, PCSS_BLOCKER_SAMPLES, rotation) * max_texels);
    const int2 coordinate = clamp(int2(texel), 0, int2(map_size) - 1);
    const float2 centre = (coordinate + 0.5f) / map_size;
    // In shadow there: a blocker, its depth.
    if (PCSS_COMPARE(centre) < 0.5f)
    {
      blocker_depth += PCSS_DEPTH(coordinate);
      blockers += 1.f;
    }
  }
  if (blockers == 0.f) return 1.f;
  const float penumbra_texels =
      PcssPenumbraTexels(tc.z, blocker_depth / blockers, texel_world, depth_world, sun_tangent, max_texels);
  float lit = 0.f;
  [loop]
  for (uint sample_index = 0u; sample_index < PCSS_FILTER_SAMPLES; ++sample_index)
  {
    const float2 offset = PcssVogelDisk(sample_index, PCSS_FILTER_SAMPLES, rotation) * penumbra_texels / map_size;
    lit += PCSS_COMPARE(tc.xy + offset);
  }
  return lit / PCSS_FILTER_SAMPLES;
}
