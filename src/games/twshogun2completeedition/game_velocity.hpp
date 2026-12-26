/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <mutex>
#include <shared_mutex>

#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"

#include "./object_velocity.hpp"

// The game's own velocity at the sun light draws, for the AO's history (twattila/ao_filter.hpp GameMotion): the G-buffer's fourth
// target (R16G16_FLOAT at the display's size: rendered pixels, this frame's place minus last frame's, y up, no jitter; units,
// cloth, grass, leaves, branches, imposters and wind flags write it: gbuffer.hlsl calc_motion_vector). Found where the game binds it,
// so also without the game's DLSS; the sea binds an R8 texture there (its format keeps it out).
namespace twshogun2::game_velocity {

namespace internal {

struct State {
  std::shared_mutex mutex;
  UINT display_width = 0;
  UINT display_height = 0;
  Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;  // held: its address cannot come back as another's
  bool bound = false;                                     // since the last present
  object_velocity::internal::ReadView view;
  bool warned = false;
};

static State state;

}  // namespace internal

inline void OnBindRenderTargets(reshade::api::command_list* cmd_list, uint32_t count, const reshade::api::resource_view* targets,
                                reshade::api::resource_view) {
  if (count < 4 || targets == nullptr || targets[3].handle == 0) return;
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  auto* target = reinterpret_cast<ID3D11RenderTargetView*>(targets[3].handle);
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  if (state.target.Get() != target) {
    D3D11_RENDER_TARGET_VIEW_DESC view_desc = {};
    target->GetDesc(&view_desc);
    if (view_desc.Format != DXGI_FORMAT_R16G16_FLOAT) return;
    Microsoft::WRL::ComPtr<ID3D11Resource> resource;
    target->GetResource(resource.GetAddressOf());
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    if (FAILED(resource.As(&texture))) return;
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    if (desc.Width != state.display_width || desc.Height != state.display_height) return;
    state.target = target;
  }
  state.bound = true;
}

// Present: the next frame's is looked for; one the game no longer binds (a menu, another display size) let go.
inline void OnPresent(reshade::api::command_queue*, reshade::api::swapchain* swapchain, const reshade::api::rect*,
                      const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  const auto display = swapchain->get_device()->get_resource_desc(swapchain->get_current_back_buffer());
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  if (!state.bound || state.display_width != display.texture.width || state.display_height != display.texture.height) {
    state.target.Reset();
    state.view = {};
  }
  state.bound = false;
  state.display_width = display.texture.width;
  state.display_height = display.texture.height;
}

// This frame's, to read; null: not bound since the last present.
inline Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> Take() {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  if (!state.bound) return {};
  Microsoft::WRL::ComPtr<ID3D11Resource> resource;
  state.target->GetResource(resource.GetAddressOf());
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  resource->GetDevice(device.GetAddressOf());
  auto* view = object_velocity::internal::ReadThrough(device.Get(), resource.Get(), DXGI_FORMAT_UNKNOWN, &state.view);
  if (view == nullptr && !state.warned) {
    state.warned = true;
    renodx::utils::log::w("[Shogun 2] AO filter: no view to read the game's motion vectors: the camera's motion only.");
  }
  return view;
}

// The game's device is going away: its texture let go with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  const std::unique_lock lock(internal::state.mutex);
  internal::state.target.Reset();
  internal::state.view = {};
  internal::state.bound = false;
}

inline void Uninstall() {
  const std::unique_lock lock(internal::state.mutex);
  internal::state.target.Reset();
  internal::state.view = {};
  internal::state.bound = false;
}

}  // namespace twshogun2::game_velocity
