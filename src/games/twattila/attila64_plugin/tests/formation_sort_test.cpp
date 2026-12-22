/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The formation sort (formation_sort.hpp, as shipped) against the game's own function on made-up units: the game's
// sort, its swap step and its position and bearing functions run as they are in the game's file; only its heap is a
// stand-in. Every byte of every pair is compared, and the men, places and units lie in memory that neither side may
// write while it runs.
// formation_sort_test.exe <the game's Linux executable> [rounds | -bench | dll <the plugin DLL> <variant>]; exit code =
// failures, 77 = did not run.

#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "../formation_sort.hpp"
#include "../game_code.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;
using formation_sort::EmptyCosts;
using formation_sort::Pair;

const LoaderApi* loader = nullptr;
const auto game_sort = reinterpret_cast<formation_sort::SortFn>(uintptr_t{0x7453c0});
constexpr uintptr_t MAN_TABLE = 0x37ce980;
constexpr uintptr_t STATIC_LIST = 0x4c2dea0;
constexpr uintptr_t STATIC_LIST_GUARD = 0x4c2deb8;
constexpr uintptr_t CARRIED_BEARING = 0x4c2e890;
constexpr uintptr_t BEARING_FUNCTION = 0x7e4bb0;

constexpr size_t MAN_BYTES = 0xa00;
constexpr size_t PLACE_BYTES = 0x30;
constexpr size_t PIECE_BYTES = 0x60;
constexpr size_t UNIT_BYTES = 0x3980;
constexpr size_t MEN_MAX = 600;
constexpr float INF = std::numeric_limits<float>::infinity();
constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();

// The men, places and units of a case: written by the case, read-only while the sorts run.
struct World {
  uint8_t* memory = nullptr;
  size_t bytes = 0;
  uint8_t* men = nullptr;
  uint8_t* places = nullptr;
  uint8_t* pieces = nullptr;
  uint8_t* units = nullptr;  // two
  uint8_t* records = nullptr;
  std::array<uintptr_t, 0x300 / 8> man_table = {};

  void Make() {
    bytes = (MEN_MAX * (MAN_BYTES + PLACE_BYTES)) + (4 * PIECE_BYTES) + (2 * UNIT_BYTES) + 0x1000;
    memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    men = memory;
    places = men + (MEN_MAX * MAN_BYTES);
    pieces = places + (MEN_MAX * PLACE_BYTES);
    units = pieces + (4 * PIECE_BYTES);
    records = units + (2 * UNIT_BYTES);
  }
  void Protect(DWORD protect) const {
    DWORD old = 0;
    VirtualProtect(memory, bytes, protect, &old);
  }
  uint8_t* Man(size_t index) const { return men + (index * MAN_BYTES); }
  uint8_t* Place(size_t index) const { return places + (index * PLACE_BYTES); }
};
World world;

struct Shape {
  size_t men = 0;
  float turn = 0.f;     // the formation's turn, degrees
  float forward = 0.f;  // metres
  float noise = 0.f;    // how far the men stand from their old places
  float spacing = 1.2f;
  float centre = 0.f;   // where the unit stands, both axes
  bool grid = false;    // whole numbers only: many equal sums
  bool one_facing = false;  // every man looks the same way, as a marching unit: on a grid many equal costs
  float scale = 0.f;    // the men's offset scale (+0x9dc)
};

uint32_t Bits(float value) { return std::bit_cast<uint32_t>(value); }

