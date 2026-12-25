/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The size of Attila's placement table here, for both of its sides: motion.hlsli's shaders and placed_motion.hpp, which makes it. Some hundred
// things at most (98 traces: 50 a frame), not an army: 32,768 places, 4.5 MB with last frame's. 32 a cell: a cell is 6 m wide with the reach of
// 3 m, and one spell starts many waves at one place (OP-393: Attila's numbers).
#ifndef SRC_GAMES_TWWARHAMMER3_PLACEMENT_TABLE_H_
#define SRC_GAMES_TWWARHAMMER3_PLACEMENT_TABLE_H_

#define MOTION_PLACEMENT_CELLS 1024u  // a power of two
#define MOTION_PLACEMENT_SLOTS 32u

#endif  // SRC_GAMES_TWWARHAMMER3_PLACEMENT_TABLE_H_
