/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The battle sea's motion (Attila's ocean.hlsl 0xAB20418F, The Dawnless Days' 0xF80C6EEE): its vertices are made by the CPU each
// frame on spokes and rings round a middle that goes with the camera, so a vertex number is another piece of water a frame later.
// What names the water is its resting place (POSITION1.xz: the waves, the normals and the foam are all read there). As NVIDIA's
// RTX Mega Geometry sample finds a surface that is cut into other triangles every frame (demo/shaders/motion_vectors.hlsl:122-156:
// last frame's surface at the pixel's own surface place): the draw leaves each pixel's resting place (motion_draw_ocean_sea.vs),
// and motion_sea_pixels.cs takes last frame's drawn surface there.
#ifndef SRC_GAMES_TWATTILA_MOTION_SEA_HLSLI_
#define SRC_GAMES_TWATTILA_MOTION_SEA_HLSLI_

// A sea pixel's stored depth until the pass has run: -2 - its depth (a soldier's: 2 + it, soldier_pixels.cs; motions: -1 to 1). Read
// by nobody else: MotionDepthMatches refuses it, so without the pass the pixel has the camera's motion.
// What stands says so below -2 too (dxbc.hpp STANDING_WORD: its depth times 2^128, below -4 from a depth of 2^-126 on): no sea.
static const float MOTION_SEA_MARK = 2.f;
static const float MOTION_SEA_LAST = -4.f;

#endif  // SRC_GAMES_TWATTILA_MOTION_SEA_HLSLI_
