/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where a ray toward a torch aims: a point of the sphere the torch is, never its centre. The one place that picks it (the
// picker's rays now; rt_lights, rt_path and the DI passes can take it over). After rt_scene.hlsli.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_POINT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_POINT_HLSLI_

// A point of the sphere of `radius` round `center`, on the side `origin` sees, even over the solid angle it covers there;
// `random` in 0-1 each. The game's light is the same for every point (its shader takes it from the centre): the sphere's
// even radiance over this even chance.
// [NV: RTXPT Rtxpt\Shaders\PathTracer\Lighting\PolymorphicLight.hlsli:107 SphereLight::CalcSample; a radius of 0: :278
// PointLight::CalcSample, the centre.]
// `chance`: the point's, over the solid angle (RTXPT's SolidAnglePdf; 1 for the centre, as there).
// From inside the sphere: its centre [NV: the forest sample's shaders/scene/light_sampling.h:44-46, "Inside (or on) the sphere
// there is no silhouette: light from its center."; RTXPT gives none there]. A `real` light's sphere shrinks there instead, so
// `origin` is never in it (torch_falloff.hlsli TorchSeenRadiusSquared). `origin`: the place the light is taken at.
float3 LightPoint(float3 origin, float3 center, float radius, float2 random, bool real, out float chance) {
  chance = 1.f;
  const float3 to_center = center - origin;
  const float distance_squared = dot(to_center, to_center);
  const float radius_squared = (real ? TorchSeenRadiusSquared(distance_squared, radius) : (radius * radius));
  if (!(radius > 0.f) || !(distance_squared > radius_squared)) return center;
  const float center_distance = sqrt(distance_squared);
  const float3 axis = to_center / center_distance;
  const float edge_cosine = sqrt(1.f - radius_squared / distance_squared);
  // 1 - edge_cosine without the loss of its last digits for a small or far torch, and the point's 1 - cosine from it: a cosine
  // near 1 has few float steps (0.25 m at 60 m: 145 between axis and edge), some of its points fell outside the sphere's cone.
  // [NV: Falcor 2 slang/falcor2/utils/math/warp.slang:541-545 takes the sine from 1 - cosine so.]
  const float edge_share = radius_squared / ((1.f + edge_cosine) * distance_squared);
  chance = 1.f / (6.28318531f * edge_share);
  const float share = edge_share * (1.f - random.y);
  const float cosine = 1.f - share;
  const float sine_squared = share * (2.f - share);
  // DiskPoint's point of the unit disk at that angle is the direction's part across the axis.
  const float3 direction = axis * cosine + DiskPoint(axis, 1.f, float2(sine_squared, random.x));
  return origin + direction * (center_distance * cosine - sqrt(max(radius_squared - distance_squared * sine_squared, 0.f)));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_POINT_HLSLI_
