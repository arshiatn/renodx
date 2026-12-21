/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Screen-space shadows' Softer Away from the Caster (screen_space_shadows.hpp): Bend's occlusion (t1) softened by the
// sun's disk as the extended march measured it (t2: each shadowed pixel's penumbra radius in render pixels, from its
// caster's distance), sss_soft.hlsli's two steps: a pixel's penumbra radius from the taps around it on the same surface
// (it may lie in the penumbra of a shadow next to it), at least Softness, then the occlusion over a fixed disc of that
// radius, only on the same surface (distance within 2%, from the depth at t0 and t3's depth at infinity, as sss_blur's,
// X30): sharp where things touch the ground, softer farther from what casts the shadow. The pattern stays the same every
// frame. Attila's form is sss_soft_pcss.cs_5_0.hlsl (SSS_SOFT_PCSS: Fernando 2005's PCSS in the light's space, on the
// receiver's plane; it also reads the camera at b0 and the sun at b1, as sss_setup); this file without it is the form the
// other add-ons include.
// [OURS: Softness (a player row, default off) is the least radius in both forms: the paper has no such floor, NVIDIA's
// PCSS+ a least penumbra (GFSDK_ShadowLib PCSSPenumbraParams fMinSizePercent).]
#include "./sss.hlsli"

Texture2D<float> t_sss_depth : register(t0);
Texture2D<unorm float> t_sss_occlusion : register(t1);
Texture2D<float> t_sss_penumbra : register(t2);
StructuredBuffer<int4> t_sss_parameters : register(t3);  // sss_setup's: [0] Bend's light coordinate
RWTexture2D<unorm float> t_rw_soft : register(u0);

// X30 (as sss_blur's): distance ~ 1 / (A - depth), A the depth at infinity.
float SurfaceDistance(int2 pixel)
{
  return 1.f / max(abs(asfloat(t_sss_parameters[0].z) - abs(t_sss_depth[pixel])), 9.999091e-8f);
}

#ifdef SSS_SOFT_PCSS
cbuffer camera_VS_PS : register(b0)
{
  float4x4 projection : packoffset(c5);
  float4x4 view_projection : packoffset(c9);
  float4x4 inv_projection : packoffset(c17);
}

#include "./sss_sun.hlsli"
#include "./sss_view.hlsli"
#endif

#define SSS_SOFT_DISTANCE(pixel) SurfaceDistance(pixel)
// A test's probe may read them its own way (test/tw_sss_pcss/sss_soft_reach.cs_5_0.hlsl: the pixels whose taps read a
// marked one).
#ifndef SSS_SOFT_PENUMBRA
#define SSS_SOFT_PENUMBRA(pixel) t_sss_penumbra[pixel]
#endif
#ifndef SSS_SOFT_OCCLUSION
#define SSS_SOFT_OCCLUSION(pixel) t_sss_occlusion[pixel]
#endif
#include "./sss_soft.hlsli"

[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID)
{
  const int2 size = int2(g_sss_render_size);
  if (any(int2(pixel) >= size)) return;
#ifdef SSS_SOFT_PCSS
  const SssSoftReceiver receiver = SssSoftReceiverAt(int2(pixel));
  const float radius = max(SssSoftRadius(receiver, size, g_sss_soft_radius), g_sss_softness);
  t_rw_soft[pixel] = SssSoftOcclusion(receiver, size, radius);
#else
  const float center_distance = SurfaceDistance(int2(pixel));
  const float radius = max(SssSoftRadius(int2(pixel), size, center_distance, g_sss_soft_radius), g_sss_softness);
  t_rw_soft[pixel] = SssSoftOcclusion(int2(pixel), size, center_distance, radius);
#endif
}
