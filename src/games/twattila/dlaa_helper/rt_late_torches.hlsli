/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The solid late surfaces (rt_late_surface.hlsli LATE_SOLID) as the torches' passes take a surface: for RTXDI's picks (rt_late_torches.hlsl)
// and NEE-AT's (rt_neeat_first.hlsl), and where their light goes. After rt_rtxdi_bridge.hlsli, in builds with PATH_DI and LATE_SURFACE.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_TORCHES_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_TORCHES_HLSLI_

#include "./rt_late_bounce.hlsli"

RWTexture2D<float4> late_torches : register(u192);  // dlaa_bridge.h Shared::rt_late_torches (the add-on clears it to 0)

uint PackRgba8(float4 value) {
  const uint4 steps = (uint4)(saturate(value) * 255.f + 0.5f);
  return steps.x | (steps.y << 8u) | (steps.z << 16u) | (steps.w << 24u);
}

// The surface at `pixel`, or an empty one. Its material as the ground's light surface holds it [OURS: one form for the picks, the target and
// the light on both; a G-buffer surface beside it has the same 8 bits]. All 240 rows with a sun are lit by the slm model's lobe
// (forward_rows.h). The game's light reads the drawn normal, not the one bent for a mirror's ray. No tile lists its lights: every
// torch of the frame's list is its own to pick.
RAB_Surface LateTorchSurface(uint2 pixel) {
  RAB_Surface surface = RAB_EmptySurface();
  const LateSurface late = LateSurfaceAt(int2(pixel));
  if (late.position.w <= 0.f || !DiShadedFrame()) return surface;
  const ForwardSurface own = UnpackForwardSurface(late_material[pixel], late_drawn[pixel]);
  surface.plane = normalize(late.normal);
  surface.normal = own.normal;
  surface.position = late.position.xyz;
  surface.depth = late.position.w;
  // The ground's start (rt_di_initial.hlsl), whose plane is known here.
  surface.origin = StartPast(RayOrigin(late.position, surface.plane, true), late.position);
  surface.texel = uint4(PackRgba8(float4(own.normal * 0.5f + 0.5f, 1.f - own.roughness)), PackRgba8(float4(sqrt(own.albedo), own.reflectance)),
                        PackRgba8(float4(own.specular, 0.f)), TW_POINT_LIGHT_SLM);
  surface.members = 0xFFFFFFFFu;
  return surface;
}

void StoreLateTorches(uint2 pixel, RAB_Surface surface, float3 light) {
  if (RAB_IsSurfaceValid(surface)) late_torches[pixel] = float4(DiRounded(DiKept(light), false), 1.f);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_TORCHES_HLSLI_
