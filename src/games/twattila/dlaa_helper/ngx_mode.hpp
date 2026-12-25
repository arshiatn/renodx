/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <string>

#include <nvsdk_ngx.h>

#include "../dlaa_bridge.h"
#include "../upscaler_feed.hpp"

// The one choice of NVIDIA's mode for DLSS Super Resolution (talesofarise_dlss/ngx_backend.hpp) and Ray Reconstruction
// (rr_d3d12.hpp), and NGX's render sizes it is made from (the addon gets the same ones: Shared::render_sizes).
namespace twattila::dlaa_helper {

// NGX's modes in the bridge's order (RENDER_SIZES_*): all six are asked for [NV: DLSS Programming Guide 3.2.1 p. 11, "All
// should be checked but sometimes not all are enabled"; DLSS-RR Integration Guide 3.2 p. 13]. Ultra Quality is in no table
// of theirs, only in the enumeration (nvsdk_ngx_defs.h:258): a runtime without it answers 0.
constexpr std::array<NVSDK_NGX_PerfQuality_Value, dlaa_bridge::RENDER_SIZES_MODES> NGX_MODES = {
    NVSDK_NGX_PerfQuality_Value_DLAA,    NVSDK_NGX_PerfQuality_Value_MaxQuality,       NVSDK_NGX_PerfQuality_Value_Balanced,
    NVSDK_NGX_PerfQuality_Value_MaxPerf, NVSDK_NGX_PerfQuality_Value_UltraPerformance, NVSDK_NGX_PerfQuality_Value_UltraQuality,
};
constexpr std::array<const char*, dlaa_bridge::RENDER_SIZES_MODES> NGX_MODE_NAMES = {"DLAA", "Quality", "Balanced", "Performance",
                                                                                     "Ultra Performance", "Ultra Quality"};

using NgxRenderSizes = std::array<dlaa_bridge::RenderSizes, dlaa_bridge::RENDER_SIZES_MODES>;

// NGX's optimal size and range of each mode at an output size. `query`: NGX_DLSS_GET_OPTIMAL_SETTINGS or Ray
// Reconstruction's own NGX_DLSSD_GET_OPTIMAL_SETTINGS. All zero for a mode without a valid answer (the guide's 3.2.1
// p. 11: a mode whose size comes back 0 is not to be offered).
inline NgxRenderSizes ReadRenderSizes(const auto& query, NVSDK_NGX_Parameter* parameters, uint32_t output_width, uint32_t output_height) {
  NgxRenderSizes sizes = {};
  for (size_t mode = 0; mode < NGX_MODES.size(); ++mode) {
    dlaa_bridge::RenderSizes answer;
    float sharpness = 0.f;
    if (NVSDK_NGX_SUCCEED(query(parameters, output_width, output_height, NGX_MODES[mode], &answer.width, &answer.height,
                                &answer.max_width, &answer.max_height, &answer.min_width, &answer.min_height, &sharpness))
        && answer.min_width != 0 && answer.min_height != 0 && answer.min_width <= answer.width && answer.min_height <= answer.height
        && answer.width <= answer.max_width && answer.height <= answer.max_height && answer.max_width <= output_width
        && answer.max_height <= output_height) {
      sizes[mode] = answer;
    }
  }
  return sizes;
}

struct NgxModeChoice {
  uint32_t mode = dlaa_bridge::RENDER_SIZES_DLAA;  // an index of NGX_MODES
  bool known = false;                              // NGX gave a size for it
  bool inside_range = false;                       // its range holds the input size
};

// The mode to create a feature with for an input size: DLAA at the output's size, else the closest mode whose range
// holds the size, else the closest mode.
// src: DLSS Programming Guide 3.2.1 (p. 10), 3.2.2 (p. 12): a mode's optimal size comes from the query, the mode and
// that size go to the create call as given; 3.2.2.1 (p. 12-13): an input inside the mode's range may differ from it.
// DLSS-RR Integration Guide 3.2 (p. 13): Ray Reconstruction's query of its own, the same modes.
// ours: a size that is no mode's optimal one (Ultra Quality's 77 % where NGX has no size for it, the Custom scales: the
// player's pick stays) takes the closest mode; NVIDIA names none for it.
// No sizes from NGX (`known` false: no feature is made): the closest upscaling mode by NVIDIA's shares (upscaler_feed.hpp
// MODE_SHARES), for the rows that follow the mode the player picked, whatever upscales (rt_neeat_host.hpp NEEAT_PICKS).
inline NgxModeChoice ChooseNgxMode(const NgxRenderSizes& sizes, uint32_t width, uint32_t height, uint32_t output_width, uint32_t output_height) {
  NgxModeChoice choice;
  const bool upscaling = width != output_width || height != output_height;
  float closest = std::numeric_limits<float>::infinity();
  for (uint32_t mode = 0; mode < sizes.size(); ++mode) {
    const dlaa_bridge::RenderSizes& candidate = sizes[mode];
    if (candidate.width == 0 || upscaling != (mode != dlaa_bridge::RENDER_SIZES_DLAA)) continue;
    const bool inside_range = width >= candidate.min_width && width <= candidate.max_width && height >= candidate.min_height
                              && height <= candidate.max_height;
#if defined(CONTROL_NGX_MODE_FIRST_IN_RANGE)
    // The control (test/tw_ngx_create_size): Ray Reconstruction's choice before R-2322b M3, the first mode whose range
    // holds the size.
    const float distance = static_cast<float>(mode);
#else
    const float distance = std::abs(static_cast<float>(width) - static_cast<float>(candidate.width)) / static_cast<float>(output_width)
                           + std::abs(static_cast<float>(height) - static_cast<float>(candidate.height)) / static_cast<float>(output_height);
#endif
    const bool same_range = (inside_range == choice.inside_range);
    if (same_range && distance >= closest) continue;
    if (!same_range && choice.inside_range) continue;
    choice = {.mode = mode, .known = true, .inside_range = inside_range};
    closest = distance;
  }
  if (!choice.known && upscaling && output_width != 0) {
    const float share = static_cast<float>(width) / static_cast<float>(output_width);
    choice.mode = dlaa_bridge::RENDER_SIZES_QUALITY;
    for (uint32_t mode = dlaa_bridge::RENDER_SIZES_BALANCED; mode < upscaler_feed::MODE_SHARES.size(); ++mode) {
      if (std::abs(upscaler_feed::MODE_SHARES[mode] - share) < std::abs(upscaler_feed::MODE_SHARES[choice.mode] - share)) {
        choice.mode = mode;
      }
    }
  }
  return choice;
}

// The frame's mode, for the rows that follow it (rt_d3d12.hpp NeeatMode): by the sizes NGX gave for this display, Ray
// Reconstruction's where the settings ask for it, else DLSS's; by NVIDIA's shares where it gave none (FSR and XeSS never
// ask it, on any card; theirs is the paths' filter, their torches are not picked here): RTXPT's preset is the one its player
// picks [NV: 303b408 SampleUI.cpp:54-83]. DLAA at full size, and for an add-on older than the sizes.
inline uint32_t FrameNgxMode(const dlaa_bridge::Shared& shared, uint32_t version) {
  if (version < 36) return dlaa_bridge::RENDER_SIZES_DLAA;
  const std::array<uint32_t, 2> answered = {shared.render_sizes_output_width, shared.render_sizes_output_height};
  // The display's size, told when it changes; an add-on that does not tell it: the one NGX's sizes are for.
  const std::array<uint32_t, 2> display = (version >= 41 && shared.warm_output_width != 0)
                                              ? std::array<uint32_t, 2>{shared.warm_output_width, shared.warm_output_height}
                                              : answered;
  const uint32_t known = shared.render_sizes_known & ((1u << dlaa_bridge::RENDER_SIZES_FEATURES) - 1u);
  NgxRenderSizes sizes = {};
  if (known != 0 && display == answered) {
    const bool reconstruct = version >= 41 && (shared.warm_features & dlaa_bridge::WARM_RECONSTRUCTION) != 0;
    const uint32_t wanted = (reconstruct ? dlaa_bridge::RENDER_SIZES_RR : dlaa_bridge::RENDER_SIZES_DLSS);
    const uint32_t feature = ((known & (1u << wanted)) != 0) ? wanted : static_cast<uint32_t>(std::countr_zero(known));
    std::ranges::copy(shared.render_sizes[feature], sizes.begin());
    if (version >= 39) {
      sizes[dlaa_bridge::RENDER_SIZES_ULTRA_QUALITY] = shared.render_sizes_ultra_quality[feature];
    }
  }
  return ChooseNgxMode(sizes, shared.rt_width, shared.rt_height, display[0], display[1]).mode;
}

// A created feature's mode and preset for the log, NVIDIA's optimal size and range beside the input.
inline std::string DescribeNgxMode(const NgxRenderSizes& sizes, const NgxModeChoice& choice, uint32_t preset, uint32_t width,
                                   uint32_t height, uint32_t output_width, uint32_t output_height) {
  const dlaa_bridge::RenderSizes& chosen = sizes[choice.mode];
  return std::format("SDK mode {} ({}); preset {}; optimal {}x{}; supported input {}x{}..{}x{}; active input {}x{} -> {}x{}",
                     static_cast<int>(NGX_MODES[choice.mode]), NGX_MODE_NAMES[choice.mode],
                     (preset == 0 ? std::string("NVIDIA default") : std::string(1, static_cast<char>('A' + preset - 1))), chosen.width,
                     chosen.height, chosen.min_width, chosen.min_height, chosen.max_width, chosen.max_height, width, height, output_width,
                     output_height);
}

}  // namespace twattila::dlaa_helper
