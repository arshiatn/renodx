/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

#include <d3d11_1.h>
#include <wrl/client.h>
#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/resource.hpp"
#include "../../utils/resource_upgrade.hpp"
#include "../../utils/state.hpp"
#include "../../utils/swapchain.hpp"

// Bandai keeps linear scene light in RGBA8 pictures in two places, which cuts it at 1 and leaves 8-bit steps in the dark:
//  - the screen-space reflection of water and shiny floors (UE class FScreenSpaceLocalReflectionTO14CS and its blurs: compute
//    passes 0xB81E220D, 0x91EC6207, 0x3222F1EF, 0x1408A232, 0xCD0979EF), cut at 1.43 of the scene's light;
//  - the light of a far bright sky that bleeds over near plants (the lighting passes' target 4, its half-size copy 0x3672E8C3
//    and FDeferredStageRadialBlurPassTO14PS 0xA5AFEAB4), cut at 2 of the scene's light.
// These pictures move to RGBA16F view clones when their own pass writes them. By pass, not by size and format: the
// swap chain module's list takes render targets of the screen's shape only, and Unreal has other RGBA8 pictures.
// A picture stays raised until Unreal frees it, also when its pool gives it to another pass (a G-buffer after a change of the
// render size): that pass then writes 16 bits too, uncut. The clone goes with the picture.
namespace talesofarise::light_pictures {

namespace internal {

static renodx::utils::resource::ResourceUpgradeInfo picture_target = {
    .old_format = reshade::api::format::r8g8b8a8_typeless,
    .new_format = reshade::api::format::r16g16b16a16_float,
    .use_resource_view_cloning = true,
    .use_resource_view_hot_swap = true,
};

// A clone is new memory without first data: what stood there (a NaN too) is emptied before the first pass writes it.
constexpr std::array<float, 4> EMPTY = {};

// The stage radial blur's strength, copied back without a wait (it is a few frames old).
static Microsoft::WRL::ComPtr<ID3D11Buffer> strength_copy;
static const ID3D11Device* strength_device = nullptr;  // the copy's, compared only
static bool strength_copy_pending = false;
static std::atomic<float> strength = 0.f;

// Switches the game's RGBA8 picture behind `view` to its 16-bit clone. True once per picture: from then on resource_upgrade
// binds the clone by itself. A clone's own view, another format or an empty slot: false.
inline bool Raise(reshade::api::command_list* cmd_list, const reshade::api::resource_view& view) {
  const auto picture = renodx::utils::resource::GetResourceFromView(cmd_list->get_device(), view);
  if (picture.handle == 0u) return false;
  bool raise = false;
  renodx::utils::resource::UpdateResourceInfo(picture, [&raise](renodx::utils::resource::ResourceInfo* info) {
    if (info->destroyed || info->is_clone || info->is_swap_chain || info->clone_enabled) return;
    if (info->desc.texture.format != reshade::api::format::r8g8b8a8_typeless
        && info->desc.texture.format != reshade::api::format::r8g8b8a8_unorm) return;
    if (info->clone_target == nullptr) {
      info->clone_target = &picture_target;
    }
    raise = true;
  });
  return raise
         && renodx::utils::resource::upgrade::GetResourceClone(
                picture, {.require_enabled = false, .allow_create = true, .activate = true})
                    .handle
                != 0u;
}

}  // namespace internal

// on_draw of the reflection's compute passes: each writes u0.
inline bool OnReflectionPass(reshade::api::command_list* cmd_list) {
  const auto view = renodx::utils::state::GetBoundResourceView(
      cmd_list, reshade::api::shader_stage::compute, reshade::api::descriptor_type::unordered_access_view, 0u);
  if (internal::Raise(cmd_list, view)) {
    const auto clone = renodx::utils::resource::upgrade::GetResourceViewClone(view);
    auto* const target = reinterpret_cast<ID3D11UnorderedAccessView*>(clone.handle);
    if (target != nullptr) {
      auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
      renodx::utils::directx::TryNativeFromReShadeProxy(&context);
      // The second blur keeps 60 % of its last frame, also of what it reads beyond the view.
      context->ClearUnorderedAccessViewFloat(target, internal::EMPTY.data());
      context->CSSetUnorderedAccessViews(0, 1, &target, nullptr);
    }
  }
  return true;
}

// on_draw of the passes that write or copy the far sky's light into render target SLOT. Only while the stage's radial blur
// has a strength: at 0 it returns black and the pictures would hold their memory for nothing.
template <uint32_t SLOT>
inline bool OnSkyLightPass(reshade::api::command_list* cmd_list) {
  if (internal::strength.load(std::memory_order_relaxed) <= 0.f) return true;
  const auto& targets = renodx::utils::swapchain::GetRenderTargets(cmd_list);
  if (SLOT < targets.size() && internal::Raise(cmd_list, targets[SLOT])) {
    // The lighting's target 4 holds 0 by now: Unreal's clear, then the toon passes, which draw 0 into it and whose pixels the
    // lighting leaves alone.
    const auto clone = renodx::utils::resource::upgrade::GetResourceViewClone(targets[SLOT]);
    if (clone.handle != 0u) {
      cmd_list->clear_render_target_view(clone, internal::EMPTY.data());
    }
    renodx::utils::resource::upgrade::RewriteRenderTargets(
        cmd_list, static_cast<uint32_t>(targets.size()), targets.data(), renodx::utils::swapchain::GetDepthStencil(cmd_list));
  }
  return true;
}

// on_draw of FDeferredStageRadialBlurPassTO14PS: reads its strength (b0[28].x) for the frames after this one.
inline bool OnStageRadialBlur(reshade::api::command_list* cmd_list) {
  constexpr uint32_t STRENGTH_ROW = 28u;
  constexpr uint32_t ROW_BYTES = 16u;
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);

