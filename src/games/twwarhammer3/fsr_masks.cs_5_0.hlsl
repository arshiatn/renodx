/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// FSR's transparency and composition mask (u0) and reactive mask (u1) (taa_dlss.hpp DispatchFsrMasks). For what is see-through: the
// recipe and the defaults of AMD's FSR plugin for Unreal, as twattila/aa_fsr_masks.cs_5_0.hlsl has them [REF:
// PostProcessFFX_FSRCreateReactiveMask.usf :96-97, :168-211 (MIT, Copyright (c) 2023-2024 Advanced Micro Devices, Inc.)].
// The two pictures are the ones AMD's sample compares, before the first and behind the last see-through draw (fsrapirendermodule.cpp
// PreTransCallback, PostTransCallback, SDK 2.4.0): right behind the fog, and what the depth of field reads. The upscaler's own colour
// has that blur in it, which would mark every blurred thing; AMD places it behind the upscaler (super-resolution-upscaler.md:216-224).
// Without the depth of field's pass the second is the upscaler's own colour. In the first frame of a render size it is made here: the
// particles over the first (43606BB8: before x T + light).
// For a solid surface whose texture moves (water, lava): composition 1, nothing for the reactive mask, as AMD's sample writes them
// [REF: FidelityFX SDK 2.4.0, AnimatedTexture.hlsl:124-128; super-resolution-upscaler.md:115, :176]: its motion is right, what it shows changes.
Texture2D<float4> t_particles : register(t0);  // rgb their light, a the share T of the picture they leave (1: none)
Texture2D<float4> t_before : register(t1);     // the scene's light before everything see-through
Texture2D<float> t_exposure : register(t2);    // the tone mapper's scale, 1x1 (scene_exposure.cs_5_0.hlsl); unbound (0): T alone
Texture2D<float4> t_scene : register(t3);      // the scene's light with all of it (g_has_scene)
Texture2D<float4> t_material : register(t4);   // the G-buffer's: alpha x 255 the flags, their class 64 water (rr_guides); unbound: none
Texture2D<float> t_moving : register(t5);      // 1 on lava (OnMovingSurface); unbound: none
RWTexture2D<float> u_composition : register(u0);
RWTexture2D<float> u_reactive : register(u1);
cbuffer dlss_settings : register(b0) {
  float g_square_root;  // dlss_inputs'
  float g_has_scene;    // dlss_output's g_motion_view, 0 there with FSR's pass
  float2 g_render_size;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(float2(id.xy) >= g_render_size)) return;
  const float4 particles = t_particles[id.xy];
  const float3 before = t_before[id.xy].rgb;
  const float transmittance = saturate(particles.a);
  const float exposure = t_exposure[uint2(0, 0)];
  const float3 scene = (g_has_scene != 0.f) ? t_scene[id.xy].rgb : (before * transmittance + particles.rgb);
  const float3 delta = abs(saturate(scene * exposure) - saturate(before * exposure));
  const float left = min(transmittance, 1.f - 0.8f * saturate(length(delta)));
  const bool moving = (uint(round(t_material[id.xy].a * 255.f)) & 96u) == 64u || t_moving[id.xy] > 0.5f;
  u_composition[id.xy] = moving ? 1.f : (1.f - left);
  u_reactive[id.xy] = 0.5f * (1.f - left);
}
