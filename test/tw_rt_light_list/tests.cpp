/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light maps between two traces (dlaa_helper\rt_light_list.hpp, R-1942 R4 / R-2536 step A2a). CPU only.
// Known answers: each case's exact maps, one to one both ways. Then the light logs given on the command line. run.ps1
// also builds copies of the header with one fault each: those must fail.
#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <random>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "rt_light_list.hpp"

namespace {

using twattila::dlaa_helper::LightMaps;
using twattila::dlaa_helper::LightPlace;
using twattila::dlaa_helper::MatchLights;
constexpr uint32_t NONE = twattila::dlaa_helper::NO_MATCHING_LIGHT;

int failures = 0;

LightPlace At(float x, float y, float z, float reach) {
  return {.place = {x, y, z}, .reach = reach};
}

// `expected`: each current light's previous one.
void Case(const char* name, const std::vector<LightPlace>& previous, const std::vector<LightPlace>& current, const std::vector<uint32_t>& expected) {
  LightMaps maps = {.current_to_previous = {7u, 7u, 7u}, .previous_to_current = {7u}};  // rubbish of an older pair
  MatchLights(current, previous, &maps);
  std::vector<uint32_t> back(previous.size(), NONE);
  bool one_to_one = true;
  for (uint32_t now = 0; now < expected.size(); ++now) {
    if (expected[now] == NONE) continue;
    one_to_one = one_to_one && back[expected[now]] == NONE;
    back[expected[now]] = now;
  }
  const bool passed = one_to_one && maps.current_to_previous == expected && maps.previous_to_current == back;
  if (!passed) ++failures;
  if (!passed && expected.size() <= 8) {
    std::printf("  got:");
    for (const uint32_t before : maps.current_to_previous) std::printf(" %d", static_cast<int>(before));
    std::printf("\n");
  }
  std::printf("%s  %s\n", passed ? "ok  " : "FAIL", name);
}

void KnownAnswers() {
  std::mt19937 random(2536);
  const auto number = [&random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
  // A town: 2 torches at 2 of 3 places, as the 12-18 night battle has them.
  std::vector<LightPlace> town;
  while (town.size() < 9576) {
    const std::array<float, 3> place = {number(-700.f, 700.f), number(0.f, 60.f), number(-700.f, 700.f)};
    town.push_back({.place = place, .reach = number(4.f, 8.f)});
    if (random() % 3 != 0) town.push_back({.place = place, .reach = number(8.5f, 16.f)});
  }
  const auto identity = [](size_t count) {
    std::vector<uint32_t> same(count);
    for (uint32_t light = 0; light < count; ++light) same[light] = light;
    return same;
  };
  Case("still list", town, town, identity(town.size()));

  std::vector<LightPlace> shifted(town.begin() + 37, town.end());
  std::vector<uint32_t> expected = identity(shifted.size());
  for (uint32_t& before : expected) before += 37;
  Case("list shifted by 37 (the first 37 gone)", town, shifted, expected);

  std::vector<uint32_t> order = identity(town.size());
  std::shuffle(order.begin(), order.end(), random);
  std::vector<LightPlace> shuffled;
  for (const uint32_t light : order) shuffled.push_back(town[light]);
  Case("list shuffled", town, shuffled, order);

  // T6a (torch_list section 6): shuffled, 5 torches with a new reach, 3 gone, 3 new, 2 at one place among them.
  std::vector<LightPlace> flicker = shuffled;
  std::vector<uint32_t> flicker_expected = order;
  for (uint32_t light = 100; light < 105; ++light) flicker[light].reach *= 1.0001f;
  flicker.erase(flicker.begin(), flicker.begin() + 3);
  flicker_expected.erase(flicker_expected.begin(), flicker_expected.begin() + 3);
  for (uint32_t light = 0; light < 3; ++light) {
    flicker.push_back(At(2000.f + 10.f * light, 0.f, 0.f, 10.f));
    flicker_expected.push_back(NONE);
  }
  Case("shuffled, 5 new reaches, 3 gone, 3 new", town, flicker, flicker_expected);

  Case("two flames at one place, one changed", {At(1, 2, 3, 5), At(1, 2, 3, 9)}, {At(1, 2, 3, 9.2f), At(1, 2, 3, 5)}, {1, 0});
  Case("two flames at one place, both changed", {At(1, 2, 3, 9), At(1, 2, 3, 5)}, {At(1, 2, 3, 5.1f), At(1, 2, 3, 9.2f)}, {1, 0});
  Case("three flames at one place, all changed", {At(1, 2, 3, 9), At(1, 2, 3, 5), At(1, 2, 3, 7)}, {At(1, 2, 3, 7.1f), At(1, 2, 3, 9.2f), At(1, 2, 3, 5.1f)}, {2, 0, 1});
  // Their reaches cross: 5 -> 7.1, 7 -> 6.9. By the order in reach the two swap (allowed, one to one).
  Case("two flames cross in reach: swapped, one to one", {At(1, 2, 3, 5), At(1, 2, 3, 7)}, {At(1, 2, 3, 7.1f), At(1, 2, 3, 6.9f)}, {1, 0});
  // The first new flame (reach 9 now) must not take the light that is still there with its own reach 9.
  Case("a changed flame leaves the unchanged one its partner", {At(1, 2, 3, 9), At(1, 2, 3, 5)}, {At(1, 2, 3, 8.9f), At(1, 2, 3, 9)}, {1, 0});
  Case("birth at a held place", {At(1, 2, 3, 5)}, {At(1, 2, 3, 0), At(1, 2, 3, 5)}, {NONE, 0});
  Case("death at a held place", {At(1, 2, 3, 0.1f), At(1, 2, 3, 5)}, {At(1, 2, 3, 5)}, {1});
  Case("shaken by 1 cm, another light 1.5 cm away", {At(0, 0, 0, 5), At(0.025f, 0, 0, 6)}, {At(0.01f, 0, 0, 5)}, {0});
  // The new light at 0 (index 0) is 1 cm from the old 0 and 1.9 cm from the old 1; the new light 1 only from old 1.
  Case("two shaken lights", {At(0, 0, 0, 5), At(0.03f, 0, 0, 6)}, {At(0.011f, 0, 0, 5), At(0.045f, 0, 0, 6)}, {0, 1});
  // Step 2 before step 3: the light that shook keeps its partner although the moved one looks first.
  Case("a shaken light before a moved one", {At(1, 0, 0, 5), At(0, 0, 0, 5)}, {At(0.01f, 0, 0, 5)}, {1});
  Case("moved 1 m", {At(0, 0, 0, 5)}, {At(1, 0, 0, 5)}, {0});
  Case("moved 2.9 m", {At(0, 0, 0, 5)}, {At(0, 0, 2.9f, 5)}, {0});
  Case("moved 3 m (the limit is in)", {At(0, 0, 0, 5)}, {At(0, 3, 0, 5)}, {0});
  Case("moved 3.1 m: new", {At(0, 0, 0, 5)}, {At(0, 0, 3.1f, 5)}, {NONE});
  Case("moved 2.5 m on each axis (4.3 m): new", {At(0, 0, 0, 5)}, {At(2.5f, 2.5f, 2.5f, 5)}, {NONE});
  Case("an old light between two new ones takes the nearer", {At(0, 0, 0, 5)}, {At(-2, 0, 0, 5), At(1.5f, 0, 0, 5)}, {NONE, 0});
  Case("at equal distances the lower index", {At(0, 0, 0, 5)}, {At(2, 0, 0, 5), At(-2, 0, 0, 5)}, {0, NONE});
  Case("a place with NaN is no light", {At(0, 0, 0, 5), At(NAN, 0, 0, 5)}, {At(NAN, 0, 0, 5), At(0, 0, 0, 5)}, {NONE, 0});
  Case("a reach with NaN, an infinite place", {At(0, 0, 0, NAN), At(INFINITY, 0, 0, 5)}, {At(0, 0, 0, NAN), At(INFINITY, 0, 0, 5)}, {NONE, NONE});
  // Another light 1 cm away comes first in the last list: without -0 = 0 the light would take that one or cross in reach.
  Case("-0 is 0", {At(0, 5, 0, 5), At(0, 5, 0, 5.5f)}, {At(-0.f, 5, -0.f, 5.5f)}, {1});
  Case("equal four floats twice", {At(1, 1, 1, 5), At(1, 1, 1, 5)}, {At(1, 1, 1, 5), At(1, 1, 1, 5), At(1, 1, 1, 5)}, {0, 1, NONE});
  Case("no lights", {}, {}, {});
  Case("0 to 2 lights (also: the caller's empty last list after a loss)", {}, {At(1, 1, 1, 5), At(2, 1, 1, 5)}, {NONE, NONE});
  Case("2 to 0 lights", {At(1, 1, 1, 5), At(2, 1, 1, 5)}, {}, {});
  Case("1 light", {At(1, 1, 1, 5)}, {At(1, 1, 1, 5)}, {0});

  std::vector<LightPlace> full;
  for (uint32_t light = 0; light < 32768; ++light) full.push_back(At(static_cast<float>(light % 256) * 8.f, 0.f, static_cast<float>(light / 256) * 8.f, 6.f));
  std::vector<LightPlace> full_moved(full.rbegin(), full.rend());
  std::vector<uint32_t> full_expected = identity(full.size());
  std::ranges::reverse(full_expected);
  for (LightPlace& light : full_moved) light.place[0] += 1.f;
  Case("32,768 lights, all moved 1 m, the list reversed", full, full_moved, full_expected);

  // Moving lights are in no log. Two torch bearers 0.5 m apart walk 0.1 m a frame beside a torch on a wall, the list's order
  // changing every frame: never swapped. A fire arrow flies 60 m/s at 60 fps (1 m a frame) over the wall's torch.
  bool followed = true;
  uint32_t arrow_kept = 0;
  std::vector<LightPlace> last;
  std::vector<uint32_t> last_names;
  for (uint32_t frame = 0; frame < 120; ++frame) {
    const std::array<LightPlace, 4> named = {At(0.1f * frame, 1.8f, 0.f, 7.f), At(0.1f * frame, 1.8f, 0.5f, 7.f), At(6.f, 3.f, 0.6f, 9.f),
                                             At(-50.f + 1.f * frame, 8.f, 0.25f, 5.f)};
    std::vector<uint32_t> names = {0, 1, 2, 3};
    std::shuffle(names.begin(), names.end(), random);
    std::vector<LightPlace> now;
    for (const uint32_t name : names) now.push_back(named[name]);
    if (frame > 0) {
      LightMaps maps;
      MatchLights(now, last, &maps);
      for (uint32_t light = 0; light < 4; ++light) {
        const uint32_t before = maps.current_to_previous[light];
        followed = followed && before != NONE && last_names[before] == names[light];
        if (names[light] == 3 && before != NONE && last_names[before] == 3) ++arrow_kept;
      }
    }
    last = now;
    last_names = names;
  }
  if (!followed) ++failures;
  std::printf("%s  two torch bearers side by side, a wall's torch, a fire arrow at 60 m/s: 119 frames (arrow kept in %u)\n", followed ? "ok  " : "FAIL", arrow_kept);
  // The same arrow at 15 fps flies 4 m a frame: over Remix's 3 m, so it is a new light in each frame. By design.
  Case("a fire arrow at 60 m/s and 15 fps (4 m a frame): new", {At(0, 8, 0, 5)}, {At(4, 8, 0, 5)}, {NONE});
}

// A light log's frames (rows of kind `entry`: 2 torches, 3 flames), without the frame's second copy of a light.
void ReplayRows(const std::string& path, uint32_t entry, std::map<std::string, uint64_t>* counts) {
  struct Row {
    uint32_t entry, frame;
    uint64_t tag;
    LightPlace light;
    uint64_t node, place_address, offset;
    uint32_t flags, thread;
  };
  static_assert(sizeof(Row) == 64);
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), {});
  if (bytes.size() < 40 || std::memcmp(bytes.data(), "RLIR", 4) != 0) {
    std::printf("FAIL  no light rows in %s\n", path.c_str());
    ++failures;
    return;
  }
  std::map<uint32_t, std::vector<LightPlace>> frames;
  for (size_t at = 40; at + sizeof(Row) <= bytes.size(); at += sizeof(Row)) {
    Row row;
    std::memcpy(&row, bytes.data() + at, sizeof(row));
    if (row.entry == entry) frames[row.frame].push_back(row.light);
  }
  const std::vector<LightPlace>* last = nullptr;
  uint32_t last_frame = 0;
  for (const auto& [frame, lights] : frames) {
    if (last != nullptr && frame == last_frame + 1) {
      LightMaps maps;
      const int64_t started = [] { LARGE_INTEGER now; QueryPerformanceCounter(&now); return now.QuadPart; }();
      MatchLights(lights, *last, &maps);
      const int64_t ended = [] { LARGE_INTEGER now; QueryPerformanceCounter(&now); return now.QuadPart; }();
      LARGE_INTEGER frequency;
      QueryPerformanceFrequency(&frequency);
      (*counts)["ns"] += static_cast<uint64_t>(ended - started) * 1000000000ull / static_cast<uint64_t>(frequency.QuadPart);
      ++(*counts)["reads"];
      std::map<std::array<uint32_t, 4>, uint32_t> exact;
      const auto bits = [](const LightPlace& light) { return std::bit_cast<std::array<uint32_t, 4>>(light); };
      for (const LightPlace& light : *last) ++exact[bits(light)];
      for (uint32_t light = 0; light < lights.size(); ++light) {
        const uint32_t before = maps.current_to_previous[light];
        ++(*counts)["lights"];
        const auto same = exact.find(bits(lights[light]));
        const bool stood = same != exact.end();
        if (before == NONE) {
          ++(*counts)["new"];
          if (stood) ++(*counts)["LOST (stood there in the last frame)"];
        } else if (bits((*last)[before]) == bits(lights[light])) {
          ++(*counts)["same place and reach"];
        } else if ((*last)[before].place == lights[light].place) {
          ++(*counts)["same place, other reach"];
          if (stood) ++(*counts)["MIXED UP"];
        } else {
          ++(*counts)["other place"];
          if (stood) ++(*counts)["MIXED UP"];
        }
      }
    }
    last = &lights;
    last_frame = frame;
  }
}

}  // namespace

int main(int argc, char** argv) {
  KnownAnswers();
  for (int argument = 1; argument + 1 < argc; argument += 2) {
    std::map<std::string, uint64_t> counts;
    // <name>:<entry>:<windows> <folder with renodx_attila64_light_rows_<n>.bin>
    const std::string what = argv[argument];
    const size_t colon = what.find(':');
    const uint32_t entry = static_cast<uint32_t>(what[colon + 1] - '0');
    const int windows = what[colon + 3] - '0';
    for (int window = 1; window <= windows; ++window) {
      ReplayRows(std::string(argv[argument + 1]) + "\\renodx_attila64_light_rows_" + std::to_string(window) + ".bin", entry, &counts);
    }
    std::printf("replay %s:", what.substr(0, colon).c_str());
    for (const auto& [name, count] : counts) std::printf(" | %s %llu", name.c_str(), static_cast<unsigned long long>(count));
    std::printf("\n");
    // Torches stand (0 of 7,362,224 pairs changed): none may be lost or mixed up.
    if (entry == 2 && (counts["MIXED UP"] != 0 || counts["LOST (stood there in the last frame)"] != 0 || counts["reads"] == 0)) ++failures;
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return (failures == 0) ? 0 : 1;
}
