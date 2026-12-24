/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "./dlaa_bridge.h"

// What the upscaler gets (anti_aliasing.hpp, feature_settings.hpp): the colour's encoding, DLSS's preset and Auto's mode. One
// rule for every host. Plain C++ (no NGX header, no D3D): test/tw_upscaler_feed calls it too.
namespace twattila::upscaler_feed {

// NVSDK_NGX_DLSS_Hint_Render_Preset's values (nvsdk_ngx_defs.h:72, :83-85, SDK 310.9.16). Default: NGX picks the model by the
// mode, NVIDIA's over-the-air one too [NV: DLSS Programming Guide 310.9.16 3.12.1].
constexpr uint32_t PRESET_DEFAULT = 0;
constexpr uint32_t PRESET_K = 11;
constexpr uint32_t PRESET_L = 12;
constexpr uint32_t PRESET_M = 13;

// Where the upscaler runs: on the lit scene before the tone mapper (NVIDIA's place: DLSS Programming Guide 310.9.16 3.1,
// DLSS-RR Integration Guide 3.1) or on the tone mapper's output.
enum class ColorStage : uint8_t {
  SCENE_LINEAR = 0,
  TONE_MAPPED = 1,
};

// Whether the upscaler gets the colour's square root (aa_dlaa_prepare; squared back in aa_dlaa_finish). `dlss_preset`: the one
// that runs (NamedPreset). `tone_mapped_root`: the player's DLSS Input for TONE_MAPPED (off: linear at both places).
// SCENE_LINEAR: linear for every preset, as NVIDIA's HDR input (DLSS Programming Guide 310.9.16 3.1.2). Measured 12-19
// (harness run H1): the root there made L and M worse in 24 of 24 dark cells; Ray Reconstruction's result was split.
// TONE_MAPPED: linear too, 3.1.2's form (ATN 12-20). The Square Root choice: [OURS: the root for L, M and Ray Reconstruction.
// On linear colour their dark tones flatten (ATN debug11: shadows one flat grey with coloured fringes; debug28: Ray
// Reconstruction's a flat violet veil; Attila 10-28), and no exposure can lift them: "Preset L always uses AutoExposure"
// (guide 3.9), Ray Reconstruction ignores the exposure (DLSS-RR Integration Guide 3.7). It departs from 3.1.2's linear
// colour; ATN 12-18.] K: linear.
// FSR and XeSS ask for linear colour at both places (FidelityFX SDK 2.4.0 super-resolution-upscaler.md:312;
// xess_sr_developer_guide_english.md:299-300).
constexpr bool SquareRootFeed(ColorStage stage, uint32_t dlss_preset, bool reconstruct, bool is_dlss, bool tone_mapped_root) {
  constexpr std::array<std::array<bool, 4>, 2> ROOT = {{
      // K, M, L, Ray Reconstruction
      {false, false, false, false},  // SCENE_LINEAR
      {false, true, true, true},     // TONE_MAPPED
  }};
  if (!is_dlss || !tone_mapped_root) return false;
  const auto& row = ROOT[static_cast<size_t>(stage)];
  if (reconstruct) return row[3];
  switch (dlss_preset) {
    case PRESET_M: return row[1];
    case PRESET_L: return row[2];
    default: return row[0];
  }
}

// The render sizes of NVIDIA's modes as shares of the display's width, in dlaa_bridge.h RENDER_SIZES_*' order: DLAA,
// Quality, Balanced, Performance, Ultra Performance (Ultra Quality is in no table of theirs) [NV: DLSS-RR Integration Guide
// 310.9.16 3.2; DLSS Programming Guide 310.9.16 3.7.1.1's ratios].
constexpr std::array<float, dlaa_bridge::RENDER_SIZES_ULTRA_QUALITY> MODE_SHARES = {1.f, 2.f / 3.f, 0.58f, 0.5f, 1.f / 3.f};

// NVIDIA's own preset for a render scale (render / display width): K for DLAA, Quality and Balanced, M for Performance,
// L for Ultra Performance (DLSS Programming Guide 310.9.16 3.12). [OURS: the closest of NVIDIA's modes for the sizes it
// names no preset for, Ultra Quality (77 %: K) and Custom.]
inline uint32_t NvidiaPreset(float render_scale) {
  constexpr std::array<uint32_t, MODE_SHARES.size()> PRESETS = {PRESET_K, PRESET_K, PRESET_K, PRESET_M, PRESET_L};
  size_t closest = 0;
  for (size_t mode = 1; mode < MODE_SHARES.size(); ++mode) {
    if (std::abs(MODE_SHARES[mode] - render_scale) < std::abs(MODE_SHARES[closest] - render_scale)) {
      closest = mode;
    }
  }
  return PRESETS[closest];
}

// The preset that runs for the one asked of NGX at a render scale: Default's is the guide's for the mode. The rules that
// depend on the model (the exposure, the colour's encoding, the creation size) read this one.
inline uint32_t NamedPreset(uint32_t preset, float render_scale) {
  return (preset == PRESET_DEFAULT ? NvidiaPreset(render_scale) : preset);
}

// DLSS's Auto mode at an output size [NV: RTX UI Developer Guidelines, "DLSS Super Resolution Options", the default modes'
// table: up to 2560 x 1440 Quality, up to 3840 x 2160 Performance, above it Ultra Performance], other aspects by their
// pixels, the table's megapixels. Below 1920 x 1080 the table turns DLSS off: DLAA's 100 % here [OURS: the method row turns
// DLSS off, this one only picks its size].
constexpr dlaa_bridge::RenderSizesMode AutoMode(uint32_t output_width, uint32_t output_height) {
  const uint64_t pixels = uint64_t{output_width} * output_height;
  if (pixels < 1920ull * 1080ull) return dlaa_bridge::RENDER_SIZES_DLAA;
  if (pixels <= 2560ull * 1440ull) return dlaa_bridge::RENDER_SIZES_QUALITY;
  if (pixels <= 3840ull * 2160ull) return dlaa_bridge::RENDER_SIZES_PERFORMANCE;
  return dlaa_bridge::RENDER_SIZES_ULTRA_PERFORMANCE;
}

}  // namespace twattila::upscaler_feed
