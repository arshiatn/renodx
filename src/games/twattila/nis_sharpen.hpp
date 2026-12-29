/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <span>

#include <include/reshade.hpp>

#include "../../../external/Streamline/source/plugins/sl.nis/NIS/NIS_Config.h"
#include "../../utils/directx.hpp"
#include "./compute_bindings.hpp"
#include "./shared.h"
#include "./frame_gamma.hlsli"

// NVIDIA Image Scaling's sharpening after DLSS or XeSS (nis_sharpen.cs_5_0.hlsl). It runs in the add-on, not in the helper: their
// output there is the scene before the tone mapper, and NVIDIA asks for NIS after it [NV: NIS_Scaler.h].
namespace twattila::nis_sharpen {

// nis_sharpen.cs_5_0.hlsl and nis_sharpen_sdr.cs_5_0.hlsl, or their _256 twins.
struct Shaders {
  std::span<const uint8_t> linear;
  std::span<const uint8_t> encoded;
};

namespace internal {

struct Pass {
  bool encoded = false;  // which shader
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
  Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
#if !defined(_WIN64)
  Microsoft::WRL::ComPtr<ID3D11Texture2D> input;  // a copy of a frame no shader can read
#endif
  Microsoft::WRL::ComPtr<ID3D11Texture2D> output;
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> output_uav;
};

struct State {
  std::shared_mutex mutex;
  Pass pass;
};
static State state;

// The pass's objects for `desc`'s frames; false: not all of them.
inline bool Prepare(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& desc, const Shaders& shaders, bool encoded, Pass* pass) {
  D3D11_TEXTURE2D_DESC made = {};
  if (pass->output) pass->output->GetDesc(&made);
  if (pass->device.Get() == device && pass->encoded == encoded && made.Width == desc.Width && made.Height == desc.Height && made.Format == desc.Format) return true;
  *pass = {};
  constexpr D3D11_BUFFER_DESC CONSTANTS = {.ByteWidth = sizeof(NISConfig), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_TEXTURE2D_DESC output = {.Width = desc.Width, .Height = desc.Height, .MipLevels = 1, .ArraySize = 1, .Format = desc.Format,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
  const auto& shader = (encoded ? shaders.encoded : shaders.linear);
  if (FAILED(device->CreateComputeShader(shader.data(), shader.size(), nullptr, pass->shader.GetAddressOf()))
      || FAILED(device->CreateBuffer(&CONSTANTS, nullptr, pass->constants.GetAddressOf()))
      || FAILED(device->CreateTexture2D(&output, nullptr, pass->output.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(pass->output.Get(), &view, pass->output_uav.GetAddressOf()))) {
    *pass = {};
    return false;
  }
  pass->device = device;
  pass->encoded = encoded;
  return true;
}

}  // namespace internal

// The pass's memory and its device let go.
inline void Release() {
  const std::unique_lock lock(internal::state.mutex);
  internal::state.pass = {};
}

inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.pass.device.Get() == native) internal::state.pass = {};
}

// `frame` (RGBA16F), hdr_to_screen's output with `shader_injection`, sharpened in place by `sharpness` (0-1; 0: nothing runs);
// the game's bindings put back after. False: not sharpened. NVIDIA's input is what the display shows of it (hdr_to_screen.hlsli,
// swap_chain_proxy.hlsli) [NV: NIS_Scaler.h, Color Space and Ranges]: an HDR picture on an HDR output linear, 1.0 = 80 nits;
// an SDR one (Rendering Mode SDR, or an SDR output) as an SDR display gets it, gamma 2.2, 0 to 1, whatever white it is shown at.
inline bool Sharpen(ID3D11DeviceContext* native, ID3D11Texture2D* frame, float sharpness, const ShaderInjectData& shader_injection,
                    const Shaders& shaders) {
  if (sharpness <= 0.f) return false;
  const bool encoded = shader_injection.hdr < 1.f || ATTILA_SDR_OUTPUT;
  const std::unique_lock lock(internal::state.mutex);
  auto* const pass = &internal::state.pass;
  using Microsoft::WRL::ComPtr;
  D3D11_TEXTURE2D_DESC desc = {};
  frame->GetDesc(&desc);
  if ((desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Format != DXGI_FORMAT_R16G16B16A16_TYPELESS) || desc.SampleDesc.Count != 1) return false;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC VIEW = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> frame_view;
  NISConfig config = {};
  ID3D11Texture2D* read = frame;
#if !defined(_WIN64)
  // The 32-bit add-on's scRGB output: hdr_to_screen draws into the swap chain's own back buffer (the 64-bit one's frame is
  // the add-on's own, readable).
  if ((desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0) {
    const D3D11_TEXTURE2D_DESC input = {.Width = desc.Width, .Height = desc.Height, .MipLevels = 1, .ArraySize = 1, .Format = desc.Format,
                                        .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    if (!internal::Prepare(device.Get(), desc, shaders, encoded, pass)
        || (!pass->input && FAILED(device->CreateTexture2D(&input, nullptr, pass->input.GetAddressOf())))) {
      return false;
    }
    native->CopySubresourceRegion(pass->input.Get(), 0, 0, 0, 0, frame, 0, nullptr);
    read = pass->input.Get();
  }
#endif
  if (FAILED(device->CreateShaderResourceView(read, &VIEW, frame_view.GetAddressOf())) || !internal::Prepare(device.Get(), desc, shaders, encoded, pass)
      || !NVSharpenUpdateConfig(config, sharpness, 0, 0, desc.Width, desc.Height, desc.Width, desc.Height, 0, 0,
                                (encoded ? NISHDRMode::None : NISHDRMode::Linear))) {
    return false;
  }
  // The scale and the power that make it so of the frame: its 1.0 is the UI's white, the SDR picture's own white the paper white.
  config.reserved0 = (encoded ? std::pow(ATTILA_PAPER_WHITE, -1.f / 2.2f) : shader_injection.graphics_white_nits / 80.f);
  config.reserved1 = (encoded ? TW_FRAME_GAMMA / 2.2f : TW_FRAME_GAMMA);
  native->UpdateSubresource(pass->constants.Get(), 0, nullptr, &config, 0, 0);
  // The frame is the game's render target now: off while it is read.
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
  ComPtr<ID3D11DepthStencilView> depth;
  native->OMGetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), depth.GetAddressOf());
  for (size_t index = 0; index < game_targets.size(); ++index) targets[index].Attach(game_targets[index]);
  native->OMSetRenderTargets(0, nullptr, nullptr);
  {
    const ComputeBindings<1, 1> bindings(native);
    native->CSSetShader(pass->shader.Get(), nullptr, 0);
    native->CSSetShaderResources(0, 1, frame_view.GetAddressOf());
    native->CSSetConstantBuffers(0, 1, pass->constants.GetAddressOf());
    native->CSSetUnorderedAccessViews(0, 1, pass->output_uav.GetAddressOf(), nullptr);
    native->Dispatch((desc.Width + 31) / 32, (desc.Height + 31) / 32, 1);
  }
  native->CopySubresourceRegion(frame, 0, 0, 0, 0, pass->output.Get(), 0, nullptr);
  native->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), depth.Get());
  return true;
}

}  // namespace twattila::nis_sharpen
