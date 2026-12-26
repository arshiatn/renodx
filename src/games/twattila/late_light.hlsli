/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// late_light.hpp's constants (Constants there).
static const uint LATE_BLENDED = 1u;     // the game blends what it draws late into its light
static const uint LATE_HALF_STEPS = 2u;  // the light is R11G11B10_FLOAT
static const uint LATE_SOLID = 4u;       // solid things (ropes, nets, what fades): fully lit without an answer

cbuffer late_light : register(b8)
{
  float3 camera_position;
  uint late_flags;  // LATE_*
}
