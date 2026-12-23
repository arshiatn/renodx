/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// How a drawn light finds its record among the frame's traced ones: the light shaders' rule (rt_local_lights.hlsli) and the
// pick's, which lists the lights that rule can't tell apart together (light_stacks.hpp). The same text is HLSL and C++.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md RAB_TranslateLightIndex: each light has its own identity in every
// pass.
// [OURS: the game's light draws carry no index into the list, its records are a few frames old] the identity is the place
// and the reach; with the whole list (rt_light_table.h) the place alone.
#ifndef SRC_GAMES_TWATTILA_RT_LIGHT_MATCH_H_
#define SRC_GAMES_TWATTILA_RT_LIGHT_MATCH_H_

// Metres. [OURS OP-023: 0.25 m; within 1 cm only, a moving torch lost its shadow. A drawn light past it keeps the game's own light,
// beside the picker's at its old place. In the ten light logs of 12-23 no torch was carried so far in the records' 3 frames; those that
// swing move 3.9 cm a frame at most.]
static const float RT_LIGHT_MATCH_DISTANCE = 0.25f;
// A share of the longer reach. A torch is two lights at one place, 0.62 apart; a burning house has up to 6 at one place,
// each with a reach that pulses on its own (12-18 light logs: Constantinople has torches only, night1 torches and one
// burning fire, 4 to 6 lights of 1.5 to 4.0 m).
static const float RT_LIGHT_MATCH_REACH = 0.3f;
// A fire's reach changes by up to this share in the records' few frames (that fire: 0.12 at most in 4 frames, 0.225 in 8).
static const float RT_LIGHT_REACH_FLICKER = 0.22f;

#endif  // SRC_GAMES_TWATTILA_RT_LIGHT_MATCH_H_
