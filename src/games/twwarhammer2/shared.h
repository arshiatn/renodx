#ifndef SRC_TEMPLATE_SHARED_H_
#define SRC_TEMPLATE_SHARED_H_

struct ShaderInjectData {
  float peak_white_nits;
  float diffuse_white_nits;
  float graphics_white_nits;
  float gamma_correction;
  // float custom_brightness;
  float peak_test;
  float swap_chain_encoding;  // 0 HDR10, 1 scRGB, 2 SDR (gamma 2.2; Peak, Paper White and UI unused)
  // float whiteclip;

  // float dof;
  float uvdistort;
  float hdr;
  float bloom;
  float vignette;
  // float godrays;
  // float filmgrain;
  // float lut;
  // float ui;

  //for ToneMapASS
  float exposure_tpm;
  float highlights_tpm;
  float shadows_tpm;
  float contrast_tpm;
  float saturation_tpm;
  
  //FOR PSYCHOV30:
  float exposure;
  float highlights;
  float shadows;
  float contrast;
  float saturation;
  float cone_response_exponent;

  //TODO: ONLY FOR DEBUG DELETE LATER:
  // float current_adaptive_state_bt709;
  // float current_background_state_bt709;


  //Game specific:
  // float someindicators;

  // VFX Controls //////////////////////////////////////////////////////////////////////////////////
  // float vfxrain;
  // float vfxbloodsplash;
  // float vfxbasebrightness;
  // float vfxweather;
  // float vfxsnow;
  // float vfxfirebrightness;
  // float vfxnormalstrength;
  // float vfxshadowstrength;
  // float vfxlightingstrength;
  // float vfxspecularbrightness;
  // float vfxreflectionbrightness;
  // float vfxsoftparticlestrength;
  // float vfxopacity;
  // float vfxoverallbrightness;
  // float vfxfogamount;
  // float vfxfogbrightness;
  // float vfxdebugslice;
  // float vfxdebugmode;

  // Appended.
  float sharpening;
  float hue_shift;  // PsychoV30 highlight hue shift: 0 none, 1 Test30, 2 full

  // Appended.
  float lensflare;  // lens flares (lensflare00-03), 1 the game's

  // PsychoV31 (Rendering Mode 3), appended.
  float v31_exposure;
  float v31_highlights;
  float v31_shadows;
  float v31_contrast;
  float v31_highlight_contrast;          // above mid gray, 1 V31's own
  float v31_shadow_contrast;             // below mid gray, 1 V31's own
  float v31_flare;                       // 0 none, deeper blacks above it
  float v31_saturation;
  float v31_dechroma;                    // 0 none, bright colors toward white above it
  float v31_highlight_saturation;
  float v31_roll_off;                    // 0 latest, 1 default, 2 soonest
  float v31_gamut_compression;           // 0 none (the display clips), 1 full
  float v31_gamut_compression_mode;      // V31's target: 0 BT.709, 1 BT.2020, 3 Display P3
  float v31_highlight_hue_shift;         // hue toward the SDR image's above mid gray, 0 - 1
  float v31_highlight_saturation_shift;  // saturation toward the SDR image's, as the hue shift, 0 - 1
  // Appended (round 3).
  float video_autohdr;    // AutoHDR on the videos: 0 SDR, 1 video white at Peak
  float video_dithering;  // 1: 1 code value of dither before the video AutoHDR
  float ssao_mode;        // 0 the game's ambient occlusion, 1 visibility bitmask
  float ssao_strength;    // visibility bitmask: an exponent
  float ssao_radius;      // visibility bitmask: x 2 m
  float ssao_thickness;   // visibility bitmask: metres behind each depth sample (more far away)

