/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// aa_dlaa_prepare with the change of the view depth in the motion's third channel, for a host whose moving draws write theirs
// (object_motion.hpp KnowsPast) and a share with four channels (dlaa_bridge.hpp PrepareOptions::motion_depth).
#define MOTION_WITH_DEPTH
#include "./aa_dlaa_prepare.cs_5_0.hlsl"
