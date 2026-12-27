/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * A set with every option of the add-on's own on, for the tests that ask for all of it: this folder's, and tw_helper_lifetime's
 * whole_set.cpp. What there is to ask for and what a set holds: bridge_lists.h, written by lists.py from the add-on itself.
 */

#pragma once

#include <d3d11_4.h>

#include <array>
#include <cstdint>
#include <string_view>
#include <type_traits>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"

#include "bridge_lists.h"

namespace tw_bridge_textures {

namespace bridge_api = twattila::dlaa_bridge;

// Each name of lists.py's is a member, and a structured binding takes exactly as many names as the structure has members: none is left out.
[[maybe_unused]] inline void EveryOption(const bridge_api::PrepareOptions& options) {
  [[maybe_unused]] const auto& [BRIDGE_OPTION_NAMES] = options;
}
[[maybe_unused]] inline void EveryHandle(const bridge_api::internal::SharedSet& set) {
  [[maybe_unused]] const auto& [BRIDGE_SET_NAMES] = set;
}
static_assert(std::is_same_v<decltype(&bridge_api::Prepare), bool (*)(ID3D11Device*, UINT, UINT, bool, bool, DXGI_FORMAT, bool, uint32_t, uint32_t, uint32_t, bool,
                                                                      bridge_api::PrepareOptions)>,
              "Prepare has another parameter: tell Everything, Prepare below and the shapes of tests.cpp part 3");

// What an option can be: the first value is the one with everything on, each other gets a set of its own. A switch needs no line here. None: red.
template <typename Value>
std::vector<Value> Values(std::string_view option, UINT width, UINT height) {
  if constexpr (std::is_same_v<Value, bool>) {
    if (option == "ask_only") return {false};  // no texture's: a set with it is only asked about
    return {true, false};
  } else if constexpr (std::is_same_v<Value, DXGI_FORMAT>) {
    if (option == "motion_format") return {DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R16G16_FLOAT};
    if (option == "depth_format") return {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R16_FLOAT};
    if (option == "color_format") return {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT};
  } else if constexpr (std::is_same_v<Value, uint32_t>) {
    if (option == "places") return {3, 2, 1};
  } else if constexpr (std::is_same_v<Value, std::array<UINT, 2>>) {
    if (option == "input_size") return {Value{width, height}, Value{width / 2, height / 2}};
  } else if constexpr (std::is_same_v<Value, std::array<uint32_t, 3>>) {
    if (option == "volume_cells") return {bridge_api::VolumeCells(bridge_api::RT_VOLUME_LOW, width, height), Value{}};
  }
  return {};
}

// `visit(name, member, its values)` for every option of `asked`, which it may change.
template <typename Visit>
void EachOption(bridge_api::SetAsked* asked, const Visit& visit) {
  const auto one = [&]<typename Value>(const char* name, Value* value) { visit(name, value, Values<Value>(name, asked->width, asked->height)); };
#define VISIT(name) one(#name, &asked->options.name);
  BRIDGE_OPTIONS(VISIT)
#undef VISIT
}

// FSR for its masks, DLSS's frame generation for the haze: both ask for the most.
inline bridge_api::SetAsked Everything(UINT width, UINT height) {
  bridge_api::SetAsked asked = {.width = width,
                                .height = height,
                                .guides = true,
                                .ray_tracing = true,
                                .fg_format = DXGI_FORMAT_R10G10B10A2_UNORM,
                                .reflections = true,
                                .upscaler = bridge_api::UPSCALER_FSR,
                                .fg_backend = bridge_api::FG_BACKEND_DLSS,
                                .rr_extra = (1u << bridge_api::RR_EXTRA_INPUTS) - 1u,
                                .hit_distance_fill = true};
  EachOption(&asked, [](const char*, auto* value, const auto& values) {
    if (!values.empty()) {
      *value = values.front();
    }
  });
  return asked;
}

inline bool Prepare(ID3D11Device* device, const bridge_api::SetAsked& asked) {
  return bridge_api::Prepare(device, asked.width, asked.height, asked.guides, asked.ray_tracing, asked.fg_format, asked.reflections, asked.upscaler,
                             asked.fg_backend, asked.rr_extra, asked.hit_distance_fill, asked.options);
}

}  // namespace tw_bridge_textures
