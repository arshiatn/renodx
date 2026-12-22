#ifndef SRC_TWWARHAMMER2_HDR_TO_SCREEN_HLSLI_
#define SRC_TWWARHAMMER2_HDR_TO_SCREEN_HLSLI_

// hdr_to_screen, every permutation (t01 / t02 and t03-t08): the native grade bridge, Extended's grading, PsychoV30 /
// V31, and the SDR / HDR ends. Include after the shader's cbuffers and textures (colour_matrix, lut_texture_1-3,
// lut_sampler_1-3_s, lut_weights, g_brightness, g_gamma_output, g_inv_gamma_output).
#include "./shared.h"
#include "../twattila/psycho_test30.hlsli"
#include "../twattila/psycho_test31.hlsli"
#include "../twattila/psycho35.hlsli"

// t00's tone_mapping (2333E142's b1), copied by the add-on at t00's draw and bound here at t01 - t08's (addon.cpp
// OnToneMapper / OnHdrToScreen). Its brightness is never 0 in the game's files: 0 means no copy yet, and a b4 without
// the tag the game's own buffer (the hook didn't run): both Musa's own.
cbuffer wh2_tone_mapping_copy : register(b4)
{
  float wh2_copied_brightness : packoffset(c0);
  float wh2_copied_burn : packoffset(c0.y);
  uint wh2_copy_tag : packoffset(c1);
}

// PsychoV35's game response at the bound burn: shared.h's per-burn fit, linear between its burns, clamped at both ends.
float4 Wh2V35Response()
{
  static const float burns[WH2_V35_KNOTS] = {WH2_V35_BURNS};
  static const float contrasts[WH2_V35_KNOTS] = {WH2_V35_CONTRASTS};
  static const float shadows[WH2_V35_KNOTS] = {WH2_V35_SHADOWS};
  static const float saturations[WH2_V35_KNOTS] = {WH2_V35_SATURATIONS};
  static const float highlight_contrasts[WH2_V35_KNOTS] = {WH2_V35_HIGHLIGHT_CONTRASTS};
  [branch]
  if (wh2_copy_tag != WH2_TONE_MAPPING_COPY_TAG || wh2_copied_brightness == 0.f) return 1.f;
  const float burn = clamp(wh2_copied_burn, burns[0], burns[WH2_V35_KNOTS - 1]);
  float4 response = float4(contrasts[0], shadows[0], saturations[0], highlight_contrasts[0]);
  [unroll]
  for (int i = 1; i < WH2_V35_KNOTS; ++i) {
    const float t = saturate((burn - burns[i - 1]) / (burns[i] - burns[i - 1]));
    [flatten]
    if (burn > burns[i - 1]) {
      response = lerp(float4(contrasts[i - 1], shadows[i - 1], saturations[i - 1], highlight_contrasts[i - 1]),
                      float4(contrasts[i], shadows[i], saturations[i], highlight_contrasts[i]), t);
    }
  }
  return response;
}

float3 ApplyHDR1UserGrading(float3 color)
{
  const float3 kLuminance = float3(0.212599993f, 0.715200007f, 0.0722000003f);
  const float mid_gray = 0.18f;

  float luminance = max(dot(color, kLuminance), 0.f);
  float graded_luminance = luminance * SI.exposure_tpm;
  graded_luminance = renodx::color::grade::Highlights(graded_luminance, SI.highlights_tpm, mid_gray);
  graded_luminance = renodx::color::grade::Shadows(graded_luminance, SI.shadows_tpm, mid_gray);

  if (SI.contrast_tpm != 1.f)
  {
    float normalized = max(graded_luminance / mid_gray, 0.f);
    graded_luminance = pow(normalized, SI.contrast_tpm) * mid_gray;
  }

  float tonal_scale = luminance > 0.0000010002287f ? graded_luminance / luminance : 1.f;
  color *= tonal_scale;

  // Luma-preserving saturation control. 1.0 is identity.
  float graded_y = dot(color, kLuminance);
  return lerp(graded_y.xxx, color, SI.saturation_tpm);
}

float3 ApplyHDR1PeakShoulder(float3 color)
{
  // Above 1 each channel rolls off to Peak on its own, as SDR clips each channel: bright fire turns yellow / white at
  // its core (as Ryse). (The brightest-channel roll-off kept fire's full orange saturation up to Peak: flat, salmon.)
  const float headroom = max(TW_TONE_MAP_PEAK, 1.0001f) - 1.f;
  const float3 over = max(color - 1.f, 0.f);
  return min(color, 1.f)
         + float3(renodx::tonemap::Neutwo(over.r, headroom), renodx::tonemap::Neutwo(over.g, headroom),
                  renodx::tonemap::Neutwo(over.b, headroom));
}

