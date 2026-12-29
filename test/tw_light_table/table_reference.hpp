/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// The place table (rt_light_table.h) made on the processor, as the add-on made it before the graphics card did: what the card's is
// held against, and a table for tests that only read one. It keeps no gap: a torch that is no number has no number here.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

#include "../../src/games/twattila/rt_light_match.h"
#include "../../src/games/twattila/rt_light_table.h"

namespace table_reference {

using Light = std::array<float, 4>;  // place, reach

// The buckets of the cells `light` touches, one after the other.
template <typename Function>
void ForBuckets(const Light& light, const Function& function) {
  const auto cell_of = [](float metres) { return static_cast<uint32_t>(static_cast<int32_t>(std::floor(metres))); };
  for (uint32_t corner = 0; corner < 8; ++corner) {
    std::array<uint32_t, 3> cell;
    bool again = false;  // an axis on which both sides lie in one cell counts once
    for (uint32_t axis = 0; axis < 3; ++axis) {
      const uint32_t low = cell_of(light[axis] - RT_LIGHT_MATCH_DISTANCE);
      const uint32_t high = cell_of(light[axis] + RT_LIGHT_MATCH_DISTANCE);
      const bool upper = ((corner >> axis) & 1u) != 0u;
      cell[axis] = (upper ? high : low);
      again = again || (upper && high == low);
    }
    if (!again) function(RtLightTableBucket(cell[0], cell[1], cell[2]));
  }
}

inline std::vector<uint32_t> Words(const std::vector<Light>& listed) {
  std::vector<Light> lights;
  // One that is no place at all matches no draw; farther out a float has no centimetres left.
  std::ranges::copy_if(listed, std::back_inserter(lights), [](const Light& light) { return std::ranges::all_of(light, [](float value) { return std::abs(value) < 1.e5f; }); });
  // How many entries each bucket gets, then where each starts, then the entries.
  std::vector<uint32_t> counts(RT_LIGHT_TABLE_BUCKETS);
  size_t entries = 0;
  for (const Light& light : lights) {
    ForBuckets(light, [&](uint32_t bucket) {
      if (counts[bucket] == RT_LIGHT_TABLE_COUNT_MAX) return;
      ++counts[bucket];
      ++entries;
    });
  }
  constexpr size_t FIRST_ENTRY = RT_LIGHT_TABLE_ENTRIES_BYTE / 4;
  const size_t first_light = FIRST_ENTRY + entries;
  std::vector<uint32_t> words(first_light + (lights.size() * 4));
  words[0] = static_cast<uint32_t>(first_light * 4);
  words[1] = static_cast<uint32_t>(lights.size());
  uint32_t* const buckets = words.data() + (RT_LIGHT_TABLE_HEADER_BYTES / 4);
  uint32_t next = 0;
  for (uint32_t bucket = 0; bucket < RT_LIGHT_TABLE_BUCKETS; ++bucket) {
    if (counts[bucket] != 0) buckets[bucket] = next;
    next += counts[bucket];
  }
  for (size_t index = 0; index < lights.size(); ++index) {
    ForBuckets(lights[index], [&](uint32_t bucket) {
      const uint32_t filled = buckets[bucket] >> RT_LIGHT_TABLE_COUNT_SHIFT;
      if (filled == RT_LIGHT_TABLE_COUNT_MAX) return;
      words[FIRST_ENTRY + (buckets[bucket] & RT_LIGHT_TABLE_FIRST_MASK) + filled] = static_cast<uint32_t>(index);
      buckets[bucket] += 1u << RT_LIGHT_TABLE_COUNT_SHIFT;
    });
    for (size_t part = 0; part < 4; ++part) words[first_light + (index * 4) + part] = std::bit_cast<uint32_t>(lights[index][part]);
  }
  return words;
}

}  // namespace table_reference
