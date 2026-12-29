/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// How a surface's matte light and its shine share the light: the lobes' table with both its numbers (rt_lobe_weight.h) and its reading, for the
// builds with LOBE_SHARES (rt_path.hlsli, rt_di_shade.hlsl). What is made of them: material_shine.hlsli MaterialSplitOf.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_SHARES_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_SHARES_HLSLI_

Texture2D<unorm float2> reflect_lobe_weight : register(t20);

// What a GGX lobe sends back with a Fresnel of 1 (x, LobeMeanWeight's), and the part of it that Schlick's (1 - v.h)^5 carries (y): the
// table's two numbers, the second as rt_lobe_weight.py stores it. At most 0.0008 off the integral (tw_lobe_weight). y never over x: 16-bit
// rounding lets it, and what is left for the matte light would fall under 0 at the rim.
// [NV: vk_gltf_renderer 2026.12 bsdf_tables.h.slang:85-94]
float2 LobeShares(float n_dot_v, float alpha) {
  alpha = max(alpha, 0.0016f);
  const float2 place = saturate(float2(sqrt(n_dot_v * (1.f + alpha) / (n_dot_v + alpha)), (sqrt(alpha) - 0.04f) / 0.96f)) * 63.f;
  const uint2 corner = min(uint2(place), 62u);
  const float2 part = place - float2(corner);
  const float2 read = lerp(lerp(reflect_lobe_weight[corner], reflect_lobe_weight[corner + uint2(1u, 0u)], part.x),
                           lerp(reflect_lobe_weight[corner + uint2(0u, 1u)], reflect_lobe_weight[corner + 1u], part.x), part.y);
  return float2(read.x, clamp(read.x * pow(max(1.f - n_dot_v, 0.f), 5.f) + read.y - 0.96f, 0.f, read.x));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LOBE_SHARES_HLSLI_
