/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// AMD's screen-space reflections (ssr_amd.hlsli): which pixels get a ray, and which take a neighbour's [ffx_sssr_classify_tiles.h].
// A surface smoother than AMD's threshold (alpha 0.2: roughness 0.447) reflects; of its 2 x 2 pixels as many trace as the row
// says, a mirror's all, and every one whose light still changed last frame.
#include "./ssr_amd_scene.hlsli"

Texture2D<float> t_variance_history : register(t3);
RWTexture2D<uint> t_rw_rays : register(u1);   // 1: a ray; 2, 4, 8: it is the pixel's too beside, under, across from it
RWTexture2D<uint> t_rw_tiles : register(u2);  // 8 x 8 pixels with something to denoise

// The lanes AMD's wave functions name: ^1 the pixel beside in its 2 x 2, ^2 the one under it, ^3 across.
static uint own_lane;
bool ffxWaveIsFirstLane() { return own_lane == 0u; }
uint ffxWaveLaneIndex() { return own_lane; }
#define ffxWaveReadAtLaneIndexB1(value, lane) (g_RequireCopy[lane] != 0u)
#define ffxWavePrefixCountBits(value) 0u  // no list to place the ray in
#define ffxWaveReadLaneFirstU1(value) 0u

bool IsReflectiveSurface(uint2 pixel, float roughness) { return t_pyramid.Load(int3(pixel, 0)) < 1.f; }
float FFX_SSSR_LoadVarianceHistory(int3 pixel) { return t_variance_history.Load(pixel); }
void FFX_SSSR_StoreRadiance(uint2 pixel, float4 value) { t_rw_radiance[pixel] = value; }
void IncrementRayCounter(uint value, out uint before) { before = 0u; }
void IncrementDenoiserTileCounter(out uint before) { before = 0u; }
void StoreDenoiserTile(int index, uint2 pixel) {}  // main's

void StoreRay(int index, uint2 pixel, bool copy_horizontal, bool copy_vertical, bool copy_diagonal)
{
  t_rw_rays[pixel] = 1u | (copy_horizontal ? 2u : 0u) | (copy_vertical ? 4u : 0u) | (copy_diagonal ? 8u : 0u);
}

#include "./ffx_sssr/ffx_sssr_classify_tiles.h"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local : SV_GroupThreadID, uint2 group : SV_GroupID)
{
  PrepareThread(pixel);
  own_lane = (local.x & 1u) | ((local.y & 1u) << 1u) | ((local.x >> 1u) << 2u) | ((local.y >> 1u) << 4u);
  t_rw_rays[pixel] = 0u;
  ClassifyTiles(pixel, local, t_roughness.Load(int3(pixel, 0)));
  if (all(local == 0u)) t_rw_tiles[group] = (g_TileCount > 0u) ? 1u : 0u;
}
