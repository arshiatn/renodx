/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// R-2538 step 1: what step 2 brings to the add-on. run.ps1 puts this in front of each blur shader; step 2 defines
// RENODX_ATTILA_REFLECT in twattila/shared.h and moves RtTracedHere into rt_reflection.hlsli, and this file goes.
#define RENODX_ATTILA_REFLECT
#include "rt_reflection.hlsli"

bool RtTracedHere(float2 render_pixel, float roughness) {          // the rays' own light stands here
  if (rt_reflection_flags.y != 0u) return t_rt_reflection.Load(int3(render_pixel, 0)).a > 0.5f;
  return roughness <= RT_REFLECTION_ROUGH_LIMIT;                   // the split, as before
}
