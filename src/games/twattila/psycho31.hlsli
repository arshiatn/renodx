#ifndef SRC_TWATTILA_PSYCHO31_HLSLI_
#define SRC_TWATTILA_PSYCHO31_HLSLI_

// PsychoV31 for the games whose sliders are Attila's (SI.v31_*). Include after the game's shared.h (renodx.hlsl, SI,
// frame_gamma.hlsli). A game's own values, its macros before it: its Peak over Paper White, the luminance above which a
// black result is a failed one, and the one above which the highlight shifts run.
#ifndef PSYCHO31_PEAK
#define PSYCHO31_PEAK TW_TONE_MAP_PEAK
#endif
#ifndef PSYCHO31_BLACK_Y
#define PSYCHO31_BLACK_Y 1e-6f
#endif
#ifndef PSYCHO31_SHIFT_START_Y
#define PSYCHO31_SHIFT_START_Y 0.18f
#endif
#include "./psycho_test31.hlsli"

// PsychoV31, anchored at mid gray (the game's own curve runs before it, as a grade); target-only where its source cage
// returns black. Highlight Hue / Saturation Shift: toward the SDR image's, which clips each channel at white (bright fire
// turns orange / yellow there, V31 keeps the scene's hue), above mid gray, fully from white. Gamut Compression (0: not at
// all, 1: the whole way) acts twice: PsychoV31's own compression first takes its share of what lies outside the target
// gamut, then, last, the fit its share of the rest and of what the shifts pushed out. So at 0.5 at most a quarter of what
// lay outside before the shifts stays there.
float3 ApplyPsychoV31(float3 color)
{
  // SDR output: BT.709 (the proxy clips per channel).
  const int target_gamut = ((SI.swap_chain_encoding == 2.f) ? renodx::tonemap::psychov::CUSTOM_PSYCHO31_TARGET_GAMUT_BT709
                                                            : int(SI.v31_gamut_compression_mode));
  const float compression = 1.f + 0.5f * SI.v31_roll_off * SI.v31_roll_off;
  float3 result = renodx::tonemap::psychov::custom_psychotm_test31(
      color, PSYCHO31_PEAK, SI.v31_exposure, SI.v31_highlights, SI.v31_shadows, SI.v31_contrast, SI.v31_flare,
      SI.v31_highlight_contrast, SI.v31_shadow_contrast, SI.v31_saturation, SI.v31_highlight_saturation,
      SI.v31_dechroma, 0.18f, 0.18f, 0.f, SI.v31_gamut_compression, target_gamut, compression, 1.f, 0.5f, 0.f,
      renodx::tonemap::psychov::PSYCHO30_SOURCE_BOUNDARY_BT709, 1.f);
  const float3 exposed = color * SI.v31_exposure;
  const float scene_y = renodx::color::y::from::BT709(exposed);
  [branch]
  if (all(result == 0.f) && scene_y > PSYCHO31_BLACK_Y) {
    result = renodx::tonemap::psychov::custom_psychotm_test31(
        color, PSYCHO31_PEAK, SI.v31_exposure, SI.v31_highlights, SI.v31_shadows, SI.v31_contrast, SI.v31_flare,
        SI.v31_highlight_contrast, SI.v31_shadow_contrast, SI.v31_saturation, SI.v31_highlight_saturation,
        SI.v31_dechroma, 0.18f, 0.18f, 0.f, SI.v31_gamut_compression, target_gamut, compression, 1.f, 0.5f, 0.f,
        renodx::tonemap::psychov::PSYCHO30_SOURCE_BOUNDARY_BT709, 0.f);
  }
  [branch]
  if ((SI.v31_highlight_hue_shift > 0.f || SI.v31_highlight_saturation_shift > 0.f) && scene_y > PSYCHO31_SHIFT_START_Y) {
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
    // From the fitted colour, so that the slider's 1 is it to the bit. [OURS: a straight blend, the form of PsychoV31's own
    // gamut_compression (psycho_test31.hlsli, output_lms); RenoDX's fit has no partial one, its strength only goes from a
    // hard to a soft fit, both within the gamut]
    result = lerp(renodx::tonemap::psychov::FitToTargetGamut(result, target_gamut), result, 1.f - SI.v31_gamut_compression);
  }
  return result;
}

#endif  // SRC_TWATTILA_PSYCHO31_HLSLI_
