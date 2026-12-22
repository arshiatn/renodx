#ifndef SRC_TWTROY_HDR_TO_SCREEN_HLSLI_
#define SRC_TWTROY_HDR_TO_SCREEN_HLSLI_

// hdr_to_screen, every permutation (t01-t08, photo01-04): the native grade bridge, Extended's grading, PsychoV30 /
// V31. Include after the shader's cbuffers and textures (colour_matrix, lut_texture, lut_strength, g_gamma_output).
#include "./shared.h"
#include "./highlights.hlsli"
#include "../twattila/psycho_test30.hlsli"
#define PSYCHO31_BLACK_Y 1.0001283e-6f
#include "../twattila/psycho31.hlsli"
#include "../twattila/psycho35.hlsli"

// The game's matrix + LUT, made for the gamma-encoded 0-1 picture: sampled where SDR samples them up to 1, a brighter colour
// scaled to a brightest channel of 1 before and back after (as Warhammer II's). At in-game Brightness 10 and Gamma 22, as the
// page asks for: the HDR modes read neither, their brightness is Paper White and Exposure.
float3 ApplyTroyNativeGradeHDRSafe(float3 grade_source_linear)
{
  const float grade_peak = max(grade_source_linear.r, max(grade_source_linear.g, grade_source_linear.b));
  const float grade_scale = (grade_peak > 1.f) ? rcp(grade_peak) : 1.f;
  float3 grade_proxy_linear = grade_source_linear * grade_scale;

  float3 grade_proxy_gamma = renodx::color::gamma::EncodeSafe(grade_proxy_linear);

  float4 matrix_input = float4(grade_proxy_gamma, 1.f);
  float3 matrix_output_gamma;
  matrix_output_gamma.x = dot(matrix_input, colour_matrix._m00_m10_m20_m30);
  matrix_output_gamma.y = dot(matrix_input, colour_matrix._m01_m11_m21_m31);
  matrix_output_gamma.z = dot(matrix_input, colour_matrix._m02_m12_m22_m32);

  // No saturate on the LUT coordinate - stock samples the raw matrix output.
  float3 lut_output_gamma =
      lut_texture.SampleLevel(lut_sampler_s, matrix_output_gamma, 0).xyz;
  float3 graded_gamma = lerp(matrix_output_gamma, lut_output_gamma, lut_strength);

  float3 graded_proxy_linear = renodx::color::gamma::DecodeSafe(graded_gamma);
  return renodx::math::DivideSafe(graded_proxy_linear, grade_scale.xxx, graded_proxy_linear);
}

// Mode 1 user grading. Identity at default settings.
float3 ApplyTroyHDR1UserGrading(float3 color)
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

  float tonal_scale = luminance > 0.0000010000304f ? graded_luminance / luminance : 1.f;
  color *= tonal_scale;

  float graded_y = dot(color, kLuminance);
  return lerp(graded_y.xxx, color, SI.saturation_tpm);
}

// The Psycho modes: PsychoV30 (Rendering Mode 2) or PsychoV31 (3).
float3 ApplyTroyPsycho(float3 color)
{
  [branch]
  if (HDR >= 3.5f) {
    return ApplyPsychoV35(color, TW_TONE_MAP_PEAK, SI.swap_chain_encoding == 2.f);
  }
  [branch]
  if (HDR >= 2.5f) {
    return ApplyPsychoV31(color);
  }
  return ApplyPsychoV30(color);
}

// SDR: the stock result, clipped as the original 8-bit target, at Paper White relative to UI (in the frame's gamma).
float4 SdrToScreenOutput(float4 stock)
{
  stock = saturate(stock);
  stock.xyz = SdrToFrame(stock.xyz, g_gamma_output, SDR_PAPER_WHITE);
  return stock;
}

// HDR: the native matrix + LUT on a bounded proxy, then the mode's tone mapper, Paper White relative to UI, in the
// frame's gamma.
float4 HdrToScreenOutput(float3 color, float alpha)
{
  float3 graded_hdr = ApplyTroyNativeGradeHDRSafe(max(color, 0.f));
  [branch]
  if (HDR < 1.5f) {
    graded_hdr = ApplyTroyHDR1UserGrading(graded_hdr);
    graded_hdr = RollOffAboveWhite(graded_hdr, TW_TONE_MAP_PEAK);
  } else {
    graded_hdr = ApplyTroyPsycho(graded_hdr);
  }
  return float4(HdrToFrame(graded_hdr, SI.diffuse_white_nits / SI.graphics_white_nits), alpha);
}

#endif  // SRC_TWTROY_HDR_TO_SCREEN_HLSLI_
