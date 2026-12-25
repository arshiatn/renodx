#ifndef SRC_GAMES_DIVINITYORIGINALSINENHANCED_SHARED_H_
#define SRC_GAMES_DIVINITYORIGINALSINENHANCED_SHARED_H_

// The shaders' and the add-on's: one layout, so both are rebuilt together. New fields at the end.
struct ShaderInjectData {
  float peak_white_nits;
  float diffuse_white_nits;
  float graphics_white_nits;
  float swap_chain_encoding;  // twattila/output_encoding.hpp: 0 HDR10, 1 scRGB, 2 SDR

  float rendering_mode;              // RENDERING_MODE_*
  float gamma_correction;            // 1: the picture as a gamma 2.2 display shows it, 0: a gamma 2.0 one
  float hue_clip;                    // Hue Clip Emulation, 0 - 1
  float highlight_saturation_shift;  // 0 - 1

  float bloom;
  float vignette;
  float depth_of_field;
  float sun_shadow_softness;  // the sun's PCSS light size x this

  // PsychoV35 (twattila/psycho35.hlsli reads these names).
  float v35_exposure;
  float v35_highlights;
  float v35_shadows;
  float v35_contrast;
  float v35_highlight_contrast;
  float v35_shadow_contrast;
  float v35_flare;
  float v35_saturation;
  float v35_dechroma;
  float v35_highlight_saturation;
  float v35_roll_off;
  float v35_gamut_compression;
};

#define SI shader_injection

#define RENDERING_MODE_SDR      0.f
#define RENDERING_MODE_EXTENDED 1.f
#define RENDERING_MODE_PSYCHO35 2.f
#define HDR                     ((SI.rendering_mode == RENDERING_MODE_SDR) ? 0.f : 1.f)

#define DIVINITY_SDR_OUTPUT (SI.swap_chain_encoding == 2.f)

// From the tone mapper to the swap chain proxy the frame is the game's own: gamma 2.2 (its tone mapper encodes with
// exactly 1 / 2.2), 1 = Paper White. The proxy decodes it: Gamma Correction on 2.2, off 2.0.
#define TW_FRAME_GAMMA       ((SI.gamma_correction != 0.f) ? 2.2f : 2.f)
#define TW_FRAME_WHITE_NITS  SI.diffuse_white_nits

#ifndef __cplusplus
#if ((__SHADER_TARGET_MAJOR == 5 && __SHADER_TARGET_MINOR >= 1) || __SHADER_TARGET_MAJOR >= 6)
cbuffer shader_injection : register(b10, space50) {
#elif (__SHADER_TARGET_MAJOR < 5) || ((__SHADER_TARGET_MAJOR == 5) && (__SHADER_TARGET_MINOR < 1))
cbuffer shader_injection : register(b10) {
#endif
  ShaderInjectData shader_injection : packoffset(c0);
}

// Every isnan() below tests the bits (as twattila/shared.h's: fxc drops the built-in where it takes a value for never NaN).
#define isnan(x) renodx::math::IsNaN(x)
#include "../../shaders/renodx.hlsl"

float3 DecodeFrame(float3 color) {
  return (SI.gamma_correction != 0.f) ? renodx::color::gamma::DecodeSafe(color, 2.2f) : renodx::color::gamma::DecodeSafe(color, 2.f);
}
#endif

#endif  // SRC_GAMES_DIVINITYORIGINALSINENHANCED_SHARED_H_
