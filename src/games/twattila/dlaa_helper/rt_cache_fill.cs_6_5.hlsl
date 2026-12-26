/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's radiance cache, filled (rt_path.hlsli; before the paths). With the frame's prepared light (PATH_LIGHT):
// one bounce texel of every 2 x 2 (another each frame) adds it (with Path-Traced Ambient and the game's sun light its
// light of no view: SeenDiffuseLight) to its world cell at the face its normal turns to (rt_path.hlsli CacheCell); with
// the G-buffer guides the lowest texel that added to a cell becomes its owner (rt_cache_resolve writes the owner's base
// colour there), and one in eight adds to the learned lighting's sums: the base colour, and (without the game's sun light) y = the light / the
// base colour, x = the sun's visibility (the ray-traced one when traced) x N.L. A reflections request's light buffer
// (PATH_LIGHT_FINAL) with no prepared light this frame comes as bounce texels of one render pixel. Without any (reflections
// only, a game that passes no light buffer): one render pixel of every 2 x 2 adds last frame's scene colour where last
// frame saw it.
// [OURS: the cache and the learned lighting; why, and NVIDIA's form, at rt_path.hlsli CACHE_ENTRIES.]
// The sums are integers: a wave adds its lanes' together, one lane each (the same sums as an add a lane, without a cell's
// lanes, most of a wave's, or the whole screen's for the learned lighting queuing on the same addresses).
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_cache_fill.h -Vn RT_CACHE_FILL; its DXR 1.2 build dxc -T cs_6_9 -D OPACITY_MICROMAPS
// -Fh rt_cache_fill_omm.h -Vn RT_CACHE_FILL_OMM (the micromapped TLAS: X18). -D CACHE_BASES_ONLY -Fh rt_cache_bases.h -Vn
// RT_CACHE_BASES: no cell's light, for the frames whose passes ask none (rt_d3d12.hpp screen_light); it traces nothing.
#undef RENODX_TW_WEAK_RAY  // rt_path.hlsli: every torch sample gets its ray here
#include "./rt_path.hlsli"

// A cell's owner, ~texel (0: none; rt_cache_resolve writes its base colour and clears it). Every texel that added to a
// cell wrote its colour there before, the last one's stayed: another texel's colour each run, and two plays of one
// recording differed in the bounce, the reflections, the cache and ReSTIR GI's reservoirs. Behind them: CACHE_ROOM's.
RWByteAddressBuffer cache_owners : register(u0, space1);

