/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <include/reshade.hpp>

#include "./dlaa.hpp"

// Bloom (General): multiplies the glow once. The chain starts from the scene (PPBloomScaleBiasDownsampleAndBlur, its t0) and
// adds up in five PPBloomUpsampleAndBlur draws (bloom00: t0 what the glow goes onto), the last one onto that scene: only
// that one takes the row. The inventory's portrait has a chain of its own before the main view's.
namespace divinity2::bloom {

namespace internal {

// The chain's scene, only compared (no reference held).
static const ID3D11Resource* scene = nullptr;

// The resource a draw's pixel shader reads at t0, only compared.
inline const ID3D11Resource* PixelInput(reshade::api::command_list* cmd_list) {
  ID3D11DeviceContext* native = dlaa::internal::ImmediateContext(cmd_list);
  if (native == nullptr) return nullptr;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
  native->PSGetShaderResources(0, 1, view.GetAddressOf());
  if (view == nullptr) return nullptr;
  Microsoft::WRL::ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  return resource.Get();
}

}  // namespace internal

// PPBloomScaleBiasDownsampleAndBlur (before its draw): the scene this chain starts from.
inline void KeepScene(reshade::api::command_list* cmd_list) {
  internal::scene = internal::PixelInput(cmd_list);
}

// PPBloomUpsampleAndBlur (before its draw): whether it is the chain's last, onto the scene.
inline bool OntoScene(reshade::api::command_list* cmd_list) {
  const ID3D11Resource* base = internal::PixelInput(cmd_list);
  return base != nullptr && base == internal::scene;
}

}  // namespace divinity2::bloom