// A unit in rank and file, each man on his old place but for the noise, and the same formation moved and turned.
void MakeUnit(const Shape& shape, std::mt19937* random) {
  std::normal_distribution<float> spread(0.f, 1.f);
  std::uniform_real_distribution<float> one(0.f, 1.f);
  const auto files = std::max<size_t>(1, static_cast<size_t>(std::lround(std::sqrt(static_cast<double>(shape.men) * 2.5))));
  const float turn = shape.turn * 0.017453292f;
  const float cosine = std::cos(turn);
  const float sine = std::sin(turn);
  const float middle_x = (static_cast<float>(std::min(files, shape.men) - 1) * shape.spacing) * 0.5f;
  const float middle_z = -(static_cast<float>((shape.men - 1) / files) * shape.spacing) * 0.5f;
  const auto facing = static_cast<uint16_t>((*random)());
  for (size_t index = 0; index < shape.men; ++index) {
    uint8_t* man = world.Man(index);
    uint8_t* place = world.Place(index);
    std::memset(place, 0, PLACE_BYTES);
    float x = static_cast<float>(index % files) * shape.spacing;
    float z = -(static_cast<float>(index / files) * shape.spacing);
    float man_x = x + (spread(*random) * shape.noise);
    float man_z = z + (spread(*random) * shape.noise);
    x -= middle_x;
    z -= middle_z;
    float place_x = middle_x + (cosine * x) - (sine * z);
    float place_z = middle_z + shape.forward + (sine * x) + (cosine * z);
    if (shape.grid) {
      man_x = std::round(man_x);
      man_z = std::round(man_z);
      place_x = std::round(place_x);
      place_z = std::round(place_z);
    }
    At<uintptr_t>(man, 0) = MAN_TABLE;
    At<float>(man, 0x78) = shape.centre + man_x;
    At<float>(man, 0x7c) = one(*random);
    At<float>(man, 0x80) = shape.centre + man_z;
    At<uint16_t>(man, 0x98) = static_cast<uint16_t>(facing + (shape.one_facing ? 0 : ((*random)() % 4096)));
    At<uint8_t*>(man, 0x2e8) = nullptr;
    At<uint8_t*>(man, 0x2f0) = world.units;
    At<uint16_t>(man, 0x9d8) = static_cast<uint16_t>((*random)());
    At<float>(man, 0x9dc) = shape.scale;
    At<float>(place, 0) = shape.centre + place_x;
    At<float>(place, 4) = one(*random);
    At<float>(place, 8) = shape.centre + place_z;
    At<uint32_t>(place, 0x24) = static_cast<uint32_t>(index / files);
  }
}

void MakeWorld(std::mt19937* random) {
  world.Make();
  std::uniform_real_distribution<float> number(-1.f, 1.f);
  for (size_t index = 0; index < 4; ++index) {
    uint8_t* piece = world.pieces + (index * PIECE_BYTES);
    const float angle = number(*random) * 3.14159f;
    const std::array<float, 9> turn = {std::cos(angle), 0.f, -std::sin(angle), 0.f, 1.f, 0.f, std::sin(angle), 0.f, std::cos(angle)};
    std::memcpy(piece + 0x38, turn.data(), sizeof(turn));
    At<float>(piece, 0x18) = number(*random) * 5.f;
    At<float>(piece, 0x1c) = number(*random);
    At<float>(piece, 0x20) = number(*random) * 5.f;
  }
  for (size_t index = 0; index < 2; ++index) {
    uint8_t* unit = world.units + (index * UNIT_BYTES);
    uint8_t* setup = world.records + (index * 0x800);
    uint8_t* setup_kind = setup + 0x400;
    uint8_t* record = setup + 0x480;
    uint8_t* kind = record + 0x100;
    uint8_t* distances = kind + 0x40;
    At<uint8_t*>(unit, 0x38) = setup;
    At<uint8_t*>(unit, 0x40) = record;
    At<uint8_t*>(setup, 0) = setup_kind;
    At<uint8_t>(setup, 0x378) = 1;
    At<uint8_t*>(record, 0x28) = kind;
    At<uint32_t>(kind, 0x2c) = ((index == 0) ? 1 : 3);
    At<uint8_t*>(record, 0xb0) = distances;
    At<uint8_t>(unit, 0x3950) = ((index == 0) ? 0 : 0x10);
    At<uint32_t>(unit, 0xb4) = static_cast<uint32_t>(index);
    for (size_t offset = 4; offset < 0x40; offset += 4) {
      At<float>(distances, offset) = 0.5f + (number(*random) * 0.4f);
    }
  }
  for (uint32_t bearing = 0; bearing < 65536; ++bearing) {
    const double angle = bearing * (6.283185307179586 / 65536.0);
    At<float>(reinterpret_cast<void*>(formation_sort::DIRECTIONS), bearing * size_t{8}) = static_cast<float>(std::sin(angle));
    At<float>(reinterpret_cast<void*>(formation_sort::DIRECTIONS), (bearing * size_t{8}) + 4) = static_cast<float>(std::cos(angle));
  }
  At<uint16_t>(reinterpret_cast<void*>(CARRIED_BEARING), 0) = 0x1234;
}

// The game's heap, for its list of candidates.
ATTILA64_GAME_CALL void* GameMalloc(size_t bytes, uint32_t /*alignment*/) noexcept { return std::malloc(bytes); }
ATTILA64_GAME_CALL void GameFree(void* memory) noexcept { std::free(memory); }

constexpr uint32_t PATTERN = 0xa5c3a5c3;
constexpr size_t EDGE = 2;
struct Side {
  std::vector<Pair> pairs;
  bool result = false;
  uint32_t mxcsr = 0;
  Pair* First() { return pairs.data() + EDGE; }
};

struct Options {
  uint32_t passes = 0;
  float limit = FLT_MAX;
  EmptyCosts empty_costs = {};
  uint32_t mxcsr = 0x1f80;
};

