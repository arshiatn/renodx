/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <embed/shaders.h>

#include "../../utils/log.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "./create_failed.hpp"

// Specular Anti-Aliasing (Experimental, off): the tiled lighting (cs 0x897232B5 and its two permutations: t0 the linear
// depth, t1 the normals, t2 the specular texture, its x the gloss) reads a copy of the specular texture with less gloss where the
// normals change inside a pixel (specular_aa.cs_5_0.hlsl), so the lights' small highlights stop sparkling. After ray
// tracing's guides are taken (the rays and Ray Reconstruction keep the game's roughness); the game's texture back after.
namespace rysesonofrome::specular_aa {

using Microsoft::WRL::ComPtr;

namespace internal {

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> filter;
  ComPtr<ID3D11Texture2D> filtered;  // the size of the game's texture
  ComPtr<ID3D11UnorderedAccessView> filtered_uav;
  ComPtr<ID3D11ShaderResourceView> filtered_srv;
  UINT width = 0;
  UINT height = 0;
  bool failed = false;
  ComPtr<ID3D11ShaderResourceView> game_specular;  // while ours is bound
};
static Objects objects;

constexpr UINT DEPTH_SLOT = 0;
constexpr UINT NORMAL_SLOT = 1;
constexpr UINT SPECULAR_SLOT = 2;

inline bool Create(ID3D11Device* device, UINT width, UINT height) {
  if (objects.device.Get() != device) {
    objects = {};
    objects.device = device;
    const auto failed = [](HRESULT result, const char* object) { return CreateFailed(result, "Specular Anti-Aliasing", object); };
    objects.failed = failed(talesofarise::dlss::MakeContextState(device, &objects.private_state) ? S_OK : E_FAIL, "private_state")
                     || failed(device->CreateComputeShader(__specular_aa.data(), __specular_aa.size(), nullptr,
                                                           objects.filter.GetAddressOf()),
                               "filter");
  }
  if (objects.failed) return false;
  if (objects.width == width && objects.height == height) return objects.filtered_srv != nullptr;
  objects.width = width;
  objects.height = height;
  objects.filtered.Reset();
  objects.filtered_uav.Reset();
  objects.filtered_srv.Reset();
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = DXGI_FORMAT_R16G16B16A16_UNORM,
      .SampleDesc = {.Count = 1},
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
  };
  if (FAILED(device->CreateTexture2D(&desc, nullptr, objects.filtered.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(objects.filtered.Get(), nullptr, objects.filtered_uav.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(objects.filtered.Get(), nullptr, objects.filtered_srv.GetAddressOf()))) {
    objects.filtered_srv.Reset();
    renodx::utils::log::e("[Ryse] Specular Anti-Aliasing: no texture of ", width, "x", height, ", off.");
    return false;
  }
  return true;
}

}  // namespace internal

// Before the tiled lighting's dispatch (its bindings set).
inline void Bind(ID3D11DeviceContext* context) {
  using internal::objects;
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  ComPtr<ID3D11ShaderResourceView> depth;
  ComPtr<ID3D11ShaderResourceView> normal;
  ComPtr<ID3D11ShaderResourceView> specular;
  context->CSGetShaderResources(internal::DEPTH_SLOT, 1, depth.GetAddressOf());
  context->CSGetShaderResources(internal::NORMAL_SLOT, 1, normal.GetAddressOf());
  context->CSGetShaderResources(internal::SPECULAR_SLOT, 1, specular.GetAddressOf());
  if (!depth || !normal || !specular) return;
  ComPtr<ID3D11Resource> resource;
  ComPtr<ID3D11Texture2D> texture;
  specular->GetResource(resource.GetAddressOf());
  if (FAILED(resource.As(&texture))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (!internal::Create(device.Get(), desc.Width, desc.Height)) return;
  {
    const talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
    ID3D11ShaderResourceView* inputs[] = {normal.Get(), specular.Get(), depth.Get()};
    ID3D11UnorderedAccessView* output = objects.filtered_uav.Get();
    context->CSSetShader(objects.filter.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 3, inputs);
    context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
    context->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);
  }
  ID3D11ShaderResourceView* bound = objects.filtered_srv.Get();
  context->CSSetShaderResources(internal::SPECULAR_SLOT, 1, &bound);
  objects.game_specular = specular;
}

// After it: the game's texture back.
inline void Restore(ID3D11DeviceContext* context) {
  using internal::objects;
  if (!objects.game_specular) return;
  context->CSSetShaderResources(internal::SPECULAR_SLOT, 1, objects.game_specular.GetAddressOf());
  objects.game_specular.Reset();
}

// The game's device is going away, or the row is off: the addon's objects on it go.
inline void Release() {
  internal::objects = {};
}

}  // namespace rysesonofrome::specular_aa
