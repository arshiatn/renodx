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

// Natural Skin Light without Ray Reconstruction (shaders/skin01's fixed set of points): each point reads the skin's light
// at the level whose texel is as large as the skin the point stands for (Colbert, Krivanek, GPU-Based Importance Sampling,
// GPU Gems 3, chapter 20.4). Those levels, made before skin01's draw from its own inputs (t4 the light, t2 the mark), are its
// t5, read through s5; what the game had there back after.
namespace rysesonofrome::skin_light {

using Microsoft::WRL::ComPtr;

namespace internal {

constexpr UINT MARK_SLOT = 2;
constexpr UINT LIGHT_SLOT = 4;
constexpr UINT LEVELS_SLOT = 5;
constexpr UINT KINDS = 3;
// The first level's size is a multiple of 2^(LEVEL_COUNT - 1): each texel of a level is then the mean of four of the level
// before. At an odd size GenerateMips leaves a row out or counts it twice, and a bright pixel's light with it.
constexpr UINT LEVEL_COUNT = 9;
constexpr UINT SIZE_STEP = 1u << (LEVEL_COUNT - 1);

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> first_level;
  ComPtr<ID3D11SamplerState> sampler;
  bool failed = false;
  UINT width = 0;  // the light's
  UINT height = 0;
  ComPtr<ID3D11UnorderedAccessView> levels_uav;  // the first level
  ComPtr<ID3D11ShaderResourceView> levels_srv;
  // While ours are bound.
  bool bound = false;
  ComPtr<ID3D11ShaderResourceView> game_view;
  ComPtr<ID3D11SamplerState> game_sampler;
};
static Objects objects;

}  // namespace internal

// Before skin01's draw (its bindings set).
inline void Bind(ID3D11DeviceContext* context) {
  using internal::objects;
  ComPtr<ID3D11DeviceContext1> context1;
  ComPtr<ID3D11ShaderResourceView> mark;
  ComPtr<ID3D11ShaderResourceView> light;
  context->PSGetShaderResources(internal::MARK_SLOT, 1, mark.GetAddressOf());
  context->PSGetShaderResources(internal::LIGHT_SLOT, 1, light.GetAddressOf());
  if (!mark || !light || FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  ComPtr<ID3D11Resource> resource;
  light->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return;
  D3D11_TEXTURE2D_DESC light_desc = {};
  texture->GetDesc(&light_desc);
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  const auto failed = [](HRESULT result, const char* object) { return CreateFailed(result, "Natural Skin Light", object); };
  if (objects.device != device) {
    objects = {.device = device};
    const D3D11_SAMPLER_DESC sampler_desc = {
        .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
        .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
        .ComparisonFunc = D3D11_COMPARISON_NEVER,
        .MaxLOD = D3D11_FLOAT32_MAX,
    };
    objects.failed = failed(talesofarise::dlss::MakeContextState(device.Get(), &objects.private_state) ? S_OK : E_FAIL, "private_state")
                     || failed(device->CreateComputeShader(__skin_light_levels.data(), __skin_light_levels.size(), nullptr,
                                                           objects.first_level.GetAddressOf()),
                               "first_level")
                     || failed(device->CreateSamplerState(&sampler_desc, objects.sampler.GetAddressOf()), "sampler");
  }
  if (objects.failed) return;
  // Half the light's size, then no skin up to the next multiple of SIZE_STEP.
  const UINT width = (((light_desc.Width + 1) / 2) + internal::SIZE_STEP - 1) & ~(internal::SIZE_STEP - 1);
  const UINT height = (((light_desc.Height + 1) / 2) + internal::SIZE_STEP - 1) & ~(internal::SIZE_STEP - 1);
  if (objects.width != light_desc.Width || objects.height != light_desc.Height) {
    objects.width = light_desc.Width;
    objects.height = light_desc.Height;
    objects.levels_uav.Reset();
    objects.levels_srv.Reset();
    const D3D11_TEXTURE2D_DESC levels_desc = {
        .Width = width,
        .Height = height,
        .MipLevels = internal::LEVEL_COUNT,
        .ArraySize = internal::KINDS,
        .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET,
        .MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS,
    };
    ComPtr<ID3D11Texture2D> levels;
    if (failed(device->CreateTexture2D(&levels_desc, nullptr, levels.GetAddressOf()), "levels")
        || failed(device->CreateUnorderedAccessView(levels.Get(), nullptr, objects.levels_uav.GetAddressOf()), "levels_uav")
        || failed(device->CreateShaderResourceView(levels.Get(), nullptr, objects.levels_srv.GetAddressOf()), "levels_srv")) {
      objects.levels_uav.Reset();
      objects.levels_srv.Reset();
    }
  }
  if (!objects.levels_uav || !objects.levels_srv) return;
  {
    const talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
    context->CSSetShader(objects.first_level.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, light.GetAddressOf());
    context->CSSetShaderResources(internal::MARK_SLOT, 1, mark.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, objects.levels_uav.GetAddressOf(), nullptr);
    context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    ID3D11UnorderedAccessView* no_output = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
    context->GenerateMips(objects.levels_srv.Get());
  }
  context->PSGetShaderResources(internal::LEVELS_SLOT, 1, objects.game_view.ReleaseAndGetAddressOf());
  context->PSGetSamplers(internal::LEVELS_SLOT, 1, objects.game_sampler.ReleaseAndGetAddressOf());
  context->PSSetShaderResources(internal::LEVELS_SLOT, 1, objects.levels_srv.GetAddressOf());
  context->PSSetSamplers(internal::LEVELS_SLOT, 1, objects.sampler.GetAddressOf());
  objects.bound = true;
}

// After it: what the game had there back.
inline void Restore(ID3D11DeviceContext* context) {
  using internal::objects;
  if (!objects.bound) return;
  context->PSSetShaderResources(internal::LEVELS_SLOT, 1, objects.game_view.GetAddressOf());
  context->PSSetSamplers(internal::LEVELS_SLOT, 1, objects.game_sampler.GetAddressOf());
  objects.game_view.Reset();
  objects.game_sampler.Reset();
  objects.bound = false;
}

// The game's device is going away: the addon's objects on it with it.
inline void Release() {
  internal::objects = {};
}

}  // namespace rysesonofrome::skin_light
