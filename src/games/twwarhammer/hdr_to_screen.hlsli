#ifndef SRC_TWWARHAMMER_HDR_TO_SCREEN_HLSLI_
#define SRC_TWWARHAMMER_HDR_TO_SCREEN_HLSLI_

// hdr_to_screen, every permutation (t01-t08): the HDR end. Include after the shader's cbuffers and textures
// (colour_matrix, lut_texture_1-3, lut_sampler_1-3_s, lut_weights, g_brightness, g_gamma_output, g_inv_gamma_output).
#include "./shared.h"
#include "../twattila/psycho_test30.hlsli"
#include "../twattila/psycho_test31.hlsli"
#include "../twattila/psycho35.hlsli"

// PsychoV31, anchored at mid gray (Warhammer's S-curve runs before, in t00); target-only where its source cage returns
// black. Highlight Hue / Saturation Shift: toward the SDR image's, which clips each channel at white (bright fire turns
// orange / yellow there, V31 keeps the scene's hue), above mid gray, fully from white. Last, what the shifts pushed out
// of the target gamut is brought back.
float3 ApplyPsychoV31(float3 color)
{
  // SDR output: BT.709 (the proxy clips per channel).
  const int target_gamut = ((SI.swap_chain_encoding == 2.f) ? renodx::tonemap::psychov::CUSTOM_PSYCHO31_TARGET_GAMUT_BT709
                                                          : int(SI.v31_gamut_compression_mode));
  const float compression = 1.f + 0.5f * SI.v31_roll_off * SI.v31_roll_off;
  float3 result = renodx::tonemap::psychov::custom_psychotm_test31(
      color, TW_TONE_MAP_PEAK, SI.v31_exposure, SI.v31_highlights, SI.v31_shadows, SI.v31_contrast, SI.v31_flare,
      SI.v31_highlight_contrast, SI.v31_shadow_contrast, SI.v31_saturation, SI.v31_highlight_saturation,
      SI.v31_dechroma, 0.18f, 0.18f, 0.f, SI.v31_gamut_compression, target_gamut, compression, 1.f, 0.5f, 0.f,
      renodx::tonemap::psychov::PSYCHO30_SOURCE_BOUNDARY_BT709, 1.f);
  const float3 exposed = color * SI.v31_exposure;
  const float scene_y = renodx::color::y::from::BT709(exposed);
  [branch]
  if (all(result == 0.f) && scene_y > 9.999621e-7f) {
    result = renodx::tonemap::psychov::custom_psychotm_test31(
        color, TW_TONE_MAP_PEAK, SI.v31_exposure, SI.v31_highlights, SI.v31_shadows, SI.v31_contrast, SI.v31_flare,
        SI.v31_highlight_contrast, SI.v31_shadow_contrast, SI.v31_saturation, SI.v31_highlight_saturation,
        SI.v31_dechroma, 0.18f, 0.18f, 0.f, SI.v31_gamut_compression, target_gamut, compression, 1.f, 0.5f, 0.f,
        renodx::tonemap::psychov::PSYCHO30_SOURCE_BOUNDARY_BT709, 0.f);
  }
  [branch]
  if ((SI.v31_highlight_hue_shift > 0.f || SI.v31_highlight_saturation_shift > 0.f) && scene_y > 0.18001847f) {
    const float t = saturate(log2(scene_y / 0.18f) / log2(1.f / 0.18f));
    const float weight = t * t * (3.f - 2.f * t);
    const float3 sdr = saturate(exposed);
    result = renodx::color::correct::Hue(result, sdr, SI.v31_highlight_hue_shift * weight);
    [branch]
    if (SI.v31_highlight_saturation_shift > 0.f) {
      result = renodx::tonemap::psychov::ShiftSaturationToward(result, sdr, SI.v31_highlight_saturation_shift * weight);
    }
  }
  [branch]
  if (SI.v31_gamut_compression > 0.f) {
    result = lerp(result, renodx::tonemap::psychov::FitToTargetGamut(result, target_gamut), SI.v31_gamut_compression);
  }
  return result;
}

// HDR: the native matrix + three LUTs on a bounded proxy, expanded back, PsychoV30, V31 or V35, Paper White relative to
// UI, in the frame's gamma.
float4 HdrToScreenOutput(float3 hdr_color, float output_alpha)
{
  // The game's matrix + LUTs, made for the gamma-encoded 0-1 picture: read where SDR reads them up to 1, a brighter colour
  // scaled to a brightest channel of 1 before and back after (Warhammer II's).
  const float grade_peak = g_brightness * max(hdr_color.r, max(hdr_color.g, hdr_color.b));
  const float grade_scale = (grade_peak > 1.f) ? rcp(grade_peak) : 1.f;
  float3 grade_input_gamma = pow(saturate(g_brightness * hdr_color * grade_scale), g_inv_gamma_output.xxx);

  float4 matrix_input = float4(grade_input_gamma, 1.f);
  float3 matrix_output_gamma;
  matrix_output_gamma.x = dot(matrix_input, colour_matrix._m00_m10_m20_m30);
  matrix_output_gamma.y = dot(matrix_input, colour_matrix._m01_m11_m21_m31);
  matrix_output_gamma.z = dot(matrix_input, colour_matrix._m02_m12_m22_m32);

  //Tried to use renodx LUT and copying it from Total War Three Kingdoms but no matter what that was changing the colors and etc. sao I am sticking to  game's SDR way.
  // scaled down -> matrix color -> lut -> scale up (which is probably not 100% correct scale because LUT can change it)
  float3 lut_1 = lut_texture_1.SampleLevel(lut_sampler_1_s, matrix_output_gamma, 0).xyz;
  float3 lut_2 = lut_texture_2.SampleLevel(lut_sampler_2_s, matrix_output_gamma, 0).xyz;
  float3 lut_3 = lut_texture_3.SampleLevel(lut_sampler_3_s, matrix_output_gamma, 0).xyz;

  float3 graded_gamma = lut_1 * lut_weights[0] + lut_2 * lut_weights[1] + lut_3 * lut_weights[2];

  float3 graded_proxy = renodx::color::gamma::DecodeSafe(graded_gamma, g_gamma_output);
  float3 graded_hdr = renodx::math::DivideSafe(graded_proxy, grade_scale.xxx, graded_proxy);

  float3 color;
  [branch]
  if (HDR >= 3.f) {
    color = ApplyPsychoV35(graded_hdr, TW_TONE_MAP_PEAK, SI.swap_chain_encoding == 2.f);
  } else if (HDR >= 2.f) {
    color = ApplyPsychoV31(graded_hdr);
  } else {
    color = ApplyPsychoV30(graded_hdr);
  }
  return float4(HdrToFrame(color, SI.diffuse_white_nits / SI.graphics_white_nits), output_alpha);
}

#endif  // SRC_TWWARHAMMER_HDR_TO_SCREEN_HLSLI_
