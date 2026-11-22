#ifndef RUSE_POSTPROCESS_HLSLI_
#define RUSE_POSTPROCESS_HLSLI_

// Native final-postprocess permutations share grading and Psycho controls, but
// have different blur kernels and s1/s2 bindings. Bindings/constants come from CSO/ASM.
#ifndef RUSE_POSTPROCESS_BLUR_RADIUS
#define RUSE_POSTPROCESS_BLUR_RADIUS 8
#endif
#ifndef RUSE_POSTPROCESS_BLOOM
#define RUSE_POSTPROCESS_BLOOM 1
#endif
#ifndef RUSE_POSTPROCESS_SIMPLE
#define RUSE_POSTPROCESS_SIMPLE 0
#endif

#include "../shared.h"
#if (__SHADER_TARGET_MAJOR == 3)
// SM3: fxc lowers isinf() to rcp(x) == 0 and then miscompiles V31 (the whole
// tonemapper folds to black). SM3 has no reliable NaN/Inf anyway: checks off.
#define isnan(x) ((x) != (x))
#define isinf(x) ((x) != (x))
#endif
#include "../../twattila/psycho_test31.hlsli"
#include "../../twattila/psycho35.hlsli"

// PsychoV31 as Attila's (twattila/hdr_to_screen.hlsli ApplyPsychoV31, its rows), anchored at mid gray after the map's
// response; `sdr` the clipped SDR picture its Highlight Hue / Saturation Shift go toward.
float3 ApplyPsychoV31(float3 color, float3 sdr) {
  // SDR output: BT.709 (its chain is BT.709).
  const int target_gamut = (SI.swap_chain_encoding == 2.f) ? renodx::tonemap::psychov::CUSTOM_PSYCHO31_TARGET_GAMUT_BT709
                                                           : int(SI.v31_gamut_compression_mode);
  const float compression = 1.f + 0.5f * SI.v31_roll_off * SI.v31_roll_off;
  float3 result = renodx::tonemap::psychov::custom_psychotm_test31(
      color, HDR_PEAK, SI.v31_exposure, SI.v31_highlights, SI.v31_shadows, SI.v31_contrast, SI.v31_flare,
      SI.v31_highlight_contrast, SI.v31_shadow_contrast, SI.v31_saturation, SI.v31_highlight_saturation,
      SI.v31_dechroma, 0.18f, 0.18f, 0.f, SI.v31_gamut_compression, target_gamut, compression, 1.f, 0.5f, 0.f,
      renodx::tonemap::psychov::PSYCHO30_SOURCE_BOUNDARY_BT709, 1.f);
  const float scene_y = renodx::color::y::from::BT709(color * SI.v31_exposure);
  [branch]
  if ((SI.v31_highlight_hue_shift > 0.f || SI.v31_highlight_saturation_shift > 0.f) && scene_y > 0.18f) {
    const float t = saturate(log2(scene_y / 0.18f) / log2(1.f / 0.18f));
    const float weight = t * t * (3.f - 2.f * t);
    result = renodx::color::correct::Hue(result, sdr, SI.v31_highlight_hue_shift * weight);
    [branch]
    if (SI.v31_highlight_saturation_shift > 0.f) {
      result = renodx::tonemap::psychov::ShiftSaturationToward(result, sdr, SI.v31_highlight_saturation_shift * weight);
    }
  }
  [branch]
  if (SI.v31_gamut_compression > 0.f) {
    result = renodx::tonemap::psychov::FitToTargetGamut(result, target_gamut);
  }
  return result;
}

float4 PostProcess[11] : register(c0);
#define OverlayColor      PostProcess[1].xyz
#define MinVignettage     PostProcess[2].x
#define VignettageExtent  PostProcess[3].x
#define BloomFactor       PostProcess[4].x
#define Gamma             PostProcess[5].x
#define Brightness        PostProcess[6].x
#define Desaturation      PostProcess[8].x
#define DominantColor     PostProcess[9].xyz
#define DominantColorProp PostProcess[10].x

sampler2D PrincipalMap : register(s0);
#if !RUSE_POSTPROCESS_SIMPLE
float2 PrincipalMap_HDRParam : register(c11);
#if RUSE_POSTPROCESS_BLOOM
sampler2D DownSizeMap : register(s1);
sampler2D ShadowMap : register(s2);
#else
sampler2D ShadowMap : register(s1);
#endif
#endif

static const float3 kLuma = float3(0.299f, 0.587f, 0.114f);
#if !RUSE_POSTPROCESS_SIMPLE
#if RUSE_POSTPROCESS_BLUR_RADIUS == 8
static const float kBlurWeights[8] = {
  0.807401419f, 0.617947221f, 0.424969733f, 0.262608856f,
  0.145816088f, 0.0727522448f, 0.0326160975f, 0.0131390067f
};
static const float kBlurNormalize = 0.173777029f;
static const float kBlurStep = 0.00999999978f;
#elif RUSE_POSTPROCESS_BLUR_RADIUS == 6
static const float kBlurNormalize = 0.0769230798f;
static const float kBlurStep = 0.0133333337f;
#elif RUSE_POSTPROCESS_BLUR_RADIUS == 4
static const float kBlurNormalize = 0.111111112f;
static const float kBlurStep = 0.0199999996f;
#else
#error Unsupported native postprocess blur radius
#endif
#endif

