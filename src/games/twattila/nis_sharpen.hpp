/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <span>

#include "../../../external/Streamline/source/plugins/sl.nis/NIS/NIS_Config.h"
#include "./compute_bindings.hpp"

// NVIDIA Image Scaling's sharpening after DLSS (nis_sharpen.cs_5_0.hlsl). It runs in the add-on, not in the helper: DLSS's
// output there is the scene before the tone mapper, and NVIDIA asks for NIS after it [NV: NIS_Scaler.h].
namespace twattila::nis_sharpen {

// nis_sharpen.cs_5_0.hlsl and nis_sharpen_sdr.cs_5_0.hlsl.
struct Shaders {
  std::span<const uint8_t> linear;
  std::span<const uint8_t> encoded;
};

struct Pass {
  bool encoded = false;  // which shader
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
  Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> output;
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> output_uav;
};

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

// `frame` (RGBA16F: linear, its 1.0 `white` x 80 nits; `white` 0: SDR's encoded colour) sharpened in place by `sharpness` (0-1;
// 0: nothing runs, the pass's memory let go); the game's bindings put back after. False: not sharpened.
inline bool Sharpen(ID3D11DeviceContext* native, ID3D11Texture2D* frame, float sharpness, float white, const Shaders& shaders, Pass* pass) {
  if (sharpness <= 0.f) {
    *pass = {};
    return false;
  }
  using Microsoft::WRL::ComPtr;
  D3D11_TEXTURE2D_DESC desc = {};
  frame->GetDesc(&desc);
  if ((desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Format != DXGI_FORMAT_R16G16B16A16_TYPELESS) || desc.SampleDesc.Count != 1) return false;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC VIEW = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> frame_view;
  NISConfig config = {};
  if (FAILED(device->CreateShaderResourceView(frame, &VIEW, frame_view.GetAddressOf())) || !Prepare(device.Get(), desc, shaders, white == 0.f, pass)
      || !NVSharpenUpdateConfig(config, sharpness, 0, 0, desc.Width, desc.Height, desc.Width, desc.Height, 0, 0,
                                (white == 0.f ? NISHDRMode::None : NISHDRMode::Linear))) {
    return false;
  }
  config.reserved0 = (white == 0.f ? 1.f : white);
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
