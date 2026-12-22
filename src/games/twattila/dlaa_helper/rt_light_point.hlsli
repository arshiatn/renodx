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
// [OURS: from inside the sphere the centre: RTXPT gives no light there, the game lights such a surface.] A `real` light
// (torch_falloff.hlsli) stays there as bright as at its radius [NV: the forest sample's shaders/scene/light_sampling.h:133,
// max(distance^2, radius^2)]: its radiance over this chance, 1 / pi, is that light.
float3 LightPoint(float3 origin, float3 center, float radius, float2 random, bool real, out float chance) {
  chance = (real && radius > 0.f) ? 0.318309886f : 1.f;
  const float3 to_center = center - origin;
  const float distance_squared = dot(to_center, to_center);
  const float radius_squared = radius * radius;
  if (!(radius > 0.f) || !(distance_squared > radius_squared)) return center;
  const float center_distance = sqrt(distance_squared);
  const float3 axis = to_center / center_distance;
  const float edge_cosine = sqrt(1.f - radius_squared / distance_squared);
  // 1 - edge_cosine without the loss of its last digits for a small or far torch.
  chance = (1.f + edge_cosine) * distance_squared / (6.28318531f * radius_squared);
  const float cosine = lerp(edge_cosine, 1.f, random.y);
  const float sine_squared = max(1.f - cosine * cosine, 0.f);
  // DiskPoint's point of the unit disk at that angle is the direction's part across the axis.
  const float3 direction = axis * cosine + DiskPoint(axis, 1.f, float2(sine_squared, random.x));
  return origin + direction * (center_distance * cosine - sqrt(max(radius_squared - distance_squared * sine_squared, 0.f)));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_POINT_HLSLI_