  // Appended.
  float ssao_quality;     // visibility bitmask: 8 x 2^this samples per side of a slice
  float ssao_directions;  // visibility bitmask: 2^this directions around the view
  float ssao_auto_thickness;  // visibility bitmask: 1 each occluder as thick as it is wide
  float ssao_resolution;  // visibility bitmask: 0 full, 1 half resolution (twwarhammer2/line_sweep_ao.hpp)
  float light_bounce_strength;    // Light Bounce (twattila/light_bounce.hpp): x the bounced light, 0 off
  float light_bounce_radius;      // Light Bounce: metres
  float light_bounce_quality;     // Light Bounce: 8 x 2^this samples per side of a direction
  float light_bounce_directions;  // Light Bounce: 2^this directions
  float light_bounce_resolution;  // Light Bounce: traced at 1 / 2^this of the resolution
  float light_bounce_temporal;    // Light Bounce: 1 the last frames kept
  float light_bounce_multi_bounce;  // Light Bounce: share of the last frame's bounce bounced again
  float light_bounce_checkerboard;  // Light Bounce: 1 half the texels traced each frame (temporal)
  float light_bounce_msaa_pixel;  // Light Bounce: 1 with the game's MSAA the apply once per pixel
  float light_bounce_backface;  // Light Bounce: 1 back faces rejected (experiment)
  float light_bounce_auto_thickness;  // Light Bounce: 1 each occluder as thick as it is wide
  float light_bounce_denoise;  // Light Bounce: 1 the Denoiser
  float sky_deband;               // the sky's debanding and dither (twattila/sky.hlsli): 0 off, 1-3 low / medium / high
  float ssao_temporal;  // visibility bitmask: 1 Temporal Smoothing (twattila/ao_filter.hpp), its noise moving each frame
  float ssao_frame;     // its noise's frame, 0-63 (0: off)
  float ssao_edge_fix;  // Temporal Smoothing's Edge Fix (ao_filter.hpp)
  float ssao_denoise;   // the Denoiser (ao_filter.hpp)
  float sky_smooth;               // the fog's and the sky's sky cube smoothed (twattila/sky_smooth.hlsli): 1 Low, 2 Medium, 3 High
  float sky_smooth_strength;      // how wide, x 0 to 2

  // PsychoV35 (Rendering Mode 4): Musa's (twattila/psycho35.hlsli), its own sliders as V31's, appended.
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

  // Appended (parity round 2026-11-14).
  float someindicators;  // Unit/Building Indicator Brightness: x the indicators' and fire-arc / deployment lines' colour in HDR
  float fog_strength;    // Fog Strength: x the battle fog's opacity (extinction 16AB86F4; its light: addon.cpp FogRays' b8), 1 the game's
  float grass_height_distance;  // Grass Height Distance: x the grass's 100 m (its height, normal and pre-pass), 1 the game's
  float dof;  // Depth of Field: x its circle of confusion (depth_of_field pixel_dof_coc), 1 the game's, 0 off
  // Appended (fix round 2026-11-16): Modded Auto Exposure (shaders/autoexposure00, Warhammer's).
  float auto_exposure_highlight_protection;     // 0: the game's, 1: the metered maximum capped
  float auto_exposure_highlight_headroom_stops; // the cap: last frame's average x 2^this
  float ssao_exact_depth;  // GT-VBAO: 1 Exact Depth Samples (twattila/bitmask.hlsli BitmaskPlaneDepth, Experimental)
  float reflection_game_ao;  // ssr00: the game's AO's share beside t46 (Path-Traced Reflection Occlusion: 1 - its strength; 0: t46 whole)

  float units_per_metre;  // GT-VBAO: the world's units a metre (the campaign map's scale, rt_core.hpp RangeScale; 1 in a battle)
};

