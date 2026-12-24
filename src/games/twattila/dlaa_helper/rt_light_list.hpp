/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * MatchLights follows the steps of RTX Remix's light manager (dxvk-remix a437ee8c, src/dxvk/rtx_render/
 * rtx_light_manager.cpp and rtx_lights.cpp: Copyright (c) 2021-2026 NVIDIA CORPORATION, MIT License); no code of it is
 * copied.
 */

// Which light of this trace is which light of the last one (R-1942 R4, R-2536 step A2a): RTX Remix's rule for games that
// hand their lights over by value, with no object behind them. RTXDI's reservoirs and NEE-AT's votes both need it.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_LIST_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_LIST_HPP_

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace twattila::dlaa_helper {

// A light's world position and reach (metres).
struct LightPlace {
  std::array<float, 3> place = {};
  float reach = 0.f;
};

// RTXDI's and NEE-AT's "no such light" (RTXPT 303b408 NEEATShared.hlsli:139).
inline constexpr uint32_t NO_MATCHING_LIGHT = 0xFFFFFFFFu;

// Remix's fixed threshold for a light that only shook (rtx_light_manager.cpp:717 kDistanceThresholdMeters, metres; no
// option).
inline constexpr float SHAKEN_LIGHT_DISTANCE = 0.02f;
// Remix's default for a light that moves (rtx_options.h:527 uniqueObjectDistance = 300 game units, its lower limit 0). A
// game unit is 1 cm at its default sceneScale 1 (:306, :1531), so 3 m; Attila's unit is the metre.
inline constexpr float MOVED_LIGHT_DISTANCE = 3.f;

// The list's numbers: torches from 0, at most MAX_LISTED_TORCHES of them; behind their room two fixed places, the sun's and
// the sky's, so a number of the last trace stays right when the count of torches changes. FullSample too has one list with
// the lights without a place last (PrepareLightsPass.cpp:445-456). Empty for now: no torch may take them, and MatchLights has
// no entry for them (each is itself in every trace). The sky's map must not hold the sun, or it counts twice.
// Inside NEE-AT's own list the order will be another (step N3): the sky's 2,812 lights first, then the torches, then the sun.
// NVIDIA's EnvLights passes write the sky's from number 0 on, and its host puts them into an empty list [NV: RTXPT 303b408
// LightsBaker.hlsl:324-345, LightsBaker.cpp:465-485, :1179-1182]. Only its records and the maps it gets move by 2,812.
inline constexpr uint32_t MAX_LISTED_TORCHES = 32768;  // the bridge's room; NEE-AT's own is 2 M (NEEATConfig.h:18)
inline constexpr uint32_t SUN_LIGHT = MAX_LISTED_TORCHES;
inline constexpr uint32_t SKY_LIGHT = MAX_LISTED_TORCHES + 1;
inline constexpr uint32_t LISTED_LIGHTS = MAX_LISTED_TORCHES + 2;

struct LightMaps {
  std::vector<uint32_t> current_to_previous;  // one entry a current light
  std::vector<uint32_t> previous_to_current;  // one entry a previous light
};

// Pairs the two lists one to one; the rest is new or gone (NO_MATCHING_LIGHT). After a skipped trace, a restart, a lost
// device or in another battle the caller passes an empty `previous`, so no index of a dead list survives.
// [OURS] the reach in step 1's key and step 2's order by reach. Remix hashes place and radius too, but ignores a second light
// with an equal place in its later steps (isSimilar compares the position alone); 4,000 of the 5,567 places of the 12-18
// night battle hold two torches, which it would merge or swap. For the same reason every light goes through step 1 before
// any goes to step 2, where Remix matches light by light as the game adds them.
inline void MatchLights(std::span<const LightPlace> current, std::span<const LightPlace> previous, LightMaps* maps) {
  maps->current_to_previous.assign(current.size(), NO_MATCHING_LIGHT);
  maps->previous_to_current.assign(previous.size(), NO_MATCHING_LIGHT);
  const auto pair = [&](uint32_t now, uint32_t before) {
    maps->current_to_previous[now] = before;
    maps->previous_to_current[before] = now;
  };
  // + 0.f: -0 and 0 are one place.
  const auto bits_of = [](const LightPlace& light) {
    return std::array<uint32_t, 4>{std::bit_cast<uint32_t>(light.place[0] + 0.f), std::bit_cast<uint32_t>(light.place[1] + 0.f),
                                   std::bit_cast<uint32_t>(light.place[2] + 0.f), std::bit_cast<uint32_t>(light.reach + 0.f)};
  };
  const auto usable = [](const LightPlace& light) {
    return std::isfinite(light.place[0]) && std::isfinite(light.place[1]) && std::isfinite(light.place[2]) && std::isfinite(light.reach);
  };

  // Step 1, the same place and reach: the same light (Remix: rtx_lights.cpp:297-309 the hash, brightness left out;
  // rtx_light_manager.cpp:674-700). Open addressing over the previous list, filled in its order.
  const size_t slots = std::bit_ceil(std::max<size_t>(previous.size() * 2, 16));
  std::vector<uint32_t> table(slots, NO_MATCHING_LIGHT);
  const auto slot_of = [slots](const std::array<uint32_t, 4>& bits) {
    uint64_t mixed = 0x9E3779B97F4A7C15ull;
    for (const uint32_t word : bits) {
      mixed = (mixed ^ word) * 0xFF51AFD7ED558CCDull;
      mixed ^= mixed >> 32;
    }
    return static_cast<size_t>(mixed) & (slots - 1);
  };
  for (uint32_t before = 0; before < previous.size(); ++before) {
    if (!usable(previous[before])) continue;
    size_t slot = slot_of(bits_of(previous[before]));
    while (table[slot] != NO_MATCHING_LIGHT) slot = (slot + 1) & (slots - 1);
    table[slot] = before;
  }
  for (uint32_t now = 0; now < current.size(); ++now) {
    if (!usable(current[now])) continue;
    const std::array<uint32_t, 4> bits = bits_of(current[now]);
    for (size_t slot = slot_of(bits); table[slot] != NO_MATCHING_LIGHT; slot = (slot + 1) & (slots - 1)) {
      const uint32_t before = table[slot];
      if (maps->previous_to_current[before] == NO_MATCHING_LIGHT && bits_of(previous[before]) == bits) {
        pair(now, before);
        break;
      }
    }
  }

  // The lights without a partner yet, by place, then reach, then index.
  const auto left_over = [&](std::span<const LightPlace> lights, const std::vector<uint32_t>& partners) {
    std::vector<uint32_t> left;
    for (uint32_t light = 0; light < lights.size(); ++light) {
      if (partners[light] == NO_MATCHING_LIGHT && usable(lights[light])) left.push_back(light);
    }
    std::ranges::sort(left, [&](uint32_t a, uint32_t b) {
      if (lights[a].place != lights[b].place) return lights[a].place < lights[b].place;
      return (lights[a].reach != lights[b].reach) ? (lights[a].reach < lights[b].reach) : (a < b);
    });
    return left;
  };
  const std::vector<uint32_t> left_before = left_over(previous, maps->previous_to_current);
  const std::vector<uint32_t> left_now = left_over(current, maps->current_to_previous);

  // Step 2, a light that changed or shook (Remix: rtx_light_manager.cpp:701-745, the most similar light within 2 cm). First
  // the lights of one exact place, whose similarity is equal: in the order of their reach until one side ends.
  for (size_t before = 0, now = 0; before < left_before.size() && now < left_now.size();) {
    const std::array<float, 3>& place_before = previous[left_before[before]].place;
    const std::array<float, 3>& place_now = current[left_now[now]].place;
    if (place_before == place_now) {
      pair(left_now[now++], left_before[before++]);
    } else if (place_before < place_now) {
      ++before;
    } else {
      ++now;
    }
  }
  // The nearest light without a partner within `distance` (inclusive, as Remix's isSimilar, :553-598) of `place`; at equal
  // distances the lower index. `left` is sorted by x, so only its part within the distance is looked at.
  const auto nearest = [](std::span<const LightPlace> lights, const std::vector<uint32_t>& partners, const std::vector<uint32_t>& left,
                          const std::array<float, 3>& place, float distance) {
    uint32_t found = NO_MATCHING_LIGHT;
    double found_square = std::numeric_limits<double>::infinity();
    const double limit = distance;
    auto candidate = std::ranges::lower_bound(left, static_cast<double>(place[0]) - limit, {},
                                              [&](uint32_t light) { return static_cast<double>(lights[light].place[0]); });
    for (; candidate != left.end() && static_cast<double>(lights[*candidate].place[0]) - place[0] <= limit; ++candidate) {
      if (partners[*candidate] != NO_MATCHING_LIGHT) continue;
      double square = 0.;
      for (size_t axis = 0; axis < 3; ++axis) {
        const double apart = static_cast<double>(lights[*candidate].place[axis]) - place[axis];
        square += apart * apart;
      }
      if (square <= limit * limit && (square < found_square || (square == found_square && *candidate < found))) {
        found = *candidate;
        found_square = square;
      }
    }
    return found;
  };
  // Remix takes the lights in the order the game added them: here the lists' own.
  for (uint32_t now = 0; now < current.size() && !left_before.empty(); ++now) {
    if (maps->current_to_previous[now] != NO_MATCHING_LIGHT || !usable(current[now])) continue;
    const uint32_t before = nearest(previous, maps->previous_to_current, left_before, current[now].place, SHAKEN_LIGHT_DISTANCE);
    if (before != NO_MATCHING_LIGHT) pair(now, before);
  }

  // Step 3, a light that moves (Remix: rtx_light_manager.cpp:189-240 dynamicLightMatching): each light of the last list
  // without a partner takes the nearest new one.
  for (uint32_t before = 0; before < previous.size() && !left_now.empty(); ++before) {
    if (maps->previous_to_current[before] != NO_MATCHING_LIGHT || !usable(previous[before])) continue;
    const uint32_t now = nearest(current, maps->current_to_previous, left_now, previous[before].place, MOVED_LIGHT_DISTANCE);
    if (now != NO_MATCHING_LIGHT) pair(now, before);
  }
}

// The torches by the ground they reach, for a place that adds up every torch near it (rt_smoke_light.hlsl): a grid on the ground
// round the eye [NV: dx12_forest_ray_tracing 86e32b7 shaders/scene/scene_update_light_grid.comp.hlsl: each light in every cell it
// reaches], made on the processor [Persson 2013, "Practical Clustered Shading"; Bevy cluster/assign.rs: starts + one list; NVIDIA's own
// warning about the card's order: scene_dx12.cpp:577-581]: another order is another ray and another last digit. No limit a cell.
// [OURS OP-287: cells of 16 m, 160 x 160; NVIDIA's are 100 m and its fog reads 32 lights of one.]
inline constexpr uint32_t TORCH_GRID_CELLS = 160;  // each way
inline constexpr float TORCH_GRID_CELL = 16.f;     // metres
struct GridTorch {
  float x = 0.f;  // from the grid's first corner (metres)
  float z = 0.f;
  float reach = 0.f;
  uint32_t number = 0;  // in the frame's list
  bool operator==(const GridTorch&) const = default;
};
// The world place (x or z) of the grid's first corner for an eye there: whole cells, so a torch that stands still keeps its cells.
inline double TorchGridCorner(float eye) {
  return (std::floor(double{eye} / TORCH_GRID_CELL) - (TORCH_GRID_CELLS / 2)) * TORCH_GRID_CELL;
}
// Cell n (x first) holds entries starts[n] to starts[n + 1], the torches' numbers in the order given: each torch whose circle on the
// ground meets the cell's square. False: more than `room` entries, none written.
inline bool MakeTorchGrid(std::span<const GridTorch> torches, size_t room, std::vector<uint32_t>* starts, std::vector<uint32_t>* entries) {
  const auto each_cell = [&](const auto& visit) {
    constexpr double LAST = TORCH_GRID_CELLS - 1;
    for (const GridTorch& torch : torches) {
      const double first_row = std::max(std::floor((double{torch.z} - torch.reach) / TORCH_GRID_CELL), 0.0);
      const double last_row = std::min(std::floor((double{torch.z} + torch.reach) / TORCH_GRID_CELL), LAST);
      for (double row = first_row; row <= last_row; ++row) {
        const double away = std::max({(row * TORCH_GRID_CELL) - torch.z, torch.z - ((row + 1.0) * TORCH_GRID_CELL), 0.0});
        const double half = std::sqrt(std::max((double{torch.reach} * torch.reach) - (away * away), 0.0));
        const double first = std::max(std::floor((torch.x - half) / TORCH_GRID_CELL), 0.0);
        const double last = std::min(std::floor((torch.x + half) / TORCH_GRID_CELL), LAST);
        for (double column = first; column <= last; ++column) {
          visit((static_cast<size_t>(row) * TORCH_GRID_CELLS) + static_cast<size_t>(column), torch.number);
        }
      }
    }
  };
  starts->assign((size_t{TORCH_GRID_CELLS} * TORCH_GRID_CELLS) + 1, 0);
  size_t total = 0;
  each_cell([&](size_t cell, uint32_t) {
    ++(*starts)[cell + 1];
    ++total;
  });
  if (total > room) return false;
  for (size_t cell = 1; cell < starts->size(); ++cell) (*starts)[cell] += (*starts)[cell - 1];
  entries->resize(total);
  std::vector<uint32_t> next(starts->begin(), starts->end() - 1);
  each_cell([&](size_t cell, uint32_t number) { (*entries)[next[cell]++] = number; });
  return true;
}

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_LIGHT_LIST_HPP_
