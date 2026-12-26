/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where the sunlight that leaves the skin of a pixel went in: how far beside it, drawn from Burley's diffusion profile, and the colour
// weight of that one point [NV: RTXCR-Material-Library eb184f9 SubsurfaceScattering.hlsli:58-95, SubsurfaceMaterial.hlsli
// RTXCR_ComputeTransmissionAlbedo and RTXCR_ComputeSubsurfaceMaterialCoefficients].
// The profile: Christensen and Burley, "Approximate Reflectance Profiles for Efficient Subsurface Scattering", Pixar Technical Memo
// 15-04, 2015; its light past r: exp(-r / d) / 4 + 3 exp(-r / 3d) / 4, d = scatter radius / (1.85 - A + 7 |A - 0.8|^3).
// No includes: test/tw_skin_sun reads this text alone.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SKIN_POINT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SKIN_POINT_HLSLI_

// Red, green, blue, in metres: scatteringColor (1, 0.3, 0.1) x scale 0.4 x the library's centimetre [NV: NRD-Sample a4f1be9
// RaytracingShared.hlsli:1327-1328; SubsurfaceMaterial.hlsli SSS_METERS_UNIT].
static const float3 SKIN_SCATTER_RADIUS = float3(0.004f, 0.0012f, 0.0004f);

struct SkinPoint {
  float radius;   // metres
  float3 weight;  // of its light, per colour; 1 on the mean over the points
};

// `colour`: the skin's albedo; `u`: two even random numbers. Black skin: the place itself.
SkinPoint DrawSkinPoint(float3 colour, float2 u) {
  SkinPoint drawn;
  drawn.radius = 0.f;
  drawn.weight = 1.f;
  // The reflectance the light scatters with to look like `colour`.
  const float3 absorbed = abs(4.09712f + 4.20863f * colour - sqrt(9.59217f + 41.6808f * colour + 17.7126f * colour * colour));
  const float3 albedo = max(0.88f * (1.f - absorbed) / (1.f + 1.5535f * absorbed), 0.f);
  const float sum = albedo.r + albedo.g + albedo.b;
  if (!(sum > 1.0e-4f)) return drawn;
  const float3 share = albedo / sum;
  const float3 off = abs(albedo - 0.8f);
  const float3 falloff = (1.85f - albedo + 7.f * off * off * off) / SKIN_SCATTER_RADIUS;
  // One colour's profile by its share, one of its two exponentials 1 : 3.
  const float chosen = (u.x < share.r) ? falloff.r : ((u.x < share.r + share.g) ? falloff.g : falloff.b);
  drawn.radius = ((u.y < 0.25f) ? -log(1.f - u.y * 4.f) : (-3.f * log(1.f - (u.y - 0.25f) / 0.75f))) / chosen;
  // Each colour's density there over that of the whole draw [NV: the same file:94, whose weight has the albedo in it: the game's
  // shader multiplies its own]. The densities share their 1 / (2 pi r).
  const float3 density = 0.25f * falloff * (exp(-drawn.radius * falloff) + exp(-drawn.radius * falloff / 3.f));
  const float whole = dot(share, density);
  if (whole > 0.f) drawn.weight = density / whole;
  return drawn;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SKIN_POINT_HLSLI_
