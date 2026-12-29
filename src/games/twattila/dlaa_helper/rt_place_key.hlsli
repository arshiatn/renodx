/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The key of a placed thing in rt_place.cs_6_5.hlsl's table, by which rt_fire_inputs.hlsli finds it again.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PLACE_KEY_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PLACE_KEY_HLSLI_

// A desc's key: its record and its place in centimetres; grass's across only, in 10 cm cells (its blades' shrink with the
// camera's distance lifts it: a moving camera made a new key at each placement, its kept copy stayed beside the new one,
// twice the grass in the shadows and in every ray's TLAS until it stopped, ATN's debug33).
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

uint2 PlaceKey(uint record, float3 position, bool grass) {
  return CellKey(record, grass ? int3(floor(float3(position.x, 0.f, position.z) * 10.f)) : int3(floor(position * 100.f)));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_PLACE_KEY_HLSLI_