struct Tally {
  uint64_t rounds = 0;
  uint64_t ours = 0;  // sorted here and not handed to the game's function
  uint64_t men = 0;
  uint64_t moved = 0;  // pairs that end with another man
  uint64_t wrong = 0;
};

// One list sorted by both. `list` holds the pairs with the costs' old values.
void Compare(const std::vector<Pair>& list, const Options& options, Tally* tally) {
  static Side game;
  static Side ours;
  const size_t count = list.size();
  for (Side* side : {&game, &ours}) {
    side->pairs.assign(count + (2 * EDGE), {.man = reinterpret_cast<uint8_t*>(uintptr_t{PATTERN}), .place = nullptr, .cost = 1.f, .unused = PATTERN});
    std::ranges::copy(list, side->First());
  }
  // The men and places are read-only while a sort runs: a write would end the test. For the small units one in eight is
  // enough, the switch takes longer than their sort.
  const bool guarded = count > 16 || tally->rounds % 8 == 0;
  if (guarded) world.Protect(PAGE_READONLY);
  const uint32_t own_mxcsr = _mm_getcsr();
  uint8_t calculator = 0;
  _mm_setcsr(options.mxcsr);
  game.result = game_sort(&options.empty_costs, game.First(), game.First() + count, &calculator, options.passes, options.limit);
  game.mxcsr = _mm_getcsr();
  _mm_setcsr(options.mxcsr);
  const bool taken = formation_sort::Run(game_sort, &options.empty_costs, ours.First(), ours.First() + count, &calculator,
                                         options.passes, options.limit, *loader);
  ours.result = taken || game_sort(&options.empty_costs, ours.First(), ours.First() + count, &calculator, options.passes, options.limit);
  ours.mxcsr = _mm_getcsr();
  _mm_setcsr(own_mxcsr);
  if (guarded) world.Protect(PAGE_READWRITE);
  constexpr uint32_t FLAGS = 0x3f;
  const bool same = std::memcmp(game.pairs.data(), ours.pairs.data(), game.pairs.size() * sizeof(Pair)) == 0
                    && game.result == ours.result && ((game.mxcsr ^ ours.mxcsr) & ~FLAGS) == 0
                    && At<uint32_t>(reinterpret_cast<void*>(STATIC_LIST), 0xc) == 0;
  ++tally->rounds;
  tally->ours += (taken ? 1 : 0);
  tally->men += count;
  tally->wrong += (same ? 0 : 1);
  for (size_t index = 0; index < count; ++index) {
    tally->moved += ((game.First()[index].man != list[index].man) ? 1 : 0);
  }
}

std::vector<Pair> List(size_t count) {
  std::vector<Pair> list(count);
  for (size_t index = 0; index < count; ++index) {
    list[index] = {.man = world.Man(index), .place = world.Place(index), .cost = static_cast<float>(index), .unused = PATTERN + static_cast<uint32_t>(index)};
  }
  return list;
}

Shape RandomShape(std::mt19937* random, size_t men) {
  const auto pick = [&](auto... values) {
    const std::array choices = {static_cast<float>(values)...};
    return choices[(*random)() % choices.size()];
  };
  return {.men = men,
          .turn = pick(0, 0, 0, 5, 30, 90, 180, 270),
          .forward = pick(0, 0.3, 1, 4, 50),
          .noise = pick(0, 0.05, 0.2, 0.8, 2, 10),
          .spacing = pick(0.6, 1, 1.2, 2, 3),
          .centre = pick(0, 0, 100, -700, 5000, 1e5, 3e6),
          .grid = (*random)() % 4 == 0,
          .one_facing = (*random)() % 3 == 0,
          .scale = pick(0, 0, 0.5, 1, -1)};
}

void Report(const char* name, const Tally& tally, uint64_t least_ours) {
  std::printf("  %-34s %8llu sorts, %8llu ours, %10llu men, %9llu moved, %llu different\n", name, tally.rounds, tally.ours,
              tally.men, tally.moved, tally.wrong);
  Expect(tally.wrong == 0 && tally.ours >= least_ours, name);
}

