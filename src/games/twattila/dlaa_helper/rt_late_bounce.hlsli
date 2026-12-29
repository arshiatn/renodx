/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The solid late surfaces' own look and the normal their bounced light is gathered about: for the paths from them (rt_late_path.hlsl) and
// for the denoiser of that light (rt_nrd_front.hlsl NRD_FRONT_LATE_BOUNCE), which wants the one the rays spread around [NV: RTXPT
// 303b408 PostProcess.hlsl:206, a layer's own normal; NRD-Sample TraceOpaque.cs.hlsl:518].
// After rt_scene.hlsli and rt_camera.hlsli, in builds with LATE_SURFACE.
// CONTROL_LATE_NORMAL_NOT_BENT (tests, tw_late_sun case=bounce): the drawn normal as it is, which must fail the slope row.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_BOUNCE_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_BOUNCE_HLSLI_

#include "./rt_late_surface.hlsli"
#include "./rt_lobe_normal.hlsli"
#include "../forward_surface.hlsli"

Texture2D<uint4> late_material : register(t90);  // forward_surface.hlsli's two targets, by the add-on's draw (Shared::rt_late_material,
Texture2D<uint2> late_drawn : register(t91);     // rt_late_drawn)

float3 LateBounceNormal(ForwardSurface own, LateSurface late) {
#if defined(CONTROL_LATE_NORMAL_NOT_BENT)
  return own.normal;
#else
  // [NV: RTXDI FullSample RasterizedGBuffer.hlsl:154-159, the normal turned to the viewer and bent before the surface is stored]
  return LobeNormal(own.normal, normalize(late.normal), normalize(sun[uint2(1, 0)].xyz - late.position.xyz));
#endif
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LATE_BOUNCE_HLSLI_
