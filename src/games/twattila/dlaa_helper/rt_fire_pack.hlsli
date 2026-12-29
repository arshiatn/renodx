/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A triangle that gives light, as NVIDIA's lists store it: PolymorphicLight.hlsli's TriangleLight (RTXPT 303b408, compiled
// unmodified from a local copy; NVIDIA RTX SDKs License; not part of this file). This software contains source code provided
// by NVIDIA Corporation. FIRE_PACK_RTXDI: for the unified's list (RTXPT's Rtxpt\RTXDI\PrepareLights.hlsl), which has the
// light types of PolymorphicLightRTXDI.hlsli and no clusters; else NEE-AT's (LightsBaker.hlsl).
// Build: -I <RTXPT>\Rtxpt\Shaders, -D TARGET_D3D12.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_PACK_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_PACK_HLSLI_

#include "PathTracer/Config.h"
#define Luminance NeeatNvidiaLuminance  // as rt_neeat.hlsli: rt_scene.hlsli has one
#include "Libraries/NEE-AT/NEEATConfig.h"
#if defined(FIRE_PACK_RTXDI)
// [NV: PolymorphicLightRTXDI.hlsli:20-31, the list of types that file configures.]
#define POLYLIGHT_SPHERE_ENABLE 1
#define POLYLIGHT_POINT_ENABLE 1
#define POLYLIGHT_TRIANGLE_ENABLE 1
#define POLYLIGHT_DIRECTIONAL_ENABLE 1
#define POLYLIGHT_ENV_ENABLE 1
#define POLYLIGHT_QT_ENV_ENABLE 0
#define POLYLIGHT_LIGHT_CLUSTER 0
#define POLYLIGHT_CONFIGURED
#else
#include "PathTracer/Lighting/PolymorphicLightPTConfig.h"
#endif
#include "PathTracer/Lighting/PolymorphicLight.h"
#include "PathTracer/Lighting/PolymorphicLight.hlsli"
#undef Luminance
// NVIDIA's headers leave this on row_major: back to the compiler's default for the includer's own matrices.
#pragma pack_matrix(column_major)

// `mirrored`: the placement's transform turns the winding round, so the edges swap [NV: LightsBaker.hlsl:770-803,
// PrepareLights.hlsl:180-206, the same lines in both]. It shines on its front side only.
PolymorphicLightInfoFull FirePackTriangle(float3 corners[3], bool mirrored, float3 radiance) {
  TriangleLight light = (TriangleLight)0;
  light.base = corners[0];
  light.edge1 = (mirrored ? corners[2] : corners[1]) - corners[0];
  light.edge2 = (mirrored ? corners[1] : corners[2]) - corners[0];
  light.radiance = radiance;
  return light.Store();
}

// The area the lists see: of the stored edges, which are halves.
float FireStoredArea(float3 corners[3]) {
  return 0.5f * length(cross(f16tof32(f32tof16(corners[1] - corners[0])), f16tof32(f32tof16(corners[2] - corners[0]))));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_FIRE_PACK_HLSLI_
