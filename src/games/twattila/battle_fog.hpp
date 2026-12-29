/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <span>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./ask_again.hpp"
#include "./compute_bindings.hpp"
#include "./ssr_hiz.hpp"

// The game's battle fog for the add-on's own D3D11 passes, with ray tracing or without (rt_battle_fog.hlsli; R-2893): at a frame's
// first fog draw its numbers (rt_fog_numbers.cs) into a texture of our own, and the sky cube it reads. The passes that run before
// that draw read the last frame's.
namespace twattila::battle_fog {

using Microsoft::WRL::ComPtr;

struct Views {
  ComPtr<ID3D11ShaderResourceView> numbers;  // 16 x 1, texels 10 to 13 as in the sun texture
  ComPtr<ID3D11ShaderResourceView> sky;      // the fog's cube, as an array of one
};

namespace internal {

struct Objects {
  ComPtr<ID3D11Device> device;
  bool made = false;  // all but `views.sky`
  AskAgain again;     // one of them, or the view of the game's cube, was refused
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> strength;
  ComPtr<ID3D11UnorderedAccessView> numbers_uav;
  Views views;                                // `sky` null: no fog draw in the last frame, or nobody asked
  ComPtr<ID3D11ShaderResourceView> game_sky;  // what `views.sky` was made from
  uint64_t refused_sky = 0;                   // the address of the game's cube whose view was refused: compared alone
};

static struct {
  std::shared_mutex mutex;
  std::span<const uint8_t> code;  // rt_fog_numbers.cs
  bool wanted = false;
  bool written = false;  // this frame
  float strength = 1.f;
  uint64_t frame = 0;
  Objects objects;
} runtime;

constexpr auto OnFogDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const std::unique_lock lock(runtime.mutex);
  if (!runtime.wanted || runtime.written) return {};
  auto* native = ssr_hiz::internal::ImmediateContext(command.cmd_list);
  if (native == nullptr) return {};
  ComPtr<ID3D11Buffer> lighting;
  ComPtr<ID3D11Buffer> fog;
  ComPtr<ID3D11ShaderResourceView> game_sky;
  ComPtr<ID3D11Device> device;
  native->PSGetConstantBuffers(1, 1, lighting.GetAddressOf());
  native->PSGetConstantBuffers(2, 1, fog.GetAddressOf());
  native->PSGetShaderResources(1, 1, game_sky.GetAddressOf());
  native->GetDevice(device.GetAddressOf());
  if (!lighting || !fog || !game_sky) return {};
  auto& objects = runtime.objects;
  if (objects.device != device) {
    objects = {.device = device};
  }
  const auto sky_address = reinterpret_cast<uint64_t>(game_sky.Get());
  if (objects.refused_sky != 0 && objects.refused_sky != sky_address) {  // another cube is asked for at once (ask_again.hpp)
    objects.again = {};
  }
  if (objects.again.Waits(runtime.frame)) return {};
  bool made = objects.made;
  if (!made) {
    objects = {.device = device, .again = objects.again};  // what a refused try left goes
    const D3D11_BUFFER_DESC strength_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_TEXTURE2D_DESC numbers_desc = {
        .Width = 16,
        .Height = 1,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
    };
    ComPtr<ID3D11Texture2D> numbers;
    made = SUCCEEDED(device->CreateComputeShader(runtime.code.data(), runtime.code.size(), nullptr, objects.shader.GetAddressOf()))
           && SUCCEEDED(device->CreateBuffer(&strength_desc, nullptr, objects.strength.GetAddressOf()))
           && SUCCEEDED(device->CreateTexture2D(&numbers_desc, nullptr, numbers.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(numbers.Get(), nullptr, objects.views.numbers.GetAddressOf()))
           && SUCCEEDED(device->CreateUnorderedAccessView(numbers.Get(), nullptr, objects.numbers_uav.GetAddressOf()));
    objects.made = made;
  }
  if (made && objects.game_sky != game_sky) {
    objects.views.sky.Reset();
    objects.game_sky.Reset();
    D3D11_SHADER_RESOURCE_VIEW_DESC game_desc = {};
    game_sky->GetDesc(&game_desc);
    // As rt_battle_fog.hlsli reads it, an array of one, at the level the game's own view begins with.
    const D3D11_SHADER_RESOURCE_VIEW_DESC sky_desc = {
        .Format = game_desc.Format,
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY,
        .TextureCubeArray = {.MostDetailedMip = game_desc.TextureCube.MostDetailedMip, .MipLevels = 1, .First2DArrayFace = 0, .NumCubes = 1},
    };
    ComPtr<ID3D11Resource> cube;
    game_sky->GetResource(cube.GetAddressOf());
    made = game_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURECUBE
           && SUCCEEDED(device->CreateShaderResourceView(cube.Get(), &sky_desc, objects.views.sky.GetAddressOf()));
    if (made) {
      objects.game_sky = game_sky;
      objects.refused_sky = 0;
    } else {
      objects.refused_sky = sky_address;
    }
  }
  if (!made) {
    if (objects.again.Failed(runtime.frame)) {
      renodx::utils::log::w("[Total War] Reflections: the fog's numbers could not be made: no haze in the screen's reflections until they can.");
    }
    return {};
  }
  objects.again = {};
  const std::array<float, 4> strength = {runtime.strength};
  native->UpdateSubresource(objects.strength.Get(), 0, nullptr, strength.data(), 0, 0);
  const ComputeBindings<1, 3> game_bindings(native);
  const std::array<ID3D11Buffer*, 3> constants = {lighting.Get(), fog.Get(), objects.strength.Get()};
  native->CSSetConstantBuffers(0, 3, constants.data());
  native->CSSetUnorderedAccessViews(0, 1, objects.numbers_uav.GetAddressOf(), nullptr);
  native->CSSetShader(objects.shader.Get(), nullptr, 0);
  native->Dispatch(1, 1, 1);
  runtime.written = true;
  return {};
};

}  // namespace internal

// For a pass before the fog draw. Held for the pass alone. Both null: no haze.
inline Views LastFrames() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.objects.views.sky ? internal::runtime.objects.views : Views{};
}

// Every present. `wanted`: a pass of the next frame reads the fog. `strength`: the add-on's Fog Strength. Without a fog draw in this
// frame the cube goes, and the haze with it.
inline void Update(bool wanted, float strength) {
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.wanted = wanted;
  runtime.strength = strength;
  if (!runtime.written || !wanted) {
    runtime.objects.views.sky.Reset();
    runtime.objects.game_sky.Reset();
  }
  runtime.written = false;
  ++runtime.frame;
}

inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  if (runtime.objects.device.Get() != native) return;
  runtime.objects = {};
  runtime.written = false;
}

// `fog_shaders`: rt_scene.hpp FOG_SHADERS. A registration of its own: OnFogDraw there ends early without ray tracing. `numbers_code`:
// rt_fog_numbers.cs, handed over so that a test with ssr_nvidia.hpp in it need not build that shader.
inline void Install(std::span<const uint32_t> fog_shaders, std::span<const uint8_t> numbers_code) {
  internal::runtime.code = numbers_code;
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
  for (const uint32_t hash : fog_shaders) {
    renodx::utils::command_action::Register(
        internal::OnFogDraw, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(internal::OnFogDraw);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyDevice);
}

}  // namespace twattila::battle_fog