#define SI shader_injection
// Output SDR has no Paper White (as Attila).
#define SDR_PAPER_WHITE ((SI.swap_chain_encoding == 2.f) ? 1.f : SI.diffuse_white_nits / SI.graphics_white_nits)
#define AO_NOISE_FRAME SI.ssao_frame  // twwarhammer2/bitmask_ao.hlsli
#define HDR_PEAK max(SI.peak_white_nits, SI.diffuse_white_nits) / max(SI.diffuse_white_nits, 0.000099996454f) //added guard
#define HDR_INTSCALING SI.diffuse_white_nits / SI.graphics_white_nits
#define HDR_STOPS log2(HDR_MAXEXPECTED / HDR_PEAK)

// PsychoV30 keeps a fixed 1.0 exposure, 0.18 input/output anchors, full target
// gamut projection, BT.2020 target volume (BT.709 on Output SDR), and automatic compression. The
// compatibility-only parameters between purity and cone response stay neutral.
// Last: highlight hue shift (SI.hue_shift).
#define ApplyPsychoV30(color)                                               \
  renodx_custom::tonemap::psycho30::psychotm_test30(                             \
      (color), TW_TONE_MAP_PEAK,  SI.exposure, SI.highlights, SI.shadows, SI.contrast,    \
      SI.saturation, 1.f, 100.f, 1.f, 1.f, 0, SI.cone_response_exponent,       \
      0.18f, 0.18f, 1.f, ((SI.swap_chain_encoding == 2.f) ? 0 : 1), 1.f, 0.f, SI.hue_shift)


// For the modded auto exposure
#define AutoExposureHighlightProtection     SI.auto_exposure_highlight_protection
#define AutoExposureHighlightHeadroomStops  SI.auto_exposure_highlight_headroom_stops

// Grass Height Distance on the grass's g_inv_lod_distance (1 / 100 m): its shaders (shaders/grass00-02) and their motion and
// ray-tracing copies. At 1 the same bits; settings not yet written (0) leave the game's.
#define GRASS_INV_DISTANCE(game) ((SI.grass_height_distance > 0.f) ? (game) / SI.grass_height_distance : (game))

// PsychoV35 at the game's own response per map: its Extended Reinhard's shadows below mid gray and its colour at equal
// lightness depend on the map's burn (each weather\battle and campaign lighting .environment's tone_mapping burn, 0 -
// 0.83 in the packs; its brightness is an exposure both modes share). Contrast / Shadows / Saturation / Highlight
// Contrast minimax-fitted on WARP against the game's SDR through t00 2333E142 -> t01 187C9C6D at each burn below (the V35
// fit recipe, its highlight guard ladder), Highlight Contrast keeping PsychoV35's highlights; hdr_to_screen.hlsli interpolates
// them at the bound burn and multiplies the rows by them (the rows' 1: the game's response; Musa's own where the copy is
// missing). Burn 0.5 is Musa's own (1 everywhere); at burn 0.2 (best 5.7 %) and 0.83 (best 13.3 %) no highlight guard
// reaches 5 %: the 10 % guard's fit, as near as the four sliders get.
#define WH2_V35_BURNS               0.f, 0.02f, 0.05f, 0.1f, 0.15f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.83f
#define WH2_V35_CONTRASTS           1.09f, 1.10f, 1.10f, 1.10f, 1.10f, 1.10f, 1.01f, 1.00f, 1.00f, 0.99f, 0.90f
#define WH2_V35_SHADOWS             0.52f, 0.58f, 0.62f, 0.69f, 0.79f, 0.95f, 0.57f, 0.69f, 1.00f, 1.27f, 1.34f
#define WH2_V35_SATURATIONS         0.84f, 0.87f, 0.87f, 0.87f, 0.87f, 0.90f, 0.91f, 0.97f, 1.00f, 1.01f, 0.99f
#define WH2_V35_HIGHLIGHT_CONTRASTS 0.87f, 0.87f, 0.87f, 0.87f, 0.87f, 0.90f, 0.93f, 0.97f, 1.00f, 0.97f, 1.07f
#define WH2_V35_KNOTS               11
// c1.x of the add-on's copy at b4 (ours, "WH2T"): b4 without it is a buffer of the game's (e.g. the battle fog's, its
// density at c0), not a copy, and gets Musa's own.
#define WH2_TONE_MAPPING_COPY_TAG   0x57483254u

