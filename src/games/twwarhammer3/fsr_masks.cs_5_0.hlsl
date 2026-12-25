/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// FSR's transparency and composition mask (u0) and reactive mask (u1) for Warhammer III's particles (taa_dlss.hpp FsrMasks): the
// recipe and the defaults of AMD's FSR plugin for Unreal, as twattila/aa_fsr_masks.cs_5_0.hlsl has them [REF:
// PostProcessFFX_FSRCreateReactiveMask.usf :96-97, :168-211 (MIT, Copyright (c) 2023-2024 Advanced Micro Devices, Inc.)].
// The picture with the particles is the one right behind their composite (43606BB8: before x T + light), as AMD's sample compares
// right behind the see-through draws (fsrapirendermodule.cpp PostTransCallback, SDK 2.4.0): the upscaler's own colour has the game's
// depth of field in it, which would mark every blurred thing. AMD places depth of field behind the upscaler
// (super-resolution-upscaler.md:216-224).
Texture2D<float4> t_particles : register(t0);  // rgb their light, a the share T of the picture they leave (1: none)
Texture2D<float4> t_before : register(t1);     // the scene's light before them
Texture2D<float> t_exposure : register(t2);    // the tone mapper's scale, 1x1 (scene_exposure.cs_5_0.hlsl); unbound (0): T alone
RWTexture2D<float> u_composition : register(u0);
RWTexture2D<float> u_reactive : register(u1);
cbuffer dlss_settings : register(b0) {
  float g_square_root;  // dlss_inputs'
  float g_motion_view;  // dlss_output's
  float2 g_render_size;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(float2(id.xy) >= g_render_size)) return;
  const float4 particles = t_particles[id.xy];
  const float3 before = t_before[id.xy].rgb;
  const float transmittance = saturate(particles.a);
  const float exposure = t_exposure[uint2(0, 0)];
  const float3 delta = abs(saturate((before * transmittance + particles.rgb) * exposure) - saturate(before * exposure));
  const float left = min(transmittance, 1.f - 0.8f * saturate(length(delta)));
  u_composition[id.xy] = 1.f - left;
  u_reactive[id.xy] = 0.5f * (1.f - left);
}