float3 ApplyNativeGradeHDRSafe(float3 grade_source_linear)
{
  // The game's 3D LUTs are authored for the SDR 0..1 domain. For HDR values,
  // normalize only when necessary, perform the native grade on that proxy, then
  // restore the neutral magnitude. This preserves the LUT's artistic color work
  // without feeding out-of-domain HDR coordinates into the LUT.
  // g_brightness is applied before the LUT, so the check includes it (no flat spot if raised).
  float grade_max_channel = g_brightness * max(grade_source_linear.r, max(grade_source_linear.g, grade_source_linear.b));
  float grade_scale = (grade_max_channel > 1.f) ? rcp(grade_max_channel) : 1.f;
  float3 grade_proxy_linear = grade_source_linear * grade_scale;

  // Match the native SDR pre-LUT brightness and gamma controls rather than
  // assuming a fixed 2.2 transfer.
  float3 grade_proxy_gamma = pow(saturate(g_brightness * grade_proxy_linear), g_inv_gamma_output.xxx);
  float4 matrix_input = float4(grade_proxy_gamma, 1.f);

  float3 matrix_output_gamma;
  matrix_output_gamma.x = dot(matrix_input, colour_matrix._m00_m10_m20_m30);
  matrix_output_gamma.y = dot(matrix_input, colour_matrix._m01_m11_m21_m31);
  matrix_output_gamma.z = dot(matrix_input, colour_matrix._m02_m12_m22_m32);

  float3 lut_1 = lut_texture_1.SampleLevel(lut_sampler_1_s, matrix_output_gamma, 0).xyz;
  float3 lut_2 = lut_texture_2.SampleLevel(lut_sampler_2_s, matrix_output_gamma, 0).xyz;
  float3 lut_3 = lut_texture_3.SampleLevel(lut_sampler_3_s, matrix_output_gamma, 0).xyz;
  float3 graded_gamma = lut_1 * lut_weights[0] + lut_2 * lut_weights[1] + lut_3 * lut_weights[2];

  float3 graded_proxy_linear = renodx::color::gamma::DecodeSafe(graded_gamma, g_gamma_output);
  return renodx::math::DivideSafe(graded_proxy_linear, grade_scale.xxx, graded_proxy_linear);
}

// PsychoV31, on t00's scene-linear handoff (mid gray at 0.18); target-only where its source cage returns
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
  if (all(result == 0.f) && scene_y > 9.997844e-7f) {
    result = renodx::tonemap::psychov::custom_psychotm_test31(
        color, TW_TONE_MAP_PEAK, SI.v31_exposure, SI.v31_highlights, SI.v31_shadows, SI.v31_contrast, SI.v31_flare,
        SI.v31_highlight_contrast, SI.v31_shadow_contrast, SI.v31_saturation, SI.v31_highlight_saturation,
        SI.v31_dechroma, 0.18f, 0.18f, 0.f, SI.v31_gamut_compression, target_gamut, compression, 1.f, 0.5f, 0.f,
        renodx::tonemap::psychov::PSYCHO30_SOURCE_BOUNDARY_BT709, 0.f);
  }
  [branch]
  if ((SI.v31_highlight_hue_shift > 0.f || SI.v31_highlight_saturation_shift > 0.f) && scene_y > 0.18f) {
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

// The Psycho modes: PsychoV30 (Rendering Mode 2) or PsychoV31 (3).
float3 ApplyWarhammer2Psycho(float3 color)
{
  [branch]
  if (HDR >= 3.5f) {
    wh2_v35_response = Wh2V35Response();
    return ApplyPsychoV35(color, TW_TONE_MAP_PEAK, SI.swap_chain_encoding == 2.f);
  }
  [branch]
  if (HDR >= 2.5f) {
    return ApplyPsychoV31(color);
  }
  return ApplyPsychoV30(color);
}

// SDR: the stock result at Paper White relative to UI (in the frame's gamma), as t01.
float4 SdrToScreenOutput(float4 stock)
{
  stock.xyz = SdrToFrame(stock.xyz, g_gamma_output, SDR_PAPER_WHITE);
  return stock;
}

// HDR: the native grade on a bounded proxy, then Extended's grading and shoulder or PsychoV30 / V31 / V35, in the
// frame's gamma.
float4 HdrToScreenOutput(float3 color, float alpha)
{
  float3 graded_hdr = ApplyNativeGradeHDRSafe(color);
  [branch]
  if (HDR < 1.5f) {
    graded_hdr = ApplyHDR1UserGrading(graded_hdr);
    graded_hdr = ApplyHDR1PeakShoulder(graded_hdr);
  } else {
    graded_hdr = ApplyWarhammer2Psycho(graded_hdr);
  }
  return float4(HdrToFrame(graded_hdr, SI.diffuse_white_nits / SI.graphics_white_nits), alpha);
}

#endif  // SRC_TWWARHAMMER2_HDR_TO_SCREEN_HLSLI_