// Ordinary units of every kind, in every float mode the game could be in.
void TestUnits(const char* name, uint32_t rounds, size_t least_men, size_t most_men, bool modes) {
  std::mt19937 random(static_cast<uint32_t>(rounds + most_men));
  Tally tally;
  for (uint32_t round = 0; round < rounds; ++round) {
    const size_t men = least_men + (random() % (most_men - least_men + 1));
    MakeUnit(RandomShape(&random, men), &random);
    if (random() % 4 == 0) {
      // Places on a path piece, men with a carrier, without a unit or of the other unit; the same man or place twice.
      for (size_t index = 0; index < men; ++index) {
        const uint32_t kind = random() % 8;
        if (kind == 0) At<uint8_t*>(world.Place(index), 0x18) = world.pieces + ((random() % 4) * PIECE_BYTES);
        if (kind == 1) At<uint8_t*>(world.Man(index), 0x2e8) = world.units;
        if (kind == 2) At<uint8_t*>(world.Man(index), 0x2f0) = nullptr;
        if (kind == 3) At<uint8_t*>(world.Man(index), 0x2f0) = world.units + UNIT_BYTES;
        if (kind == 4) std::memcpy(world.Man(index) + 0x78, world.Man(random() % men) + 0x78, 12);
        if (kind == 5) std::memcpy(world.Place(index), world.Place(random() % men), 12);
        if (kind == 6) std::memcpy(world.Man(index) + 0x78, world.Place(index), 12);  // on his place
      }
    }
    std::vector<Pair> list = List(men);
    if (random() % 16 == 0) {
      list[random() % men].man = world.Man(random() % men);
      list[random() % men].place = world.Place(random() % men);
    }
    if (random() % 4 == 0) {
      std::ranges::shuffle(list, random);
    }
    Options options;
    if (modes) {
      options.mxcsr = 0x1f80 | ((random() % 4) << 13) | ((random() % 2) << 15) | ((random() % 2) << 6);
    }
    Compare(list, options, &tally);
  }
  Report(name, tally, rounds);
}

// Numbers no battle has: what the sort may not take goes to the game's function, and the end is the same.
void TestOddNumbers(uint32_t rounds) {
  std::mt19937 random(77);
  const std::array<float, 18> odd = {NOT_A_NUMBER, -NOT_A_NUMBER, INF, -INF, FLT_MAX, -FLT_MAX, 1e20f, -1e20f, 1e12f, 0x1p40f, 0x1.fffffep39f,
                                     -0x1.fffffep39f, FLT_MIN, 1e-41f, -1e-41f, 0.f, -0.f, 1e10f};
  Tally tally;
  for (uint32_t round = 0; round < rounds; ++round) {
    const size_t men = 1 + (random() % 40);
    MakeUnit(RandomShape(&random, men), &random);
    for (uint32_t change = 0; change < 1 + (random() % 6); ++change) {
      const float value = odd[random() % odd.size()];
      uint8_t* man = world.Man(random() % men);
      uint8_t* place = world.Place(random() % men);
      switch (random() % 6) {
        case 0:  At<float>(man, 0x78) = value; break;
        case 1:  At<float>(man, 0x80) = value; break;
        case 2:  At<float>(place, 0) = value; break;
        case 3:  At<float>(place, 8) = value; break;
        case 4:  At<float>(man, 0x9dc) = value; break;
        default: At<uint32_t>(man, 0x78) = random(); break;
      }
    }
    Options options;
    options.mxcsr = 0x1f80 | ((random() % 4) << 13) | ((random() % 2) << 15) | ((random() % 2) << 6);
    Compare(List(men), options, &tally);
  }
  Report("odd numbers", tally, rounds / 100);
}

// The refusal's edge: two men who, swapped, stand 2 m in front of their places and look straight at them, so the new sum
// is the squared distances alone, exactly 8. The second man starts a hair off, and the old sum goes over 8 in single
// float steps: 8 itself is refused, the next float is a swap.
void TestEdge() {
  std::mt19937 random(8);
  Tally tally;
  uint32_t at_eight = 0;
  uint32_t one_step = 0;
  for (uint32_t rounding = 0; rounding < 4; ++rounding) {
    for (uint32_t step = 1; step <= 4096; ++step) {
      MakeUnit({.men = 2}, &random);
      const float hair = static_cast<float>(step) * 0x1p-22f;
      const std::array<float, 2> man_z = {0.f, hair};
      const std::array<float, 2> place_z = {2.f + hair, 2.f};
      for (size_t index = 0; index < 2; ++index) {
        At<float>(world.Man(index), 0x78) = 0.f;
        At<float>(world.Man(index), 0x80) = man_z[index];
        At<uint16_t>(world.Man(index), 0x98) = 0;
        At<float>(world.Place(index), 0) = 0.f;
        At<float>(world.Place(index), 8) = place_z[index];
      }
      const float old_sum = (place_z[0] * place_z[0]) + ((2.f - hair) * (2.f - hair));
      at_eight += ((rounding == 0 && old_sum == 8.f) ? 1 : 0);
      one_step += ((rounding == 0 && old_sum == 0x1.000002p3f) ? 1 : 0);
      Compare(List(2), {.mxcsr = 0x1f80 | (rounding << 13)}, &tally);
    }
  }
  Expect(at_eight > 100 && one_step > 100, "the edge: old sums of 8 and one float step over it");
  Expect(tally.moved > 0 && tally.moved < 2 * tally.rounds, "the edge: some swap and some do not");
  Report("the refusal's edge", tally, tally.rounds);
}

