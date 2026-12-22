/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion and depth of the game's blended hair (beards, plumes, hair pieces without a solid core) for the upscalers
// (hair_motion.hpp; 0x52594501 reads both). Drawn with the vertex shader, textures and constants of the game's own motion
// draw of that hair, which goes into the motion blur's picture alone: scaled by the frame rate, capped, times the alpha.
// NVIDIA: "Motion vectors for all scenes, materials and objects are accurate" (DLSS Programming Guide 3.6); for hair, last
// frame's place of the hair itself, projected (RTXCR, RtxcrHairGuide.md, Hair Animation Denoising). Depth along with it, "the
// same depth data used to generate motion vector data" (DLSS-RR Integration Guide 3.4.7). [OURS until R-2426: with Ray
// Reconstruction the albedos, normal, roughness and specular hit distance at these pixels are still the background's; 3.4.1
// asks for depth, normal and specular hit distance of one surface.]
// [OURS] Which pixels count as hair: the guides name none for half-transparent hair; "where overlaid transparent surface
// color dominates" (3.4.1) is an alpha of one half. HAIR_CUTOFF: the draw's own limit first, as RTX Remix takes for hair
// cards (rtx_instance_manager.cpp:852-863); RTX Remix draws the card as a cut-out, here it stays blended.

Texture2D<float4> DiffuseMap : register(t0);
SamplerState DiffuseSampler : register(s0);

void main(
    float4 position : SV_Position0,
    float4 current : TEXCOORD0,   // xy / w: this frame's uv (the vertex shader's place x g_VS_HPosScale)
    float4 previous : TEXCOORD1,  // xy / w: last frame's, with this frame's jitter as well: their difference has none
    float4 uv : TEXCOORD2,
    out float2 motion : SV_Target0,  // uv, previous - current
    out float depth : SV_Target1) {  // the depth buffer's
  const float alpha = saturate(DiffuseMap.Sample(DiffuseSampler, uv.xy).w * HairParams.y) * AmbientOpPB.w;
  if (alpha < HAIR_CUTOFF || previous.w <= 0.f) discard;
  motion = clamp((previous.xy / previous.w) - (current.xy / current.w), -65504.f, 65504.f);
  depth = position.z;
}
