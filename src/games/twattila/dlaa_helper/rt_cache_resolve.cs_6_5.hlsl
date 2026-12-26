/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's radiance cache, resolved (rt_path.hlsli; after the fill, before the paths): each cell seen this frame
// moves CACHE_BLEND of the way toward this frame's mean (a new one takes it), its sums cleared; with the guides its
// owner's base colour is written (rt_cache_fill: the lowest texel that added to it), also where no light was worked out
// (CACHE_BASES_ONLY: its old light goes, CacheLookup then finds none and a hit lights itself); cells whose light and
// base colour went unseen and unasked for CACHE_LIFETIME frames, fewer in a full cache (CACHE_ROOM), are dropped. The first
// thread solves the learned lighting from this frame's sums (the line through them), blends it into the kept one and clears
// the sums.
// [OURS: the cache and the learned lighting; why, and NVIDIA's form, at rt_path.hlsli CACHE_ENTRIES.]
// Build (build.ps1): dxc -T cs_6_5 -Fh rt_cache_resolve.h -Vn RT_CACHE_RESOLVE.
#include "./rt_path.hlsli"

RWByteAddressBuffer cache_owners : register(u0, space1);  // rt_cache_fill's (~texel), cleared here; CACHE_ROOM's

void SolveLightFit() {
  const float count = (float)light_fit[0];
  // The screen's mean base colour (rt_path.hlsli HitAlbedo) in every mode: the unified mode has the game's sun light from its
  // first frame on, and a mean learned only without it left its unknown hits at UNSEEN_ALBEDO for the whole battle.
  if (count >= 64.f) {
    const float3 mean_base = float3(light_fit[9], light_fit[10], light_fit[11]) / (LIGHT_FIT_X * count);
    light_kept[3] = float4(lerp(light_kept[3].rgb, mean_base, (light_kept[3].w > 0.f) ? LIGHT_FIT_BLEND : 1.f), 1.f);
  }
  // The game's own sun light in every mode whose add-on passes it (as NVIDIA's tracers light a hit by the scene's lights);
  // learned from the screen only without it.
  const float4 given = sun[uint2(SUN_LIGHT_TEXEL, 0)];
  if (given.w != 0.f) light_kept[1] = float4(given.rgb, 1.f);
  // With Path-Traced Ambient the screen's light holds no ambient but the game's sun and sky specular toward the camera:
  // refit from it, the sun's share followed the view (ATN's log: x1.57 in 6 minutes; the harness's pedestal 24 to 36 by
  // camera, the sun 20). With the game's sun light the shade and the ambient cube's scale stay as learned with the game's
  // ambient. Without it the refit goes on: frozen as learned with the game's ambient the sun came out 4 to 11 there (one
  // shade for all faces, the walls' less than the ground's).
  if (SunLightGiven() || count < 64.f) return;
  const float sum_x = light_fit[1] / LIGHT_FIT_X;
  const float sum_xx = light_fit[2] / LIGHT_FIT_X;
  const float3 sum_y = float3(light_fit[3], light_fit[4], light_fit[5]) / LIGHT_FIT_Y;
  const float3 sum_xy = float3(light_fit[6], light_fit[7], light_fit[8]) / LIGHT_FIT_Y;
  const float spread = count * sum_xx - sum_x * sum_x;
  const float4 shade = light_kept[0];
  const float4 sunlit = light_kept[1];
  // Too little difference in sunlight across the screen (all shade or all sun): the sun's share stays as it was.
  float3 slope = sunlit.rgb;
  if (spread > 0.010000842f * count * count) slope = max((count * sum_xy - sum_x * sum_y) / spread, 0.f);
  const float3 intercept = max((sum_y - slope * sum_x) / count, 0.f);
  const float blend = (shade.w > 0.f) ? LIGHT_FIT_BLEND : 1.f;
  if (given.w == 0.f) light_kept[1] = float4(lerp(sunlit.rgb, slope, blend), 1.f);
  // With Path-Traced Ambient the screen's shade is the paths' own sky (learned from it, it would only darken): the shade
  // and the ambient cube's scale stay as learned with the game's ambient.
  if ((path_flags & PATH_KEEP_LIGHT) != 0u) return;
  const float3 kept = lerp(shade.rgb, intercept, blend);
  light_kept[0] = float4(kept, 1.f);
  if (sun[uint2(3, 0)].w != 0.f) light_kept[2] = float4(kept / max(AmbientCubeMean(), 1.0001452e-4f), 1.f);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint entry = id.x;
  if (entry == 0u) {
    light_kept[4] = float4(AmbientCubeMean() * sun[uint2(4, 0)].w, 1.f);  // for the helper's log at a freeze
    SolveLightFit();
    [unroll]
    for (uint sum = 0u; sum < 12u; ++sum) {
      light_fit[sum] = 0u;
    }
  }
  if (entry >= CACHE_ENTRIES || cache_keys[entry] == 0u) return;
  // A colour the last update carried over from another cell size stands from now on (rt_sharc_update.hlsli).
  const uint2 carried = cache_albedo[entry];
  if (carried.x != 0u && (carried.x >> 24) == 0u) cache_albedo[entry] = uint2(carried.x | (255u << 24), carried.y);
  const uint count = cache_sums[entry * 4u + 3u];
  const uint owner = cache_owners.Load(entry * 4u);
  float4 kept = cache_radiance[entry];
  float unseen = (count != 0u) ? 0.f : max((float)frame + 1.f - max(kept.w, (float)cache_albedo[entry].y), 0.f);
  if (count != 0u) {
    const float3 mean = float3(cache_sums[entry * 4u], cache_sums[entry * 4u + 1u], cache_sums[entry * 4u + 2u]) / (CACHE_SCALE * count);
    kept = float4((kept.w > 0.f) ? lerp(kept.rgb, mean, CACHE_BLEND) : mean, (float)frame + 1.f);
    cache_radiance[entry] = kept;
    cache_sums[entry * 4u] = 0u;
    cache_sums[entry * 4u + 1u] = 0u;
    cache_sums[entry * 4u + 2u] = 0u;
    cache_sums[entry * 4u + 3u] = 0u;
#if !defined(MUTANT_OLD_LIGHT_STAYS)  // tests only
  } else if (owner != 0u && kept.w > 0.f) {
    cache_radiance[entry] = 0.f;  // seen, its light not worked out: no old light for a pass that asks later
#endif
  }
#if defined(MUTANT_BASE_BY_LIGHT)  // tests only
  const bool owned = owner != 0u && count != 0u;
#else
  const bool owned = owner != 0u;
#endif
  if (owned) {
    // Its base colour from its owner's pixel (the guides' at the fill's bounce texel).
    const uint2 cell = uint2(~owner % bounce_width, ~owner / bounce_width);
    const uint3 bytes = (uint3)(saturate(guide_albedo[min(cell * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u)].rgb) * 255.f + 0.5f);
    cache_albedo[entry] = uint2(bytes.r | (bytes.g << 8) | (bytes.b << 16) | (255u << 24), frame + 1u);
    cache_owners.Store(entry * 4u, 0u);
    unseen = 0.f;  // its base colour was asked for in this frame
  } else if (unseen > min(CACHE_LIFETIME, (float)cache_owners.Load(CACHE_ROOM))) {
    cache_keys[entry] = 0u;
    cache_radiance[entry] = 0.f;
    cache_albedo[entry] = 0u;
    return;
  }
  if ((entry & 63u) == 0u) {
    cache_owners.InterlockedAdd(CACHE_ROOM + 4u + min((uint)unseen / CACHE_AGE_STEP, CACHE_AGES - 1u) * 4u, 1u);
  }
}
