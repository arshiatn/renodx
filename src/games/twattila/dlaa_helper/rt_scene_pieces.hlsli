/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The corners of everything that moves, where they were streamed, in the numbers of rt_corner_places.h.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_PIECES_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_PIECES_HLSLI_

#include "./rt_corner_places.h"

// 16 bytes a corner: x, y, z, and a leaf's UV as two halves or a soldier's cut (../rt_capture.hlsli RtSevered). The helper's own
// two, the game's, then the see-through layers' [NV: RTXPT DonutGeometryHelpers.hlsli:149-150: raw buffers of one array, by a non-uniform index].
ByteAddressBuffer scene_pieces[CORNER_PIECES] : register(t53);

// The four words of the corner at `place`.
uint4 SceneCorner(uint place) {
  return scene_pieces[NonUniformResourceIndex(place >> CORNER_PIECE_SHIFT)].Load4((place & CORNER_IN_PIECE) * 16u);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SCENE_PIECES_HLSLI_