#if RUSE_POSTPROCESS_SIMPLE
float4 main(float2 v1 : TEXCOORD1) : COLOR0
#else
float4 main(float2 v0 : TEXCOORD0, float2 v1 : TEXCOORD1, float2 v2 : TEXCOORD2) : COLOR0
#endif
{
  bool injection_valid = SI.peak_white_nits > 0.f && SI.diffuse_white_nits > 0.f;
  int hdr_mode = injection_valid ? (int)clamp(floor(HDR + 0.5f), 0.f, 4.f) : 0;
  bool hdr = hdr_mode != 0;

  // Native scene/bloom storage is UNORM. Keep its range multiplier after sampling.
  float tap_max = 1.f;
#if RUSE_POSTPROCESS_SIMPLE
  float3 color = clamp(tex2D(PrincipalMap, v1).rgb, 0.f, tap_max);
#else
  float3 color = clamp(tex2Dlod(PrincipalMap, float4(v1, 0, 0)).rgb, 0.f, tap_max);
  float2 offset_map = tex2D(ShadowMap, v1).yz - 0.501960814f;
  float2 step_uv = (float2(offset_map.x, -offset_map.y) + v2) * kBlurStep;
  float motion_blur = injection_valid ? saturate(SI.motion_blur) : 1.f;
  step_uv *= motion_blur;
  // Off retains the centre sample. At 1, preserve the previous native tap path.
  [branch]
  if (motion_blur > 0.f && (!hdr || any(step_uv != 0.f))) {
    float4 step4 = float4(step_uv, -step_uv);
    float4 tap_uv = v1.xyxy + step4;
    [unroll]
    for (int i = 0; i < RUSE_POSTPROCESS_BLUR_RADIUS; ++i) {
#if RUSE_POSTPROCESS_BLUR_RADIUS == 8
      color += clamp(tex2Dlod(PrincipalMap, float4(tap_uv.xy, 0, 0)).rgb, 0.f, tap_max) * kBlurWeights[i];
      color += clamp(tex2Dlod(PrincipalMap, float4(tap_uv.zw, 0, 0)).rgb, 0.f, tap_max) * kBlurWeights[i];
#else
      color += clamp(tex2Dlod(PrincipalMap, float4(tap_uv.xy, 0, 0)).rgb, 0.f, tap_max);
      color += clamp(tex2Dlod(PrincipalMap, float4(tap_uv.zw, 0, 0)).rgb, 0.f, tap_max);
#endif
      tap_uv += step4;
    }
    color *= kBlurNormalize;
  }
#if RUSE_POSTPROCESS_BLOOM
  float3 bloom = clamp(tex2D(DownSizeMap, v1).rgb, 0.f, tap_max) * BloomFactor;
  if (hdr) bloom *= SI.bloom;
  color += bloom;
#endif
  color *= PrincipalMap_HDRParam.x;
#endif

  float lightness = 0.5f * (max(color.r, max(color.g, color.b)) + min(color.r, min(color.g, color.b)));
  color = lerp(color, lightness.xxx, Desaturation);
  color *= OverlayColor / dot(OverlayColor, kLuma);
  color = lerp(color, dot(color, 1.f) * DominantColor, DominantColorProp);

#if !RUSE_POSTPROCESS_SIMPLE
  float2 edge = min(1.f - v0, v0);
  float t = saturate(sqrt(edge.x * edge.y) / VignettageExtent);
  // The shipped CSO's dp2add saturates (census 0x232EB5DF: dp2add_sat_pp); a no-op for the maps' MinVignettage <= 0.05.
  float vignette = saturate((MinVignettage - 1.f) * t * t + (2.f - 2.f * MinVignettage) * t + MinVignettage);
  if (hdr) vignette = 1.f - saturate((1.f - vignette) * SI.vignette);
  color *= vignette;
#endif

  // Every mode keeps the native response: the map's Brightness / Gamma grade, whose clip at 1 is the game's only tone
  // mapping (test/tw_psychov35 part 6: its slope and colours kept there). `responded`: the SDR picture before its clip.
  const float luma = dot(color, kLuma);
  const float3 responded = ((luma > 0.f) ? color * pow(luma, Gamma - 1.f) : 0.f) * Brightness;
  color = responded;

  if (!hdr) {
    if (!injection_valid) return float4(saturate(color), 1.f);
    color = renodx::color::gamma::DecodeSafe(saturate(color));
    color *= SI.diffuse_white_nits / RUSE_REFERENCE_WHITE;
    return float4(renodx::color::gamma::EncodeSafe(color), 1.f);
  }

  // The HDR modes replace the clip and retain decoded RGB ratios.
  color = renodx::color::gamma::DecodeSafe(color);
  [branch]
  if (hdr_mode == 4) {
    // Extended: the SDR picture up to Paper White; above it each channel rolls off to Peak on its own, as the clip turns
    // bright colours toward white (Ryse fix32's shoulder).
    const float shoulder = max(HDR_PEAK, 1.0001f) - 1.f;
    color = min(color, 1.f) + renodx::tonemap::neutwo::PerChannel(max(color - 1.f, 0.f), shoulder.xxx);
  } else if (hdr_mode == 3) {
    // PsychoV35 (twattila/psycho35.hlsli) in place of the clip; Hue Clip Emulation toward the hue the clip gives.
    [branch]
    if (SI.hue_clip > 0.f) {
      color = renodx::tonemap::psychov::HueTransfer(color, renodx::color::gamma::DecodeSafe(saturate(responded)), SI.hue_clip);
    }
    color = ApplyPsychoV35(color, HDR_PEAK, SI.swap_chain_encoding == 2.f);
  } else {
    color = ApplyPsychoV31(color, renodx::color::gamma::DecodeSafe(saturate(responded)));
  }
  color *= SI.diffuse_white_nits / RUSE_REFERENCE_WHITE;
  return float4(renodx::color::gamma::EncodeSafe(color), 1.f);
}

#endif  // RUSE_POSTPROCESS_HLSLI_
