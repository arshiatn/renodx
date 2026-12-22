/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// late_light.hpp's constants (Constants there).
cbuffer late_light : register(b8)
{
  float3 camera_position;
  uint blended;  // 1: the game blends what it draws late into its light buffer
}
