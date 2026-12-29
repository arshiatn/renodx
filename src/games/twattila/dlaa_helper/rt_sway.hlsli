/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War ray tracing's swaying placed instances left still (Swaying Shadows Range, Off-Screen Sway: Experimental,
// dlaa_helper/rt_d3d12.hpp): rt_compact.cs_6_5.hlsl leaves out the swaying copy of an instance SwayTraced turns down,
// rt_place.cs_6_5.hlsl then shows its placed (still) copy instead of hiding it. Both ask with the instance's rows (its
// origin) and the same constants: no instance goes missing. Grass Ray Tracing Range (Experimental): both leave a grass
// instance past it out of the scene, swaying and still copies alike (InViewRange); Units Ray Tracing Range (Experimental):
// rt_compact.cs_6_5.hlsl leaves a unit's instance past it out (InViewRange at its first vertex).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SWAY_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SWAY_HLSLI_

static const uint SWAY_CUT = 1u;      // swaying copies left out past the range or the view
static const uint SWAY_IN_VIEW = 2u;  // swaying copies only near the view
static const uint SWAY_GRASS_FADE = 0xFC00u;  // bits 10 to 15: Grass Fades Out, percent of Grass Ray Tracing Range (0: a hard end)
static const float SWAY_VIEW_MARGIN = 16.f;  // metres outside the view's sides

// False: `world` is outside the view's four sides (from the view-projection's rows 0, 1 and 3) moved out by `margin`
// metres.
bool NearView(float4 world, float4 row0, float4 row1, float4 row3, float margin) {
  const float4 sides[4] = {row3 + row0, row3 - row0, row3 + row1, row3 - row1};
  [unroll]
  for (uint side = 0u; side < 4u; ++side) {
    if (dot(sides[side], world) < -margin * length(sides[side].xyz)) return false;
  }
  return true;
}

// True: a swaying instance at `origin` keeps its swaying copy: within `range` metres of the camera along the view (0:
// any) and, with SWAY_IN_VIEW, near the view.
bool SwayTraced(float3 origin, float4 row0, float4 row1, float4 row3, float range, uint flags) {
  const float4 world = float4(origin, 1.f);
  if (range > 0.f && abs(dot(row3, world)) > range) return false;
  return (flags & SWAY_IN_VIEW) == 0u || NearView(world, row0, row1, row3, SWAY_VIEW_MARGIN);
}

// True: a grass or unit instance at `origin` stays in the scene: within `range` metres of the camera along the view (the
// view-projection's row 3; 0: any). Its shadows farther off are a few pixels at most.
bool InViewRange(float3 origin, float4 row3, float range) {
  return range <= 0.f || abs(dot(row3, float4(origin, 1.f))) <= range;
}

// The key of a cell of a record's things.
// 64 bits, as the keys NVIDIA's hash grid stores and compares [NV: SHaRC HashGridCommon.h:179-197, :268-285]; there the cell
// itself, here two hashes of 32 of it (record and place take 92 bits). With one hash, 5 of 150,000 things at places by chance shared
// another's key and were left out of the rays, and things of one mesh at one height more often: the first hash gives up to half of such
// cells a twin a few hundred cells away, the two together none.
uint2 CellKey(uint record, int3 cell) {
  uint key = record * 0x9E3779B1u;
  key = (key ^ asuint(cell.x)) * 0x85EBCA77u;
  key = (key ^ asuint(cell.y)) * 0xC2B2AE3Du;
  key = (key ^ asuint(cell.z)) * 0x27D4EB2Fu;
  uint check = (record ^ 0x165667B1u) * 0x27D4EB2Fu;
  check = (check ^ (check >> 15) ^ asuint(cell.x)) * 0x9E3779B1u;
  check = (check ^ (check >> 15) ^ asuint(cell.y)) * 0x85EBCA77u;
  check = (check ^ (check >> 15) ^ asuint(cell.z)) * 0xC2B2AE3Du;
  return uint2(key ^ (key >> 15), check ^ (check >> 15)) | 1u;
}

// The same for a grass patch at `origin`, thinned out over the last part of its range (SWAY_GRASS_FADE of `flags`): each patch is kept or left
// out by a number of its own against how far into that part it stands, so none comes or goes while the camera stands still
// [NV: RTX Remix point_instancer_culling.comp.slang:74-87, off there by default (rtx.pointInstancer.fadeStartRadius 0)]. Her number is the copy's
// place in a list that never changes. [OURS: the game's lists change with the camera, so the patch's place is hashed instead, across only and in the
// 10 cm cells of rt_place.cs_6_5.hlsl PlaceKey, without its record: a patch's swaying copy has another record than its still one, and both must
// agree.] Units, and grass captured as drawn (rt_scene_data.cs_6_5.hlsl), have no number that stays with them: the hard end above.
bool GrassInRange(float3 origin, float4 row3, float range, uint flags) {
  if (!InViewRange(origin, row3, range)) return false;
  const float fade = float((flags & SWAY_GRASS_FADE) >> 10) * 0.01f;
  if (range <= 0.f || fade <= 0.f) return true;
  const float start = range * (1.f - fade);
  const uint hash = CellKey(0u, int3(floor(origin.x * 10.f), 0, floor(origin.z * 10.f))).x * 2654435761u;
  return float(hash & 0xFFFFu) / 65535.f >= (abs(dot(row3, float4(origin, 1.f))) - start) / (range - start);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SWAY_HLSLI_
