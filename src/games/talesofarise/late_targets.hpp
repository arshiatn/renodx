/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Pictures of the finished frame (Unreal games: Tales of Arise, Expeditions: Rome): once the tone mapper has drawn this frame,
 * a render target of the frame's kind bound after it (a capture, a fade, a pass that stands in no list) switches to its 16-bit
 * clone as well, and so does the destination of a copy of the 16-bit frame (else the swap chain module skips that copy as
 * mismatched). ATN, Tales: loading and battle ends showed the frame clamped.
 */

#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <span>

#include <include/reshade.hpp>

#include "../../utils/resource.hpp"
#include "../../utils/resource_upgrade.hpp"

namespace talesofarise::late_targets {

// Set once the tone mapper (or a pass after it) has drawn this frame; the next present starts a new frame.
static std::atomic<bool> frame_tonemapped = false;

// Install's.
static bool single_targets_only = false;

static void OnBindRenderTargetsAndDepthStencil(reshade::api::command_list* cmd_list, uint32_t count,
                                               const reshade::api::resource_view* rtvs, reshade::api::resource_view) {
  if (!frame_tonemapped.load(std::memory_order_relaxed)) return;
  const std::span<const reshade::api::resource_view> targets(rtvs, count);
  if (single_targets_only && std::ranges::count_if(targets, [](const auto& rtv) { return rtv.handle != 0u; }) != 1) return;
  for (const auto& rtv : targets) {
    renodx::utils::resource::upgrade::ActivateCloneHotSwap(cmd_list->get_device(), rtv);
  }
}

static bool OnCopyResource(reshade::api::command_list*, reshade::api::resource source, reshade::api::resource dest) {
  if (!frame_tonemapped.load(std::memory_order_relaxed)) return false;
  // The frame in 16 bits: an active clone, or in scRGB a swap chain buffer itself (RGBA16F; its clone, the swap chain
  // pass's copy, stays off), else the capture holds utils' 8-bit draw of it, clamped (DrawToEightBit).
  bool source_16_bit = false;
  renodx::utils::resource::GetResourceInfo(source, [&source_16_bit](const renodx::utils::resource::ResourceInfo& info) {
    source_16_bit = info.clone_enabled
                    || (info.is_swap_chain && info.desc.texture.format == reshade::api::format::r16g16b16a16_float);
  });
  if (!source_16_bit) return false;
  // Not a swap chain buffer: in scRGB its clone is the swap chain pass's copy (off), which that pass overwrites (black).
  bool activate = false;
  renodx::utils::resource::GetResourceInfo(dest, [&activate](const renodx::utils::resource::ResourceInfo& info) {
    activate = info.clone_target != nullptr && !info.is_swap_chain && !info.clone_enabled;
  });
  if (activate) {
    // utils' activation turns the destination's views on with it: made with the texture, they'd keep reading the 8-bit
    // original, and a later render target bind could no longer hot-swap them. utils' copy makes the clone if missing.
    renodx::utils::resource::upgrade::GetResourceClone(dest, {.require_enabled = false, .allow_create = false, .activate = true});
  }
  return false;
}

static void OnPresent(reshade::api::command_queue*, reshade::api::swapchain*, const reshade::api::rect*, const reshade::api::rect*, uint32_t,
                      const reshade::api::rect*) {
  frame_tonemapped.store(false, std::memory_order_relaxed);
}

// Before the swap chain module's Use: its own handlers then bind / copy the clones. only_single_targets: a pass with several
// targets keeps them all (a game whose upgrade rule names its G-buffer's formats too).
static void Install(bool only_single_targets) {
  single_targets_only = only_single_targets;
  reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBindRenderTargetsAndDepthStencil);
  reshade::register_event<reshade::addon_event::copy_resource>(OnCopyResource);
  reshade::register_event<reshade::addon_event::present>(OnPresent);
}

static void Uninstall() {
  reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBindRenderTargetsAndDepthStencil);
  reshade::unregister_event<reshade::addon_event::copy_resource>(OnCopyResource);
  reshade::unregister_event<reshade::addon_event::present>(OnPresent);
}

}  // namespace talesofarise::late_targets
