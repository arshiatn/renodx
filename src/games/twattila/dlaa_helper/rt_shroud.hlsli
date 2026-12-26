/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHROUD_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHROUD_HLSLI_

// The campaign's fog of war on a surface's colour, as every G-buffer writer of the game with s_shroud has it (CEC593C4, C219B2B6): in the
// stored colour, before the light [NV: dxvk-remix a437ee8 documentation/TerrainSystem.md:3, :27]. Nothing is bound here.
struct Shroud {
  bool enabled;
  float4 bounds;  // of the world: x0, z0, x1, z1
  float2 inset;
};

float2 ShroudPlace(Shroud shroud, float2 place) {
  const float2 uv = (place - shroud.bounds.xy) / (shroud.bounds.zw - shroud.bounds.xy);
  return uv * (1.f - 2.f * shroud.inset) + shroud.inset;
}

float ShroudSmooth(float t) { return t * t * (3.f - 2.f * t); }

// `sight`: the map at `uv`, clamped, its largest mip.
float3 ShroudColour(float2 uv, float sight, float3 colour) {
  float4 edge = saturate((uv.xyxy + float4(0.01f, 0.01f, -1.f, -1.f)) * 100.f);
  edge = edge * edge * (3.f - 2.f * edge);
  const float seen = sight * edge.x * edge.y * (1.f - edge.z) * (1.f - edge.w);
  const float3 dark = saturate(0.2f * ShroudSmooth(saturate((seen - 0.1f) * 2.5f)) * colour);
  return lerp(dark, colour, ShroudSmooth(saturate((seen - 0.5f) * 2.f)));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHROUD_HLSLI_
