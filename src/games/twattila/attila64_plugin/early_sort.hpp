/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

#include "battle_step.hpp"
#include "loader_api.h"
#include "node_clears.hpp"
#include "sites.h"

// Early Soldier Sort: the task that sorts the soldiers a frame draws starts before the game updates its effects, not
// after.
//
// At least once a frame, on the main thread, the game's pass over a scene (PASS) first updates the scene (SCENE_UPDATE:
// mostly the effects) and then calls every scene node's own update. The model node's starts one task per draw list, each
// by the same rule: flag 0 = flag 1 and start. The soldier list's task runs longest, so the main thread waits for it
// when it draws. Its input is complete before the pass begins; SceneUpdateEntry, the hook at SCENE_UPDATE's entry (PASS
// is its only caller), does that rule for the soldier list of every model node and passes on. The node's own update then
// finds the flag set. The task, the join, the list's reset and the order of the list stay the game's, or the loader's
// where it replaced one. [OURS; the 32-bit add-on's design of the same start.]
//
// Why nothing touches the list between the two places (read from the game's code, which CODE_RANGES holds):
// - A soldier enters a list only with a matrix list (SOLDIER_ADD returns without one), one in simulated cloth only with
//   its cloth's instance (CLOTH_ADD). What adds models inside the window, the effects and the terrain's decals, passes
//   neither.
// - The list's reset waits for the task and clears the flag itself. The one other clear, NODE_FREE, frees every record
//   of every list and waits for nothing. The one caller found, the bake of the far soldiers' pictures (0x32d8e02), has
//   reset this node just before (0x32d90c7), so the flag is 0 there; for a caller nobody found, NodeFreeEntry makes it
//   wait. The wait takes one signal of the task per start, so the flag is cleared with it: the 32-bit form, which
//   leaves the flag set, would make the next wait never return.
// - The sky's capture runs whole passes and draws of the same scene inside the window. Each of its draws comes after a
//   pass of its own (CAPTURE_DRAW), so the flag at every join is what it is without an early start.
// - A scene with models registered since its last frame registers all nodes' models again inside the window. That writes
//   nothing the task reads; such a pass starts nothing early all the same.
namespace twattila::attila64_plugin::early_sort {

using battle_step::At;

inline constexpr uint32_t PASS = 0x30b6170;
inline constexpr uint32_t SCENE_UPDATE = 0x30b5e20;
inline constexpr uint32_t NODE_UPDATE = 0x33f59d0;
inline constexpr uint32_t NODE_FREE = 0x33f9840;
inline constexpr uint32_t SOLDIER_ADD = 0x3418f80;
inline constexpr uint32_t CLOTH_ADD = 0x341d0d0;
inline constexpr uint32_t CAPTURE_DRAW = 0x3108c90;
inline constexpr uint32_t HOOK_BYTES = 5;

// The scene, as the pass reads it: its nodes' count and array (0x30b6238, 0x30b6252), and the byte SCENE_UPDATE tests
// before it registers all models again (0x30b5eb4).
inline constexpr size_t SCENE_NODE_COUNT = 0x724;
inline constexpr size_t SCENE_NODES = 0x728;
inline constexpr size_t SCENE_REGISTER_AGAIN = 0x2958;
// The model node's table, and its soldier list: flag, task and list (node_clears.hpp's first block).
inline constexpr uintptr_t MODEL_NODE_TABLE = 0x3c545b0;
inline constexpr const node_clears::ListBlock& SOLDIER_LIST = node_clears::LIST_BLOCKS[0];
static_assert(SOLDIER_LIST.flag == 0xbd8 && SOLDIER_LIST.group == 0xbb8 && SOLDIER_LIST.list == 0xbc8);
// The start: the task and its priority, 0 as in NODE_UPDATE (0x33f5b4d).
inline constexpr uintptr_t TASK_START = 0x3062b50;
using TaskStartFn = void(ATTILA64_GAME_CALL*)(void* task, uint32_t priority) noexcept;

// In order: the pass, the scene update behind the hook, the node's update (the eleven starts), the join, the list reset
// (node_clears.hpp's own row), the free behind the hook, the mesh free it calls and that one's body, the soldier mesh's
// add, the cloth mesh's up to its two returns, the stores that leave both pointers out (an effect's model, a decal), the
// capture's pass and its draw.
inline constexpr std::array<battle_step::CodeRange, 14> CODE_RANGES = {{
    {.address = PASS, .length = 0x11a, .hash = 0xe37b89c54ec9dbb1},
    {.address = SCENE_UPDATE + HOOK_BYTES, .length = 0x154, .hash = 0x90c28032ed1e5720},
    {.address = NODE_UPDATE, .length = 0x27d, .hash = 0x6745862a75df0557},
    {.address = 0x33f5500, .length = 0x163, .hash = 0x036232757071db21},
    node_clears::CODE_RANGES[0],
    {.address = NODE_FREE + HOOK_BYTES, .length = 0x3d, .hash = 0x2929e3d0993665f1},
    {.address = 0x34185e0, .length = 0xc, .hash = 0x94663e96fd10436a},
    {.address = 0x34f40d0, .length = 0xe6, .hash = 0x91d7bb8339bdb568},
    {.address = SOLDIER_ADD, .length = 0x54, .hash = 0xf07960a014543f4f},
    {.address = CLOTH_ADD, .length = 0x43, .hash = 0x8acca1107072ea8c},
    {.address = 0x3500096, .length = 0x2f, .hash = 0x887777c3af99688a},
    {.address = 0x9c6fb7, .length = 0x17, .hash = 0x77f86a17885fe0fd},
    {.address = 0x3108c80, .length = 0x9, .hash = 0x8ac32228a9210bfe},
    {.address = CAPTURE_DRAW, .length = 0x3f, .hash = 0xe473010e5278e768},
}};
static_assert(CODE_RANGES[4].address == node_clears::NODE_CLEAR + node_clears::HOOK_BYTES);
// The model node's update, list reset and free, and the pass the capture's draw helper calls.
inline constexpr std::array<battle_step::TableWord, 4> TABLE_WORDS = {{
    {.address = MODEL_NODE_TABLE + 0x68, .value = NODE_UPDATE},
    {.address = MODEL_NODE_TABLE + 0x88, .value = node_clears::NODE_CLEAR},
    {.address = MODEL_NODE_TABLE + 0x1a0, .value = NODE_FREE},
    {.address = 0x3bf1b60, .value = 0x3108c80},
}};

// The two sites, outside SITES like the block pools' (sites.h): written by a step of their own in main.cpp.
inline constexpr Site UPDATE_SITE = {
    .address = SCENE_UPDATE,
    .length = HOOK_BYTES,
    .row = ROW_NODE_CLEARS,
    .kind = SITE_HOOK,
    .window = {
        0xc3, 0x31, 0xc0, 0xc3, 0x66, 0x66, 0x66, 0x2e, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x53, 0x48, 0x81, 0xec, 0x80, 0x04, 0x00, 0x00, 0x48,
        0x89, 0xfb, 0x48, 0x8b, 0x05,
    },
};
inline constexpr Site FREE_SITE = {
    .address = NODE_FREE,
    .length = HOOK_BYTES,
    .row = ROW_NODE_CLEARS,
    .kind = SITE_HOOK,
    .window = {
        0x89, 0xc7, 0xe8, 0x99, 0x18, 0x13, 0xfd, 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x41, 0x57, 0x41, 0x56, 0x53, 0x49, 0x89, 0xfe, 0x45, 0x8b, 0xbe, 0xf4, 0x00, 0x00, 0x00, 0x4d,
        0x85, 0xff, 0x74, 0x28, 0x31,
    },
};
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  const auto meets = [&site](uint32_t address, uint32_t length) {
    return site.address < address + length && site.address + site.length > address;
  };
  return meets(SCENE_UPDATE - SITE_MARGIN, HOOK_BYTES + (2 * SITE_MARGIN))
         || meets(NODE_FREE - SITE_MARGIN, HOOK_BYTES + (2 * SITE_MARGIN))
         || std::ranges::any_of(CODE_RANGES, [&meets](const battle_step::CodeRange& range) {
              return meets(range.address, range.length);
            });
}), "no site of SITES within the two sites' windows or inside the hashed code");

