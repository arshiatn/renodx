/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// motion_draw_ocean_tdd with the sea's resting places (motion_sea.hlsli) for object_motion.hpp's MotionKind::SEA.
#include "./motion_past.hlsli"
#define MOTION_SEA
#include "./motion_sea.hlsli"

#include "./motion_draw_ocean_tdd.vs_4_0.hlsl"
