/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The temporal pass with what it works out kept beside its store (last_scene.hpp T-1, T-2, T-2c): the light of last frame's path as it
// was stored and traced anew, and with -D LAB_KEPT_WAY_TRACED that path's way back in last frame's scene beside its stored target. Rows,
// four a pixel:
//   [0] age, surfaces the light meets past the point (-1: the light is the point, or no triangle), light (0 a lamp, 1 the sun, 2 the
//       sky), 1 there is such a path | 2 its light is traced anew | 4 through a leaf | 8 chosen, its way back known | 16 on a cluster
//   [1] the light: the farthest channel's |anew / stored - 1|, what is allowed for the stored point's place; the target: |traced /
//       stored - 1|, and what is allowed for that place there
//   [2] |the two ways' factors' product - 1|, the stored light, the pixel's rays into today's scene, into last frame's
//   [3] the way back's receiver: its cosine toward the point, the point's vertex number; what [1].y is with each hit's slope counted

static uint pt_note_rays_today = 0u;
static uint pt_note_rays_last = 0u;
static bool pt_note_forward = true;
static bool pt_note_anew = false;
static float3 pt_note_light;
static float3 pt_note_way;
static float3 pt_note_normal;
static float pt_note_leaving_way = 0.f;
static float pt_note_slopes = 1.f;
static float pt_note_back_jacobian = 0.f;
static float pt_note_numerator = 0.f;

#define PT_NOTE(what, value)      PT_NOTE_##what(value)
#define PT_NOTE_rays_today(value) pt_note_rays_today += value;
#define PT_NOTE_rays_last(value)  pt_note_rays_last += value;
#define PT_NOTE_path(value)       if (!pt_asks_last) PtNotePath(value);
#define PT_NOTE_light_anew(value) \
  if (!pt_asks_last) {            \
    pt_note_light = value;        \
    pt_note_anew = true;          \
  }
#define PT_NOTE_last_way(value)    if (!pt_asks_last) pt_note_way = value;
#define PT_NOTE_last_normal(value) if (!pt_asks_last) pt_note_normal = value;
#define PT_NOTE_leaving_way(value) if (!pt_asks_last) pt_note_leaving_way = value;
#define PT_NOTE_met_cosine(value)  if (!pt_asks_last) pt_note_slopes /= max(value, 1.0e-3f);
#define PT_NOTE_last_receiver(value)     pt_note_receiver = value;
#define PT_NOTE_way_back_jacobian(value) pt_note_back_jacobian = value;
#define PT_NOTE_way_back(value)          pt_note_numerator = value;

#define PT_LAST_NUMBERS
#define PT_LAST_SCENE_BUILD
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"

static RTXDI_PTReservoir pt_note_kept;
static bool pt_note_there = false;
static RAB_Surface pt_note_receiver;
void PtNotePath(RTXDI_PTReservoir path) {
  pt_note_kept = path;
  pt_note_there = path.weightSum > 0.f;
}

#define main TemporalMain
#include "../../src/games/twattila/dlaa_helper/rt_pt_temporal.hlsl"
#undef main

RWStructuredBuffer<float4> picture_rows : register(u204);

