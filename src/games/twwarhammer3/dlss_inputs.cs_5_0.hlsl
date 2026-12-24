/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// An upscaler's inputs from Warhammer III's TAA pass (taa_dlss.hpp): this frame's colour (jittered; nothing below 0: FSR's
// and XeSS's histories keep what they can't blend), its depth (the G-buffer depth's x) and its velocity (clip-space now -
// before) as motion in pixels to where each pixel was last frame (x right, y down: the TAA's own reprojection; the things drawn
// again for their motion: theirs, motion_final.hlsli), at the render size (below 100% the top-left of these textures). The light as it is for every upscaler, NVIDIA's form before a tone
// mapper (DLSS Programming Guide 310.9.16 3.1.2); g_square_root: its square root (dlss_output squares it).
Texture2D<float4> t_depth : register(t0);
Texture2D<float4> t_velocity : register(t1);
Texture2D<float4> t_color : register(t2);
RWTexture2D<float4> u_color : register(u0);
RWTexture2D<float> u_depth : register(u1);
RWTexture2D<float2> u_motion : register(u2);
cbuffer dlss_settings : register(b0) {
  float g_square_root;
  float g_motion_view;  // dlss_output's
  float2 g_render_size;
}

#include "./motion_final.hlsli"
#include "./particle_smear.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(float2(id.xy) >= g_render_size)) return;
  const float3 color = max(t_color[id.xy].rgb, 0.f);
  u_color[id.xy] = float4((g_square_root != 0.f) ? sqrt(color) : color, 1.f);
  const float depth = t_depth[id.xy].x;
  u_depth[id.xy] = depth;
  u_motion[id.xy] = ParticleSmearMotion(id.xy, FinalMotion(id.xy, depth, t_velocity[id.xy].xy, g_render_size), g_render_size);
}
