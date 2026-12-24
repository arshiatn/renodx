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

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./compute_bindings.hpp"

// Modded Auto Exposure's number: the luminance NVIDIA's tone mapper would show as white, from the lit scene's histogram
// (exposure_histogram.cs, exposure_shown_white.cs) [NV: Donut ToneMappingPasses.cpp ToneMappingPass::SimpleRender: histogram
// cleared, filled, read, each frame, just before the tone mapper].
namespace twattila::scene_exposure {

struct Shaders {
  std::span<const uint8_t> histogram;
  std::span<const uint8_t> shown_white;
};

namespace internal {

struct Objects {
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> histogram_shader;
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> shown_white_shader;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> histogram_srv;
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> histogram_uav;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shown_white_srv;
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> shown_white_uav;
  bool ready = false;     // false with a device: this device refused them, not asked again
  bool measured = false;  // a number no exposure pass has taken yet
};

struct State {
  std::shared_mutex mutex;
  Objects objects;
};
static State state;

}  // namespace internal

// Before the game's pass that meters `scene` (one sample): its histogram and the number. `share`: a buffer laid out as
// render_scale.hlsli's (zw: the part of the scene the 3D drew), null: all of it. The game's compute bindings are put back.
inline void Measure(ID3D11DeviceContext* native, ID3D11ShaderResourceView* scene, ID3D11Buffer* share, const Shaders& shaders) {
  using Microsoft::WRL::ComPtr;
  if (scene == nullptr) return;
  ComPtr<ID3D11Resource> resource;
  scene->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  if (desc.SampleDesc.Count != 1) return;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  const std::unique_lock lock(internal::state.mutex);
  auto& objects = internal::state.objects;
  if (objects.device != device) {
    objects = {.device = device};
    constexpr UINT BINDS = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    constexpr UINT BINS = 256;  // HISTOGRAM_BINS
    constexpr D3D11_BUFFER_DESC HISTOGRAM = {.ByteWidth = BINS * sizeof(uint32_t), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = BINDS};
    constexpr D3D11_SHADER_RESOURCE_VIEW_DESC HISTOGRAM_SRV = {
        .Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER, .Buffer = {.FirstElement = 0, .NumElements = BINS}};
    constexpr D3D11_UNORDERED_ACCESS_VIEW_DESC HISTOGRAM_UAV = {
        .Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.FirstElement = 0, .NumElements = BINS}};
    constexpr D3D11_TEXTURE2D_DESC WHITE = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = BINDS};
    ComPtr<ID3D11Buffer> histogram;
    ComPtr<ID3D11Texture2D> shown_white;
    objects.ready =
        SUCCEEDED(device->CreateComputeShader(shaders.histogram.data(), shaders.histogram.size(), nullptr, objects.histogram_shader.GetAddressOf()))
        && SUCCEEDED(device->CreateComputeShader(shaders.shown_white.data(), shaders.shown_white.size(), nullptr, objects.shown_white_shader.GetAddressOf()))
        && SUCCEEDED(device->CreateBuffer(&HISTOGRAM, nullptr, histogram.GetAddressOf()))
        && SUCCEEDED(device->CreateShaderResourceView(histogram.Get(), &HISTOGRAM_SRV, objects.histogram_srv.GetAddressOf()))
        && SUCCEEDED(device->CreateUnorderedAccessView(histogram.Get(), &HISTOGRAM_UAV, objects.histogram_uav.GetAddressOf()))
        && SUCCEEDED(device->CreateTexture2D(&WHITE, nullptr, shown_white.GetAddressOf()))
        && SUCCEEDED(device->CreateShaderResourceView(shown_white.Get(), nullptr, objects.shown_white_srv.GetAddressOf()))
        && SUCCEEDED(device->CreateUnorderedAccessView(shown_white.Get(), nullptr, objects.shown_white_uav.GetAddressOf()));
    if (!objects.ready) {
      renodx::utils::log::w("[Total War] Modded Auto Exposure: its objects could not be made; the game's exposure stays.");
    }
  }
  if (!objects.ready) return;
  const ComputeBindings<1, 13> game_bindings(native);
  constexpr std::array<UINT, 4> ZERO = {};
  native->ClearUnorderedAccessViewUint(objects.histogram_uav.Get(), ZERO.data());
  native->CSSetShader(objects.histogram_shader.Get(), nullptr, 0);
  native->CSSetShaderResources(0, 1, &scene);
  native->CSSetConstantBuffers(12, 1, &share);
  native->CSSetUnorderedAccessViews(0, 1, objects.histogram_uav.GetAddressOf(), nullptr);
  native->Dispatch((desc.Width + 15u) / 16u, (desc.Height + 15u) / 16u, 1);
  // The histogram from written to read: the output first.
  native->CSSetUnorderedAccessViews(0, 1, objects.shown_white_uav.GetAddressOf(), nullptr);
  native->CSSetShader(objects.shown_white_shader.Get(), nullptr, 0);
  native->CSSetShaderResources(0, 1, objects.histogram_srv.GetAddressOf());
  native->Dispatch(1, 1, 1);
  objects.measured = true;
}

// The number for this exposure pass, once a Measure; null: none (the shader then reads 0, the game's exposure).
inline Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> Take() {
  const std::unique_lock lock(internal::state.mutex);
  if (!internal::state.objects.measured) return nullptr;
  internal::state.objects.measured = false;
  return internal::state.objects.shown_white_srv;
}

// Its memory and its device let go.
inline void Release() {
  const std::unique_lock lock(internal::state.mutex);
  internal::state.objects = {};
}

inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.objects.device.Get() == native) internal::state.objects = {};
}

}  // namespace twattila::scene_exposure