// Every case that is the game's own function's, one by one: none may be taken, and a taken one between them shows
// that the case alone made the difference.
void TestHandedOver() {
  std::mt19937 random(5);
  const auto taken = [&](size_t men, const Options& options, const auto& change) {
    MakeUnit({.men = men, .turn = 90.f, .noise = 0.3f}, &random);
    std::vector<Pair> list = List(men);
    change(&list);
    Tally tally;
    Compare(list, options, &tally);
    Expect(tally.wrong == 0, "handed over: the same end");
    return tally.ours == 1;
  };
  const auto nothing = [](std::vector<Pair>* /*list*/) {};
  Expect(taken(20, {}, nothing), "an ordinary unit is sorted here");
  Expect(!taken(20, {.passes = 1, .limit = 16.f}, nothing), "the light form is the game's");
  Expect(!taken(20, {.passes = 1}, nothing) && !taken(20, {.passes = 3}, nothing), "a number of passes is the game's");
  Expect(!taken(20, {.limit = 16.f}, nothing) && !taken(20, {.limit = INF}, nothing) && !taken(20, {.limit = NOT_A_NUMBER}, nothing),
         "another limit is the game's");
  Expect(!taken(20, {.empty_costs = {.no_man = 1.f}}, nothing) && !taken(20, {.empty_costs = {.no_place = 5.f}}, nothing),
         "other costs of an empty pair are the game's");
  Expect(!taken(20, {}, [](std::vector<Pair>* list) { (*list)[7].man = nullptr; }), "a missing man is the game's");
  Expect(!taken(20, {}, [](std::vector<Pair>* list) { (*list)[19].place = nullptr; }), "a missing place is the game's");
  Expect(!taken(0, {}, nothing), "no pair is the game's");
  Expect(taken(formation_sort::MAN_LIMIT, {}, nothing) && taken(formation_sort::MAN_LIMIT - 1, {}, nothing), "the columns' last man is sorted here");
  Expect(!taken(formation_sort::MAN_LIMIT + 1, {}, nothing), "one man more is the game's");
  At<uint8_t>(reinterpret_cast<void*>(formation_sort::OFFSET_BY_ROW), 0) = 1;
  Expect(!taken(20, {}, nothing), "offsets by the place's row are the game's");
  At<uint8_t>(reinterpret_cast<void*>(formation_sort::OFFSET_BY_ROW), 0) = 0;
  formation_sort::state.on = false;
  Expect(!taken(20, {}, nothing), "with the row off every sort is the game's");
  formation_sort::state.on = true;
  Expect(taken(20, {}, nothing), "and on again");
}

// The check mode: its lines, and a difference (the game's function changed under it) is seen once and turned off.
ATTILA64_GAME_CALL bool WrongSort(const EmptyCosts* empty_costs, Pair* first, Pair* last, void* calculator, uint32_t passes, float limit) noexcept {
  const bool result = game_sort(empty_costs, first, last, calculator, passes, limit);
  first->cost += 1.f;
  return result;
}
void TestCheckMode() {
  std::mt19937 random(6);
  Tally tally;
  formation_sort::state.check = true;
  log_lines.clear();
  // Two sorts of the light form, a unit too large and two with a missing man: left to the game, and counted.
  std::vector<Pair> missing = List(5);
  missing[2].man = nullptr;
  Tally left;
  Compare(List(5), {.passes = 1, .limit = 16.f}, &left);
  Compare(List(5), {.passes = 1, .limit = 16.f}, &left);
  Compare(List(formation_sort::MAN_LIMIT + 1), {}, &left);
  Compare(missing, {}, &left);
  Compare(missing, {}, &left);
  Expect(left.wrong == 0 && left.ours == 0 && log_lines.empty(), "check mode: what the game keeps is the game's, without a line");
  for (uint32_t round = 0; round < 1000; ++round) {
    MakeUnit(RandomShape(&random, 5), &random);
    Compare(List(5), {}, &tally);
  }
  Expect(tally.wrong == 0 && tally.ours == 1000 && log_lines.size() == 3
             && log_lines[2] == "renodx_attila64: formation sort check: 1000 sorts of 5000 men equal to the game's, "
                                "3 left to the game, 2 of its light form",
         "check mode: three lines for 1000 sorts, with the sorts left to the game");
  MakeUnit({.men = 30, .turn = 90.f, .noise = 0.3f}, &random);
  std::vector<Pair> pairs = List(30);
  const EmptyCosts empty_costs;
  const bool first = formation_sort::Run(&WrongSort, &empty_costs, pairs.data(), pairs.data() + 30, nullptr, 0, FLT_MAX, *loader);
  std::vector<Pair> game = List(30);
  WrongSort(&empty_costs, game.data(), game.data() + 30, nullptr, 0, FLT_MAX);
  Expect(first && std::memcmp(pairs.data(), game.data(), 30 * sizeof(Pair)) == 0 && !formation_sort::state.on && log_lines.size() == 4
             && log_lines[3].find("DIFFERENT") != std::string::npos,
         "check mode: a difference gives the game's pairs, one line, and the row is off");
  Expect(!formation_sort::Run(&WrongSort, &empty_costs, pairs.data(), pairs.data() + 30, nullptr, 0, FLT_MAX, *loader),
         "check mode: the game's function from then on");
  formation_sort::state.on = true;
  formation_sort::state.check = false;
}

