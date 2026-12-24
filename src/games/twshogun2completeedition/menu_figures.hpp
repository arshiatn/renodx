/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstdint>

#include <include/reshade.hpp>

#include "../../utils/resource.hpp"
#include "../../utils/swapchain.hpp"

namespace twshogun2::menu_figures {

// uifigure00 / 01 (variantweightedvtf, rigidstandard ps30_main_ui).
constexpr std::array<uint32_t, 2> PIXEL_SHADERS = {0xF45347E8, 0xA406D4BE};

// Whether a draw with one of them takes the add-on's shader, which clamps to 0 - 1: where the game made the target with 8 or 10 bits
// a channel (it clamps what is drawn) and the add-on's upgrade took that away. The game holds uifigure01's very bytes a second time,
// for see-through things in the scene (rigidstandard ps30_alpha): there the target is the scene's own 16-bit one, never upgraded, and
// a clamp would cut the highlights at 1. No target, or one nobody has seen being made: as in the menus.
inline bool OnReplace(reshade::api::command_list* cmd_list) {
  const auto& targets = renodx::utils::swapchain::GetRenderTargets(cmd_list);
  if (targets.empty() || targets.front().handle == 0u) return true;
  const reshade::api::resource target = cmd_list->get_device()->get_resource_from_view(targets.front());
  if (target.handle == 0u) return true;
  bool clamped = true;
  renodx::utils::resource::GetResourceInfo(target, [&clamped](const renodx::utils::resource::ResourceInfo& info) {
    clamped = info.is_swap_chain || info.is_clone || info.clone_target != nullptr;
  });
  return clamped;
}

}  // namespace twshogun2::menu_figures
