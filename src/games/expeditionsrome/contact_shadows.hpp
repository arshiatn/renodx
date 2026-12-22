/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <utility>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "./sun_light.hpp"

// The sun's light constants for its deferred light draw (the light rectangle vs 0x7C21DA11 with a light's constants at ps b1,
// UE 4.23 FDeferredLightUniformStruct): copied with two changes (cs 0x7A1E0D43), the copy bound for the draw, the game's
// binding back after it. The copy runs in the addon's own context state.
// - Contact shadows (Experimental): Unreal's own. The game's sun light shader already has them (a short screen-space march
//   toward the light, 8 steps), but the game gives its sun a ContactShadowLength of 0.
// - The distance fade to the baked shadows 0 when the light attenuation was written for this draw (sun_attenuation.hlsli: it
//   holds the fade already).
// Registered after what writes the attenuation (dlss_graphics.hpp Install).
namespace expeditionsrome::dlss::contact_shadows {

using Microsoft::WRL::ComPtr;

// Unreal's ContactShadowLength for the sun: a share of the screen (0: the game's, none).
inline std::atomic<float> length = 0.f;
// The ray-traced sun shadows went into this draw's light attenuation (ray_tracing.hpp, just before): none of these.
inline std::atomic<bool> ray_traced = false;

namespace internal {
// 0x7A1E0D43's.
struct Settings {
  float contact_shadow_length = -1.f;
  uint32_t fade_written = 0;
  std::array<uint32_t, 2> padding = {};
  bool operator==(const Settings&) const = default;
};
struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> copy_shader;
  ComPtr<ID3D11Buffer> written;  // the copy as the shader writes it (raw)
  ComPtr<ID3D11UnorderedAccessView> written_uav;
  ComPtr<ID3D11Buffer> light_copy;  // bound for the draw
  ComPtr<ID3D11Buffer> settings;
  Settings uploaded;
  bool failed = false;
  talesofarise::dlss::ConstantBinding game_light;  // the game's binding, put back after the draw
};
static Objects objects;

}  // namespace internal

// The copy's shader and buffers; false: could not be made, so nothing may write the light attenuation (its fade would count
// twice).
inline bool Prepare(ID3D11Device* device) {
  using internal::objects;
  if (objects.device.Get() != device) {
    objects = {.device = device};
    const D3D11_BUFFER_DESC written_desc = {
        .ByteWidth = sun_light::MAX_LIGHT_BYTES,
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
    };
    D3D11_UNORDERED_ACCESS_VIEW_DESC written_uav_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
    written_uav_desc.Buffer = {.FirstElement = 0, .NumElements = sun_light::MAX_LIGHT_BYTES / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW};
    const D3D11_BUFFER_DESC light_copy_desc = {
        .ByteWidth = sun_light::MAX_LIGHT_BYTES,
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    const D3D11_BUFFER_DESC settings_desc = {.ByteWidth = sizeof(internal::Settings), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    objects.failed =
        !talesofarise::dlss::MakeContextState(device, &objects.private_state)
        || FAILED(device->CreateComputeShader(__0x7A1E0D43.data(), __0x7A1E0D43.size(), nullptr, objects.copy_shader.GetAddressOf()))
        || FAILED(device->CreateBuffer(&written_desc, nullptr, objects.written.GetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(objects.written.Get(), &written_uav_desc, objects.written_uav.GetAddressOf()))
        || FAILED(device->CreateBuffer(&light_copy_desc, nullptr, objects.light_copy.GetAddressOf()))
        || FAILED(device->CreateBuffer(&settings_desc, nullptr, objects.settings.GetAddressOf()));
    if (objects.failed) {
      renodx::utils::log::w("[Rome sun light] Could not create the light constants' shader or buffers: no contact, ray-traced or screen-space sun shadows.");
    }
  }
  return !objects.failed;
}

constexpr auto OnLightRectangle = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using internal::objects;
  const bool fade_written = std::exchange(sun_light::attenuation.written, false);
  const float contact_length = (ray_traced.load(std::memory_order_relaxed) ? 0.f : length.load(std::memory_order_relaxed));
  if (!fade_written && contact_length <= 0.f) return {};
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  ComPtr<ID3D11DeviceContext1> context1;
  if (context == nullptr || FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return {};

  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (!Prepare(device.Get())) return {};

  sun_light::Constants constants;
  if (!sun_light::ReadConstants(context1.Get(), &constants)) return {};
  objects.game_light = constants[1];
  const internal::Settings now = {.contact_shadow_length = contact_length, .fade_written = (fade_written ? 1u : 0u)};
  if (now != objects.uploaded) {
    context->UpdateSubresource(objects.settings.Get(), 0, nullptr, &now, 0, 0);
    objects.uploaded = now;
  }
  {
    const talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
    ID3D11Buffer* game_light = objects.game_light.buffer.Get();
    ID3D11Buffer* settings = objects.settings.Get();
    ID3D11UnorderedAccessView* written = objects.written_uav.Get();
    context1->CSSetShader(objects.copy_shader.Get(), nullptr, 0);
    context1->CSSetConstantBuffers1(0, 1, &game_light, &objects.game_light.first, &objects.game_light.count);
    context1->CSSetConstantBuffers(1, 1, &settings);
    context1->CSSetUnorderedAccessViews(0, 1, &written, nullptr);
    context1->Dispatch(1, 1, 1);
  }
  context->CopyResource(objects.light_copy.Get(), objects.written.Get());
  ID3D11Buffer* light_copy = objects.light_copy.Get();
  context->PSSetConstantBuffers(1, 1, &light_copy);
  return {.post_callback = [](Context& command, const void*) {
    auto* context = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&context);
    ComPtr<ID3D11DeviceContext1> context1;
    if (context == nullptr || FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
    ID3D11Buffer* game_light = objects.game_light.buffer.Get();
    context1->PSSetConstantBuffers1(1, 1, &game_light, &objects.game_light.first, &objects.game_light.count);
    objects.game_light = {};
  }};
};

// A device is going away: the addon's objects on it with it.
inline void Release(ID3D11Device* device) {
  if (internal::objects.device.Get() == device) {
    internal::objects = {};
  }
}

}  // namespace expeditionsrome::dlss::contact_shadows
