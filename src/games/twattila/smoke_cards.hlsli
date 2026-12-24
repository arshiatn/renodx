/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_GAMES_TWATTILA_SMOKE_CARDS_HLSLI_
#define SRC_GAMES_TWATTILA_SMOKE_CARDS_HLSLI_

// Smoke shadows without rays (smoke_map.hpp) with the game's own pictures: a puff as its card facing the sun, in the place of
// SmokePuff's round one.
#include "./smoke_map.hlsli"

struct SmokeCardPuff
{
  float3 place;       // its card's middle along right, up and toward the sun
  float opacity;      // before the picture (0: none)
  float2 side;        // half the card along right and up: the picture's u
  float2 height;      // against its v
  float4 cell;        // the picture's corner and size
  float2 next_cell;
  float radius;       // metres: half the soft sphere the light goes through
  float slice;        // of the game's particle pictures, and the two cells' mix after the point (-1: no picture, all of the card)
};

#endif  // SRC_GAMES_TWATTILA_SMOKE_CARDS_HLSLI_
