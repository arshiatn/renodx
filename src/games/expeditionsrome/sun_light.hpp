/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "../../utils/log.hpp"
#include "../talesofarise_dlss/native_state.hpp"

// The sun's deferred light draw, which the ray-traced shadows (ray_tracing.hpp), Bend's shadows and GT-VBGI
// (ue_effects.hpp) and Unreal's contact shadows and distance fade (contact_shadows.hpp) hook: its bindings, and its light attenuation to
// write. Render thread only.
namespace expeditionsrome::dlss::sun_light {

using Microsoft::WRL::ComPtr;

// The draw's vertex shader. UE 4.23 draws only directional lights as a rectangle; spot and point lights are geometry with
// other shaders.
constexpr uint32_t LIGHT_RECTANGLE_SHADER = 0x7C21DA11;
// FDeferredLightUniformStruct at ps b1 is 144 bytes (160 in Unreal's buffer pool); this vertex shader's other passes bind a
// larger View there.
constexpr UINT MIN_LIGHT_BYTES = 144;
constexpr UINT MAX_LIGHT_BYTES = 256;
// The pixel shader's textures: the scene depth, G-buffer A - C and E, the screen-space AO, the light attenuation.
constexpr size_t DEPTH = 1, GBUFFER_A = 2, GBUFFER_B = 3, GBUFFER_C = 4, GBUFFER_E = 6, AMBIENT = 7, ATTENUATION = 8;
using Inputs = std::array<ComPtr<ID3D11ShaderResourceView>, ATTENUATION + 1>;
using Constants = std::array<talesofarise::dlss::ConstantBinding, 2>;

// The draw's View (ps b0) and light (ps b1) bindings; false: not a light's draw.
inline bool ReadConstants(ID3D11DeviceContext1* context, Constants* constants) {
  for (UINT slot = 0; slot < 2; ++slot) {
    auto& binding = (*constants)[slot];
    context->PSGetConstantBuffers1(slot, 1, binding.buffer.ReleaseAndGetAddressOf(), &binding.first, &binding.count);
    if (!binding.buffer) return false;
  }
  const auto& light = (*constants)[1];
  D3D11_BUFFER_DESC desc = {};
  light.buffer->GetDesc(&desc);
  const UINT bytes = std::min(desc.ByteWidth - std::min(light.first * 16, desc.ByteWidth), light.count * 16);
  return bytes >= MIN_LIGHT_BYTES && bytes <= MAX_LIGHT_BYTES;
}

inline Inputs ReadInputs(ID3D11DeviceContext* context) {
  std::array<ID3D11ShaderResourceView*, ATTENUATION + 1> pointers = {};
  context->PSGetShaderResources(0, static_cast<UINT>(pointers.size()), pointers.data());
  Inputs inputs;
  for (size_t index = 0; index < pointers.size(); ++index) inputs[index].Attach(pointers[index]);
  return inputs;
}

// The add-on's view of the last game texture asked for: one at a time (a view holds its texture). One that could not be
// made stays null until another texture comes, and is logged once.
template <typename View>
struct KeptView {
  ComPtr<ID3D11Resource> resource;
  ComPtr<View> view;
};

inline ID3D11RenderTargetView* TargetOf(ID3D11Device* device, ID3D11Resource* resource, DXGI_FORMAT format,
                                        KeptView<ID3D11RenderTargetView>* kept) {
  if (kept->resource.Get() != resource) {
    *kept = {.resource = resource};
    const D3D11_RENDER_TARGET_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
    if (FAILED(device->CreateRenderTargetView(resource, &desc, kept->view.GetAddressOf()))) {
      renodx::utils::log::w("[Rome sun light] No render target view of the game's texture: an effect stays off on it.");
    }
  }
  return kept->view.Get();
}

inline ID3D11ShaderResourceView* SourceOf(ID3D11Device* device, ID3D11Resource* resource, KeptView<ID3D11ShaderResourceView>* kept) {
  if (kept->resource.Get() != resource) {
    *kept = {.resource = resource};
    if (FAILED(device->CreateShaderResourceView(resource, nullptr, kept->view.GetAddressOf()))) {
      renodx::utils::log::w("[Rome sun light] No shader resource view of the game's texture: an effect stays off on it.");
    }
  }
  return kept->view.Get();
}

// The light attenuation's copy, which the shaders that write it read (sun_attenuation.hlsli).
struct Attenuation {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Texture2D> copy;
  ComPtr<ID3D11ShaderResourceView> copy_view;
  ComPtr<ID3D11BlendState> replace;  // no blending, all four channels
  KeptView<ID3D11RenderTargetView> target;
  bool refused = false;  // logged
  bool written = false;  // for the draw to come: it needs a fade of 0 (contact_shadows.hpp)
};
static Attenuation attenuation;

// The light attenuation (`view`: Unreal's B8G8R8A8 target, at least `render_size`; a light without shadows binds a 1 x 1
// white texture) copied into attenuation.copy; its render target to write with attenuation.replace. Null: left alone.
inline ID3D11RenderTargetView* OpenAttenuation(ID3D11DeviceContext* context, ID3D11ShaderResourceView* view,
                                               const std::array<UINT, 2>& render_size) {
  if (view == nullptr) return nullptr;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  if (attenuation.device != device) {
    attenuation = {.device = device};
    D3D11_BLEND_DESC blend_desc = {};
    blend_desc.RenderTarget[0] = {.BlendEnable = FALSE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO,
                                  .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO,
                                  .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                  .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
    if (FAILED(device->CreateBlendState(&blend_desc, attenuation.replace.GetAddressOf()))) {
      renodx::utils::log::w("[Rome sun light] No blend state: no ray-traced or screen-space sun shadows.");
    }
  }
  if (!attenuation.replace) return nullptr;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  D3D11_TEXTURE2D_DESC desc = {};
  if (SUCCEEDED(resource.As(&texture))) texture->GetDesc(&desc);
  if (desc.Width < render_size[0] || desc.Height < render_size[1]) return nullptr;
  if ((desc.Format != DXGI_FORMAT_B8G8R8A8_TYPELESS && desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM) || desc.MipLevels != 1
      || desc.ArraySize != 1 || desc.SampleDesc.Count != 1 || (desc.BindFlags & D3D11_BIND_RENDER_TARGET) == 0) {
    if (!attenuation.refused) {
      renodx::utils::log::w("[Rome sun light] Not Unreal's light attenuation (format ", static_cast<uint32_t>(desc.Format),
                            "): no ray-traced or screen-space sun shadows into it.");
    }
    attenuation.refused = true;
    return nullptr;
  }
  D3D11_TEXTURE2D_DESC copy_desc = {};
  if (attenuation.copy) attenuation.copy->GetDesc(&copy_desc);
  if (desc.Width != copy_desc.Width || desc.Height != copy_desc.Height || desc.Format != copy_desc.Format) {
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_B8G8R8A8_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                       .Texture2D = {.MipLevels = 1}};
    attenuation.copy.Reset();
    attenuation.copy_view.Reset();
    if (FAILED(device->CreateTexture2D(&desc, nullptr, attenuation.copy.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(attenuation.copy.Get(), &view_desc, attenuation.copy_view.GetAddressOf()))) {
      renodx::utils::log::w("[Rome sun light] No copy of the light attenuation: no ray-traced or screen-space sun shadows.");
      attenuation.replace.Reset();  // not tried again on this device
    }
  }
  auto* target = TargetOf(device.Get(), resource.Get(), DXGI_FORMAT_B8G8R8A8_UNORM, &attenuation.target);
  if (!attenuation.copy_view || target == nullptr) return nullptr;
  context->CopyResource(attenuation.copy.Get(), resource.Get());
  return target;
}

// A device is going away: the add-on's objects on it with it.
inline void Release(ID3D11Device* device) {
  if (attenuation.device.Get() == device) attenuation = {};
}

}  // namespace expeditionsrome::dlss::sun_light
