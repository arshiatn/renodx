/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstdint>

#include <include/reshade.hpp>

#include "../../mods/shader.hpp"

// Sharper Ground's switch (the mix itself: ground_blend.hlsli). Off, the game's own shader draws: not a copy of it, and nothing is bound.
namespace twattila::sharper_ground {

// ground_blend00 and ground_blend01, the TDD mod's twin.
inline constexpr std::array<uint32_t, 2> SHADERS = {0x60A41D54, 0x9AE10D4F};

static float row = 0.f;  // the setting's value

// 64-bit alone. Ours reads no b13: nothing is pushed. An on_replace turns mods::shader's replacing at the bind off for every shader (its
// Use): the add-on's others are replaced where the game creates them.
inline void SetUp(renodx::mods::shader::CustomShaders* custom_shaders) {
  for (const uint32_t hash : SHADERS) {
    if constexpr (sizeof(void*) == 8) {
      auto& shader = custom_shaders->at(hash);
      shader.on_replace = [](reshade::api::command_list*) { return row != 0.f; };
      shader.on_inject = [](reshade::api::command_list*) { return false; };
    } else {
      custom_shaders->erase(hash);
    }
  }
}

}  // namespace twattila::sharper_ground
