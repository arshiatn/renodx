/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which banner of last frame each banner of a draw was: nothing in the game's data names one. Of the same indices, pictures and
// colour, the nearest within 3 m, the closest pairs first and each of last frame's once [NV: RTX Remix
// rtx_draw_call_tracker.cpp:232-360 (materialHash, sourceVertexBufferAddress, frameLastSeen), :651-737 repairCluster;
// rtx.uniqueObjectDistance 300 cm (Remix docs, Game Setup): a battle's unit is a metre]. One thread, as repairCluster: each
// banner keeps its nearest and looks again only when another one took it.
#include "./motion_banner.hlsli"

cbuffer BannerDraw : register(b0)
{
  uint g_first;       // this draw's banners in t_banners, t_records, t_rw_matches
  uint g_count;
  uint g_last_count;  // 0: no last frame
  uint g_group;
};
struct BannerRecord {
  float fade;
  float mixed;
  float3 colour;
  float alpha;
};
StructuredBuffer<BannerMatrix> t_banners : register(t0);
StructuredBuffer<BannerRecord> t_records : register(t1);
StructuredBuffer<BannerMatrix> t_last_banners : register(t2);
StructuredBuffer<BannerRecord> t_last_records : register(t3);
StructuredBuffer<BannerInfo> t_last_infos : register(t4);
RWBuffer<uint> t_rw_matches : register(u0);
RWBuffer<uint> t_rw_taken : register(u1);  // last frame's banners that already are one of this frame's

static const float REACH = 3.f;
static const float FAR_AWAY = 3.402823466e+38f;
static const uint NONE = 0xFFFFFFFFu;
static const uint LOOK = 0xFFFFFFFEu;  // not looked for yet

groupshared float3 s_last_place[BANNERS];
groupshared float3 s_last_colour[BANNERS];
groupshared uint s_last_free[BANNERS];
groupshared float3 s_place[BANNERS];
groupshared float3 s_colour[BANNERS];
groupshared uint s_nearest[BANNERS];  // last frame's banner (NONE: there is none, or it has its own)
groupshared float s_apart[BANNERS];   // their distance squared

[numthreads(1, 1, 1)]
void main()
{
  const uint count = min(g_count, BANNERS);
  const uint last_count = min(g_last_count, BANNERS);
  uint last;
  [loop]
  for (last = 0u; last < last_count; ++last) {
    s_last_place[last] = t_last_banners[last].rows[3].xyz;
    s_last_colour[last] = t_last_records[last].colour;
    s_last_free[last] = (t_last_infos[last].group == g_group && t_rw_taken[last] == 0u) ? 1u : 0u;
  }
  uint banner;
  [loop]
  for (banner = 0u; banner < count; ++banner) {
    s_place[banner] = t_banners[g_first + banner].rows[3].xyz;
    s_colour[banner] = t_records[g_first + banner].colour;
    s_nearest[banner] = LOOK;
    t_rw_matches[g_first + banner] = 0u;
  }
  [loop]
  for (uint pairs = 0u; pairs < count; ++pairs) {
    uint closest = NONE;
    float closest_apart = FAR_AWAY;
    [loop]
    for (banner = 0u; banner < count; ++banner) {
      uint nearest = s_nearest[banner];
      if (nearest == LOOK || (nearest != NONE && s_last_free[nearest] == 0u)) {
        nearest = NONE;
        float nearest_apart = REACH * REACH;
        [loop]
        for (last = 0u; last < last_count; ++last) {
          const float3 away = s_place[banner] - s_last_place[last];
          const float apart = dot(away, away);
          if (s_last_free[last] != 0u && apart <= nearest_apart && all(s_colour[banner] == s_last_colour[last])) {
            nearest_apart = apart;
            nearest = last;
          }
        }
        s_nearest[banner] = nearest;
        s_apart[banner] = nearest_apart;
      }
      if (nearest != NONE && s_apart[banner] < closest_apart) {
        closest_apart = s_apart[banner];
        closest = banner;
      }
    }
    if (closest == NONE) break;
    const uint taken = s_nearest[closest];
    s_last_free[taken] = 0u;
    s_nearest[closest] = NONE;
    t_rw_matches[g_first + closest] = taken + 1u;
    t_rw_taken[taken] = 1u;
  }
}
