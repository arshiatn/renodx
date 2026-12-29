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

// rt_scene.hlsli's DIM_*: their picks (+ 2: the cell's tile). Numbers of their own, not those of the ground behind them [NV: RTXDI FullSample
// ShadeSecondarySurfaces.hlsl:60-61, a seed of the second surface's own].
static const uint DIM_LATE_TORCHES = 59u << 12;

uint PackRgba8(float4 value) {
  const uint4 steps = (uint4)(saturate(value) * 255.f + 0.5f);
  return steps.x | (steps.y << 8u) | (steps.z << 16u) | (steps.w << 24u);
}

// The surface at `pixel`, or an empty one. Its material packed as the ground's light surface holds it: the picks, the target and the light
// read one form [NV: RTXDI FullSample BrdfRayTracing.hlsl:272-275 packs the second surface for the same readers]. All 240 rows with a sun are
// lit by the slm model's lobe (forward_rows.h). The light reads the drawn normal, not the one bent for a mirror's ray, but on the side the
// camera sees: the game's shaders never turn it, so a cloak or a sail from behind holds its front's [NV: RTXDI FullSample
// RasterizedGBuffer.hlsl:154-159 with Donut utils.hlsli:141-146; RTXPT 303b408 PathTracerSurfaceBridgeDonut.hlsli:365, N turned by
// frontFacing]. By the bounce's rule (rt_late_bounce.hlsli, NrdNormal). CONTROL_LATE_TORCHES_NOT_TURNED (tests): the front's normal, which
// must fail a sheet seen from behind. No tile lists its lights: every torch of the frame's list is its own to pick.
RAB_Surface LateTorchSurface(uint2 pixel) {
  RAB_Surface surface = RAB_EmptySurface();
  const LateSurface late = LateSurfaceAt(int2(pixel));
  if (late.position.w <= 0.f || !DiShadedFrame()) return surface;
  const ForwardSurface own = UnpackForwardSurface(late_material[pixel], late_drawn[pixel]);
  surface.plane = normalize(late.normal);
#if defined(CONTROL_LATE_TORCHES_NOT_TURNED)
  surface.normal = own.normal;
#else
  surface.normal = NrdNormal(own.normal, surface.plane, sun[uint2(1, 0)].xyz - late.position.xyz);
#endif
  surface.position = late.position.xyz;
  surface.depth = late.position.w;
  surface.view_depth = ClipOf(late.position.xyz, view_projection).w;  // the ground's unit: RTXDI holds the two against each other
  // The ground's start (rt_di_initial.hlsl), whose plane is known here.
  surface.origin = StartPast(RayOrigin(late.position, surface.plane, true), late.position);
  surface.texel = uint4(PackRgba8(float4(surface.normal * 0.5f + 0.5f, 1.f - own.roughness)), PackRgba8(float4(sqrt(own.albedo), own.reflectance)),
                        PackRgba8(float4(own.specular, 0.f)), TW_POINT_LIGHT_SLM);
  surface.members = 0xFFFFFFFFu;
  return surface;
}

void StoreLateTorches(uint2 pixel, RAB_Surface surface, float3 light) {
  if (RAB_IsSurfaceValid(surface)) late_torches[pixel] = float4(DiRounded(DiKept(light), false), 1.f);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_TORCHES_HLSLI_
