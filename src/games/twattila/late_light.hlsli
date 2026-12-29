/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// late_light.hpp's constants (Constants there).
static const uint LATE_BLENDED = 1u;     // the game blends what it draws late into its light
static const uint LATE_HALF_STEPS = 2u;  // the light is R11G11B10_FLOAT
static const uint LATE_SOLID = 4u;       // solid things (what fades): fully lit without an answer
static const uint LATE_BOUNCE = 8u;      // the rays' bounce comes on them
static const uint LATE_NO_AMBIENT = 16u;  // the game's ambient light is not in the pair
static const uint LATE_REFLECTION = 32u;  // the rays' reflection comes on them, and the game's environment is not in the pair
static const uint LATE_TORCHES = 64u;  // the path-traced torches come on them (the game has none there)

cbuffer late_light : register(b8)
{
  float3 camera_position;
  uint late_flags;  // LATE_*
  float bounce_strength;
  float3 late_fill;
}