enum Mode : uint32_t {
  MODE_OFF,  // both hooks only pass on
  MODE_ON,
  // Starts nothing early: counts a node's soldiers at the early place and again at the list's reset.
  MODE_CHECK
};

inline constexpr uint32_t CHECK_NODES = 16;
inline constexpr uint32_t CHECK_LINES = 16;
// A mesh of the soldier list: the virtual that tells its kind (0x354fe5f), and its lists of soldiers.
inline constexpr size_t MESH_PREPARE_SLOT = 0x278 / sizeof(void*);
inline constexpr uintptr_t SOLDIER_MESH_PREPARE = 0x3418420;

using SceneUpdateFn = void(ATTILA64_GAME_CALL*)(uint8_t* scene);
using NodeFreeFn = void(ATTILA64_GAME_CALL*)(uint8_t* node);

struct Counted {
  const void* node = nullptr;
  uint64_t soldiers = 0;
};
// `mode` is written once, at the game's first start. The rest below it is the pass's thread's, the game's main one.
struct State {
  std::atomic<Mode> mode = MODE_OFF;
  // What the key asks for, until the game's first start has checked the code again.
  std::atomic<Mode> wanted = MODE_OFF;
  SceneUpdateFn scene_update = nullptr;
  NodeFreeFn node_free = nullptr;
  const LoaderApi* loader = nullptr;
  bool first_logged = false;
  bool waited_logged = false;
  std::array<Counted, CHECK_NODES> counted = {};
  uint64_t resets = 0;
  uint64_t differences = 0;
};
static State state;

