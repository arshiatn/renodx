#ifndef SRC_TWATTILA_HDR_TO_SCREEN_HLSLI_
#define SRC_TWATTILA_HDR_TO_SCREEN_HLSLI_

// hdr_to_screen, every permutation: the game's last pass (fog of war, colour matrix, brightness, gamma), its HDR and
// SDR ends. Include after the shader's cbuffers (colour_matrix, g_gamma_output). Alpha 0: no HUD yet; its draws add their opacity
// for frame generation (frame_generation.hpp HudLayer); nothing shows it.
#include "./shared.h"
#include "./psycho_test30.hlsli"
#define PSYCHO31_BLACK_Y 9.999015e-7f
#include "./psycho31.hlsli"
#include "./psycho35.hlsli"

// HDR: the colour matrix (made for the clipped SDR image, gamma 2.0 = stock at in-game gamma 20) on a scaled copy
// (Neutwo by max channel, its exact inverse after), PsychoV30, V31 or V35, Paper White relative to UI, in the frame's
// gamma. The copy's 1 is the tone mapper's Peak (C, TW_TONE_MAP_PEAK), not its top: brighter colours go on to at most
// C / sqrt(C^2 - 1) (1.19 at Peak 400, Paper White 203, Gamma Correction on), and at C = 1 the copy is the colour
// itself. So the matrix's effect on highlights moves with Peak. Game's Own Mid Tones: shared.h's AttilaMidToneScale instead.
float4 HdrToScreenOutput(float3 hdr_color)
{
  float matrix_scale = renodx::tonemap::neutwo::ComputeMaxChannelScale(hdr_color, 1.f, TW_TONE_MAP_PEAK);
  [branch]
  if (SI.game_mid_tones > 0.f) {
    matrix_scale = AttilaMidToneScale(hdr_color);
  }
  const float4 matrix_input = float4(renodx::color::gamma::EncodeSafe(hdr_color * matrix_scale, 2.f), 1.f);
  const float3 matrix_output_gamma = float3(dot(matrix_input, colour_matrix._m00_m10_m20_m30),
                                            dot(matrix_input, colour_matrix._m01_m11_m21_m31),
                                            dot(matrix_input, colour_matrix._m02_m12_m22_m32));
  const float3 graded_shaped = renodx::color::gamma::DecodeSafe(matrix_output_gamma, 2.f);
  const float3 graded_hdr = renodx::math::DivideSafe(graded_shaped, matrix_scale.xxx, graded_shaped);
  float3 color;
  [branch]
  if (HDR >= 3.f) {
    // PsychoV35 (psycho35.hlsli; t00 applied Attila's auto exposure, its Hue Clip Emulation replaces V31's highlight shifts).
    color = ApplyPsychoV35(graded_hdr, TW_TONE_MAP_PEAK, ATTILA_SDR_OUTPUT);
  } else {
    [branch]
    if (HDR >= 2.f) {
      color = ApplyPsychoV31(graded_hdr);
    } else {
      color = ApplyAttilaPsychoV30(graded_hdr);
    }
  }
  return float4(HdrToFrame(color, ATTILA_PAPER_WHITE), 0.f);
}

// SDR: the stock result, clipped as the original 8-bit target, at Paper White relative to UI (in the frame's gamma).
float4 SdrToScreenOutput(float4 stock)
{
  stock = saturate(stock);
  stock.xyz = SdrToFrame(stock.xyz, g_gamma_output, ATTILA_PAPER_WHITE);
  stock.w = 0.f;
  return stock;
}

#endif  // SRC_TWATTILA_HDR_TO_SCREEN_HLSLI_
