/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <mutex>
#include <shared_mutex>

#include "battle_step.hpp"
#include "hooks.hpp"
#include "loader_api.h"
#include "sites.h"

// The path count, a test key's (PathCount): how often the campaign's search for a way between areas is asked the same
// question again within one End Turn, and what those repeats cost. It only reads and counts; no answer is changed.
// Without the key nothing here runs and no byte of the game is touched. One log line per End Turn (TurnEntry).
//
// The search (SEARCH_SITE) is asked by the campaign AI's "how far is it" helpers, at five places: the two forms of the
// door (0x1b98880, 0x1b98990) and three helpers that carry the door's code in themselves. All five hand it the same two
// records, a start and a target, so the hook sits on the search and not on one door.
//
// What decides an answer, read from the code in CODE_RANGES, and so what a question's hash is made of:
// - the map it walks (the search's owner) and in it the start's and the target's point and area. The map is made or
//   loaded with the campaign and never written after that; its records stay where they are, so an address names one;
// - the start's two cost lists, looked up by a point's two places (8 bytes) and giving a number: every step's cost
//   reads both. By content in list order: each asker makes its own lists;
// - whether other land masses are allowed, and the limit on the length;
// - the permission set at the map, or that there is none: its flag, the two sets of factions, the set of regions and
//   the set of the areas' low bytes. By content: it lives on an asker's stack.
// The records' byte at 0x29 follows from the permission set and the start's region, their byte at 0x2a only says which
// is the start. The search's node budget is 2^32 - 1, so it never ends one.
// One thing outside the question decides too: who owns a region (the permission check asks for the owner). An answer
// that differs from the one before is therefore put under "owners" when any region has another owner than at the
// earlier one, else under "unexplained": more than 0 there means the list above is not complete.
namespace twattila::attila64_plugin::path_count {

inline constexpr wchar_t INI_PATH_COUNT[] = L"PathCount";

// The search's entry, and the end of a faction's start of turn (once per faction, in turn order). Their rows are the
// game code row's by name only: they are written by a step of their own (main.cpp), outside SITES.
inline constexpr Site SEARCH_SITE = {
    .address = 0x1c14510,
    .length = 5,
    .row = ROW_GAME_CODE,
    .kind = SITE_HOOK,
    .window = {
        0x48, 0x89, 0xc7, 0xe8, 0xf8, 0x96, 0x3a, 0xff, 0x48, 0x89, 0xdf, 0xe8, 0x10, 0x53, 0x7f, 0xfe,
        0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x83, 0xec, 0x38, 0x4c, 0x89,
        0x44, 0x24, 0x18, 0xf3, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    },
};
inline constexpr Site TURN_SITE = {
    .address = 0x1761230,
    .length = 7,
    .row = ROW_GAME_CODE,
    .kind = SITE_HOOK,
    .window = {
        0xfe, 0x48, 0x89, 0xdf, 0xe8, 0xf7, 0x85, 0xca, 0xfe, 0x0f, 0x1f, 0x80, 0x00, 0x00, 0x00, 0x00,
        0x41, 0x56, 0x53, 0x50, 0x48, 0x89, 0xfb, 0xe8, 0x44, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x43, 0x48,
        0x48, 0x8b, 0x4b, 0x58, 0x48, 0x8b, 0x59, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    },
};

// The game code the list above is read from, as FNV-1a (64 bits) of its bytes in memory: both sites' functions behind
// the hooked bytes, the search's loop, the neighbours, a step's cost, the twin of a point, the distance inside an area,
// the cost lists' order, the two permission checks, a region by its number, the world, a region's owner, the two doors.
inline constexpr std::array<battle_step::CodeRange, 15> CODE_RANGES = {{
    {.address = 0x1c14515, .length = 0x2e1, .hash = 0x116b2d887b7fe8f1},
    {.address = 0x1761237, .length = 0x49, .hash = 0x7c0b2e501c74045c},
    {.address = 0x1c14ca0, .length = 0x4e6, .hash = 0x81dd9697a9527fa5},
    {.address = 0x1b98210, .length = 0x320, .hash = 0x4bdd25adead049bf},
    {.address = 0x1b99060, .length = 0x1b0, .hash = 0x9d5efcd5e9a2ba89},
    {.address = 0x1048f90, .length = 0x130, .hash = 0x1f14d1e7e2980874},
    {.address = 0x10490c0, .length = 0x30, .hash = 0xd2ea961f6d279ee1},
    {.address = 0x1048a70, .length = 0x30, .hash = 0x523d326634dac2d2},
    {.address = 0x1b98530, .length = 0x180, .hash = 0xe2176440a0fe3198},
    {.address = 0x1b446f0, .length = 0x180, .hash = 0x5873cd1c0806387c},
    {.address = 0x131c2f0, .length = 0xf, .hash = 0x4dc459bae34af4fe},
    {.address = 0x1769990, .length = 0x10, .hash = 0x7dff73568579d1f0},
    {.address = 0x12f0870, .length = 0x20, .hash = 0xb652fb6cf0310988},
    {.address = 0x1b98880, .length = 0x110, .hash = 0x959732e9b1e38cee},
    {.address = 0x1b98990, .length = 0x110, .hash = 0x6be70d1b39b9cf4d},
}};
inline constexpr char CODE_LINE[] = "renodx_attila64: path count: game code differs (%#x+%#x)";

// The start's and the target's record, and a node of the way found (0x1b98907..0x1b98972).
inline constexpr size_t RECORD_MAP = 0x0;
inline constexpr size_t RECORD_START_COSTS = 0x8;
inline constexpr size_t RECORD_TARGET_COSTS = 0x10;
inline constexpr size_t RECORD_POINT = 0x18;
inline constexpr size_t RECORD_AREA = 0x20;
inline constexpr size_t RECORD_ANY_LAND_MASS = 0x28;  // a byte
// The way found, appended to the asker's list (0x1c150e1, 0x1c15164).
inline constexpr size_t PATH_COUNT = 0x4;  // a uint32_t
inline constexpr size_t PATH_NODES = 0x8;
// The permission set at the map (0x1b988b8) and its parts (0x1b988c7, 0x1b98677, 0x1b4483b, 0x1b982ba, 0x1b9853d).
inline constexpr size_t MAP_PERMISSIONS = 0x180;
inline constexpr size_t PERMISSIONS_POOL = 0x0;
inline constexpr size_t PERMISSIONS_PASS_FACTIONS = 0x8;
inline constexpr size_t PERMISSIONS_STAND_FACTIONS = 0x20;
inline constexpr size_t PERMISSIONS_REGIONS = 0x38;
inline constexpr size_t PERMISSIONS_AREAS = 0x50;
inline constexpr size_t PERMISSIONS_STAND_CHECKED = 0x68;  // a byte
// From the permission set to every region's owner (0x1b98640, 0x1769990, 0x131c2f0, 0x12f0870).
inline constexpr size_t POOL_CENTRE = 0x98;
inline constexpr size_t CENTRE_WORLD = 0xb0;
inline constexpr size_t WORLD_REGION_COUNT = 0x104;  // a uint32_t
inline constexpr size_t WORLD_REGIONS = 0x108;
inline constexpr size_t REGION_SETTLEMENT = 0x8;  // null without one
inline constexpr size_t SETTLEMENT_OWNER = 0x8;
// The game's ordered lists and sets: a head node, whose first word is the first element, and the count behind it. In a
// node the smaller side, the parent, the larger side, the key; the byte that marks the head follows the element.
inline constexpr size_t TREE_HEAD = 0x8;
inline constexpr size_t TREE_COUNT = 0x10;
inline constexpr size_t NODE_LEFT = 0x0;
inline constexpr size_t NODE_PARENT = 0x8;
inline constexpr size_t NODE_RIGHT = 0x10;
inline constexpr size_t NODE_KEY = 0x18;
inline constexpr size_t COST_NODE_VALUE = 0x20;  // a uint32_t; the key is a point
inline constexpr size_t COST_NODE_END = 0x29;
inline constexpr size_t FACTION_NODE_END = 0x21;
inline constexpr size_t REGION_NODE_END = 0x1b;  // a uint16_t key
inline constexpr size_t AREA_NODE_END = 0x1a;    // a uint8_t key
// From the turn hook's argument to whose turn begins (0x176123c .. 0x1761259) and whether a player has that faction.
inline constexpr size_t TURN_MODEL = 0x48;
inline constexpr size_t MODEL_WORLD = 0x2d30;
inline constexpr size_t WORLD_FACTION = 0x60;
inline constexpr size_t FACTION_IS_PLAYER = 0x970;  // a byte

// Typed noexcept as hooks.hpp's: a frame of ours stands under the search, which throws nothing of its own.
using SearchFn = bool(ATTILA64_GAME_CALL*)(void* search, void* path, const void* start, const void* const* target,
                                           float limit, void* scratch) noexcept;
using TurnFn = void(ATTILA64_GAME_CALL*)(void* campaign) noexcept;

// A question of the turn `turn`; an entry of another turn is free. Taken once, at init (32 MB, only with the key).
struct Entry {
  uint64_t question = 0;
  uint64_t answer = 0;  // the last one: found or not, and the way's points and areas
  uint64_t owners = 0;  // every region's owner at the last ask
  uint32_t turn = 0;
};
inline constexpr size_t ENTRY_COUNT = size_t{1} << 20;
inline constexpr uint64_t MOST_QUESTIONS = (ENTRY_COUNT / 4) * 3;

// calls = questions + same + owners + unexplained + not_kept.
struct Totals {
  uint64_t calls = 0;
  uint64_t questions = 0;
  uint64_t same = 0;
  uint64_t owners = 0;
  uint64_t unexplained = 0;
  uint64_t not_kept = 0;     // no room for a new question
  int64_t search_ticks = 0;  // QPC, the game's function alone
  int64_t same_ticks = 0;    // of it, in the repeats with the same answer
  int64_t kept_ticks = 0;    // of those, with every region's owner as at the ask before
  int64_t own_ticks = 0;     // ours: the hashes and the table
};
struct State {
  std::shared_mutex mutex;  // for everything down to `totals`; never held while the game's code runs
  Entry* entries = nullptr;
  uint32_t turn = 1;
  uint32_t lines = 0;
  bool end_turn = false;      // another faction than the player's has begun its turn since the player's
  uint64_t calls_before = 0;  // in the player's own turn, not in the totals
  Totals totals;
  // Written at init, before any game code runs.
  SearchFn search = nullptr;
  TurnFn turn_started = nullptr;
  int64_t frequency = 0;
};
static State state;

template <typename T>
[[nodiscard]] static T Read(const void* base, size_t offset) noexcept {
  T value;
  std::memcpy(&value, static_cast<const uint8_t*>(base) + offset, sizeof(T));
  return value;
}

// One word more into a hash: splitmix64's finalizer (S. Vigna, public domain; D. Stafford's variant 13).
static void Add(uint64_t* hash, uint64_t word) noexcept {
  uint64_t mixed = *hash ^ word;
  mixed = (mixed ^ (mixed >> 30)) * 0xbf58476d1ce4e5b9;
  mixed = (mixed ^ (mixed >> 27)) * 0x94d049bb133111eb;
  *hash = mixed ^ (mixed >> 31);
}

// The elements in the game's order, whatever the tree's shape is.
template <typename Visit>
static void ForEachNode(const uint8_t* tree, size_t end_offset, const Visit& visit) noexcept {
  const auto* const head = Read<const uint8_t*>(tree, TREE_HEAD);
  const auto* node = Read<const uint8_t*>(head, NODE_LEFT);
  while (node != head) {
    visit(node);
    const auto* next = Read<const uint8_t*>(node, NODE_RIGHT);
    if (next[end_offset] == 0) {
      for (node = next; (next = Read<const uint8_t*>(node, NODE_LEFT))[end_offset] == 0;) {
        node = next;
      }
    } else {
      for (next = Read<const uint8_t*>(node, NODE_PARENT);
           next[end_offset] == 0 && node == Read<const uint8_t*>(next, NODE_RIGHT);
           next = Read<const uint8_t*>(node, NODE_PARENT)) {
        node = next;
      }
      node = next;
    }
  }
}

[[nodiscard]] static int64_t Now() noexcept {
  LARGE_INTEGER now = {};
  QueryPerformanceCounter(&now);
  return now.QuadPart;
}

static ATTILA64_GAME_CALL bool SearchEntry(void* search, void* path, const void* start, const void* const* target,
                                           float limit, void* scratch) {
  const int64_t entered = Now();
  const auto* const map = Read<const uint8_t*>(start, RECORD_MAP);
  const auto* const permissions = Read<const uint8_t*>(map, MAP_PERMISSIONS);
  uint64_t question = 0;
  Add(&question, reinterpret_cast<uintptr_t>(map));
  Add(&question, Read<uint64_t>(start, RECORD_POINT));
  Add(&question, Read<uint64_t>(start, RECORD_AREA));
  Add(&question, Read<uint64_t>(*target, RECORD_POINT));
  Add(&question, Read<uint64_t>(*target, RECORD_AREA));
  Add(&question, (uint64_t{Read<uint8_t>(start, RECORD_ANY_LAND_MASS)} << 32) | std::bit_cast<uint32_t>(limit));
  for (const size_t offset : {RECORD_START_COSTS, RECORD_TARGET_COSTS}) {
    const auto* const costs = Read<const uint8_t*>(start, offset);
    Add(&question, Read<uint64_t>(costs, TREE_COUNT));
    ForEachNode(costs, COST_NODE_END, [&question](const uint8_t* node) {
      Add(&question, Read<uint64_t>(Read<const uint8_t*>(node, NODE_KEY), 0));
      Add(&question, Read<uint32_t>(node, COST_NODE_VALUE));
    });
  }
  if (permissions != nullptr) {
    Add(&question, 1 + uint64_t{permissions[PERMISSIONS_STAND_CHECKED]});
    for (const size_t offset : {PERMISSIONS_PASS_FACTIONS, PERMISSIONS_STAND_FACTIONS}) {
      Add(&question, Read<uint64_t>(permissions + offset, TREE_COUNT));
      ForEachNode(permissions + offset, FACTION_NODE_END,
                  [&question](const uint8_t* node) { Add(&question, Read<uint64_t>(node, NODE_KEY)); });
    }
    Add(&question, Read<uint64_t>(permissions + PERMISSIONS_REGIONS, TREE_COUNT));
    ForEachNode(permissions + PERMISSIONS_REGIONS, REGION_NODE_END,
                [&question](const uint8_t* node) { Add(&question, Read<uint16_t>(node, NODE_KEY)); });
    Add(&question, Read<uint64_t>(permissions + PERMISSIONS_AREAS, TREE_COUNT));
    ForEachNode(permissions + PERMISSIONS_AREAS, AREA_NODE_END,
                [&question](const uint8_t* node) { Add(&question, node[NODE_KEY]); });
  }
  const auto path_start = Read<uint32_t>(path, PATH_COUNT);

  const int64_t search_start = Now();
  const bool found = state.search(search, path, start, target, limit, scratch);
  const int64_t search_ticks = Now() - search_start;

  uint64_t answer = 0;
  Add(&answer, (found ? 1 : 0));
  const auto path_end = Read<uint32_t>(path, PATH_COUNT);
  for (uint32_t index = path_start; index < path_end; ++index) {
    const auto* const node =
        Read<const uint8_t*>(Read<const uint8_t*>(path, PATH_NODES), size_t{index} * sizeof(void*));
    Add(&answer, Read<uint64_t>(node, RECORD_POINT));
    Add(&answer, Read<uint64_t>(node, RECORD_AREA));
  }

  // Every region's owner. Without a permission set no owner is asked for.
  uint64_t owners = 0;
  if (permissions != nullptr) {
    const auto* const pool = Read<const uint8_t*>(permissions, PERMISSIONS_POOL);
    const auto* const world = Read<const uint8_t*>(Read<const uint8_t*>(pool, POOL_CENTRE), CENTRE_WORLD);
    const auto* const regions = Read<const uint8_t*>(world, WORLD_REGIONS);
    const auto region_count = Read<uint32_t>(world, WORLD_REGION_COUNT);
    for (uint32_t region = 0; region < region_count; ++region) {
      const auto* const settlement =
          Read<const uint8_t*>(Read<const uint8_t*>(regions, size_t{region} * sizeof(void*)), REGION_SETTLEMENT);
      Add(&owners, ((settlement == nullptr) ? 0 : Read<uint64_t>(settlement, SETTLEMENT_OWNER)));
    }
  }

  const std::scoped_lock lock(state.mutex);
  Totals& totals = state.totals;
  size_t index = question % ENTRY_COUNT;
  while (state.entries[index].turn == state.turn && state.entries[index].question != question) {
    index = (index + 1) % ENTRY_COUNT;
  }
  Entry& entry = state.entries[index];
  const bool asked_before = entry.turn == state.turn;
  if (!asked_before && totals.questions == MOST_QUESTIONS) {
    ++totals.not_kept;
  } else {
    const bool same_owners = entry.owners == owners;
    if (!asked_before) {
      ++totals.questions;
    } else if (entry.answer == answer) {
      ++totals.same;
      totals.same_ticks += search_ticks;
      if (same_owners) {
        totals.kept_ticks += search_ticks;
      }
    } else if (same_owners) {
      ++totals.unexplained;
    } else {
      ++totals.owners;
    }
    // Every ask, the same answer too: a later one is compared with the owners of the ask right before it.
    entry = {.question = question, .answer = answer, .owners = owners, .turn = state.turn};
  }
  ++totals.calls;
  totals.search_ticks += search_ticks;
  totals.own_ticks += (Now() - entered) - search_ticks;
  return found;
}

// An End Turn: from the first other faction's turn to the player's next one. What the player's own turn asks is only
// counted (calls_before).
static ATTILA64_GAME_CALL void TurnEntry(void* campaign) {
  const auto* const world =
      Read<const uint8_t*>(Read<const uint8_t*>(campaign, TURN_MODEL), MODEL_WORLD);
  const bool player = Read<uint8_t>(Read<const uint8_t*>(world, WORLD_FACTION), FACTION_IS_PLAYER) != 0;
  Totals totals;
  uint64_t calls_before = 0;
  uint32_t line = 0;
  // Null when the search's hook did not go in.
  if (state.search != nullptr) {
    const std::scoped_lock lock(state.mutex);
    if (player == state.end_turn) {
      totals = state.totals;
      if (player) {
        calls_before = state.calls_before;
        line = ++state.lines;
      } else {
        state.calls_before = totals.calls;
      }
      state.end_turn = !player;
      state.totals = {};
      ++state.turn;
    }
  }
  if (line != 0) {
    const auto milliseconds = [](int64_t ticks) {
      return static_cast<double>(ticks) * 1000.0 / static_cast<double>(state.frequency);
    };
    loader->log("renodx_attila64: path count: end turn %u: calls %llu, questions %llu, same %llu, owners %llu, "
                "unexplained %llu, not kept %llu, search %.1f ms, same %.1f ms, kept %.1f ms, own %.1f ms, before %llu",
                line, totals.calls, totals.questions, totals.same, totals.owners, totals.unexplained, totals.not_kept,
                milliseconds(totals.search_ticks), milliseconds(totals.same_ticks), milliseconds(totals.kept_ticks),
                milliseconds(totals.own_ticks), calls_before);
  }
  [[clang::musttail]] return state.turn_started(campaign);
}

}  // namespace twattila::attila64_plugin::path_count
