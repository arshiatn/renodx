#ifndef SRC_GAMES_DIVINITYORIGINALSINENHANCED_SHARED_H_
#define SRC_GAMES_DIVINITYORIGINALSINENHANCED_SHARED_H_

struct ShaderInjectData {
  float peak_white_nits;
  float diffuse_white_nits;
  float graphics_white_nits;
  float swap_chain_encoding;
  float tonemap_type; // 0 = SDR, 1 = UC2 Extended / PsychoV30, 2 = UC2 Extended / Pragmap, 3 = Extended, 4 = PsychoV35.

  float vignette;
  float bloom;
  float godrays; 
  float ui; //visibility fo UI
  float firehighlightmultiplier; // Pragmap fire control.
  float candlehighlightmultiplier; // Pragmap candle control.
  float candlehighlightmultiplierpsycho;  
  float player_light_intensity;
  float local_light_intensity;

  //For PsychoV30
  float exposure;
  float highlights;
  float shadows;
  float cone_response_exponent;
  float contrast;
  float purity_scale;

  float brazier_boost_enabled; // PsychoV30: fixed RGB boost on/off.

  // PsychoV35 (twattila/psycho35.hlsli reads these names).
  float hue_clip;                  // Hue Clip Emulation, 0 - 1
  float v35_exposure;
  float v35_highlights;
  float v35_shadows;
  float v35_contrast;
  float v35_highlight_contrast;    // above mid gray, 1 V35's own
  float v35_shadow_contrast;       // below mid gray, 1 V35's own
  float v35_flare;                 // 0 none, deeper blacks above it
  float v35_saturation;
  float v35_dechroma;              // 0 none, bright colors toward white above it
  float v35_highlight_saturation;
  float v35_roll_off;              // 0 latest, 1 Musa's compression, 2 soonest
  float v35_gamut_compression;     // 0 none (the display clips), 1 full

  float ext_hue_clip;              // HDR (Extended)'s Hue Clip Emulation, 0 - 1
  float sun_shadow_softness;       // the sun's PCSS light size x this, 1 the game's
  float grade_shoulder;            // Smooth Grade Shoulder (Experimental): 1 a smooth shoulder from 0.8, 0 the knee at 1
  float vfx_brightness;            // VFX Brightness (Experimental): the effects' colour x this, 1 the game's (and until a
                                   // restart installs the other effects' patch: addon.cpp OnPresent)
};

#define SI shader_injection
// Keep HDR a binary flag for shared effects and output handling.
#define TONEMAP_SDR 0.f
#define TONEMAP_PSYCHO 1.f
#define TONEMAP_PRAGMAP 2.f
// Each on the scene once, at the stock curve's place, the game's grade after it (shaders/tonemappers.hlsli ApplyOnScene).
#define TONEMAP_EXTENDED 3.f
#define TONEMAP_PSYCHO35 4.f
#define TONEMAP_MODE (SI.tonemap_type)
#define HDR (TONEMAP_MODE == TONEMAP_SDR ? 0.f : 1.f)
// Peak over Paper White, never under 1: the sliders allow Peak 400 with Paper White 500.
#define HDR_PEAK max(SI.peak_white_nits / SI.diffuse_white_nits, 1.f)
// Output SDR: the HDR modes fitted into an SDR display (Peak 1, BT.709).
#define DIVINITY_SDR_OUTPUT (SI.swap_chain_encoding == 2.f)
#define DIVINITY_PEAK (DIVINITY_SDR_OUTPUT ? 1.f : HDR_PEAK)
// Scene white over UI white; SDR output: both the display's white.
#define HDR_INTSCALING (DIVINITY_SDR_OUTPUT ? 1.f : SI.diffuse_white_nits / SI.graphics_white_nits)

// PsychoV35's slider defaults here: the game's own response (Hable's toe below mid gray, its colour at equal
// lightness), Highlight Contrast keeping PsychoV35's highlights. Minimax-fitted on WARP against the game's SDR with R1's
// traced tone map constants (test/tw_divinity1, part 7), with Shadow Contrast as a fifth; the other PsychoV35 sliders
// keep Musa's defaults. No fit reaches 5 % (four 20.6 %, five 18.3 %), so they stay Musa's own (1).
#define DIVINITY_V35_CONTRAST           1.f
#define DIVINITY_V35_SHADOWS            1.f
#define DIVINITY_V35_SATURATION         1.f
#define DIVINITY_V35_HIGHLIGHT_CONTRAST 1.f
#define DIVINITY_V35_SHADOW_CONTRAST    1.f

// PsychoV30 receives linear BT.709, uses the exposed grading controls, and
// returns linear BT.709 (possibly signed for its BT.2020 target volume).
// Input/output anchors remain 0.18; full target projection and automatic
// compression use PsychoV30 defaults. Compatibility placeholders stay neutral.
#define ApplyAttilaPsychoV30(color)                                               \
  renodx_custom::tonemap::psycho30::psychotm_test30(                             \
      (color), DIVINITY_PEAK, SI.exposure, SI.highlights, SI.shadows, SI.contrast,            \
      SI.purity_scale, 1.f, 100.f, 1.f, 1.f, 0, SI.cone_response_exponent)

//extra
#define GODRAYS (HDR == 1.f ? SI.godrays : 1.f)
#define SUN_SHADOW_SOFTNESS SI.sun_shadow_softness
#define LOCAL_LIGHT_INTENSITY (HDR == 1.f ? SI.local_light_intensity : 1.f)
#define PLAYER_LIGHT_INTENSITY (HDR == 1.f ? SI.player_light_intensity : 1.f)
// The add-on's fire and particles (the other effects: vfx_brightness.hpp's cb7).
#define VFX_BRIGHTNESS (HDR == 1.f ? SI.vfx_brightness : 1.f)

#ifndef __cplusplus
#if ((__SHADER_TARGET_MAJOR == 5 && __SHADER_TARGET_MINOR >= 1) || __SHADER_TARGET_MAJOR >= 6)
cbuffer shader_injection : register(b10, space50) { // Changed to b10
#elif (__SHADER_TARGET_MAJOR < 5) || ((__SHADER_TARGET_MAJOR == 5) && (__SHADER_TARGET_MINOR < 1))
cbuffer shader_injection : register(b10) {          // Changed to b10
#endif
  ShaderInjectData shader_injection : packoffset(c0);
}

// Pragmap's JzAzBz takes the scene's absolute light: Paper White, not renodx.hlsl's 203 nits.
#define RENODX_DIFFUSE_WHITE_NITS SI.diffuse_white_nits
#include "../../shaders/renodx.hlsl"

#endif

#endif  // SRC_GAMES_DIVINITYORIGINALSINENHANCED_SHARED_H_
