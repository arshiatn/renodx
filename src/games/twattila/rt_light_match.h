/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// How a drawn light finds its record among the frame's traced ones: the light shaders' rule (rt_local_lights.hlsli) and the
// pick's, which lists the lights that rule can't tell apart together (light_stacks.hpp). The same text is HLSL and C++.
// src: spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md RAB_TranslateLightIndex: each light has its own identity in every
// pass.
// [OURS: the game's light draws carry no index into the list, its records are a few frames old] the identity is the place
// and the reach.
#ifndef SRC_GAMES_TWATTILA_RT_LIGHT_MATCH_H_
#define SRC_GAMES_TWATTILA_RT_LIGHT_MATCH_H_

// Metres. [OURS: 0.25 m: a carried torch moves that far in the records' few frames; within 1 cm only, its shadow went.]
static const float RT_LIGHT_MATCH_DISTANCE = 0.25f;
// A share of the longer reach. A torch is two lights at one place, 0.62 apart (12-18 light logs, night1 and
// Constantinople: torches only); a burning house has 2 to 6 at one place with nearly the same reach.
static const float RT_LIGHT_MATCH_REACH = 0.3f;
// A fire's reach changes by up to this share in the records' few frames (99 of 100 there).
static const float RT_LIGHT_REACH_FLICKER = 0.22f;

#endif  // SRC_GAMES_TWATTILA_RT_LIGHT_MATCH_H_
