/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// The frame's light list without a cut through a stack of lights, for Path-Traced Torch Light (rt_core.hpp Trace): a
// burning house has up to 6 lights at one place with nearly the same reach. Where only some of them are listed, the light
// shaders take a missing one for its listed neighbour (rt_light_match.h) and leave it to the helper's DI, which never got
// it: its light is gone. So a stack is listed whole or not at all; left out, it keeps the game's own light.
// [OURS: NVIDIA lists every light of the frame, each with its own index (spec:rtxdi@fdbd9b3:Doc/RtxdiApplicationBridge.md
// RAB_TranslateLightIndex), so nothing is cut; the bridge holds 128 of a night's 4800.]
// A tile's own cut (more than 32 listed lights reach one 8 x 8 tile, rt_local_lights.hlsli) can still part one stack, the
// tile's last: a stack's lights stand together in the list. It cost nothing in the recorded night (tw_torch_di).

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <utility>
#include <vector>

#include "./rt_light_match.h"

namespace twattila::light_stacks {

// Kept between frames for its room.
struct Workspace {
  std::vector<uint32_t> cells;  // a cell's latest light + 1, 0 none (hashed: several cells can share one)
  std::vector<uint32_t> next;   // the one before it in the cell, as `cells`
  std::vector<uint8_t> seen;
  std::vector<uint32_t> stack;
};

// `lights`: xyz, w the reach. `leads`: indices into it, the best first; `picked` gets up to `room` indices, each lead with
// its whole stack behind it, a stack without room left out. `any_reach`: the lights at one place are one stack whatever
// their reach (the mask's words are shadow ratios too, RT_LIGHT_WORDS_RATIO: the shaders go by the place alone there).
template <std::ranges::random_access_range Lights, std::ranges::input_range Leads>
void PickWhole(const Lights& lights, const Leads& leads, size_t room, bool any_reach, Workspace* workspace, std::vector<uint32_t>* picked) {
  const auto count = static_cast<uint32_t>(std::ranges::size(lights));
  // Cells of twice the match distance: a light's neighbours lie in at most two of them an axis.
  const uint32_t mask = std::bit_ceil(std::max(count, 1u)) - 1u;
  const auto cell_at = [&](float x, float y, float z) {
    const auto bits = [](float metres) { return std::bit_cast<uint32_t>(std::floor(metres * (0.5f / RT_LIGHT_MATCH_DISTANCE)) + 0.f); };
    uint32_t hash = (bits(x) * 0x9E3779B1u) ^ (bits(y) * 0x85EBCA77u) ^ (bits(z) * 0xC2B2AE3Du);
    hash ^= hash >> 15;
    return ((hash * 0x2C1B3C6Du) >> 7) & mask;
  };
  auto& [cells, next, seen, stack] = *workspace;
  cells.assign(size_t{mask} + 1, 0u);
  next.resize(count);
  seen.assign(count, 0u);
  for (uint32_t index = 0; index < count; ++index) {
    const std::array<float, 4>& light = lights[index];
    next[index] = std::exchange(cells[cell_at(light[0], light[1], light[2])], index + 1);
  }
  picked->clear();
  for (const uint32_t lead : leads) {
    if (picked->size() == room) break;
    if (seen[lead] != 0u) continue;
    seen[lead] = 1u;
    stack.assign(1, lead);
    for (size_t place = 0; place < stack.size(); ++place) {
      const std::array<float, 4>& light = lights[stack[place]];
      for (uint32_t corner = 0; corner < 8; ++corner) {
        const auto side = [&](uint32_t axis) {
          return light[axis] + (((corner >> axis) & 1u) != 0u ? RT_LIGHT_MATCH_DISTANCE : -RT_LIGHT_MATCH_DISTANCE);
        };
        for (uint32_t entry = cells[cell_at(side(0), side(1), side(2))]; entry != 0u; entry = next[entry - 1]) {
          const uint32_t other = entry - 1;
          if (seen[other] != 0u) continue;
          const std::array<float, 4>& mate = lights[other];
          const float x = mate[0] - light[0];
          const float y = mate[1] - light[1];
          const float z = mate[2] - light[2];
          if (!((x * x) + (y * y) + (z * z) < RT_LIGHT_MATCH_DISTANCE * RT_LIGHT_MATCH_DISTANCE)) continue;
          // The records are a few frames old: a reach the flicker can bring within the shaders' rule counts too.
          if (!any_reach
              && std::abs(mate[3] - light[3]) > (RT_LIGHT_MATCH_REACH + RT_LIGHT_REACH_FLICKER) * std::max(mate[3], light[3])) {
            continue;
          }
          seen[other] = 1u;
          stack.push_back(other);
        }
      }
    }
    if (stack.size() <= room - picked->size()) {
      picked->insert(picked->end(), stack.begin(), stack.end());
    }
  }
}

}  // namespace twattila::light_stacks
