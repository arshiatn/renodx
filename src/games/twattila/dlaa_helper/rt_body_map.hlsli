/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// body_map as its writers see it (rt_body_map.h; rt_compact, rt_place with -D BODIES, rt_body_links).
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_MAP_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_MAP_HLSLI_

#include "./rt_body_map.h"

RWByteAddressBuffer body_map_out : register(u175);
Texture2D<uint> body_answers : register(t39);

// Where a number's pair {last -> this, this -> last} lies.
uint BodyPairAt(uint number) {
  return ((number & BODY_CLUSTER) != 0u) ? BODY_MAP_CLUSTERS + (number & ~BODY_CLUSTER) * BODY_PAIR_BYTES : BODY_MAP_PLACED + number * BODY_PAIR_BYTES;
}
uint BodySoldierAt(uint list, uint record) {
  return BODY_MAP_SOLDIERS + (list * BODY_SOLDIER_ROOM + record) * 8u;
}
uint BodyRigidAt(uint list, uint record) {
  return BODY_MAP_RIGID + (list * BODY_RIGID_ROOM + record) * 4u;
}
uint BodyAnswer(uint first_row, uint record) {
  return body_answers[uint2(record % BODY_ANSWERS_WIDTH, first_row + record / BODY_ANSWERS_WIDTH)];
}
// `now` in this scene is last frame's `last`. Both halves hold BODY_NONE before; where two share one, the lowest number stays, so two
// runs of one frame give the same table. A reader takes `now` for known only where BodyNow(BodyLast(now)) == now.
void BodyLink(uint last, uint now) {
  body_map_out.InterlockedMin(BodyPairAt(last), now);
  body_map_out.InterlockedMin(BodyPairAt(now) + 4u, last);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_BODY_MAP_HLSLI_
