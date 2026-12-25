/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "battle_core.hpp"
#include "battle_step.hpp"
#include "loader_api.h"
#include "pack_rows.hpp"
#include "sites.h"

// Pack Only Drawn Soldiers (value key PackDrawnOnly) and Skip Mouse Picking Lists (value key PickingLists).
//
// A scene node keeps one list of soldier parts, sorted by view type, and each type's range in it. The first view of a
// frame packs the bones of the whole list, one animation texture after the other, although some types are drawn by
// nobody: the cutscene lights' without such a light, the mouse picking's, a sun map's that the add-on leaves out. What
// lies outside the packed window a view packs itself, right before it draws. So the window decides the work, never the
// picture. Here (hooks.hpp ViewDrawEntry and PackEntry, the drawing thread alone; without the pass draw row nobody names
// that thread and the game packs every list):
//   - each view that is drawn leaves its type in its node's set; one the add-on skips takes it out;
//   - the first pack starts at the view's own type and goes up over every type that is in the set or empty, up to the
//     first one nobody drew. The set then turns over: it holds what has been drawn since the last pack.
// [NV: dxvk-remix rtx_geometry_utils.cpp:289, bones go with the draw that needs them, nothing else is sent] a view packs
// what it draws. [OURS OP-351: the game has one sorted list and one window of it, so the drawn types become one run of
// that list.] It goes up only: a frame without sun maps finds last frame's in the set, below the picture.
//
// The picking lists: the scene notes for each pass kind which views want a model listed. Nobody ever writes the picking
// view's word, so it holds what the memory held before, and by chance every soldier is listed once more.
// SceneViewsEntry clears it in front of the game's own function, as that does for the kinds it knows. An empty picking
// list and a window's end both uncover a fault of the game's pack loop, so either needs the cure in PackEntry, and the
// cure asks for no more than they do: the pack's hook and the checked code (State::on).
namespace twattila::attila64_plugin::pack_window {

using battle_step::At;

// The scene node.
inline constexpr size_t NODE_CACHE = 0xe18;         // the pack's `self`
inline constexpr size_t NODE_LIST = 0x140;          // the pack's list (pack_rows.hpp LIST_COUNT, LIST_PARTS)
inline constexpr size_t NODE_RANGE_FIRST = 0x150;   // per view type
inline constexpr size_t NODE_RANGE_END = 0x1ac;
inline constexpr size_t NODE_PACKED = 0xd70;        // a byte: the frame's first pack has run
inline constexpr size_t NODE_WINDOW_FIRST = 0xe0c;  // the packed window's first part
inline constexpr size_t NODE_WINDOW_END = 0xe10;    // and its end, the first pack's cursor
inline constexpr uint32_t VIEW_TYPES = 23;
// Where the game's pack returns to from a view's own pack of what lies outside the window (the frame's first pack:
// pack_rows::PREPARE_RETURN).
inline constexpr uintptr_t VIEW_PACK_RETURN = 0x33f6d11;

// The view type of a view's pass kind, as the scene node's code picks it (0x33f6a1a .. 0x33f6abd and its two tables at
// 0x3c52870 and 0x3c52778). Kind 0's comes from two more virtuals of the view.
inline constexpr size_t VIEW_KIND_SLOT = 0x80 / sizeof(void*);  // the view's pass kind, a virtual
inline constexpr size_t VIEW_INDEX_SLOT = 0xb0 / sizeof(void*);
inline constexpr size_t VIEW_FIRST_INDEX_SLOT = 0xb8 / sizeof(void*);
inline constexpr uint8_t VIEW_TYPE_OTHER = 8;
inline constexpr std::array<uint8_t, 0x63> VIEW_TYPE_OF_KIND = [] {
  std::array<uint8_t, 0x63> types = {};
  types.fill(VIEW_TYPE_OTHER);
  constexpr std::array<std::array<uint8_t, 2>, 21> OWN = {{
      {0x0d, 0x11}, {0x0e, 0x11}, {0x10, 0x0f}, {0x1a, 0x09}, {0x1e, 0x0d}, {0x20, 0x0e}, {0x21, 0x0b},
      {0x3d, 0x05}, {0x3e, 0x05}, {0x44, 0x05}, {0x45, 0x0a}, {0x49, 0x00}, {0x50, 0x10}, {0x53, 0x10},
      {0x55, 0x07}, {0x56, 0x06}, {0x59, 0x12}, {0x5e, 0x0c}, {0x5f, 0x13}, {0x60, 0x14}, {0x61, 0x15},
  }};
  for (const auto& [kind, type] : OWN) {
    types[kind] = type;
  }
  types[0x62] = 0x16;
  return types;
}();
// The pass kinds in which the scene node draws its soldiers (its switch at 0x33f6120).
inline constexpr std::array<uint32_t, 9> SOLDIER_KINDS = {0x00, 0x05, 0x0d, 0x0e, 0x15, 0x1e, 0x45, 0x49, 0x5f};

// The picking lists' site, outside SITES like the early soldier sort's two (early_sort.hpp): a step of its own in main.cpp.
inline constexpr uint32_t SCENE_VIEWS = 0x30b2930;
inline constexpr size_t SCENE_PICKING_MASK = 0x13a8;  // the word of pass kind 0x5f: 0x7c8 + 0x20 a kind (0x30b2ae4)
inline constexpr Site SCENE_VIEWS_SITE = {
    .address = SCENE_VIEWS,
    .length = 5,
    .row = ROW_BONE_FLUSH,
    .kind = SITE_HOOK,
    .window = {
        0x5d, 0x41, 0x5e, 0x41, 0x5f, 0x5d, 0xc3, 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48, 0x83, 0xec, 0x28, 0x49, 0x89,
        0xfe, 0x49, 0x8b, 0x86, 0x78,
    },
};
// The whole function behind the hook.
inline constexpr std::array<battle_step::CodeRange, 1> SCENE_VIEWS_CODE = {{
    {.address = SCENE_VIEWS + 5, .length = 0x26a, .hash = 0x216cc3553f3d1d67},
}};
static_assert(std::ranges::none_of(SITES, [](const Site& site) {
  return site.address < SCENE_VIEWS_CODE[0].address + SCENE_VIEWS_CODE[0].length
         && site.address + site.length > SCENE_VIEWS - SITE_MARGIN;
}), "no site of SITES within the site's window or inside the hashed code");
using SceneViewsFn = void(ATTILA64_GAME_CALL*)(uint8_t* scene);

// What a scene node's views left behind.
struct Node {
  const uint8_t* node = nullptr;
  uint32_t drawn = 0;        // a bit per view type drawn since the node's last first pack
  uint32_t view_type = 0;    // of the view that is being drawn
  uint32_t end = 0;          // the window's, while `cut`
  uint32_t first_calls = 0;  // the game's pack calls under the view that is being drawn: the frame's first pack
  uint32_t view_calls = 0;   // and the view's own
  bool armed = false;        // the view that is being drawn makes the first pack
  bool cut = false;          // the first pack ends at `end`
  bool turned = false;       // a first pack has turned `drawn` over: it holds a whole frame
};
inline constexpr uint32_t BIG_LIST = 20000;  // parts: the log's "big frame"

// The drawing thread's, but for `on` and `start_pending`.
struct State {
  // The pack's hook is in and the game's code is the code that was read, checked at the game's start. Without it every
  // call is the game's, the picking lists' too: an emptied picking list needs the last part's cure (hooks.hpp).
  std::atomic<bool> on = false;
  std::atomic<bool> start_pending = false;
  bool drawn_only = false;
  std::array<Node, 4> nodes = {};
  uint32_t oldest_node = 0;
  bool left_out_logged = false;
  bool refusal_logged = false;
  const LoaderApi* loader = nullptr;
  SceneViewsFn scene_views = nullptr;
};
static State state;

// The test key PackRowsViews: which views' lists are drawn and which are packed, one line per VIEWS_MS. A type with
// packed parts that nobody drew is work for nothing.
inline constexpr wchar_t INI_VIEWS[] = L"PackRowsViews";
inline constexpr uint64_t VIEWS_MS = 10000;
struct ViewRows {
  uint32_t drawn = 0;  // views of the type in which the scene node drew its soldiers
  uint32_t calls = 0;  // pack calls with a part of its range
  uint64_t parts = 0;  // of its range, packed
};
struct Views {
  bool on = false;
  uint64_t since = 0;  // GetTickCount64 at the last line
  uint32_t frames = 0;
  std::array<ViewRows, VIEW_TYPES> types = {};
};
static Views views;

[[nodiscard]] static bool OnDrawingThread() noexcept {
  return GetCurrentThreadId() == battle_core::state.drawing_tid.load(std::memory_order_relaxed);
}

// An enabled scene node and one of its views, in front of the game's draw (`drawn`) or as the add-on leaves it out.
static void NoteView(uint8_t* node, void* view, bool drawn) noexcept {
  if (!state.on.load(std::memory_order_acquire) || !OnDrawingThread()) return;
  using ViewFn = uint32_t(ATTILA64_GAME_CALL*)(void* view) noexcept;
  const uint32_t kind = battle_step::Slot<ViewFn>(view, VIEW_KIND_SLOT)(view);
  if (std::ranges::find(SOLDIER_KINDS, kind) == SOLDIER_KINDS.end()) return;
  uint32_t type = VIEW_TYPE_OF_KIND[kind];
  if (kind == 0) {
    type = battle_step::Slot<ViewFn>(view, VIEW_INDEX_SLOT)(view) + 1
           - battle_step::Slot<ViewFn>(view, VIEW_FIRST_INDEX_SLOT)(view);
  }
  const uint32_t type_bit = ((type < VIEW_TYPES) ? 1u << type : 0);
  auto known = std::ranges::find(state.nodes, node, &Node::node);
  if (!drawn) {
    if (known != state.nodes.end()) {
      known->drawn &= ~type_bit;
    }
    return;
  }
  if (known == state.nodes.end()) {
    known = state.nodes.begin() + state.oldest_node;
    state.oldest_node = (state.oldest_node + 1) % state.nodes.size();
    *known = {.node = node};
  }
  known->drawn |= type_bit;
  known->view_type = type;
  known->first_calls = 0;
  known->view_calls = 0;
  known->armed = At<uint8_t>(node, NODE_PACKED) == 0;
  if (views.on && type < VIEW_TYPES) {
    ++views.types[type].drawn;
  }
}

// The views' line when it is due, at a frame's first pack, before that is counted. `drawn`: the types drawn since the
// last first pack. The poses are the new frame's, under those types: how many different ones, and how many of the
// texture's rows they would fill with one place each.
static void LogViews(uint8_t* node, uint32_t drawn) noexcept {
  const uint64_t now = GetTickCount64();
  if (views.since == 0) {
    views.since = now;
  }
  if (now - views.since < VIEWS_MS) {
    ++views.frames;
    return;
  }
  const uint32_t* const range_first = &At<uint32_t>(node, NODE_RANGE_FIRST);
  const uint32_t* const range_end = &At<uint32_t>(node, NODE_RANGE_END);
  std::array<char, 1600> words = {};
  size_t length = 0;
  const auto say = [&](const char* format, auto... values) {
    if (length < words.size()) {
      length += static_cast<size_t>(std::snprintf(words.data() + length, words.size() - length, format, values...));
    }
  };
  for (uint32_t type = 0; type < VIEW_TYPES; ++type) {
    const ViewRows& rows = views.types[type];
    if (rows.drawn == 0 && rows.calls == 0 && range_first[type] == range_end[type]) continue;
    say(" | %u: %u, %u-%u, %u, %llu", type, rows.drawn, range_first[type], range_end[type], rows.calls,
        static_cast<unsigned long long>(rows.parts));
  }
  const uint8_t* const cache = node + NODE_CACHE;
  uint8_t* const* const list = *reinterpret_cast<uint8_t* const* const*>(node + NODE_LIST + pack_rows::LIST_PARTS);
  struct Pose {
    uint8_t* pose = nullptr;
    size_t place = 0;  // its first part's in the list
  };
  std::vector<Pose> poses;
  std::vector<void*> records;
  for (const auto& [name, types] : {std::pair{"type 8", drawn & (1u << VIEW_TYPE_OTHER)}, std::pair{"all drawn types", drawn}}) {
    poses.clear();
    records.clear();
    for (uint32_t type = 0; type < VIEW_TYPES; ++type) {
      if ((types & (1u << type)) == 0) continue;
      for (uint32_t part = range_first[type]; part < range_end[type]; ++part) {
        poses.push_back({.pose = At<uint8_t*>(list[part], pack_rows::PART_ANIMATION), .place = poses.size()});
        records.push_back(At<void*>(list[part], pack_rows::PART_RECORD_WORD));
      }
    }
    const size_t parts = poses.size();
    std::ranges::sort(poses, [](const Pose& left, const Pose& right) {
      return ((left.pose != right.pose) ? left.pose < right.pose : left.place < right.place);
    });
    const auto same_poses = std::ranges::unique(poses, {}, &Pose::pose);
    poses.erase(same_poses.begin(), same_poses.end());
    std::ranges::sort(poses, {}, &Pose::place);
    std::ranges::sort(records);
    const auto same_records = std::ranges::unique(records);
    records.erase(same_records.begin(), same_records.end());
    // The game's own placing: the next free bones of the row, or the next row.
    const uint32_t row_bones = *reinterpret_cast<const uint32_t*>(cache + pack_rows::CACHE_ROW_BONES);
    uint32_t rows = 0;
    uint32_t room = 0;
    for (const Pose& entry : poses) {
      const uint32_t need = pack_rows::BonesNeeded(entry.pose);
      if (need > room) {
        ++rows;
        room = row_bones;
      }
      room -= std::min(need, room);
    }
    say(" || this frame, last frame's types, %s: %zu parts, %zu poses, %u rows, %zu records", name, parts, poses.size(), rows,
        records.size());
  }
  state.loader->log("renodx_attila64: pack rows: views in %llu ms, %u frames (type: drawn, rows now, pack calls, parts)%s",
                    static_cast<unsigned long long>(now - views.since), views.frames, words.data());
  views = {.on = true, .since = now, .frames = 1};
}

// SCENE_VIEWS' replacement: the game's function by a tail call, behind the word it does not know. In this order: should
// a scene ever list the picking view, the game's own write stands. Never written anywhere else, since other threads list
// models by it while a frame runs. Not noexcept, as hooks.hpp's entries are not (a guaranteed tail call).
static ATTILA64_GAME_CALL void SceneViewsEntry(uint8_t* scene) {
  if (state.on.load(std::memory_order_acquire)) {
    At<uint64_t>(scene, SCENE_PICKING_MASK) = 0;
  }
  [[clang::musttail]] return state.scene_views(scene);
}

}  // namespace twattila::attila64_plugin::pack_window
