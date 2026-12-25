/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <utility>

#include <include/reshade.hpp>

#include "../../mods/shader.hpp"
#include "../../mods/swapchain.hpp"

namespace twattila::d3d11_alone {

// For a game that can also start in a DirectX 12 mode: there its swap chain and its shaders stay the game's. The swap chain
// proxy, which encodes our HDR output, is Direct3D 11's: an upgraded Direct3D 12 chain would show the game's SDR picture raw
// as HDR. Our constants do not fit a Direct3D 12 root signature (86 to 94 values; it holds 64 at most, the game's own
// included): the push past its end hung the GPU (test/tw_d3d12_mode). Before swapchain::Use and shader::Use, once every
// shader stands in `custom_shaders`.
inline void Configure(renodx::mods::shader::CustomShaders* custom_shaders) {
  renodx::mods::swapchain::ignored_device_apis = {reshade::api::device_api::d3d12};
  renodx::mods::shader::ignored_device_apis = {reshade::api::device_api::d3d12};
  for (auto& [hash, shader] : *custom_shaders) {
    if (shader.code.empty()) continue;
    shader.code_by_device = {{reshade::api::device_api::d3d11, std::exchange(shader.code, {})}};
  }
}

}  // namespace twattila::d3d11_alone
