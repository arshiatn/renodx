/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>

#include <embed/shaders.h>

#include "./compute_bindings.hpp"
#include "./output_bindings.hpp"
#include "./pass_timing.hpp"

// The frame's lighting models, a byte a pixel: the stencil the game's sun light draws test. Stencil: the game's own, as the
// passes read it that have its targets off (Ray Reconstruction's guides, the Light Bounce's prepare) [NV: RTXPT's 8-bit
// shader id in its G-buffer, GBufferBindings.hlsli:30, :41-46, :61-63: read per pixel, no copy]. Write: a copy of it, for the
// Light Bounce's composite alone (light_bounce.hpp material_id_of).
namespace twattila::material_id {

struct State {
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> depth;  // the depth-stencil texture `stencil` and the plane below are of
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> stencil;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
  bool written = false;  // this frame
};
// Only on the thread of the game's sun draws (the immediate context's), as anti_aliasing.hpp's guides.
static State state;

// The stencil of the depth-stencil texture behind `depth` (a sun draw's depth channel), its byte in g. Null: none to read (the
// game's MSAA). D3D11 binds it only while that texture is no target, read-only in its depth alone (Attila's sun draws): OutputsOff.
inline ID3D11ShaderResourceView* Stencil(ID3D11Device* device, ID3D11ShaderResourceView* depth) {
  if (depth == nullptr) return nullptr;
  Microsoft::WRL::ComPtr<ID3D11Resource> resource;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  depth->GetResource(resource.GetAddressOf());
  if (FAILED(resource.As(&texture))) return nullptr;
  if (state.device.Get() == device && state.depth == texture) return state.stencil.Get();
  state = {.device = device, .depth = texture};
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  if (desc.Format != DXGI_FORMAT_R24G8_TYPELESS || desc.SampleDesc.Count != 1) return nullptr;
  const D3D11_SHADER_RESOURCE_VIEW_DESC stencil = {
      .Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT,
      .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
      .Texture2D = {.MipLevels = 1},
  };
  if (FAILED(device->CreateShaderResourceView(texture.Get(), &stencil, state.stencil.GetAddressOf()))) return nullptr;
  return state.stencil.Get();
}

// This frame's plane over the view's `size` pixels, once a frame: at the first main view's sun draw, where no guides pass
// writes it beside its own. False: no stencil to read.
inline bool Write(ID3D11DeviceContext* native, ID3D11Device* device, ID3D11ShaderResourceView* depth, const std::array<UINT, 2>& size) {
  if (Stencil(device, depth) == nullptr) return false;
  if (state.written) return true;
  if (!state.uav) {
    D3D11_TEXTURE2D_DESC desc = {};
    state.depth->GetDesc(&desc);
    const D3D11_TEXTURE2D_DESC plane = {
        .Width = desc.Width,
        .Height = desc.Height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R8_UINT,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
    };
    Microsoft::WRL::ComPtr<ID3D11Texture2D> made;
    if (FAILED(device->CreateComputeShader(__aa_rr_guides_material_only.data(), __aa_rr_guides_material_only.size(), nullptr,
                                           state.shader.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateTexture2D(&plane, nullptr, made.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(made.Get(), nullptr, state.srv.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(made.Get(), nullptr, state.uav.GetAddressOf()))) {
      return false;
    }
  }
  const PredicateOff predicate_off(native);
  const OutputsOff outputs_off(native);
  const ComputeBindings<1, 0> game(native);
  native->CSSetShaderResources(0, 1, state.stencil.GetAddressOf());
  native->CSSetUnorderedAccessViews(0, 1, state.uav.GetAddressOf(), nullptr);
  native->CSSetShader(state.shader.Get(), nullptr, 0);
  const pass_timing::OwnPass mark(native, "aa_rr_guides_material_only", pass_timing::Stage::COMPUTE);
  native->Dispatch((size[0] + 7) / 8, (size[1] + 7) / 8, 1);
  state.written = true;
  return true;
}

// This frame's plane (null: not written yet): light_bounce::internal::material_id_of.
inline ID3D11ShaderResourceView* View() {
  return state.written ? state.srv.Get() : nullptr;
}

// Every present.
inline void Update() {
  state.written = false;
}

inline void OnDestroyDevice(const ID3D11Device* device) {
  if (state.device.Get() == device) {
    state = {};
  }
}

}  // namespace twattila::material_id
