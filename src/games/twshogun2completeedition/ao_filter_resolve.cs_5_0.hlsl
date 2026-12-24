/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's AO filter, Temporal Smoothing (twattila/ao_filter.hpp), NVIDIA's form, by the game's own motion vectors.
#define AO_FILTER_TILE
#define AO_FILTER_GAME_MOTION
#include "../twattila/ao_filter_resolve.cs_5_0.hlsl"