[[nodiscard]] static bool CheckGameCode(const LoaderApi& loader) noexcept {
  return battle_step::CheckCodeRanges(CODE_RANGES, TABLE_WORDS,
                                      "renodx_attila64: early soldier sort: game code differs (%#x+%#x)", loader);
}

// Every soldier in the lists of the node's soldier meshes, merged or still in a thread's part. Only while nobody adds.
[[nodiscard]] static uint64_t CountSoldiers(void* node) noexcept {
  uint64_t soldiers = 0;
  // A list's items, then its parts' (a mesh list and a soldier list have the same layout).
  const auto for_each_block = [](uint8_t* list, const auto& visit) {
    visit(At<uint8_t**>(list, node_clears::LIST_ITEMS), At<uint32_t>(list, node_clears::LIST_COUNT));
    uint8_t* part = At<uint8_t*>(list, node_clears::LIST_PARTS);
    for (uint32_t parts = At<uint32_t>(list, node_clears::LIST_PART_COUNT); parts != 0; --parts) {
      visit(At<uint8_t**>(part, node_clears::PART_DATA), At<uint32_t>(part, node_clears::PART_USED));
      part += node_clears::PART_BYTES;
    }
  };
  for_each_block(At<uint8_t*>(node, SOLDIER_LIST.list), [&](uint8_t** meshes, uint32_t count) {
    for (uint8_t* mesh : std::span(meshes, count)) {
      if (At<uintptr_t*>(mesh, 0)[MESH_PREPARE_SLOT] != SOLDIER_MESH_PREPARE) continue;
      for (uint32_t view = 0; view < node_clears::VIEW_LISTS; ++view) {
        for_each_block(mesh + node_clears::REVIEWED_CLEARS[0].view_lists + (view * node_clears::VIEW_STRIDE),
                       [&soldiers](uint8_t**, uint32_t entries) { soldiers += entries; });
      }
    }
  });
  return soldiers;
}

