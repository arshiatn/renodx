#ifndef SRC_RUSE_SHARED_H_
#define SRC_RUSE_SHARED_H_

// Multiple of 4 floats: DX9 reads it as float4 registers (c200-c211, see SM3 below).
struct ShaderInjectData {
  float peak_white_nits;
  float diffuse_white_nits;
  float graphics_white_nits;
  float swap_chain_encoding;

  // 0 SDR, 1 PsychoV31 (after the response), 3 PsychoV35 (after the response), 4 Extended (the Rendering Mode row's
  // labels 0 - 3; 2 was PsychoV31 Full Replacement until 2026-11-22).
  float hdr;
  float bloom;
  float vignette;

  // Reuse padding without shifting existing injection offsets.
  float motion_blur;
  float depth_of_field;
  float video_autohdr;    // AutoHDR on the videos and loading screens: 0 SDR, 1 video white at Peak
  float video_dithering;  // 1: 1 code value of dither before the video AutoHDR
  float v31_flare;        // 0 none, deeper blacks above it

  // PsychoV31 (Attila's rows, twattila/addon.cpp).
  float v31_exposure;
  float v31_highlights;
  float v31_shadows;
  float v31_contrast;
  float v31_saturation;
  float v31_highlight_contrast;  // above mid gray, 1 V31's own

  float ui_scale;  // CPU-computed gamma 2.2 gain, only used by final UI draws.
  float ui_draw;   // 1 when the current draw targets the backbuffer, otherwise 0.

  float v31_shadow_contrast;  // below mid gray, 1 V31's own
  float video_scale;          // CPU-computed gamma 2.2 Paper White gain for final video draws.
  float v31_dechroma;         // 0 none, bright colors toward white above it
  float v31_highlight_saturation;

  // PsychoV35 (Rendering Mode 3): Musa's (twattila/psycho35.hlsli), its own sliders as V31's, appended.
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
  float v31_roll_off;              // 0 latest, 1 default, 2 soonest
  float v31_gamut_compression;     // 0 none (the display clips), 1 full
  float v31_gamut_compression_mode;  // V31's target: 0 BT.709, 1 BT.2020, 3 Display P3

  // c210: the ray-traced sun visibility's texel (1 / size, then half of it): the object shaders read it by VPOS (O1).
  float rays_texel_x;
  float rays_texel_y;
  float rays_half_texel_x;
  float rays_half_texel_y;

  // c211 (after c210: the patched bytecode reads that register).
  float v31_highlight_hue_shift;         // hue toward the SDR image's above mid gray, 0 - 1
  float v31_highlight_saturation_shift;  // saturation toward the SDR image's, as the hue shift, 0 - 1
  float reserved_10;
  float reserved_11;
};

#define SI shader_injection
#define RUSE_REFERENCE_WHITE 203.f
#define HDR_PEAK (max(SI.peak_white_nits, SI.diffuse_white_nits) / max(SI.diffuse_white_nits, 0.0001f))

#define HDR SI.hdr

#ifndef __cplusplus
#if (__SHADER_TARGET_MAJOR == 3)
// DX9 (the game's shaders): no constant buffers. The addon writes the struct into
// c200-c211 (constant_buffer_offset = 200 * 4). High registers: the game uses the low ones.
float4 shader_injection_registers[12] : register(c200);
static const ShaderInjectData shader_injection = {
  shader_injection_registers[0], shader_injection_registers[1], shader_injection_registers[2],
  shader_injection_registers[3], shader_injection_registers[4], shader_injection_registers[5],
  shader_injection_registers[6], shader_injection_registers[7], shader_injection_registers[8],
  shader_injection_registers[9], shader_injection_registers[10], shader_injection_registers[11]
};
#elif ((__SHADER_TARGET_MAJOR == 5 && __SHADER_TARGET_MINOR >= 1) || __SHADER_TARGET_MAJOR >= 6)
cbuffer shader_injection : register(b13, space50) {
  ShaderInjectData shader_injection : packoffset(c0);
}
#else
// DX11 (the swap chain proxy).
cbuffer shader_injection : register(b13) {
  ShaderInjectData shader_injection : packoffset(c0);
}
#endif

#include "../../shaders/renodx.hlsl"

#endif

#endif  // SRC_RUSE_SHARED_H_
