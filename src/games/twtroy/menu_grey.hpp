/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The grey picture behind an open menu (Troy, Pharaoh; fade fs_grey, the game's code): the finished frame is drawn grey into a
 * full-size R10G10B10A2 picture and from there back into the frame. Both draws switch their target to its 16-bit clone; behind the
 * second one the 10-bit picture is the game's own again. The glow and the normals have pictures of the same kind: if the game lends
 * them this one, they get it with its 10 bits (the glow's shaders rely on the format's limit).
 */

#pragma once

#include <atomic>
#include <cstdint>

#include <include/reshade.hpp>

#include "../../mods/swapchain.hpp"
#include "../../utils/resource.hpp"
#include "../../utils/swapchain.hpp"

namespace twtroy::menu_grey {

// The 10-bit picture's target view, from the first draw to the second; else 0.
static std::atomic<uint64_t> grey_view = 0u;

// Behind each draw of 8CA9434B.
static void OnDrawn(reshade::api::command_list* cmd_list) {
  const auto& targets = renodx::utils::swapchain::GetRenderTargets(cmd_list);
  if (targets.empty() || targets[0].handle == 0u) return;
  auto* device = cmd_list->get_device();
  bool is_grey_picture = false;
  renodx::utils::resource::GetResourceInfo(
      renodx::utils::resource::GetResourceFromView(device, targets[0]),
      [&is_grey_picture](const renodx::utils::resource::ResourceInfo& info) {
        // Not a back buffer: 10 bits in HDR10, and its clone (the swap chain pass's) always stays on.
        is_grey_picture = info.clone_enabled && !info.is_swap_chain
                          && (info.desc.texture.format == reshade::api::format::r10g10b10a2_unorm
                              || info.desc.texture.format == reshade::api::format::r10g10b10a2_typeless);
      });
  if (is_grey_picture) {
    grey_view.store(targets[0].handle);
    return;
  }

  const reshade::api::resource_view view = {grey_view.exchange(0u)};
  if (view.handle == 0u) return;
  // A first draw whose second one never came: its picture can be gone by now.
  bool alive = false;
  renodx::utils::resource::GetResourceViewInfo(
      view, [&alive](const renodx::utils::resource::ResourceViewInfo& info) { alive = !info.destroyed; });
  if (alive) {
    renodx::mods::swapchain::DeactivateCloneHotSwap(device, view);
  }
}

}  // namespace twtroy::menu_grey