  if (internal::strength_copy_pending) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    const HRESULT result = context->Map(internal::strength_copy.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
    if (SUCCEEDED(result)) {
      float strength = 0.f;
      std::memcpy(&strength, mapped.pData, sizeof(strength));
      context->Unmap(internal::strength_copy.Get(), 0);
      if ((strength > 0.f) != (internal::strength.exchange(strength, std::memory_order_relaxed) > 0.f)) {
        renodx::utils::log::i("[Tales] Light of the far sky over near plants: strength ", strength, ".");
      }
    }
    internal::strength_copy_pending = (result == DXGI_ERROR_WAS_STILL_DRAWING);
  }

  if (!internal::strength_copy_pending) {
    Microsoft::WRL::ComPtr<ID3D11DeviceContext1> context1;
    Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
    UINT first_constant = 0;
    UINT constant_count = 0;
    if (SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
      context1->PSGetConstantBuffers1(0, 1, constants.GetAddressOf(), &first_constant, &constant_count);
    }
    if (constants != nullptr) {
      if (internal::strength_copy == nullptr) {
        const D3D11_BUFFER_DESC desc = {
            .ByteWidth = ROW_BYTES,
            .Usage = D3D11_USAGE_STAGING,
            .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
        };
        Microsoft::WRL::ComPtr<ID3D11Device> device;
        context->GetDevice(device.GetAddressOf());
        device->CreateBuffer(&desc, nullptr, internal::strength_copy.GetAddressOf());
        internal::strength_device = device.Get();
      }
      if (internal::strength_copy != nullptr) {
        const UINT row_start = (first_constant + STRENGTH_ROW) * ROW_BYTES;
        const D3D11_BOX row = {.left = row_start, .top = 0, .front = 0, .right = row_start + ROW_BYTES, .bottom = 1, .back = 1};
        context->CopySubresourceRegion(internal::strength_copy.Get(), 0, 0, 0, 0, constants.Get(), 0, &row);
        internal::strength_copy_pending = true;
      }
    }
  }
  return OnSkyLightPass<0>(cmd_list);
}

// destroy_device: the copy belongs to that device. Never asked of the copy itself: ReShade answers a buffer's GetDevice with
// its own device object, whose last reference is gone here; letting go of a new one would destroy it a second time.
inline void OnDestroyDevice(const ID3D11Device* device) {
  if (internal::strength_device != device) return;
  internal::strength_copy.Reset();
  internal::strength_device = nullptr;
  internal::strength_copy_pending = false;
}

}  // namespace talesofarise::light_pictures
