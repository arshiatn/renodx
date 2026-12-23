/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// The place table's maker (rt_light_table.h: what it is, its layout). No D3D11 call: the caller uploads Words().

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <vector>

#include "./dlaa_helper/rt_light_list.hpp"
#include "./rt_light_match.h"
#include "./rt_light_table.h"

namespace twattila::light_table {

inline constexpr uint32_t MAX_LIGHTS = 32768;  // the list's room (rt_light_list.hpp MAX_LISTED_TORCHES)
// A torch touches at most 8 cells.
inline constexpr size_t MAX_BYTES = RT_LIGHT_TABLE_HEADER_BYTES + (size_t{RT_LIGHT_TABLE_BUCKETS} * 4) + (size_t{MAX_LIGHTS} * 8 * 4) + (size_t{MAX_LIGHTS} * 16);
static_assert(MAX_LIGHTS * 8 <= RT_LIGHT_TABLE_FIRST_MASK + 1);

// The table is made again only when a torch is new or gone, moved farther than this (metres), or its reach is off by more
// than this share. [The distance: RTX Remix's for a light that only shook. OURS: that the table has such a room at all;
// together with what a torch moves and a fire flickers in the records' few frames (22 %, RT_LIGHT_REACH_FLICKER) it stays
// inside the shaders' rule: 0.25 m and 30 %.]
inline constexpr float MADE_AGAIN_DISTANCE = dlaa_helper::SHAKEN_LIGHT_DISTANCE;
inline constexpr float MADE_AGAIN_REACH = 0.05f;

class LightTable {
 public:
  // `lights`: xyz, w the reach, the frame's whole list, at most MAX_LIGHTS. True: Words() changed and has to go to the card.
  template <std::ranges::input_range Lights>
  bool Update(const Lights& lights) {
    now_.clear();
    for (const std::array<float, 4>& light : lights) {
      // One that is no place at all matches no draw; farther out a float has no centimetres left.
      const bool usable = std::ranges::all_of(light, [](float value) { return std::abs(value) < 1.e5f; });
      if (usable) now_.push_back(light);
    }
    assert(now_.size() <= MAX_LIGHTS);
    if (!words_.empty() && Holds()) return false;

    lights_ = now_;
    const auto count = static_cast<uint32_t>(lights_.size());
    // How many entries each bucket gets, then where each starts, then the entries.
    counts_.assign(RT_LIGHT_TABLE_BUCKETS, 0);
    size_t entries = 0;
    for (const auto& light : lights_) {
      ForBuckets(light, [&](uint32_t bucket) {
        if (counts_[bucket] == RT_LIGHT_TABLE_COUNT_MAX) return;
        ++counts_[bucket];
        ++entries;
      });
    }
    const size_t first_entry = (RT_LIGHT_TABLE_HEADER_BYTES / 4) + RT_LIGHT_TABLE_BUCKETS;
    const size_t first_light = first_entry + entries;
    words_.assign(first_light + (size_t{count} * 4), 0);
    words_[0] = static_cast<uint32_t>(first_light * 4);
    words_[1] = count;
    uint32_t* const buckets = words_.data() + (RT_LIGHT_TABLE_HEADER_BYTES / 4);
    uint32_t next = 0;
    for (uint32_t bucket = 0; bucket < RT_LIGHT_TABLE_BUCKETS; ++bucket) {
      if (counts_[bucket] != 0) buckets[bucket] = next;
      next += counts_[bucket];
    }
    for (uint32_t index = 0; index < count; ++index) {
      ForBuckets(lights_[index], [&](uint32_t bucket) {
        const uint32_t filled = buckets[bucket] >> RT_LIGHT_TABLE_COUNT_SHIFT;
        if (filled == RT_LIGHT_TABLE_COUNT_MAX) return;
        words_[first_entry + (buckets[bucket] & RT_LIGHT_TABLE_FIRST_MASK) + filled] = index;
        buckets[bucket] += 1u << RT_LIGHT_TABLE_COUNT_SHIFT;
      });
      for (size_t part = 0; part < 4; ++part) words_[first_light + (size_t{index} * 4) + part] = std::bit_cast<uint32_t>(lights_[index][part]);
    }
    return true;
  }

  const std::vector<uint32_t>& Words() const { return words_; }

 private:
  static uint32_t Cell(float metres) { return static_cast<uint32_t>(static_cast<int32_t>(std::floor(metres))); }

  template <typename Function>
  static void ForBuckets(const std::array<float, 4>& light, const Function& function) {
    for (uint32_t corner = 0; corner < 8; ++corner) {
      std::array<uint32_t, 3> cell;
      bool again = false;  // an axis on which both sides lie in one cell counts once
      for (uint32_t axis = 0; axis < 3; ++axis) {
        const uint32_t low = Cell(light[axis] - RT_LIGHT_MATCH_DISTANCE);
        const uint32_t high = Cell(light[axis] + RT_LIGHT_MATCH_DISTANCE);
        const bool upper = ((corner >> axis) & 1u) != 0u;
        cell[axis] = (upper ? high : low);
        again = again || (upper && high == low);
      }
      if (!again) function(RtLightTableBucket(cell[0], cell[1], cell[2]));
    }
  }

  // Whether the table still stands for the torches of now_: as many, and each has one of its own there within the limits.
  bool Holds() {
    if (now_.size() != lights_.size()) return false;
    taken_.assign(lights_.size(), 0);
    const auto take = [&](const std::array<float, 4>& light, uint32_t index) {
      const std::array<float, 4>& held = lights_[index];
      if (taken_[index] != 0 || std::hypot(held[0] - light[0], held[1] - light[1], held[2] - light[2]) > MADE_AGAIN_DISTANCE
          || std::abs(held[3] - light[3]) > MADE_AGAIN_REACH * std::max(held[3], light[3])) {
        return false;
      }
      taken_[index] = 1;
      return true;
    };
    for (uint32_t index = 0; index < now_.size(); ++index) {
      const std::array<float, 4>& light = now_[index];
      if (take(light, index)) continue;  // the list's order seldom changes
      const uint32_t bucket = words_[(RT_LIGHT_TABLE_HEADER_BYTES / 4) + RtLightTableBucket(Cell(light[0]), Cell(light[1]), Cell(light[2]))];
      const uint32_t* const entries = words_.data() + (RT_LIGHT_TABLE_HEADER_BYTES / 4) + RT_LIGHT_TABLE_BUCKETS + (bucket & RT_LIGHT_TABLE_FIRST_MASK);
      if (std::none_of(entries, entries + (bucket >> RT_LIGHT_TABLE_COUNT_SHIFT), [&](uint32_t entry) { return take(light, entry); })) return false;
    }
    return true;
  }

  std::vector<uint32_t> words_;
  std::vector<std::array<float, 4>> lights_;  // what words_ holds
  // Kept between calls for their room.
  std::vector<std::array<float, 4>> now_;
  std::vector<uint32_t> counts_;
  std::vector<uint8_t> taken_;
};

}  // namespace twattila::light_table
