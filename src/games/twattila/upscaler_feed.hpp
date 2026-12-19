/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// What the upscaler gets (anti_aliasing.hpp, feature_settings.hpp): the colour's encoding and DLSS's preset. One rule for
// every host. Plain C++ (no NGX header, no D3D): test/tw_upscaler_feed calls it too.
namespace twattila::upscaler_feed {

// NVSDK_NGX_DLSS_Hint_Render_Preset's values (nvsdk_ngx_defs.h:83-85, SDK 310.9.16).
constexpr uint32_t PRESET_K = 11;
constexpr uint32_t PRESET_L = 12;
constexpr uint32_t PRESET_M = 13;

// Where the upscaler runs: on the lit scene before the tone mapper (NVIDIA's place: DLSS Programming Guide 310.9.16 3.1,
// DLSS-RR Integration Guide 3.1) or on the tone mapper's output.
enum class ColorStage : uint8_t {
  SCENE_LINEAR = 0,
  TONE_MAPPED = 1,
};

// Whether the upscaler gets the colour's square root (aa_dlaa_prepare; squared back in aa_dlaa_finish).
// SCENE_LINEAR: linear for every preset, as NVIDIA's HDR input (DLSS Programming Guide 310.9.16 3.1.2). Measured 12-19
// (harness run H1): the root there made L and M worse in 24 of 24 dark cells; Ray Reconstruction's result was split.
// TONE_MAPPED: [OURS: the root for L, M and Ray Reconstruction. On linear colour their dark tones flatten (ATN debug11:
// shadows one flat grey with coloured fringes; debug28: Ray Reconstruction's a flat violet veil; Attila 10-28), and no
// exposure can lift them: "Preset L always uses AutoExposure" (guide 3.9), Ray Reconstruction ignores the exposure
// (DLSS-RR Integration Guide 3.7). It departs from 3.1.2's linear colour; ATN 12-18.] K: linear.
// FSR and XeSS ask for linear colour at both places (FidelityFX SDK 2.4.0 super-resolution-upscaler.md:312;
// xess_sr_developer_guide_english.md:299-300).
constexpr bool SquareRootFeed(ColorStage stage, uint32_t dlss_preset, bool reconstruct, bool is_dlss) {
  constexpr std::array<std::array<bool, 4>, 2> ROOT = {{
      // K, M, L, Ray Reconstruction
      {false, false, false, false},  // SCENE_LINEAR
      {false, true, true, true},     // TONE_MAPPED
  }};
  if (!is_dlss) return false;
  const auto& row = ROOT[static_cast<size_t>(stage)];
  if (reconstruct) return row[3];
  switch (dlss_preset) {
    case PRESET_M: return row[1];
    case PRESET_L: return row[2];
    default: return row[0];
  }
}

// NVIDIA's own preset for a render scale (render / display width): K for DLAA, Quality and Balanced, M for Performance,
// L for Ultra Performance (DLSS Programming Guide 310.9.16 3.12). [OURS: the closest of NVIDIA's modes for the sizes it
// names no preset for, Ultra Quality (77 %: K) and Custom.]
inline uint32_t NvidiaPreset(float render_scale) {
  struct Mode {
    float scale;
    uint32_t preset;
  };
  constexpr std::array<Mode, 5> MODES = {{
      {1.f, PRESET_K},
      {2.f / 3.f, PRESET_K},
      {0.58f, PRESET_K},
      {0.5f, PRESET_M},
      {1.f / 3.f, PRESET_L},
  }};
  Mode closest = MODES[0];
  for (const Mode& mode : MODES) {
    if (std::abs(mode.scale - render_scale) < std::abs(closest.scale - render_scale)) {
      closest = mode;
    }
  }
  return closest.preset;
}

}  // namespace twattila::upscaler_feed
