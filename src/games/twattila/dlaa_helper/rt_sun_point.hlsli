/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where a ray toward the sun aims. A file of its own: rt_path.hlsli's libraries emit functions they do not use too, so it is not
// in rt_light_point.hlsli. After rt_scene.hlsli.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_POINT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_POINT_HLSLI_

// The direction to the point `uv` of the sun's disk around `centre`, evenly over it: rt_sun_pixel.hlsli's.
float3 SunLightPoint(float3 centre, float2 uv) {
  return (sun_cone > 0.f) ? normalize(centre + DiskPoint(centre, sun_cone, uv)) : centre;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_POINT_HLSLI_
