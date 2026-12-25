/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's object motion (placed_motion.hpp): the motion shaders' shared code.
#define MOTION_OWN_CLOCK  // spells scroll by their instance's own clock (POSITION6.w)
#define MOTION_OWN_TURN  // several of one mesh stand at one place, each turned its own way (the campaign map's banners)
#define MOTION_PLACEMENT_REACH 3.f  // no soldiers among them [NV: RTX Remix rtx_options.h:527 uniqueObjectDistance, 300 cm]
#include "./placement_table.h"
#include "../twattila/motion.hlsli"
