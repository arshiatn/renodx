/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Part cells (cells.hpp). CELLS_FILL: the own light cache's cells round a pixel's place on the wall ahead hold a false light. Else what a ray
// that meets the wall there brings, by the helper's own paths and by the exact picture's route form.
#define CONTROL_REF_SEEN_TORCH_T2  // of the exact picture only a path's own hit is asked here
#define SLOT_FORM_ASKED
#include "../../src/games/twattila/dlaa_helper/rt_rtxdi_pt_bridge.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_reference.hlsli"

cbuffer CellsAsked : register(b0, space8) {
  float asked_length;     // the ray's, metres
  float asked_roughness;  // of the surface it left
  float asked_density;    // its draw's, a unit of solid angle
  float false_light;
};
RWStructuredBuffer<float4> picture_rows : register(u204);

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(width, height))) return;
  fade_pixel = pixel;
  // 2.4 m of the wall (picture.hpp CreateWallAhead), straight before the camera's eye.
  const float2 at = (float2(pixel) + 0.5f) / float2(width, height);
  const float3 place = float3(-1.2f + 2.4f * at.x, 3.8f + 2.4f * at.y, 10.f);
  const float3 direction = float3(0.f, 0.f, 1.f);
#if defined(CELLS_FILL)
  // Every cell within a centimetre: a hit's last bits may put it over a cell's side, as the wall itself is one.
  [loop]
  for (uint corner = 0u; corner < 8u; ++corner) {
    const float3 beside = 0.02f * float3(corner & 1u, (corner >> 1u) & 1u, corner >> 2u) - 0.01f;
    uint entry;
    if (CacheClaim(place + beside, -direction, entry)) cache_radiance[entry] = float4(false_light.xxx, 1.f);
  }
#else
  const float3 start = place - asked_length * direction;
  path_start = ScreenCone(distance(start, Camera()), asked_density, asked_roughness);
  float first_distance;
  float3 first_normal;
  const float3 brought = PathRadiance(start, direction, 1.0e4f, 0.f, 1.f, pixel, 1u, false, SHORT_GO_ON(false) first_distance, first_normal);
  uint overflow = 0u;
  const float3 brought_exact = RefRouteIncoming(start, direction, direction, 1.0e4f, pixel, 0u, overflow);
  picture_rows[pixel.y * width + pixel.x] = float4(Luminance(brought), Luminance(brought_exact), first_distance, 1.f);
#endif
}
