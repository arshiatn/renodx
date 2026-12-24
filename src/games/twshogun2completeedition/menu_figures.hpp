/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <include/reshade.hpp>

#include "../../utils/resource.hpp"

namespace twshogun2::menu_figures {

// Whether the game made `target` with 8 or 10 bits a channel (it clamps what is drawn to 0 - 1) and the add-on's upgrade took that
// away. The menu figures' shaders (uifigure00 / 01) clamp in its place. The game holds uifigure01's very bytes a second time, for
// see-through things in the scene (rigidstandard ps30_alpha): there the target is the scene's own 16-bit one, never upgraded, and a
// clamp would cut the highlights at 1. A target nobody has seen being made: as in the menus.
inline bool ClampedByTheGame(reshade::api::resource target) {
  bool clamped = true;
  renodx::utils::resource::GetResourceInfo(target, [&clamped](const renodx::utils::resource::ResourceInfo& info) {
    clamped = info.is_swap_chain || info.is_clone || info.clone_target != nullptr;
  });
  return clamped;
}

}  // namespace twshogun2::menu_figures
