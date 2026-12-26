/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A torch as a real light, as RTX Remix makes one of an old game's point light: a sphere whose brightness is a least-squares
// fit of the game's own curve, then 1 / distance^2 without an end [NV: dxvk-remix src/dxvk/rtx_render/rtx_light_utils.cpp:29-83
// leastSquareIntensity, :122-181 calculateIntensity]. [OURS: the game's curve stands in that fit where NVIDIA has
// 1 / (a2 x^2 + a1 x + a0): the game's lights have no such three numbers, all its point-light shaders use (1 - d / r)^2 or
// 1 - d / r (tw_point_light.hlsli).] Everything per colour as the add-on sends it. For fxc (SM4, SM5) and dxc (SM6) alike.
#ifndef SRC_GAMES_TWATTILA_TORCH_FALLOFF_HLSLI_
#define SRC_GAMES_TWATTILA_TORCH_FALLOFF_HLSLI_

static const uint TORCH_REAL = 8u;                    // dlaa_bridge.h RT_LIGHT_REAL, a bit of a light's kind byte
// Remix's fit x 0.01 x 255 / pi, over the reach squared (test/tw_torch_real works both out from its five samples). The 1 / pi
// is the matte surface's, which the game's light shaders leave out.
static const float TORCH_FIT_SMOOTH = 0.0131040977f;
static const float TORCH_FIT_LINEAR = 0.0256234743f;

// Whether a lamp of `colour` (with the game's diffuse scale) gives any light: one darker than 1 / 255 gives none
// [NV: rtx_light_utils.cpp:141].
bool TorchGivesLight(float3 colour) {
  return max(colour.r, max(colour.g, colour.b)) >= 1.f / 255.f;
}

// The sphere's radius, squared, as a surface sees it: from inside the sphere or right at it the sphere shrinks to just under the
// distance and gives the same light in all, so no wall it cuts is dark or has a ring [NV: Falcor 2
// slang/falcor2/render/lights/sphere_light.slang:22-29, :60-75, its virtual sphere shrinking].
float TorchSeenRadiusSquared(float distance_squared, float radius) {
  return min(radius * radius, 0.99f * distance_squared);
}

// The light per colour toward the sphere's centre, no angle: fit x reach^2 / distance^2, whatever the radius. None within 1 mm
// [OURS: a guard, there is no direction at the centre; Falcor 2's is at 1 micrometre, there :66].
float TorchFalloff(bool linear_falloff, float light_distance, float reach) {
  if (!(light_distance > 1e-3f)) return 0.f;
  return (linear_falloff ? TORCH_FIT_LINEAR : TORCH_FIT_SMOOTH) * reach * reach / (light_distance * light_distance);
}

// The same toward a point of the sphere that rt_light_point.hlsli LightPoint picked: the sphere's radiance over the point's
// chance, the radius cancelled [NV: RTXPT Rtxpt/Shaders/PathTracer/Lighting/PolymorphicLight.hlsli:107-172]. Times the point's
// angle its mean over a sphere above the horizon is TorchFalloff times the centre's.
float TorchFalloffAtPoint(bool linear_falloff, float center_distance, float reach, float radius) {
  const float distance_squared = max(center_distance * center_distance, 1e-6f);  // TorchFalloff's 1 mm
  return TorchFalloff(linear_falloff, center_distance, reach) * 2.f
         / (1.f + sqrt(1.f - TorchSeenRadiusSquared(distance_squared, radius) / distance_squared));
}

// The most one lobe of one light sample may bring, as a luminance, in the lit scene's own unit (after the game's diffuse scale,
// before exposure); the colour stays. The share of `light` that is kept [NV: dxvk-remix src/dxvk/rtx_render/rtx_options.h:337
// fireflyFilteringLuminanceThreshold; src/dxvk/shaders/rtx/utility/common.slangh:37-48 fireflyFiltering].
// TORCH_SAMPLE_UNCUT (tests only): all of it, to compare with the exact light.
static const float TORCH_SAMPLE_MOST = 1000.f;
float TorchSampleShare(float3 light) {
#if defined(TORCH_SAMPLE_UNCUT)
  return 1.f;
#else
  const float luminance = dot(light, float3(0.2126f, 0.7152f, 0.0722f));
  return (luminance > TORCH_SAMPLE_MOST) ? (TORCH_SAMPLE_MOST / luminance) : 1.f;
#endif
}
float3 TorchSampleKept(float3 light) { return light * TorchSampleShare(light); }

// The unit of real torches' light in the smoke's store of half floats: the game's x 1 / 64. The game's HDR lays 0.004 on its light, so the limit above
// stands at 250,000 there, past a half float's 65,504; here at 3,906, and a pure blue's Co at 27,100. A power of two: no digit is lost.
static const float SMOKE_REAL_UNIT = 1.f / 64.f;

// Red, green and blue out of the brightness (Rec. 709's weights), Co and Cg that the smoke's store of light keeps.
float3 SmokeStoredColour(float3 stored) {
  const float middle = stored.x - 0.1404f * stored.y - 1.4304f * stored.z;  // of red and blue
  return max(middle + float3(stored.y, 2.f * stored.z, -stored.y), 0.f);
}

#endif  // SRC_GAMES_TWATTILA_TORCH_FALLOFF_HLSLI_
