/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <span>

// The G-buffer a lighting draw read, kept for the next frame's trace: that comes first and binds no G-buffer itself. Its guides are
// this frame's only while the game draws into the same textures again: compared here by texture (a game may make its views anew).
// The kept views hold their textures, so no other texture can have taken an address compared with theirs.
namespace twattila::gbuffer_views {

using View = Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>;

namespace internal {

// The texture of `view`, to compare only: no reference is kept.
inline const ID3D11Resource* TextureOf(ID3D11View* view) {
  Microsoft::WRL::ComPtr<ID3D11Resource> texture;
  if (view != nullptr) view->GetResource(texture.GetAddressOf());
  return texture.Get();
}

}  // namespace internal

// Whether both read the same textures, one by one; false with one missing.
inline bool SameTextures(std::span<const View> views, std::span<const View> others) {
  return std::ranges::equal(views, others, [](const View& view, const View& other) {
    return view && other && internal::TextureOf(view.Get()) == internal::TextureOf(other.Get());
  });
}

// As SameTextures, for views a pass may lack: none in both is the same.
inline bool SameOrNone(std::span<const View> views, std::span<const View> others) {
  return std::ranges::equal(views, others, [](const View& view, const View& other) { return internal::TextureOf(view.Get()) == internal::TextureOf(other.Get()); });
}

// The textures of the bound render targets, to compare only (DrawnInto).
using Targets = std::array<const ID3D11Resource*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT>;
inline Targets BoundTargets(ID3D11DeviceContext* context) {
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> bound = {};
  context->OMGetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), nullptr);
  Targets targets = {};
  std::ranges::transform(bound, targets.begin(), internal::TextureOf);
  for (auto* view : bound) {
    if (view != nullptr) view->Release();
  }
  return targets;
}

// Whether every one of `views` reads one of `targets`; false with one missing.
inline bool DrawnInto(std::span<const View> views, const Targets& targets) {
  return std::ranges::all_of(views, [&targets](const View& view) {
    return view && std::ranges::find(targets, internal::TextureOf(view.Get())) != targets.end();
  });
}

}  // namespace twattila::gbuffer_views
