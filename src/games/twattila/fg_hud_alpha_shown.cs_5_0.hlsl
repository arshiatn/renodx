/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The HUD's opacity for frame generation as it holds in the picture that is shown: See-Through Panels at HDR-Matched
// (frame_generation.hpp HudLayer). fg_hud_alpha.cs_5_0.hlsl, the other choice, hands the draws' own number on, which NVIDIA's Unreal plugin
// passes on too [NV: StreamlineCore 8.3.0 and 8.5.0 Shaders/Private/UIHintExtraction.usf], but with the finished colours beside it and
// without recomposition, which its Streamline (2.9.0, 2.10.3) did not have yet. The game blends its HUD in the frame's gamma, recomposition
// puts it together in the shown picture's numbers [NV: ProgrammingGuideDLSS_G.md 5.1, Final = UI + (1 - alpha) x HUD-less; DLSS-FG
// Programming Guide 310.7.0, UI Resources: "in the final display color space"], and PQ is another curve.
// alpha = 1 - sum(dF x dB) / sum(dB x dB) over the three channels, F the same HUD over two pictures B [Smith and Blinn, Blue Screen
// Matting, SIGGRAPH 1996, Theorem 4]. B is this frame's HUD-less picture and the same with .9 of its light.
// [OURS OP-581: the second pair is worked out from the game's own blend. Two real ones, the paper's other way, would be the last two
// frames: worse with colours, and no answer where the HUD changed or the scene stands still.]
// One number for three channels: behind strong blue or red panels without text the generated frames can be a little further off than with
// the row off in some scenes (measured over two moving walls, 60 %: up to 1.3 of 1023 steps, better in most cells).
#include "./shared.h"

#undef TW_SDR_LINEAR_OUTPUT  // frame generation gets the SDR signal on an scRGB chain too (fg_sdr.ps_5_0.hlsl)
#define SWAP_CHAIN_COLOR_ONLY
#include "./swap_chain_proxy.hlsli"

Texture2D<float4> picture : register(t0);  // the frame with its HUD; alpha: the draws' own opacity
Texture2D<float4> hudless : register(t1);  // as frame generation gets it: ten-bit HDR10, or SDR
RWTexture2D<unorm float> opacity : register(u0);

// An scRGB chain's frames go to frame generation as HDR10 (fg_hdr10.ps_5_0.hlsl).
float3 Shown(float3 color) {
  return SwapChainColor(color, (SI.swap_chain_encoding == 2.f ? 2.f : 0.f)).rgb;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint2 size;
  opacity.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  const float4 frame = picture[id.xy];
  const float3 scene_shown = hudless[id.xy].rgb;
  float alpha = saturate(frame.a);
  // A scene of at most one ten-bit step has no second picture under it.
  [branch]
  if (alpha != 0.f && alpha != 1.f && any(scene_shown > 1.f / 1023.f)) {
    // The HUD-less picture back in the frame: SwapChainColor the other way round.
    const float3 light = (SI.swap_chain_encoding == 2.f
                              ? renodx::color::gamma::DecodeSafe(scene_shown)
                              : renodx::color::bt709::from::BT2020(renodx::color::pq::DecodeSafe(scene_shown, TW_FRAME_WHITE_NITS)));
    const float3 scene = EncodeFrame(light);
    const float3 darker_scene = EncodeFrame(light * 0.9f);
    const float3 scene_step = Shown(scene) - Shown(darker_scene);
    const float3 frame_step = Shown(frame.rgb) - Shown(frame.rgb + ((1.f - alpha) * (darker_scene - scene)));
    const float under = dot(scene_step, scene_step);
    if (under != 0.f) {
      // Never 0 under a HUD pixel [NV: ProgrammingGuideDLSS_G.md 5.1].
      alpha = clamp(1.f - (dot(frame_step, scene_step) / under), 1.f / 255.f, 1.f);
    }
  }
  opacity[id.xy] = alpha;
}