// CacheAdd's (rt_path.hlsli), the lanes of a wave that claimed the same entry by one add of their sums: its last lane's, after
// the sum of the lanes before it. No loop over the entries: a loop on WaveReadLaneFirst's value is the same value to the
// compiler in every round and was taken as done after the first (DXC: one sum over all the lanes). A kept cell is found by
// loads in its whole window before any exchange (CacheClaim's find, D-18: a slot the resolve freed earlier may sit in
// front of it), so the lanes of a cell (most of a wave's) do not queue on one atomic. False: no entry.
// CONTROL_CACHE_FIRST_EMPTY: today's find (stopping at an empty slot), then the claim.
bool CacheAddInWave(float3 world, float3 normal, float3 light_there, out uint entry) {
#if defined(CONTROL_CACHE_FIRST_EMPTY)
  if (!CacheFind(world, normal, entry) && !CacheClaim(world, normal, entry)) return false;
#else
  if (!CacheClaim(world, normal, entry)) return false;
#endif
  const uint3 fixed_point = (uint3)(clamp(light_there, 0.f, CACHE_MAX) * CACHE_SCALE + 0.5f);
  const uint4 same_entry = WaveMatch(entry);
  const uint3 sum = WaveMultiPrefixSum(fixed_point, same_entry) + fixed_point;
  const uint count = WaveMultiPrefixCountBits(true, same_entry) + 1u;
  const uint4 lanes = countbits(same_entry);
  if (count == lanes.x + lanes.y + lanes.z + lanes.w) {
    InterlockedAdd(cache_sums[entry * 4u], sum.r);
    InterlockedAdd(cache_sums[entry * 4u + 1u], sum.g);
    InterlockedAdd(cache_sums[entry * 4u + 2u], sum.b);
    InterlockedAdd(cache_sums[entry * 4u + 3u], count);
  }
  return true;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  // This frame's life of the unseen cells (CACHE_ROOM), of the ages the last resolve counted, before any return.
  if (all(id.xy == 0u)) {
    uint life = CACHE_AGES;
    uint kept = 0u;
    [loop]
    for (uint age = 0u; age < CACHE_AGES; ++age) {
      kept += cache_owners.Load(CACHE_ROOM + 4u + age * 4u);
      cache_owners.Store(CACHE_ROOM + 4u + age * 4u, 0u);
      if (kept > CACHE_COUNTED_MOST) life = min(life, max(age, CACHE_AGES_LEAST));
    }
    cache_owners.Store(CACHE_ROOM, life * CACHE_AGE_STEP);
  }
  const uint2 cell = id.xy * 2u + uint2(frame & 1u, (frame >> 1u) & 1u);
  fade_pixel = cell;
  uint entry;
#if !defined(CACHE_BASES_ONLY)  // that build runs with PATH_LIGHT alone
  if ((path_flags & PATH_LIGHT) == 0u) {
    if (cell.x >= width || cell.y >= height || (path_flags & PATH_HISTORY_VALID) == 0u) return;
    const float4 seen = KeptPosition(cell);
    if (seen.w <= 0.f) return;
    // Its cell's face by the surface's normal in last frame's picture, toward its eye (0 in its own places, history_step in these).
    const float3 last_eye = (history_step.w != 0.f) ? history_step.xyz : Camera();
    const float3 normal = SurfaceNormalBy(int2(cell), int2(width, height), seen, KeptNeighbours(int2(cell)), previous_view_projection, last_eye);
    CacheAddInWave(StartPlace(seen).xyz, normal, PreviousLight(cell), entry);
    return;
  }
#endif
  if (cell.x >= bounce_width || cell.y >= bounce_height) return;
  const uint2 pixel = min(cell * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  // The texel's loads at once, before the sky test (one memory wait, not one after another).
  const float4 position = positions[pixel];
  const float3 light_there = max(light[cell], 0.f);
  const float3 base = ((path_flags & PATH_GUIDES) != 0u) ? guide_albedo[pixel].rgb : UNSEEN_ALBEDO;
  const float3 guide = GuideNormal(pixel);
  if (position.w <= 0.f || !LightKnown(light_there)) return;
  const float3 normal = (dot(guide, guide) > 0.5f) ? normalize(guide) : SurfaceNormal(int2(pixel), position);
  // Path-Traced Ambient took the game's ambient away from the screen's light: with the game's sun light its light of no
  // view (rt_path.hlsli SeenDiffuseLight) as the paths' hits take it, else the base colour x that ambient (AmbientAt),
  // unless the light holds it already (LightHoldsSky).
  const bool sun_light_given = SunLightGiven();
  // The cell a ray's hit on this surface asks.
  const float4 place = StartPlace(position);
#if defined(CACHE_BASES_ONLY)
  const bool claimed = (path_flags & PATH_GUIDES) != 0u && CacheClaim(place.xyz, normal, entry);
#else
  float3 cell_light;
  if (sun_light_given) {
    cell_light = SeenDiffuseLight(pixel, place.xyz, normal, base, uint4(cell, frame, DIM_CACHE_LIGHTS));
  } else {
    cell_light = light_there + (((path_flags & PATH_KEEP_LIGHT) != 0u && !LightHoldsSky()) ? base * AmbientAt(normal) : 0.f);
  }
  const bool claimed = CacheAddInWave(place.xyz, normal, cell_light, entry);
#endif
  if ((path_flags & PATH_GUIDES) == 0u) return;
  if (claimed) cache_owners.InterlockedMax(entry * 4u, ~(cell.x + cell.y * bounce_width));

  if (((id.x ^ id.y ^ (frame >> 2u)) & 1u) != 0u) return;
  if (dot(base, float3(0.2126f, 0.7152f, 0.0722f)) < 0.040005647f) return;
  // The mean base colour in every mode; with the game's sun light the learned lighting stays as learned
  // (rt_cache_resolve.cs_6_5.hlsl).
  const uint count = WaveActiveCountBits(true);
  const uint3 sum_base = WaveActiveSum((uint3)(saturate(base) * LIGHT_FIT_X + 0.5f));
  if (WaveIsFirstLane()) {
    InterlockedAdd(light_fit[0], count);
    InterlockedAdd(light_fit[9], sum_base.r);
    InterlockedAdd(light_fit[10], sum_base.g);
    InterlockedAdd(light_fit[11], sum_base.b);
  }
#if defined(MUTANT_BASES_NO_FIT)  // tests only
  return;
#endif
  if (sun_light_given) return;
  const float4 toward_sun = sun[uint2(0, 0)];
  const float visibility = ((path_flags & PATH_SUN_TRACED) != 0u) ? traced_visibility[pixel] : 1.f;
  const float x = (toward_sun.w != 0.f) ? visibility * saturate(dot(normal, toward_sun.xyz)) : 0.f;
  const float3 y = min(light_there / max(base, 0.04999349f), LIGHT_FIT_MAX_Y);
  const uint3 fixed_y = (uint3)(y * LIGHT_FIT_Y + 0.5f);
  const uint3 fixed_xy = (uint3)(x * y * LIGHT_FIT_Y + 0.5f);
  const uint2 fixed_x = uint2((uint)(x * LIGHT_FIT_X + 0.5f), (uint)(x * x * LIGHT_FIT_X + 0.5f));
  const uint2 sum_x = WaveActiveSum(fixed_x);
  const uint3 sum_y = WaveActiveSum(fixed_y);
  const uint3 sum_xy = WaveActiveSum(fixed_xy);
  if (!WaveIsFirstLane()) return;
  InterlockedAdd(light_fit[1], sum_x.x);
  InterlockedAdd(light_fit[2], sum_x.y);
  InterlockedAdd(light_fit[3], sum_y.r);
  InterlockedAdd(light_fit[4], sum_y.g);
  InterlockedAdd(light_fit[5], sum_y.b);
  InterlockedAdd(light_fit[6], sum_xy.r);
  InterlockedAdd(light_fit[7], sum_xy.g);
  InterlockedAdd(light_fit[8], sum_xy.b);
}