// The code check: as the game's file has it, with what the game code row writes, and with one byte changed.
void TestCode() {
  log_lines.clear();
  Expect(formation_sort::CheckGameCode(*loader) && log_lines.empty(), "the game's code is the code as read");
  for (const battle_step::CodeRange& range : formation_sort::CODE_RANGES) {
    for (const uint32_t offset : {0u, range.length - 1}) {
      auto* byte = reinterpret_cast<uint8_t*>(uintptr_t{range.address} + offset);
      *byte ^= 1;
      Expect(!formation_sort::CheckGameCode(*loader), "a changed byte is seen");
      *byte ^= 1;
    }
  }
  Expect(formation_sort::CheckGameCode(*loader), "and the code as read again");
}

// The swap step as it runs with the game code row in: the square root in place and the two sort kernels at their sites.
void WriteGameCodeRow() {
  constexpr uintptr_t FREE_CODE = 0x34ace40;  // inside a function no sort calls
  auto* const free_code = reinterpret_cast<uint8_t*>(FREE_CODE);
  std::memcpy(free_code, game_code::SORT_RESULT_KERNEL.data(), game_code::SORT_RESULT_KERNEL.size());
  std::memcpy(free_code + 64, game_code::SORT_ENTRY_KERNEL.data(), game_code::SORT_ENTRY_KERNEL.size());
  const std::array<uintptr_t, 2> slots = {FREE_CODE, FREE_CODE + 64};
  std::memcpy(free_code + 128, slots.data(), sizeof(slots));
  const auto call = [&](uintptr_t site, size_t slot) {
    auto* code = reinterpret_cast<uint8_t*>(site);
    const auto distance = static_cast<int32_t>((FREE_CODE + 128 + (slot * 8)) - (site + 6));
    code[0] = 0xff;
    code[1] = 0x15;
    std::memcpy(code + 2, &distance, sizeof(distance));
  };
  call(0x75a3ab, 0);
  call(0x75a49e, 0);
  call(0x75a366, 1);
  for (const uintptr_t site : {uintptr_t{0x7454ea}, uintptr_t{0x75a3fc}, uintptr_t{0x75a4f0}}) {
    std::memcpy(reinterpret_cast<void*>(site), game_code::SQRT_CALL_BYTES.data(), game_code::SQRT_CALL_BYTES.size());
  }
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(uintptr_t{GAME_LO}), 0x1000000);
}