[numthreads(RTXDI_BOILING_FILTER_GROUP_SIZE, RTXDI_BOILING_FILTER_GROUP_SIZE, 1)]
void main(uint2 pixel : SV_DispatchThreadID, uint2 local_index : SV_GroupThreadID) {
  TemporalMain(pixel, local_index);
  if (any(pixel >= uint2(width, height))) return;
  float4 rows[4] = {{0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, float(pt_note_rays_today), float(pt_note_rays_last)}, {0.f, 0.f, 0.f, 0.f}};
  if (pt_note_there) {
    const RTXDI_PTReservoir kept = pt_note_kept;
    const bool on_triangle = kept.body.w != 0u;
    const bool behind = on_triangle && dot(OctahedralDecode(kept.arriving), kept.worldNormal) < 0.f;
    // The kept place is off by as much as half a step of its barycentrics along both edges, `coarse` the longest edge's whole step.
    float coarse = 0.f;
    if (on_triangle) {
      float3x4 to_world = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
      uint record = body_map.Load(BODY_MAP_FIRST_CLUSTER_RECORD) + (kept.body.x & ~BODY_CLUSTER);
      if ((kept.body.x & BODY_CLUSTER) == 0u) {
        const uint set = body_map.Load(BODY_MAP_PLACED_LAST) & 1u;
        to_world = float3x4(asfloat(scene_instances[set].Load4(kept.body.x * 64u)), asfloat(scene_instances[set].Load4(kept.body.x * 64u + 16u)),
                            asfloat(scene_instances[set].Load4(kept.body.x * 64u + 32u)));
        record = scene_instances[set].Load(kept.body.x * 64u + 48u) & 0xFFFFFFu;
      }
      const uint at = (records[record].y + kept.body.y) * 36u;
      const float3 v0 = asfloat(position_pool.Load3(at));
      const float3 v1 = asfloat(position_pool.Load3(at + 12u));
      const float3 v2 = asfloat(position_pool.Load3(at + 24u));
      coarse = max(length(mul((float3x3)to_world, v1 - v0)), max(length(mul((float3x3)to_world, v2 - v1)), length(mul((float3x3)to_world, v0 - v2)))) / 65535.f;
    }
    const int past = on_triangle ? int(kept.pathLength - kept.rcVertexLength) - 1 : -1;
    const bool lamp = on_triangle && kept.light < PT_SUN_LIGHT;
    // A lamp's light goes by its distance and its cosine at the last surface, which the kept direction's roundings move too.
    float allowed = 1.0e-4f;
    if (lamp) {
      allowed += 3.f * (coarse + 6.0e-5f * pt_note_leaving_way) / max(length(pt_note_way) * abs(dot(normalize(pt_note_way), pt_note_normal)), 1.0e-6f);
    }
    rows[0] = float4(kept.age, past, lamp ? 0.f : (on_triangle && kept.light == PT_SUN_LIGHT) ? 1.f : 2.f,
                     1.f + (pt_note_anew ? 2.f : 0.f) + (behind ? 4.f : 0.f) + (((kept.body.x & BODY_CLUSTER) != 0u && on_triangle) ? 16.f : 0.f));
    if (pt_note_anew) {
      const float3 off = abs(pt_note_light - kept.radiance) / max(kept.radiance, 1.0e-20f);
      rows[1].x = max(off.x, max(off.y, off.z));
      rows[2].y = RTXDI_Luminance(kept.radiance);
    }
    rows[1].y = allowed;
    rows[3].z = 1.0e-4f + (allowed - 1.0e-4f) * pt_note_slopes;
    if (pt_chosen_kept && (g_Const.flags & PT_LAST_SCENE) != 0u && RTXDI_Luminance(pt_kept_target) > 0.f) {
      rows[0].w += 8.f;
      const float traced = (pt_note_back_jacobian > 0.f) ? pt_note_numerator / pt_note_back_jacobian : 0.f;
      rows[1].z = abs(traced / RTXDI_Luminance(pt_kept_target) - 1.f);
      // The receiver sees the point the same way: by its distance and its cosine there.
      const float3 way = EyePlace(kept.translatedWorldPosition) - pt_today.position;
      rows[1].w = allowed + 3.f * coarse / max(length(way) * abs(dot(normalize(way), pt_today.normal)), 1.0e-6f);
      const float3 back = EyePlace(kept.translatedWorldPosition) - pt_note_receiver.position;
      rows[3].xy = float2(abs(dot(normalize(back), pt_note_receiver.normal)), kept.rcVertexLength);
      rows[2].x = abs(pt_note_back_jacobian * pt_kept_jacobian - 1.f);
    }
  }
  [unroll]
  for (uint row = 0u; row < 4u; ++row) picture_rows[(pixel.y * width + pixel.x) * 4u + row] = rows[row];
}
