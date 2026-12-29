/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Reads of the hit materials' textures (R-2386, d_hit_materials_1220.md W2 / W5; rt_hit_textures.hpp keeps them). Bound
// by HitTextures::RANGES, in register spaces of their own.
#ifndef RENODX_TWATTILA_HIT_TEXTURES_HLSLI_
#define RENODX_TWATTILA_HIT_TEXTURES_HLSLI_

#include "../hit_textures.h"

StructuredBuffer<HitTextureEntry> hit_texture_table : register(t0, space10);
RWStructuredBuffer<uint> hit_texture_feedback : register(u0, space10);
#if defined(HIT_MATERIAL_ROOM)
Texture2D<float4> hit_texture_views[1] : register(t0, space11);  // tests only: a room's materials have no textures (rt_material_hits.hlsli)
#else
Texture2D<float4> hit_texture_views[] : register(t0, space11);
#endif

// `unit_level`: the level a texture of 1 x 1 texel would be read at (the cone's width and the triangle's term), so that one
// number serves every texture of a material at its own size.

// One sample of texture `id`, counted at its level of the reference size
// [RX opaque_surface_material_interaction.slangh:470-497]. The policy's levels go by a texture's longer side (Remix), a read's
// by its area (RTXPT, ReadHitTexture): the difference, half the sides' ratio, is taken off here, so that a long texture holds
// the mip its reads ask for [OURS: each rule is NVIDIA's, neither has the other's beside it; without it a 4 : 1 texture stays a
// mip coarser than its reads]. HIT_TEXTURES_UNCOUNTED: the light list's reads are no picture's (rt_fire_inputs.hlsli); counted, their finest
// level would call for every burning wall's largest mips.
static void CountHitTexture(uint id, float unit_level) {
#if !defined(HIT_TEXTURES_UNCOUNTED)
  const uint size = hit_texture_table[id].size;  // 0: nothing there yet
  const float2 sides = max(float2(size & 0xFFFFu, size >> 16u), 1.f);
  const float reference_level = unit_level - (0.5f * abs(log2(sides.x / sides.y))) + float(HIT_TEXTURE_REFERENCE_SIZE_LOG2);
  const uint level = uint(clamp(reference_level, 0.f, float(HIT_TEXTURE_FEEDBACK_LEVELS - 1u)));
  uint before;
  InterlockedAdd(hit_texture_feedback[(id * HIT_TEXTURE_FEEDBACK_LEVELS) + level], 1u, before);
#endif
}

// Where texture `id` lies, the game's texture's size and mips, and what a unit level takes to be a level of what the card holds of it.
// False: nothing of it is there yet (or `id` is HIT_TEXTURE_NONE).
static bool HeldHitTexture(uint id, out uint descriptor, out float2 size, out uint mips, out float own_level) {
  const HitTextureEntry entry = hit_texture_table[id];
  descriptor = entry.descriptor;
  size = float2(entry.size & 0xFFFFu, entry.size >> 16u);
  mips = entry.mips;
  own_level = (0.5f * log2(size.x * size.y)) - float(entry.first_mip);
  if (entry.mips != 0u) return true;
  // Row 0: how many reads found nothing (its first level).
  if (id != HIT_TEXTURE_NONE) CountHitTexture(HIT_TEXTURE_NONE, -float(HIT_TEXTURE_REFERENCE_SIZE_LOG2));
  return false;
}

// False (HeldHitTexture): `value` stays, the caller's own for that role. Coarser than asked while the finer mips are on their way: the
// level clamps to the finest one held.
static bool ReadHitTexture(uint id, SamplerState texture_sampler, float2 uv, float unit_level, inout float4 value) {
  uint descriptor;
  float2 size;
  uint mips;
  float own_level;
  if (!HeldHitTexture(id, descriptor, size, mips, own_level)) return false;
  value = hit_texture_views[NonUniformResourceIndex(descriptor)].SampleLevel(texture_sampler, uv, max(unit_level + own_level, 0.f));
  return true;
}

#endif  // RENODX_TWATTILA_HIT_TEXTURES_HLSLI_