// The two on the same units, turn about, the men and places flushed from the caches before each sort (cold) or not.
int Bench() {
  WriteGameCodeRow();
  Expect(formation_sort::CheckGameCode(*loader), "the code check with the game code row's writes in");
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  constexpr uint32_t PAIRED_ROUNDS = 201;
  struct Case {
    const char* name;
    Shape shape;
  };
  const std::array<Case, 5> cases = {{{"march, small noise", {.forward = 0.3f, .noise = 0.2f}},
                                      {"march, in disorder", {.forward = 0.3f, .noise = 2.f}},
                                      {"turn 30 degrees", {.turn = 30.f, .noise = 0.3f}},
                                      {"turn 90 degrees", {.turn = 90.f, .noise = 0.3f}},
                                      {"turn 180 degrees", {.turn = 180.f, .noise = 0.3f}}}};
  std::printf("  us a sort, median of %u paired rounds; ratio = the median of ours / the game's\n", PAIRED_ROUNDS);
  std::printf("  %-20s %5s %6s %10s %10s %7s\n", "case", "men", "caches", "game", "ours", "ratio");
  const EmptyCosts empty_costs;
  for (const Case& entry : cases) {
    for (const size_t men : {size_t{1}, size_t{4}, size_t{10}, size_t{40}, size_t{80}, size_t{120}, size_t{160}, size_t{240}}) {
      for (const bool cold : {true, false}) {
        std::mt19937 random(static_cast<uint32_t>(men));
        std::vector<double> game_us;
        std::vector<double> ours_us;
        std::vector<double> ratios;
        for (uint32_t round = 0; round < PAIRED_ROUNDS; ++round) {
          Shape shape = entry.shape;
          shape.men = men;
          shape.scale = 0.5f;
          MakeUnit(shape, &random);
          const std::vector<Pair> list = List(men);
          std::array<double, 2> us = {};
          for (uint32_t turn = 0; turn < 2; ++turn) {
            const bool ours = ((turn + round) % 2) == 1;
            std::vector<Pair> pairs = list;
            if (cold) {
              for (size_t index = 0; index < men; ++index) {
                for (size_t line = 0; line < MAN_BYTES; line += 64) _mm_clflush(world.Man(index) + line);
                _mm_clflush(world.Place(index));
                _mm_clflush(world.Place(index) + PLACE_BYTES - 1);
              }
              _mm_mfence();
            }
            LARGE_INTEGER start = {};
            LARGE_INTEGER end = {};
            QueryPerformanceCounter(&start);
            if (ours) {
              if (!formation_sort::Run(game_sort, &empty_costs, pairs.data(), pairs.data() + men, nullptr, 0, FLT_MAX, *loader)) std::abort();
            } else {
              game_sort(&empty_costs, pairs.data(), pairs.data() + men, nullptr, 0, FLT_MAX);
            }
            QueryPerformanceCounter(&end);
            us[ours ? 1 : 0] = static_cast<double>(end.QuadPart - start.QuadPart) * 1e6 / static_cast<double>(frequency.QuadPart);
          }
          game_us.push_back(us[0]);
          ours_us.push_back(us[1]);
          ratios.push_back(us[1] / std::max(us[0], 0.05));
        }
        const auto median = [](std::vector<double>* values) {
          std::ranges::nth_element(*values, values->begin() + (values->size() / 2));
          return (*values)[values->size() / 2];
        };
        std::printf("  %-20s %5zu %6s %10.2f %10.2f %7.3f\n", entry.name, men, (cold ? "cold" : "warm"), median(&game_us),
                    median(&ours_us), median(&ratios));
      }
    }
  }
  return failures;
}