// SCENE_UPDATE's replacement: the soldier lists' starts, then the game's function by a tail call, so no frame of ours
// lies over it. Not noexcept, as hooks.hpp's entries are not (a guaranteed tail call).
static ATTILA64_GAME_CALL void SceneUpdateEntry(uint8_t* scene) {
  const Mode mode = state.mode.load(std::memory_order_acquire);
  if (mode != MODE_OFF && At<uint8_t>(scene, SCENE_REGISTER_AGAIN) == 0) {
    uint32_t started = 0;
    for (uint8_t* node : std::span(At<uint8_t**>(scene, SCENE_NODES), At<uint32_t>(scene, SCENE_NODE_COUNT))) {
      if (At<uintptr_t>(node, 0) != MODEL_NODE_TABLE || At<uint8_t>(node, SOLDIER_LIST.flag) != 0) continue;
      if (mode == MODE_ON) {
        At<uint8_t>(node, SOLDIER_LIST.flag) = 1;
        std::bit_cast<TaskStartFn>(TASK_START)(At<void*>(node, SOLDIER_LIST.group), 0);
        ++started;
      } else {
        auto place = std::ranges::find(state.counted, node, &Counted::node);
        if (place == state.counted.end()) {
          place = std::ranges::find(state.counted, nullptr, &Counted::node);
        }
        if (place != state.counted.end()) {
          *place = {.node = node, .soldiers = CountSoldiers(node)};
        }
      }
    }
    if (started != 0 && !state.first_logged) {
      state.first_logged = true;
      state.loader->log("renodx_attila64: early soldier sort: first early start (%u lists)", started);
    }
  }
  [[clang::musttail]] return state.scene_update(scene);
}

// NODE_FREE's replacement: a task that runs is waited for and its output emptied, as the list's reset does, before the
// records it reads and lists are freed. The node's own update then starts the task again over the emptied lists.
static ATTILA64_GAME_CALL void NodeFreeEntry(uint8_t* node) {
  if (state.mode.load(std::memory_order_acquire) == MODE_ON && At<uint8_t>(node, SOLDIER_LIST.flag) != 0) {
    std::bit_cast<node_clears::GameCallFn>(node_clears::GROUP_WAIT)(At<void*>(node, SOLDIER_LIST.group));
    At<uint8_t>(node, SOLDIER_LIST.flag) = 0;
    At<uint32_t>(At<void*>(node, SOLDIER_LIST.list), node_clears::LIST_MERGED) = 0;
    if (!state.waited_logged) {
      state.waited_logged = true;
      state.loader->log("renodx_attila64: early soldier sort: a node was emptied while its sort ran: waited");
    }
  }
  [[clang::musttail]] return state.node_free(node);
}

// The check mode's second count, before the node's list reset (hooks.hpp NodeClearsEntry).
static void CheckAtReset(void* node) noexcept {
  if (state.mode.load(std::memory_order_acquire) != MODE_CHECK) return;
  const auto place = std::ranges::find(state.counted, node, &Counted::node);
  if (place == state.counted.end()) return;
  // The task may still run when nobody drew the list; the reset would wait for it next.
  if (At<uint8_t>(node, SOLDIER_LIST.flag) != 0) {
    place->node = nullptr;
    return;
  }
  const uint64_t soldiers = CountSoldiers(node);
  const bool differs = soldiers != place->soldiers;
  ++state.resets;
  if (differs) {
    ++state.differences;
  }
  if ((differs && state.differences <= CHECK_LINES) || std::has_single_bit(state.resets)) {
    state.loader->log("renodx_attila64: early soldier sort: %llu resets counted, %llu with soldiers added after the early "
                      "place (this one %llu, then %llu)",
                      state.resets, state.differences, place->soldiers, soldiers);
  }
  place->node = nullptr;
}

}  // namespace twattila::attila64_plugin::early_sort
