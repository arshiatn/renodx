/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <utility>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "./compute_bindings.hpp"
#include "./levelled_texture.hpp"
#include "./pass_timing.hpp"

// The game's sky cube filtered by roughness for the reflections without rays (sky_filter.hlsli; R-2839), made at a reflection draw
// when the game drew another sky [NV: RTXPT 1.9.0 IntroSample.cpp:285-361 makes hers each frame and says that a change would do].
// ssr_nvidia.hpp's mutex guards all but the two atomics.
namespace twattila::sky_filter {

using Microsoft::WRL::ComPtr;

// Raised by whatever draws into a cube the game's reflections may read (rt_scene.hpp OnSkyDomeDraw, OnSkyCloudDraw), before the draw.
static std::atomic<uint32_t> sky_draws = 0;

namespace internal {

constexpr UINT SIDE = 256;        // [NV: IntroSample.cpp:51-55]
constexpr UINT LEVELS = 8;        // sky_filter.hlsli SKY_LAST_LEVEL + 1
constexpr UINT PLAIN_LEVELS = 6;  // down to 8 x 8 a face [NV: EnvMapBaker.cpp:310]

static struct {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11ComputeShader> hold;
  ComPtr<ID3D11ComputeShader> down;
  ComPtr<ID3D11ComputeShader> filter;
  LevelledTexture filtered;
  ComPtr<ID3D11Resource> cube;  // the game's, what `filtered` was made from: held, a later one could have its address
  uint32_t draws = 0;           // `sky_draws` then
} state;
static std::atomic<uint64_t> held_cube = 0;  // `state.cube`'s address, for the callbacks below

// The game writes into its cube: false, the game's call goes on.
inline bool OnWritten(reshade::api::resource resource) {
  if (const uint64_t held = held_cube.load(std::memory_order_relaxed); held != 0 && resource.handle == held) {
    sky_draws.fetch_add(1, std::memory_order_relaxed);
  }
  return false;
}

// All the cube's levels made by the runtime: whatever drew into it, known to us or not, ends with this call.
inline bool OnGenerateMips(reshade::api::command_list* cmd_list, reshade::api::resource_view view) {
  if (view.handle == 0 || held_cube.load(std::memory_order_relaxed) == 0) return false;
  return OnWritten(cmd_list->get_device()->get_resource_from_view(view));
}

// Copies and updates: how the game can fill a cube that no draw reaches (the campaign map's is no render target).
inline bool OnCopyResource(reshade::api::command_list*, reshade::api::resource, reshade::api::resource dest) {
  return OnWritten(dest);
}
inline bool OnCopyTexture(reshade::api::command_list*, reshade::api::resource, uint32_t, const reshade::api::subresource_box*,
                          reshade::api::resource dest, uint32_t, const reshade::api::subresource_box*, reshade::api::filter_mode) {
  return OnWritten(dest);
}
inline bool OnUpdateTexture(reshade::api::device*, const reshade::api::subresource_data&, reshade::api::resource dest, uint32_t,
                            const reshade::api::subresource_box*) {
  return OnWritten(dest);
}
inline bool OnUpdateTextureCommand(reshade::api::command_list*, const reshade::api::subresource_data&, reshade::api::resource dest,
                                   uint32_t, const reshade::api::subresource_box*) {
  return OnWritten(dest);
}

}  // namespace internal

inline void Release() {
  internal::held_cube.store(0, std::memory_order_relaxed);
  internal::state = {};
}

// The filtered sky of the game's `cube`, for `linear_clamp` (linear between the levels too, no bias); null: not available.
inline ID3D11ShaderResourceView* Ready(ID3D11DeviceContext* native, ID3D11Device* device, ID3D11ShaderResourceView* cube, ID3D11SamplerState* linear_clamp) {
  auto& state = internal::state;
  if (cube == nullptr) return nullptr;
  D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
  cube->GetDesc(&desc);
  if (desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURECUBE) return nullptr;
  ComPtr<ID3D11Resource> resource;
  cube->GetResource(resource.GetAddressOf());
  const uint32_t draws = sky_draws.load(std::memory_order_relaxed);
  if (state.device.Get() == device && state.cube == resource && state.draws == draws) return state.filtered.view.Get();
  if (state.device.Get() != device) {
    Release();
    state.device = device;
  }
  const std::array<UINT, 2> size = {internal::SIDE, internal::SIDE};
  LevelledTexture source;  // the held copy and its plain levels: 4.2 MB, gone after this
  const bool made = (state.filter
                     || (SUCCEEDED(device->CreateComputeShader(__sky_filter_hold.data(), __sky_filter_hold.size(), nullptr, state.hold.ReleaseAndGetAddressOf()))
                         && SUCCEEDED(device->CreateComputeShader(__sky_filter_down.data(), __sky_filter_down.size(), nullptr, state.down.ReleaseAndGetAddressOf()))
                         && SUCCEEDED(device->CreateComputeShader(__sky_filter.data(), __sky_filter.size(), nullptr, state.filter.GetAddressOf()))))
                    && MakeLevels(device, size, internal::PLAIN_LEVELS, DXGI_FORMAT_R16G16B16A16_FLOAT, &source, true)
                    && MakeLevels(device, size, internal::LEVELS, DXGI_FORMAT_R16G16B16A16_FLOAT, &state.filtered, true);
  if (!made) {
    Release();
    return nullptr;
  }
  const ComputeBindings<1, 0> game_bindings(native);
  const pass_timing::OwnPass mark(native, "sky_filter", pass_timing::Stage::COMPUTE);
  native->CSSetSamplers(0, 1, &linear_clamp);
  // The view off before the level is written, the written level bound before the one above it is read.
  const auto pass = [native](ID3D11ComputeShader* shader, ID3D11ShaderResourceView* from, const LevelledTexture& to, UINT level) {
    constexpr ID3D11ShaderResourceView* NO_VIEW = nullptr;
    native->CSSetShader(shader, nullptr, 0);
    native->CSSetShaderResources(0, 1, &NO_VIEW);
    native->CSSetUnorderedAccessViews(0, 1, to.level_uavs[level].GetAddressOf(), nullptr);
    native->CSSetShaderResources(0, 1, &from);
    const UINT groups = ((internal::SIDE >> level) + 7) / 8;
    native->Dispatch(groups, groups, 6);
  };
  pass(state.hold.Get(), cube, source, 0);
  for (UINT level = 1; level < internal::PLAIN_LEVELS; ++level) {
    pass(state.down.Get(), source.level_views[level - 1].Get(), source, level);
  }
  for (UINT level = 1; level < internal::LEVELS; ++level) {
    pass(state.filter.Get(), source.view.Get(), state.filtered, level);
  }
  ComPtr<ID3D11Resource> held;
  ComPtr<ID3D11Resource> filtered;
  source.view->GetResource(held.GetAddressOf());
  state.filtered.view->GetResource(filtered.GetAddressOf());
  for (UINT face = 0; face < 6; ++face) {
    native->CopySubresourceRegion(filtered.Get(), D3D11CalcSubresource(0, face, internal::LEVELS), 0, 0, 0, held.Get(),
                                  D3D11CalcSubresource(0, face, internal::PLAIN_LEVELS), nullptr);
  }
  state.cube = std::move(resource);
  state.draws = draws;
  internal::held_cube.store(reinterpret_cast<uint64_t>(state.cube.Get()), std::memory_order_relaxed);
  return state.filtered.view.Get();
}

inline void Install() {
  reshade::register_event<reshade::addon_event::generate_mipmaps>(internal::OnGenerateMips);
  reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::register_event<reshade::addon_event::copy_texture_region>(internal::OnCopyTexture);
  reshade::register_event<reshade::addon_event::update_texture_region>(internal::OnUpdateTexture);
  reshade::register_event<reshade::addon_event::update_texture_region_command>(internal::OnUpdateTextureCommand);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::generate_mipmaps>(internal::OnGenerateMips);
  reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::unregister_event<reshade::addon_event::copy_texture_region>(internal::OnCopyTexture);
  reshade::unregister_event<reshade::addon_event::update_texture_region>(internal::OnUpdateTexture);
  reshade::unregister_event<reshade::addon_event::update_texture_region_command>(internal::OnUpdateTextureCommand);
}

}  // namespace twattila::sky_filter