// The built DLL on the game's image, the sort called at its own address through the hook. on: no key; check:
// FormationSort=2; key-0: FormationSort=0; foreign: a byte of the swap step changed between init and the game's start.
// Whose sort ran shows in the game's list of candidates, which only the game's own function fills.
int TestDll(const wchar_t* dll_path, std::wstring_view variant) {
  std::array<wchar_t, MAX_PATH> ini = {};
  GetModuleFileNameW(nullptr, ini.data(), MAX_PATH);
  std::wstring ini_path(ini.data());
  ini_path = ini_path.substr(0, ini_path.rfind(L'\\')) + L"\\ReShade.ini";
  DeleteFileW(ini_path.c_str());
  if (variant == L"check" || variant == L"key-0") {
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FORMATION_SORT, ((variant == L"check") ? L"2" : L"0"), ini_path.c_str());
  }
  const EmptyCosts empty_costs;
  struct Sorted {
    std::vector<Pair> pairs;
    bool by_game = false;
    bool operator==(const Sorted& other) const { return std::memcmp(pairs.data(), other.pairs.data(), pairs.size() * sizeof(Pair)) == 0; }
  };
  const auto sort = [&](uint32_t seed, uint32_t passes, float limit) {
    std::mt19937 random(seed);
    const size_t men = 20 + (seed % 180);
    MakeUnit(RandomShape(&random, men), &random);
    Sorted sorted = {.pairs = List(men)};
    auto* const list = reinterpret_cast<uint8_t*>(STATIC_LIST);
    std::free(At<void*>(list, 0x10));
    At<void*>(list, 0x10) = nullptr;
    At<uint32_t>(list, 8) = 0;
    game_sort(&empty_costs, sorted.pairs.data(), sorted.pairs.data() + men, nullptr, passes, limit);
    sorted.by_game = At<uint32_t>(list, 8) != 0;
    return sorted;
  };
  constexpr uint32_t SORTS = 1000;
  std::vector<Sorted> game;
  for (uint32_t seed = 0; seed < SORTS; ++seed) game.push_back(sort(seed, 0, FLT_MAX));
  const Sorted game_light = sort(7, 1, 16.f);

  WriteTweakObjects();
  WriteLoaderGuards();
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  const auto logged = [](std::string_view text) {
    return std::ranges::count_if(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; });
  };
  Expect(plugin.init(loader) == 0 && (plugin.block->rows_applied & RowBit(ROW_FORMATION_SORT)) != 0
             && *reinterpret_cast<const uint8_t*>(game_sort) == 0xe9
             && logged("formation sort: FormationSort 0 in [Attila64Plugin.Values]") == ((variant == L"key-0") ? 1 : 0)
             && logged("formation sort: ") == ((variant == L"key-0") ? 1 : 0) && logged(", formation sort on") == 1,
         "DLL: init puts the hook in; the row says something only when it is off");
  DeleteFileW(ini_path.c_str());
  Expect(sort(3, 0, FLT_MAX) == game[3] && sort(3, 0, FLT_MAX).by_game, "DLL: before the game's start the sort is the game's");
  auto* const swap_step = reinterpret_cast<uint8_t*>(uintptr_t{0x75a566});
  if (variant == L"foreign") *swap_step ^= 1;
  plugin.game_started(loader);
  if (variant == L"foreign") *swap_step ^= 1;
  const bool on = variant == L"on" || variant == L"check";
  Expect(logged("formation sort: on") == (on ? 1 : 0) && logged("formation sort: on, each sort checked") == ((variant == L"check") ? 1 : 0)
             && logged("formation sort: game code differs (0x75a505+0x62)") == ((variant == L"foreign") ? 1 : 0),
         "DLL: the start's line");
  bool same = true;
  uint32_t by_game = 0;
  for (uint32_t seed = 0; seed < SORTS; ++seed) {
    const Sorted sorted = sort(seed, 0, FLT_MAX);
    same = same && sorted == game[seed];
    by_game += (sorted.by_game ? 1 : 0);
  }
  Expect(same && by_game == ((variant == L"on") ? 0 : SORTS), "DLL: every sort ends as the game's, by the one that is on");
  Expect(sort(7, 1, 16.f) == game_light && sort(7, 1, 16.f).by_game, "DLL: the light form is the game's");
  Expect(logged("formation sort check: 1000 sorts of ") == ((variant == L"check") ? 1 : 0) && logged("DIFFERENT") == 0,
         "DLL: the check mode's lines");
  for (const std::string& line : log_lines) {
    if (line.find("formation sort") != std::string::npos) std::printf("  %s\n", line.c_str());
  }
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // A crash (a planted fault's) ends the test with its exit code and no window.
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  WerSetFlags(WER_FAULT_REPORTING_NO_UI);
  if (argc < 2) {
    std::printf("SKIPPED: formation_sort_test needs the game's Linux executable\n");
    return EXIT_SKIPPED;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  Expect(std::wstring_view(ROW_INI_KEYS[ROW_FORMATION_SORT]) == L"FormationSort" && FORMATION_SORT_DEFAULT == 1,
         "the row's key stands at the row's number, and its default is on");
  if (At<uintptr_t>(reinterpret_cast<void*>(MAN_TABLE), 0xb0) != BEARING_FUNCTION) {
    std::printf("FAIL: the soldier's table is not where the test has it\n");
    return 1;
  }
  WriteJump(0x525f10, reinterpret_cast<void*>(&GameMalloc));
  WriteJump(0x525fd0, reinterpret_cast<void*>(&GameFree));
  // The game's list of candidates, as its first call would make it (its guard and exit list do not run here).
  At<uint8_t>(reinterpret_cast<void*>(STATIC_LIST_GUARD), 0) = 1;
  At<uintptr_t>(reinterpret_cast<void*>(STATIC_LIST), 0) = 0x37cade0;
  std::mt19937 random(1222);
  MakeWorld(&random);
  if (argc > 4 && std::wstring_view(argv[2]) == L"dll") return TestDll(argv[3], argv[4]);
  formation_sort::state.on = true;
  if (argc > 2 && std::wstring_view(argv[2]) == L"-bench") return Bench();
  const uint32_t rounds = (argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 1000000;
  TestCode();
  TestHandedOver();
  TestCheckMode();
  TestUnits("small units", rounds, 1, 16, false);
  TestUnits("small units, every float mode", rounds / 4, 1, 16, true);
  TestUnits("units of 17 to 80 men", rounds / 50, 17, 80, false);
  TestUnits("units of 81 to 200 men", rounds / 100, 81, 200, false);
  TestUnits("units of 201 to 400 men", rounds / 1000, 201, 400, false);
  TestUnits("units of 401 to 512 men", rounds / 10000, 401, formation_sort::MAN_LIMIT, false);
  TestUnits("big units, every float mode", rounds / 5000, 81, 400, true);
  TestOddNumbers(rounds / 10);
  TestEdge();
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