// FOR VFX AND EXTRA STUFF
#define HDR                       SI.hdr
// #define SOMEINDICATORS            SI.someindicators
// #define VfxBaseBrightness         SI.vfxbasebrightness
// #define VfxWeatherBrightness      SI.vfxweather
// #define VfxSnowBrightness         SI.vfxsnow
// #define VfxBloodSplashBrightness  SI.vfxbloodsplash
// #define VfxRain                   SI.vfxrain

// #define VfxFireBrightness         SI.vfxfirebrightness
// #define VfxNormalStrength         SI.vfxnormalstrength
// #define VfxShadowStrength         SI.vfxshadowstrength
// #define VfxLightingStrength       SI.vfxlightingstrength
// #define VfxSpecularBrightness     SI.vfxspecularbrightness
// #define VfxReflectionBrightness   SI.vfxreflectionbrightness
// #define VfxSoftParticleStrength   SI.vfxsoftparticlestrength
// #define VfxOpacity                SI.vfxopacity
// #define VfxOverallBrightness      SI.vfxoverallbrightness
// #define VfxFogAmount              SI.vfxfogamount
// #define VfxFogBrightness          SI.vfxfogbrightness
// #define VfxDebugDiffuseSlice SI.vfxdebugslice
// #define VfxDebugDiffuseSliceMode SI.vfxdebugmode
// #define ExposureMode SI.exposuremode
// #define VfxOpacity                1.0f
// #define VfxOverallBrightness      1.0f
// #define VfxFireBrightness         1.0f
// #define VfxNormalStrength         1.0f
// #define VfxShadowStrength         1.0f
// #define VfxLightingStrength       1.0f
// #define VfxSpecularBrightness     1.0f
// #define VfxReflectionBrightness   1.0f
// #define VfxSoftParticleStrength   1.0f
// #define VfxFogAmount              1.0f
// #define VfxFogBrightness          1.0f



#ifndef __cplusplus
#if ((__SHADER_TARGET_MAJOR == 5 && __SHADER_TARGET_MINOR >= 1) || __SHADER_TARGET_MAJOR >= 6)
cbuffer shader_injection : register(b13, space50) {
#elif (__SHADER_TARGET_MAJOR < 5) || ((__SHADER_TARGET_MAJOR == 5) && (__SHADER_TARGET_MINOR < 1))
cbuffer shader_injection : register(b13) {
#endif
  ShaderInjectData shader_injection : packoffset(c0);
}

// PsychoV35's game response at the map's burn (hdr_to_screen.hlsli sets it right before PsychoV35): Contrast, Shadows,
// Saturation, Highlight Contrast x the rows. 1 everywhere else (the same bits).
static float4 wh2_v35_response = 1.f;

// SDR output (Output: SDR, displays without HDR): Peak, Paper White and UI white are all the display's white, so every
// tone mapper and paper white scale lands in SDR; the proxy encodes gamma 2.2.
ShaderInjectData OutputShaderInjection(ShaderInjectData data) {
  data.v35_contrast *= wh2_v35_response.x;
  data.v35_shadows *= wh2_v35_response.y;
  data.v35_saturation *= wh2_v35_response.z;
  data.v35_highlight_contrast *= wh2_v35_response.w;
  [flatten]
  if (data.swap_chain_encoding == 2.f) {
    data.peak_white_nits = 100.f;
    data.diffuse_white_nits = 100.f;
    data.graphics_white_nits = 100.f;
  }
  return data;
}
#undef SI
#define SI OutputShaderInjection(shader_injection)

#include "../../shaders/renodx.hlsl"
#include "../twattila/frame_gamma.hlsli"

#endif

#endif  // SRC_TEMPLATE_SHARED_H_
