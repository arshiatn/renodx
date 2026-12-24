/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The drawn lists, the flagged pack, the refused texture and the picking lists (pack_window.hpp behind hooks.hpp's
// PackEntry and ViewDrawEntry, as shipped) on the game's own code: its first pack, its view draw, its pack and the
// scene's view function run from the game's file; its heap, the upload's texture calls and the draw behind the view are
// stand-ins. A texture holds a pose's number in each of its bones, and every drawn part must read its own.
// One part object stands in several lists, as in the game: the torch, the picture and the picking list the same parts,
// the sun maps a share of them, and the torch and each sun map some that no other list has.
// pack_window_test.exe <the game's Linux executable> [flagged | bench | dll <the plugin DLL> <variant | mixes> |
// dll-mix <the plugin DLL> <install> <key> <key>]; exit code = failures, 77 without the game's file.

#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../hooks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;
using pack_window::NODE_CACHE;
using pack_window::NODE_LIST;
using pack_window::NODE_PACKED;
using pack_window::NODE_RANGE_END;
using pack_window::NODE_RANGE_FIRST;
using pack_window::NODE_WINDOW_FIRST;

constexpr uintptr_t GAME_PACK = 0x3416d50;
constexpr uintptr_t GAME_PREPARE = 0x33f5500;
constexpr uintptr_t GAME_VIEW_DRAW = 0x33f69b0;
constexpr uintptr_t GAME_NODE_DRAW = 0x33f6120;  // the view draw hook's site
constexpr uintptr_t GAME_DRAW_PARTS = 0x34ee290;
constexpr uintptr_t GAME_MALLOC = 0x525f10;
constexpr uintptr_t GAME_FREE = 0x525fd0;
constexpr uintptr_t GAME_DEVICE_TEXTURE = 0x30a9c90;
constexpr uintptr_t GAME_UPLOAD_BODY = 0x34175e0;
constexpr uintptr_t UPLOAD_SWITCH = 0x526e102;
constexpr uintptr_t TASKS_SWITCH = 0x526e1d2;
constexpr uintptr_t MODELS_SWITCH = 0x526bdda;  // 0: the node's draw ends in front of its lists
constexpr size_t NODE_BYTES = 0xf00;
constexpr size_t PART_BYTES = 0x10c;
constexpr size_t POSE_BYTES = 0x48;
constexpr uint32_t ROW_BONES = 256;
constexpr uint32_t POSE_BONES = 64;
constexpr uint32_t NONE = 0xffffffff;
constexpr uint32_t GARBAGE = 0xfffffffe;  // what a texture holds behind a map with discard
constexpr uint32_t CLEARED = 0;
constexpr uint32_t PARTS_BEHIND = 2;  // behind each list's end, in no range of it

using PrepareFn = void(ATTILA64_GAME_CALL*)(void* node, void* context, bool flag) noexcept;
using ViewDrawBodyFn = void(ATTILA64_GAME_CALL*)(void* node, void* context, void* view, bool flag) noexcept;

DWORD main_thread = 0;

// The views, by what they draw.
enum ViewName : uint32_t { MAP_1, MAP_2, MAP_3, MAP_4, PICTURE, TORCH, PICKING, BAKE, NO_ROWS_VIEW, VIEW_NAMES };
struct FakeView {
  void* const* table = nullptr;
  uint32_t kind = 0;
  uint32_t index = 0;
  uint32_t first_index = 0;
  uint32_t type = 0;  // written by hand
};
ATTILA64_GAME_CALL uint32_t ViewKind(const FakeView* view) noexcept { return view->kind; }
ATTILA64_GAME_CALL uint32_t ViewIndex(const FakeView* view) noexcept { return view->index; }
ATTILA64_GAME_CALL uint32_t ViewFirstIndex(const FakeView* view) noexcept { return view->first_index; }
std::array<void*, 32> view_table = {};
std::array<FakeView, VIEW_NAMES> fake_views = {{
    {.table = view_table.data(), .kind = 0, .index = 7, .first_index = 7, .type = 1},
    {.table = view_table.data(), .kind = 0, .index = 8, .first_index = 7, .type = 2},
    {.table = view_table.data(), .kind = 0, .index = 9, .first_index = 7, .type = 3},
    {.table = view_table.data(), .kind = 0, .index = 10, .first_index = 7, .type = 4},
    {.table = view_table.data(), .kind = 0x15, .type = 8},
    {.table = view_table.data(), .kind = 0x49, .type = 0},
    {.table = view_table.data(), .kind = 0x5f, .type = 19},
    {.table = view_table.data(), .kind = 0x05, .type = 8},
    {.table = view_table.data(), .kind = 0x0d, .type = 17},
}};

// An animation texture and the driver's object behind it.
struct Page {
  void* const* table = nullptr;
  uint32_t rows = 0;  // at 8, as TextureRows reads it
  struct Device {
    void* const* table = nullptr;
    Page* page = nullptr;
  } device;
  std::vector<uint32_t> bones;
};
static_assert(offsetof(Page, rows) == 8);
std::array<void*, 32> texture_table = {};
std::array<void*, 16> device_table = {};

// A sun map's list: the first `per_pose` parts of the picture's first `poses`, then parts of its own.
struct SunMap {
  uint32_t poses = 0;
  uint32_t per_pose = 0;
  uint32_t own_parts = 0;
  uint32_t own_poses = 0;
};
struct ListShape {
  uint32_t parts = 0;      // the picture's
  uint32_t poses = 0;
  uint32_t again = 0;      // poses with their last part at the list's end: they take a second place
  uint32_t torch_own = 0;  // the picture's last poses that the torch lists parts of its own for
  std::array<SunMap, 4> maps = {};
  bool picking = true;
  uint32_t textures = 10;
  uint32_t rows = 512;
};
// The lists of a recorded battle (parts by type) with the textures each type needs (2,048 poses of 64 bones fill one).
constexpr ListShape HEAVIEST = {
    .parts = 187579, .poses = 27443, .again = 6144, .torch_own = 1000,
    .maps = {{{}, {900, 5, 634, 124}, {25000, 4, 18072, 1010}, {5000, 6, 44804, 939}}},
};
constexpr ListShape MIDDLE = {
    .parts = 178379, .poses = 15565, .again = 410, .torch_own = 500,
    .maps = {{{1, 11, 0, 0}, {700, 6, 254, 119}, {13000, 8, 12629, 517}, {1500, 11, 56166, 548}}},
};
// The first minute's parts; its poses were not recorded.
constexpr ListShape FIRST_MINUTE = {
    .parts = 138129, .poses = 8000, .again = 200, .torch_own = 300,
    .maps = {{{}, {1200, 7, 223, 50}, {5000, 10, 13656, 500}, {3000, 15, 48159, 700}}},
};
constexpr ListShape ONE_TEXTURE = {
    .parts = 165000, .poses = 1400, .again = 43, .torch_own = 20,
    .maps = {{{}, {200, 20, 100, 10}, {1200, 60, 8000, 50}, {600, 100, 10000, 50}}},
};
constexpr ListShape SMALL = {
    .parts = 3000, .poses = 900, .again = 60, .torch_own = 40,
    .maps = {{{20, 2, 5, 3}, {100, 2, 30, 10}, {500, 3, 200, 40}, {200, 3, 150, 30}}},
    .rows = 32,
};

struct Scene {
  std::vector<uint8_t> node = std::vector<uint8_t>(NODE_BYTES);
  std::vector<uint8_t> parts;
  std::vector<uint8_t> poses;
  std::vector<uint8_t*> list;
  std::vector<std::unique_ptr<Page>> pages;
  std::vector<Page*> page_list;
  uint64_t model_word = 0;
  void* model_words = &model_word;

  [[nodiscard]] uint32_t First(uint32_t type) { return At<uint32_t>(node.data(), NODE_RANGE_FIRST + (4 * type)); }
  [[nodiscard]] uint32_t End(uint32_t type) { return At<uint32_t>(node.data(), NODE_RANGE_END + (4 * type)); }
  // The node, its cache and every pose and part as before the first frame.
  void Reset() {
    for (size_t at = 0; at < poses.size(); at += POSE_BYTES) {
      At<uint32_t>(&poses[at], pack_rows::ANIMATION_GENERATION) = 0;
      At<uint32_t>(&poses[at], pack_rows::ANIMATION_TEXTURE) = NONE;
      At<uint32_t>(&poses[at], pack_rows::ANIMATION_PLACE) = NONE;
    }
    for (size_t at = 0; at < parts.size(); at += PART_BYTES) {
      At<uint32_t>(&parts[at], pack_rows::PART_TEXTURE) = NONE;
    }
    for (const auto& page : pages) std::ranges::fill(page->bones, GARBAGE);
    uint8_t* const cache = node.data() + NODE_CACHE;
    At<uint64_t>(node.data(), NODE_WINDOW_FIRST) = 0;
    At<uint32_t>(cache, pack_rows::CACHE_RECORDS + 4) = 0;
    At<uint32_t>(cache, pack_rows::CACHE_GENERATION) = 1;
    At<uint32_t>(cache, pack_rows::CACHE_GENERATION + 4) = 0;
  }
};

// `types`: the parts' numbers per view type, in the list's order. `pose_of`: each part's.
std::unique_ptr<Scene> MakeScene(const std::vector<uint32_t>& pose_of, uint32_t pose_count,
                                 const std::array<std::vector<uint32_t>, pack_window::VIEW_TYPES>& types, uint32_t textures,
                                 uint32_t rows) {
  auto scene = std::make_unique<Scene>();
  scene->poses.resize(size_t{pose_count} * POSE_BYTES);
  for (uint32_t pose = 0; pose < pose_count; ++pose) {
    At<uint32_t>(&scene->poses[pose * POSE_BYTES], pack_rows::ANIMATION_BONES) = POSE_BONES;
  }
  scene->parts.resize(pose_of.size() * PART_BYTES);
  for (size_t part = 0; part < pose_of.size(); ++part) {
    uint8_t* const bytes = &scene->parts[part * PART_BYTES];
    At<uint8_t*>(bytes, pack_rows::PART_ANIMATION) = &scene->poses[size_t{pose_of[part]} * POSE_BYTES];
    At<uint64_t>(bytes, pack_rows::PART_RECORD_WORD) = 1 + (part % 7);
  }
  uint8_t* const node = scene->node.data();
  for (uint32_t type = 0; type < pack_window::VIEW_TYPES; ++type) {
    At<uint32_t>(node, NODE_RANGE_FIRST + (4 * type)) = static_cast<uint32_t>(scene->list.size());
    for (const uint32_t part : types[type]) scene->list.push_back(&scene->parts[part * PART_BYTES]);
    At<uint32_t>(node, NODE_RANGE_END + (4 * type)) = static_cast<uint32_t>(scene->list.size());
  }
  const auto listed = static_cast<uint32_t>(scene->list.size());
  for (uint32_t behind = 0; behind < PARTS_BEHIND; ++behind) {
    scene->list.push_back(&scene->parts[(pose_of.size() - 1 - behind) * PART_BYTES]);
  }
  for (uint32_t index = 0; index < textures; ++index) {
    auto page = std::make_unique<Page>();
    page->table = texture_table.data();
    page->rows = rows;
    page->device = {.table = device_table.data(), .page = page.get()};
    page->bones.resize(size_t{rows} * ROW_BONES);
    scene->page_list.push_back(page.get());
    scene->pages.push_back(std::move(page));
  }
  At<uint8_t>(node, NODE_ENABLED_OFFSET) = 1;
  At<uint32_t>(node, 0x11c) = 1;  // models in the node
  At<uint32_t>(node, NODE_LIST) = At<uint32_t>(node, NODE_LIST + pack_rows::LIST_COUNT) = listed;
  At<uint8_t**>(node, NODE_LIST + pack_rows::LIST_PARTS) = scene->list.data();
  // The model lists' own words, which the node's draw and its view draw load and hand on.
  At<void*>(node, 0xd80) = At<void*>(node, 0xd90) = &scene->model_words;
  uint8_t* const cache = node + NODE_CACHE;
  At<uint32_t>(cache, 0) = At<uint32_t>(cache, pack_rows::CACHE_TEXTURE_COUNT) = textures;
  At<Page**>(cache, 8) = scene->page_list.data();
  At<uint32_t>(cache, pack_rows::CACHE_ROW_BONES) = ROW_BONES;
  At<uint32_t>(cache, pack_rows::CACHE_ROW_PLACES) = 3 * ROW_BONES;
  scene->Reset();
  return scene;
}
std::unique_ptr<Scene> MakeScene(const ListShape& shape) {
  std::vector<uint32_t> pose_of;
  std::array<std::vector<uint32_t>, pack_window::VIEW_TYPES> types;
  uint32_t poses = shape.poses;
  std::vector<uint32_t> first_part;
  for (uint32_t pose = 0; pose <= shape.poses; ++pose) {
    first_part.push_back(static_cast<uint32_t>(uint64_t{shape.parts} * pose / shape.poses));
    pose_of.resize(first_part.back(), pose - 1);
  }
  const auto add_own = [&](std::vector<uint32_t>* type, uint32_t parts, uint32_t own_poses) {
    for (uint32_t index = 0; index < parts; ++index) {
      type->push_back(static_cast<uint32_t>(pose_of.size()));
      pose_of.push_back(poses + static_cast<uint32_t>(uint64_t{own_poses} * index / parts));
    }
    poses += own_poses;
  };
  std::vector<uint32_t> second_places;
  for (uint32_t pose = 0; pose < shape.poses; ++pose) {
    for (uint32_t part = first_part[pose]; part < first_part[pose + 1]; ++part) {
      if (pose < shape.poses - shape.torch_own) types[0].push_back(part);
      ((pose < shape.again && part + 1 == first_part[pose + 1]) ? second_places : types[8]).push_back(part);
    }
  }
  types[8].insert(types[8].end(), second_places.begin(), second_places.end());
  if (shape.picking) types[19] = types[8];
  add_own(&types[0], shape.parts - first_part[shape.poses - shape.torch_own], shape.torch_own);
  for (uint32_t map = 0; map < shape.maps.size(); ++map) {
    std::vector<uint32_t>& type = types[1 + map];
    for (uint32_t pose = 0; pose < shape.maps[map].poses; ++pose) {
      for (uint32_t part = 0; part < shape.maps[map].per_pose; ++part) type.push_back(first_part[pose] + part);
    }
    add_own(&type, shape.maps[map].own_parts, shape.maps[map].own_poses);
  }
  return MakeScene(pose_of, poses, types, shape.textures, shape.rows);
}

struct ViewCall {
  ViewName name = PICTURE;
  bool skipped = false;  // the add-on leaves it out
  uint32_t scene = 0;
};
using Pass = std::vector<ViewCall>;  // what the game draws behind one update of its nodes
struct Range {
  uint32_t view = 0;
  uint32_t first = 0;
  uint32_t end = 0;
  [[nodiscard]] bool operator==(const Range&) const = default;
};
struct FirstPack {
  const uint8_t* node = nullptr;
  uint32_t window_first = 0;
  uint32_t cursor = 0;
  uint32_t end = 0;
  bool one_end = true;  // every call of it was handed the same end
};
struct Seen {
  std::vector<Range> draws;  // a view's calls that go on where the one before ended are one
  std::vector<FirstPack> packs;
  uint32_t draw_calls = 0;
  uint32_t fills = 0;
  uint32_t pack_calls = 0;
  uint32_t before_packs = 0;
  uint64_t wrong = 0;  // drawn parts that read another pose's bones
  uint64_t crowded = 0;  // drawn in a flagged view: the pose is not alone in a cleared row
};
Seen seen;
uint32_t current_view = 0;
bool skip_now = false;
bool stand_in_works = true;  // false for the bench: neither bones nor draws
const std::vector<std::unique_ptr<Scene>>* playing = nullptr;
uint32_t refuse_at = NONE;  // the fill whose map is refused
void* game_pack = nullptr;

ATTILA64_GAME_CALL void* GameMalloc(uint64_t size, uint32_t /*heap*/) noexcept { return std::malloc(size); }
ATTILA64_GAME_CALL void GameFree(void* freed) noexcept { std::free(freed); }
ATTILA64_GAME_CALL uint32_t TextureRows(const Page* page) noexcept { return page->rows; }
ATTILA64_GAME_CALL void* DeviceTexture(Page* page) noexcept { return &page->device; }
const Page* mapped = nullptr;
ATTILA64_GAME_CALL bool Map(Page::Device* device, void* /*context*/, uint32_t, uint32_t, void** data, uint32_t* pitch) noexcept {
  if (seen.fills++ == refuse_at) return false;
  mapped = device->page;
  if (stand_in_works) std::ranges::fill(device->page->bones, GARBAGE);
  *data = device->page->bones.data();
  *pitch = ROW_BONES * sizeof(uint32_t);
  return true;
}
ATTILA64_GAME_CALL void Unmap(void* /*device*/, void* /*context*/, uint32_t) noexcept {}
ATTILA64_GAME_CALL void UploadBody(uint8_t* closure, void* /*range*/) noexcept {
  if (!stand_in_works) return;
  const bool flag = At<uint8_t>(closure, 0) != 0;
  uint8_t* const cache = At<uint8_t*>(closure, 8);
  auto* const bones = At<uint32_t*>(closure, 0x10);
  const std::span records(At<const pack_rows::Record*>(cache, pack_rows::CACHE_RECORDS + 8),
                          At<uint32_t>(cache, pack_rows::CACHE_RECORDS + 4));
  uint32_t row = NONE;
  for (const pack_rows::Record& record : records) {
    // Nothing is written past the texture's end; the part is counted as wrong when it is drawn.
    if ((size_t{record.row} * ROW_BONES) + record.used + POSE_BONES > mapped->bones.size()) continue;
    uint32_t* const row_bones = bones + (size_t{record.row} * ROW_BONES);
    if (flag && record.row != row) std::fill_n(row_bones, ROW_BONES, CLEARED);
    row = record.row;
    // A pose's number: its low address, never one of the constants above.
    std::fill_n(row_bones + record.used, POSE_BONES, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(record.animation)));
  }
}
ATTILA64_GAME_CALL void DrawParts(uint8_t* node, void* /*state*/, const FakeView* view, bool, void* list, uint32_t first,
                                  uint32_t end) noexcept {
  ++seen.draw_calls;
  if (!stand_in_works || first == end) return;
  if (!seen.draws.empty() && seen.draws.back().view == current_view && seen.draws.back().end == first) {
    seen.draws.back().end = end;
  } else {
    seen.draws.push_back({.view = current_view, .first = first, .end = end});
  }
  Page* const* const pages = At<Page**>(node + NODE_CACHE, 8);
  for (uint32_t index = first; index < end; ++index) {
    const uint8_t* const part = At<uint8_t**>(list, pack_rows::LIST_PARTS)[index];
    const auto texture = *reinterpret_cast<const uint32_t*>(part + pack_rows::PART_TEXTURE);
    const auto place = static_cast<uint32_t>(*reinterpret_cast<const float*>(part + pack_rows::PART_PLACE));
    const auto pose = static_cast<uint32_t>(*reinterpret_cast<const uintptr_t*>(part + pack_rows::PART_ANIMATION));
    if (texture >= At<uint32_t>(node + NODE_CACHE, pack_rows::CACHE_TEXTURE_COUNT)) {
      ++seen.wrong;
      continue;
    }
    if ((place / 3) + POSE_BONES > pages[texture]->bones.size()) {
      ++seen.wrong;
      continue;
    }
    const uint32_t* const row = &pages[texture]->bones[size_t{place / (3 * ROW_BONES)} * ROW_BONES];
    const uint32_t used = place % (3 * ROW_BONES) / 3;
    seen.wrong += ((row[used] == pose && row[used + POSE_BONES - 1] == pose) ? 0 : 1);
    if (view->kind == fake_views[BAKE].kind) {
      seen.crowded += ((used == 0 && std::all_of(row + POSE_BONES, row + ROW_BONES, [](uint32_t bone) { return bone == CLEARED; }))
                           ? 0 : 1);
    }
  }
}
// In front of the game's own pack: what the hook hands on.
ATTILA64_GAME_CALL bool GamePack(uint8_t* self, void* context, bool flag, void* list, uint32_t texture, uint32_t* cursor,
                                 uint32_t end, uint32_t* written) noexcept {
  ++seen.pack_calls;
  if (uint8_t* const node = self - NODE_CACHE; At<uint8_t>(node, NODE_PACKED) == 0) {
    if (seen.packs.empty() || seen.packs.back().node != node) {
      seen.packs.push_back({.node = node, .window_first = At<uint32_t>(node, NODE_WINDOW_FIRST), .cursor = *cursor, .end = end});
    }
    seen.packs.back().one_end = seen.packs.back().one_end && seen.packs.back().end == end;
  }
  return reinterpret_cast<PackFn>(game_pack)(self, context, flag, list, texture, cursor, end, written);
}
ATTILA64_GAME_CALL void GameNodeDraw(void* node, void* context, void* view) noexcept {
  const bool flag = static_cast<const FakeView*>(view)->kind == fake_views[BAKE].kind;
  reinterpret_cast<ViewDrawBodyFn>(GAME_VIEW_DRAW)(node, context, view, flag);
}
void BeforePack() noexcept { ++seen.before_packs; }
PassAction PassBegin(uint32_t /*pass_kind*/, PassMeasure* /*measure*/) noexcept {
  if (skip_now) return PASS_SKIP;
  return ((current_view % 2 == 0) ? PASS_DRAW : PASS_DRAW_MEASURED);
}
void PassEnd(uint32_t /*pass_kind*/, const PassMeasure& /*measure*/) noexcept {}
constexpr Callbacks CALLBACKS = {.before_pack = &BeforePack, .pass_begin = &PassBegin, .pass_end = &PassEnd};

enum SoldierPack { PACK_OFF, PACK_ON, PACK_CHECK };
struct Mode {
  bool game = false;  // the game's own run: every hook hands on what it got
  bool drawn_only = true;
  SoldierPack soldier_pack = PACK_OFF;
};
using Scenes = std::vector<std::unique_ptr<Scene>>;
volatile ViewDrawFn draw_view = reinterpret_cast<ViewDrawFn>(&ViewDrawEntry);
bool with_dll = false;

void Begin(const Scenes& scenes, const Mode& mode) {
  playing = &scenes;
  for (const auto& scene : scenes) scene->Reset();
  if (with_dll) return;
  battle_core::state.drawing_tid = main_thread;
  pack_window::state.nodes = {};
  pack_window::state.oldest_node = 0;
  pack_window::state.on.store(!mode.game);
  pack_window::state.drawn_only = mode.drawn_only;
  pack_rows::state.key = {};
  pack_rows::state.check = (mode.soldier_pack == PACK_CHECK);
  pack_rows::state.main_tid.store((mode.game || mode.soldier_pack == PACK_OFF) ? 0 : main_thread);
}
void DrawViews(const Pass& pass) {
  // Both ways through the view draw's hook.
  const bool skips = std::ranges::any_of(pass, &ViewCall::skipped);
  if (!with_dll) block.hooks_wanted.store(RowBit(ROW_BONE_FLUSH) | (skips ? RowBit(ROW_PASS_DRAW) : 0));
  for (current_view = 0; current_view < pass.size(); ++current_view) {
    const ViewCall& call = pass[current_view];
    skip_now = call.skipped;
    uint8_t* const node = (*playing)[call.scene]->node.data();
    draw_view(node, nullptr, &fake_views[call.name]);
    if (with_dll) GameNodeDraw(node, nullptr, &fake_views[call.name]);
  }
}
Seen Play(const Pass& pass) {
  seen = {};
  for (const auto& scene : *playing) At<uint8_t>(scene->node.data(), NODE_PACKED) = 0;
  DrawViews(pass);
  return std::exchange(seen, {});
}
// Each drawn view draws its own range, each part once and in order, with its own bones.
bool Right(const Pass& pass, const Seen& run) {
  std::vector<Range> wanted;
  for (uint32_t view = 0; view < pass.size(); ++view) {
    Scene& scene = *(*playing)[pass[view].scene];
    const uint32_t type = fake_views[pass[view].name].type;
    if (pass[view].skipped || scene.First(type) == scene.End(type)) continue;
    wanted.push_back({.view = view, .first = scene.First(type), .end = scene.End(type)});
  }
  if (run.wrong == 0 && run.draws == wanted) return true;
  static int reports = 0;
  if (++reports <= 5) {
    std::printf("  wrong: %llu parts with other bones, %zu ranges drawn, %zu wanted\n", run.wrong, run.draws.size(), wanted.size());
  }
  return false;
}

// What the game draws, pass by pass.
Pass Shadows(uint32_t maps = 4) {
  Pass pass;
  for (uint32_t map = 0; map < maps; ++map) pass.push_back({.name = static_cast<ViewName>(MAP_1 + map)});
  pass.push_back({.name = PICTURE});
  return pass;
}
// Three of the four sun maps left out, in turn.
Pass Rays(uint32_t frame) {
  Pass pass = Shadows();
  for (uint32_t map = 0; map < 4; ++map) pass[map].skipped = map != frame % 4;
  return pass;
}
Pass Joined(Pass front, const Pass& back) {
  front.insert(front.end(), back.begin(), back.end());
  return front;
}
struct Window {  // view types, from the first one's first part to the last one's end
  uint32_t from = 0;
  uint32_t to = 0;
};
struct Step {
  Pass pass;
  Window window;
};
std::vector<Step> ShadowSteps(uint32_t count) {
  std::vector<Step> steps = {{Shadows(), {1, 1}}};
  while (steps.size() < count) steps.push_back({Shadows(), {1, 8}});
  return steps;
}
std::vector<Step> RaySteps(uint32_t count) {
  constexpr std::array<Window, 4> WINDOWS = {{{1, 1}, {2, 2}, {3, 3}, {4, 8}}};
  std::vector<Step> steps;
  while (steps.size() < count) {
    const auto frame = static_cast<uint32_t>(steps.size());
    steps.push_back({Rays(frame), WINDOWS[frame % 4]});
  }
  return steps;
}
// The sun maps in every second frame.
std::vector<Step> SecondFrameSteps(uint32_t count) {
  std::vector<Step> steps;
  while (steps.size() < count) {
    steps.push_back((steps.size() % 2 == 0) ? Step{Shadows(), {1, 1}} : Step{Shadows(0), {8, 8}});
  }
  return steps;
}
// Types that wake and stop.
std::vector<Step> WakingSteps() {
  const Pass torches(4, ViewCall{.name = TORCH});
  const Pass picking(1, ViewCall{.name = PICKING});
  return {
      {Shadows(), {1, 1}},
      {Shadows(), {1, 8}},
      {Joined(Shadows(), torches), {1, 8}},  // the torch wakes behind the others
      {Joined(Shadows(), torches), {1, 8}},
      {Joined(torches, Shadows()), {0, 8}},  // and is the frame's first view
      {Shadows(), {1, 8}},
      {Joined(Shadows(), picking), {1, 8}},  // a type right behind the window's end wakes
      {Joined(Shadows(), picking), {1, 19}},
      {Shadows(), {1, 19}},
      {Shadows(), {1, 8}},  // it has stopped
      {Shadows(3), {1, 8}},
      {Shadows(3), {1, 3}},  // the fourth map has stopped, so the picture stands behind a gap
      {Shadows(0), {8, 8}},  // the frame's second pass, with other views
      {Shadows(3), {1, 1}},
      {Shadows(3), {1, 3}},
      {{{.name = NO_ROWS_VIEW}, {.name = PICTURE}}, {17, 17}},
      {Shadows(3), {1, 1}},
  };
}
bool WindowRight(const Step& step, const Seen& run, uint32_t scene_index) {
  Scene& scene = *(*playing)[scene_index];
  const uint8_t* const node = scene.node.data();
  uint32_t first = scene.First(step.window.from);
  uint32_t end = scene.End(step.window.to);
  if (first == end) first = end = 0;
  const auto pack = std::ranges::find(run.packs, node, &FirstPack::node);
  if (pack != run.packs.end() && pack->window_first == first && pack->cursor == first && pack->end == end && pack->one_end) return true;
  static int reports = 0;
  if (++reports <= 8 && pack != run.packs.end()) {
    std::printf("  window: %u (cursor %u) to %u%s, wanted %u to %u\n", pack->window_first, pack->cursor, pack->end,
                (pack->one_end ? "" : " and other ends"), first, end);
  }
  return false;
}

// T1 bones and T2 parts, in rooms of every size, behind every way through the hook.
void TestDrawn() {
  uint32_t passes = 0;
  bool game_right = true;
  bool right = true;
  bool counted = true;
  uint64_t differences = 0;
  for (const uint32_t textures : {1u, 2u, 4u, 10u, 64u}) {
    for (const bool picking : {true, false}) {
      ListShape shape = SMALL;
      shape.textures = textures;
      shape.picking = picking;
      Scenes scenes;
      scenes.push_back(MakeScene(shape));
      for (const std::vector<Step>& steps : {ShadowSteps(4), RaySteps(9), SecondFrameSteps(5), WakingSteps()}) {
        Begin(scenes, {.game = true});
        for (const Step& step : steps) game_right = game_right && Right(step.pass, Play(step.pass));
        for (const SoldierPack soldier_pack : {PACK_OFF, PACK_ON, PACK_CHECK}) {
          for (const bool drawn_only : {false, true}) {
            log_lines.clear();
            Begin(scenes, {.drawn_only = drawn_only, .soldier_pack = soldier_pack});
            for (const Step& step : steps) {
              const Seen run = Play(step.pass);
              right = right && Right(step.pass, run);
              counted = counted && (soldier_pack != PACK_OFF || run.before_packs == run.pack_calls);
              ++passes;
            }
            differences += LoggedCount("differs");
          }
        }
      }
    }
  }
  // Made-up plays: any views in any order, some left out.
  std::mt19937 random(1224);
  for (uint32_t round = 0; round < 300; ++round) {
    ListShape shape = SMALL;
    shape.textures = std::array{1u, 2u, 4u, 10u, 64u}[random() % 5];
    shape.rows = std::array{4u, 9u, 32u}[random() % 3];
    shape.picking = random() % 2 == 0;
    for (SunMap& map : shape.maps) {
      if (random() % 4 == 0) map = {};
    }
    Scenes scenes;
    scenes.push_back(MakeScene(shape));
    Begin(scenes, {.drawn_only = random() % 8 != 0, .soldier_pack = static_cast<SoldierPack>(random() % 3)});
    for (uint32_t frame = 0; frame < 8; ++frame) {
      Pass pass;
      for (uint32_t view = random() % 9; view != 0; --view) {
        pass.push_back({.name = std::array{MAP_1, MAP_2, MAP_3, MAP_4, PICTURE, TORCH, PICKING, NO_ROWS_VIEW}[random() % 8],
                        .skipped = random() % 4 == 0});
      }
      right = right && Right(pass, Play(pass));
      ++passes;
    }
  }
  std::printf("  drawn: %u passes\n", passes);
  Expect(game_right, "drawn: the game's own run draws every range with its own bones");
  Expect(right, "drawn: every view draws its own range in order, each part with its own bones");
  Expect(counted, "drawn: the add-on's before_pack runs once in front of every pack");
  Expect(differences == 0, "drawn: the soldier pack's check sees no difference");
}

// T3: the window of every first pack, and the textures filled a frame.
void TestWindow() {
  struct Case {
    const char* name = nullptr;
    const ListShape* shape = nullptr;
    std::vector<Step> steps;
    double game_fills = 0;
    double fills = 0;
  };
  const std::array<Case, 6> cases = {{
      {"heaviest, the game's shadows", &HEAVIEST, ShadowSteps(8), 44, 34},
      {"heaviest, three of four maps left out", &HEAVIEST, RaySteps(8), 31, 21},
      {"heaviest, maps every second frame", &HEAVIEST, SecondFrameSteps(8), 35.5, 25.5},
      {"middle, the game's shadows", &MIDDLE, ShadowSteps(8), 24, 16},
      {"middle, three of four maps left out", &MIDDLE, RaySteps(8), 20, 10},
      {"small, the waking types", &SMALL, WakingSteps(), 0, 0},
  }};
  for (const Case& test : cases) {
    Scenes scenes;
    scenes.push_back(MakeScene(*test.shape));
    const auto play = [&](const Mode& mode, bool* windows) {
      Begin(scenes, mode);
      uint32_t fills = 0;
      bool right = true;
      for (size_t index = 0; index < test.steps.size(); ++index) {
        const Seen run = Play(test.steps[index].pass);
        right = right && Right(test.steps[index].pass, run);
        if (windows != nullptr) *windows = WindowRight(test.steps[index], run, 0) && *windows;
        fills += ((index + 4 >= test.steps.size()) ? run.fills : 0);
      }
      Expect(right, "window: every part with its own bones");
      return fills / 4.0;  // the mean of the last four frames
    };
    bool windows = true;
    const double game_fills = play({.game = true}, nullptr);
    const double all_fills = play({.drawn_only = false}, nullptr);
    const double fills = play({}, &windows);
    const double fills_beside = play({.soldier_pack = PACK_ON}, nullptr);
    std::printf("  window: %s: %.2f textures a frame, the game %.2f\n", test.name, fills, game_fills);
    Expect(windows, "window: start and end of every first pack are the table's");
    Expect(all_fills == game_fills, "window: with the key at 0 the game's fills");
    Expect(fills_beside == fills, "window: beside the soldier pack the same fills");
    if (test.fills != 0) {
      Expect(std::abs(game_fills - test.game_fills) <= 1 && std::abs(fills - test.fills) <= 1, "window: the textures filled a frame");
    }
  }
}

// T5: two nodes that draw different views, each with its own window; then more nodes than there are slots.
void TestNodes() {
  Scenes scenes;
  for (uint32_t index = 0; index < pack_window::state.nodes.size() + 2; ++index) scenes.push_back(MakeScene(SMALL));
  const Pass both = {{.name = MAP_1}, {.name = MAP_2}, {.name = MAP_3}, {.name = MAP_2, .scene = 1}, {.name = MAP_4},
                     {.name = PICTURE}, {.name = PICTURE, .scene = 1}};
  bool right = true;
  bool windows = true;
  Begin(scenes, {});
  for (uint32_t frame = 0; frame < 5; ++frame) {
    const Seen run = Play(both);
    right = right && Right(both, run);
    windows = WindowRight({both, ((frame == 0) ? Window{1, 1} : Window{1, 8})}, run, 0) && WindowRight({both, {2, 2}}, run, 1) && windows;
  }
  Expect(windows, "nodes: each node's window is its own");
  for (uint32_t frame = 0; frame < 4; ++frame) {
    Pass all;
    for (uint32_t scene = 0; scene < scenes.size(); ++scene) {
      for (ViewCall call : Rays(frame + scene)) {
        call.scene = scene;
        all.push_back(call);
      }
    }
    right = right && Right(all, Play(all));
  }
  Expect(right, "nodes: every part with its own bones, more nodes than slots too");
}

// A list of a few parts, each with a pose of its own, for the picture (type 8) and one for the second sun map in front.
std::unique_ptr<Scene> MakeOwnPoses(uint32_t parts, bool picking) {
  std::vector<uint32_t> pose_of(parts + 40 + PARTS_BEHIND);
  std::array<std::vector<uint32_t>, pack_window::VIEW_TYPES> types;
  for (uint32_t part = 0; part < pose_of.size(); ++part) {
    pose_of[part] = part;
    if (part < parts + 40) types[(part < parts) ? 8 : 2].push_back(part);
  }
  if (picking) types[19] = types[8];
  return MakeScene(pose_of, static_cast<uint32_t>(pose_of.size()), types, 10, 512);
}
// No thread has this number: as with the view draw's hook out, nobody has named the drawing thread.
constexpr DWORD NOBODY = ~DWORD{0};

// T6, in a process of its own: a pack that never ends is what it looks for. Lists of a few parts, each with a pose of its
// own, drawn by the flagged view, as the frame's first pack and behind another view's; the same lists drawn by the
// picture with a last pose wider than a row; then made-up plays with the flagged view among the others.
void TestFlagged() {
  for (const bool drawn_only : {true, false}) {
    for (const SoldierPack soldier_pack : {PACK_OFF, PACK_ON}) {
      for (const uint32_t parts : {1u, 20u, 6000u}) {
        for (const bool picking : {false, true}) {
          for (const bool first : {true, false}) {
            for (const bool thread_known : {true, false}) {
              for (const bool wide : {false, true}) {
                const bool whole_list = !drawn_only || !thread_known;
                // With the whole list in the first pack the flagged view has no pack of its own.
                if (!first && !wide && whole_list) continue;
                // Behind the wide pose the game's own row never ends. Of a list for several textures, picking's poses
                // then go past the last one's end: the game's result is the measure there, the hook adds nothing.
                const bool past_end = wide && whole_list && picking && parts > 512 * ROW_BONES / POSE_BONES;
                Scenes scenes;
                scenes.push_back(MakeOwnPoses(parts, picking));
                if (wide) {
                  At<uint32_t>(&scenes[0]->poses[(parts - 1) * POSE_BYTES], pack_rows::ANIMATION_BONES) = ROW_BONES + 1;
                }
                Pass pass = {{.name = (wide ? PICTURE : BAKE)}};
                // The sun map's list alone is in the window then.
                if (!first) pass.insert(pass.begin(), ViewCall{.name = MAP_2});
                Seen game;
                if (past_end) {
                  Begin(scenes, {.game = true});
                  game = Play(pass);
                }
                Begin(scenes, {.drawn_only = drawn_only, .soldier_pack = soldier_pack});
                if (!thread_known) {
                  battle_core::state.drawing_tid = NOBODY;
                }
                bool right = true;
                bool alone = true;
                for (uint32_t frame = 0; frame < 2; ++frame) {
                  if (!first) pack_window::state.nodes = {};  // a first frame again: nothing was drawn before
                  const Seen run = Play(pass);
                  right = right && (past_end ? game.wrong != 0 && run.wrong == game.wrong && run.draws == game.draws
                                             : Right(pass, run));
                  alone = alone && run.crowded == 0;
                }
                Expect(right, "flagged: the view's own range, each part once with its own bones, nothing from behind it");
                Expect(alone, "flagged: each pose alone in a cleared row");
              }
            }
          }
        }
      }
    }
  }
  std::mt19937 random(1225);
  bool right = true;
  for (uint32_t round = 0; round < 100; ++round) {
    ListShape shape = SMALL;
    shape.textures = std::array{1u, 2u, 10u}[random() % 3];
    shape.rows = std::array{4u, 32u}[random() % 2];
    shape.picking = random() % 2 == 0;
    Scenes scenes;
    scenes.push_back(MakeScene(shape));
    Begin(scenes, {.drawn_only = random() % 4 != 0, .soldier_pack = static_cast<SoldierPack>(random() % 3)});
    if (random() % 4 == 0) {
      battle_core::state.drawing_tid = NOBODY;
    }
    for (uint32_t frame = 0; frame < 6; ++frame) {
      Pass pass;
      for (uint32_t view = random() % 6; view != 0; --view) {
        pass.push_back({.name = std::array{MAP_2, MAP_3, PICTURE, TORCH, BAKE, BAKE}[random() % 6],
                        .skipped = random() % 4 == 0});
      }
      right = right && Right(pass, Play(pass));
    }
  }
  Expect(right, "flagged: among other views every part has its own bones");
}

// This test once more with other arguments, ended when it takes longer than any run that ends: by the processor's time,
// since a full PC makes every run long, and by the clock for one that only waits.
struct Child {
  bool started = false;
  bool ended = false;
  DWORD code = 1;
};
Child RunChild(const std::wstring& arguments, uint64_t limit_cpu_seconds) {
  constexpr DWORD LIMIT_MS = 300000;
  constexpr DWORD STEP_MS = 50;
  std::array<wchar_t, MAX_PATH> path = {};
  GetModuleFileNameW(nullptr, path.data(), MAX_PATH);
  std::wstring line = L"\"" + std::wstring(path.data()) + L"\" " + arguments;
  STARTUPINFOW startup = {.cb = sizeof(startup)};
  PROCESS_INFORMATION process = {};
  Child child;
  child.started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process) != 0;
  if (!child.started) return child;
  for (DWORD waited = 0; waited < LIMIT_MS && !child.ended; waited += STEP_MS) {
    child.ended = WaitForSingleObject(process.hProcess, STEP_MS) == WAIT_OBJECT_0;
    FILETIME created = {};
    FILETIME exited = {};
    FILETIME kernel = {};
    FILETIME user = {};
    GetProcessTimes(process.hProcess, &created, &exited, &kernel, &user);
    if (std::bit_cast<uint64_t>(kernel) + std::bit_cast<uint64_t>(user) > limit_cpu_seconds * 10'000'000) break;
  }
  if (!child.ended) {
    TerminateProcess(process.hProcess, 1);
    WaitForSingleObject(process.hProcess, INFINITE);
  }
  GetExitCodeProcess(process.hProcess, &child.code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return child;
}
void StartFlagged(const wchar_t* game_file) {
  const Child child = RunChild(L"\"" + std::wstring(game_file) + L"\" flagged", 30);
  Expect(child.started, "flagged: the child process starts");
  Expect(child.ended, "flagged: every flagged pack ends");
  if (child.ended && child.code != 0) {
    std::printf("  flagged: the child process's exit code %#lx\n", child.code);
  }
  Expect(!child.ended || child.code == 0, "flagged: the child process's checks");
}

// T7: a refused map in the frame's first pack and in a view's own.
void TestRefused() {
  Scenes scenes;
  scenes.push_back(MakeScene(SMALL));
  uint8_t* const node = scenes[0]->node.data();
  const Pass pass = Shadows();
  // Two frames, then one whose first pack is refused its `refused`th texture; the word pair behind it.
  const auto play = [&](const Mode& mode, uint32_t refused, uint64_t* window) {
    Begin(scenes, mode);
    Play(pass);
    Play(pass);
    seen = {};
    At<uint8_t>(node, NODE_PACKED) = 0;
    pack_window::NoteView(node, &fake_views[pass[0].name], true);
    refuse_at = refused;
    reinterpret_cast<PrepareFn>(GAME_PREPARE)(node, nullptr, false);
    refuse_at = NONE;
    Expect(seen.fills == refused + 1, "refused: the first pack ends at the refused texture");
    *window = At<uint64_t>(node, NODE_WINDOW_FIRST);
    DrawViews(pass);
    return std::exchange(seen, {});
  };
  uint64_t window = 0;
  bool empty = true;
  bool right = true;
  for (const uint32_t refused : {0u, 4u, 9u}) {
    for (const SoldierPack soldier_pack : {PACK_OFF, PACK_ON, PACK_CHECK}) {
      for (const bool drawn_only : {false, true}) {
        const Seen run = play({.drawn_only = drawn_only, .soldier_pack = soldier_pack}, refused, &window);
        empty = empty && window == 0;
        right = right && Right(pass, run);
      }
    }
  }
  Expect(empty, "refused: the window's two words are 0");
  Expect(right, "refused: every view packs its own range then");
  // The ninth texture holds the second sun map's end and the third's start.
  const Seen game = play({.game = true}, 8, &window);
  Expect(window != 0 && game.wrong != 0, "refused: the game's own run draws the refused texture's parts with other bones");
  // In the picture's own pack: the view ends there.
  for (const SoldierPack soldier_pack : {PACK_OFF, PACK_ON}) {
    Begin(scenes, {.soldier_pack = soldier_pack});
    Play(pass);
    Play(pass);
    refuse_at = 11;  // the first pack fills ten
    const Seen run = Play(pass);
    refuse_at = NONE;
    Expect(run.wrong == 0 && run.fills > 11 && !run.draws.empty(), "refused: in a view's own pack nothing is drawn with other bones");
    Expect(Right(pass, Play(pass)), "refused: the frame behind it is whole");
  }
}

// T8: the picking lists' word, on the game's own function.
using GameScene = std::array<uint8_t, 0x1600>;
struct SceneView {
  void* const* table = nullptr;
  uint32_t kind = 0;
  uint32_t views = 0;
};
ATTILA64_GAME_CALL uint32_t SceneViewKind(const SceneView* view) noexcept { return view->kind; }
ATTILA64_GAME_CALL uint32_t SceneViewCount(const SceneView* view, uint32_t /*first*/) noexcept { return view->views; }
GameScene RunSceneViews(uint64_t before, bool listed) {
  static std::array<void*, 32> table = {};
  table[0x80 / 8] = reinterpret_cast<void*>(&SceneViewKind);
  table[0xa8 / 8] = reinterpret_cast<void*>(&SceneViewCount);
  static std::array<SceneView, 3> views = {{{table.data(), 0, 4}, {table.data(), 0x15, 1}, {table.data(), 0x5f, 2}}};
  static std::array<void*, 3> view_list = {&views[0], &views[1], &views[2]};
  static GameScene scene;
  scene.fill(0);
  At<uint32_t>(scene.data(), 0x774) = (listed ? 3 : 2);
  At<void**>(scene.data(), 0x778) = view_list.data();
  At<uint64_t>(scene.data(), pack_window::SCENE_PICKING_MASK) = before;
  reinterpret_cast<pack_window::SceneViewsFn>(uintptr_t{pack_window::SCENE_VIEWS})(scene.data());
  return scene;
}
constexpr std::array<uint64_t, 3> WORDS_BEFORE = {0, ~uint64_t{0}, 0x5a0f'31c2'77e1'0b9d};
uint64_t PickingWord(const GameScene& scene) {
  uint64_t word = 0;
  std::memcpy(&word, &scene[pack_window::SCENE_PICKING_MASK], sizeof(word));
  return word;
}
void TestPicking() {
  bool cleared = true;
  bool rest = true;
  bool games = true;
  bool left_alone = true;
  for (const uint64_t before : WORDS_BEFORE) {
    pack_window::state.on.store(false);
    GameScene game = RunSceneViews(before, false);
    const GameScene game_listed = RunSceneViews(before, true);
    left_alone = left_alone && PickingWord(game) == before;
    pack_window::state.on.store(true);
    const GameScene ours = RunSceneViews(before, false);
    cleared = cleared && PickingWord(ours) == 0;
    std::memset(&game[pack_window::SCENE_PICKING_MASK], 0, sizeof(uint64_t));
    rest = rest && ours == game;
    games = games && RunSceneViews(before, true) == game_listed && PickingWord(game_listed) == 0b110'0000;
  }
  Expect(left_alone, "picking: without the hook's guard the word stays, as in the game");
  Expect(cleared && rest, "picking: the word nobody writes is 0, every other byte the game's");
  Expect(games, "picking: a scene that lists the picking view gets the game's own word");
}

// The table of pass kinds against the game's own code: its two jump tables, each target's `mov r14d, type`.
void TestKinds() {
  const auto type_at = [](uintptr_t code) -> uint32_t {
    if (code == 0x33f6abd) return 0;  // r14d as it was: 0
    return ((*reinterpret_cast<const uint16_t*>(code) == 0xbe41) ? *reinterpret_cast<const uint32_t*>(code + 2) : NONE);
  };
  using pack_window::VIEW_TYPE_OF_KIND;
  bool same = VIEW_TYPE_OF_KIND[0x0d] == type_at(0x33f6a5c) && VIEW_TYPE_OF_KIND[0x10] == type_at(0x33f6a98)
              && VIEW_TYPE_OF_KIND[0x3d] == type_at(0x33f6df2) && pack_window::VIEW_TYPE_OTHER == type_at(0x33f6ab7);
  for (uint32_t kind = 0x1a; kind < 0x22; ++kind) {
    same = same && VIEW_TYPE_OF_KIND[kind] == type_at(reinterpret_cast<const uintptr_t*>(0x3c52870)[kind - 0x1a]);
  }
  for (uint32_t kind = 0x44; kind < 0x63; ++kind) {
    same = same && VIEW_TYPE_OF_KIND[kind] == type_at(reinterpret_cast<const uintptr_t*>(0x3c52778)[kind - 0x44]);
  }
  Expect(same, "views: each pass kind's type is the game code's");
}

// The views' line (PackRowsViews): every list in one texture, so each number is the shape's own.
void TestViewsLine() {
  ListShape shape = SMALL;
  shape.rows = 2048;
  Scenes scenes;
  scenes.push_back(MakeScene(shape));
  Begin(scenes, {.drawn_only = false});
  pack_window::views = {.on = true};
  log_lines.clear();
  Pass pass = Shadows();
  pass[1].skipped = true;
  Play(pass);
  Play(pass);
  Expect(log_lines.empty() && pack_window::views.frames == 2, "views: no line before its time");
  pack_window::views.since -= pack_window::VIEWS_MS;
  Play(pass);
  Scene& scene = *scenes[0];
  std::string wanted = "ms, 2 frames (type: drawn, rows now, pack calls, parts)";
  // The line comes at the third frame's first pack, whose view is counted already.
  constexpr std::array<std::array<uint32_t, 2>, 7> TYPES = {{{0, 0}, {1, 3}, {2, 0}, {3, 2}, {4, 2}, {8, 2}, {19, 0}}};
  for (const auto& [type, drawn] : TYPES) {
    char words[80];
    std::snprintf(words, sizeof(words), " | %u: %u, %u-%u, 2, %u", type, drawn, scene.First(type), scene.End(type),
                  2 * (scene.End(type) - scene.First(type)));
    wanted += words;
  }
  // 900 poses of the picture, 73 of the three maps' own; 4 fill a row.
  wanted += " || this frame, last frame's types, type 8: 3000 parts, 900 poses, 225 rows, 7 records";
  wanted += " || this frame, last frame's types, all drawn types: 5495 parts, 973 poses, 244 rows, 7 records";
  Expect(log_lines.size() == 1 && Logged(wanted.c_str()), "views: one line with each type's drawn views, rows and pack calls");
  pack_window::views = {};
}

// The notice for the add-on's log: a room too small, not every pack of a view's own.
void TestNotice() {
  for (const uint32_t textures : {64u, 2u}) {
    ListShape shape = SMALL;
    shape.textures = textures;
    Scenes scenes;
    scenes.push_back(MakeScene(shape));
    block.notices.store(0);
    Begin(scenes, {});
    bool own_packs = false;
    for (uint32_t frame = 0; frame < 8; ++frame) {
      const Seen run = Play(Rays(frame));
      own_packs = own_packs || run.packs.empty() || run.pack_calls > run.packs.size();
    }
    Expect(own_packs && (block.notices.load() == NOTICE_REST_PACK) == (textures == 2), "notice: left only when a pack did not fit");
  }
  block.notices.store(0);
}

// The drawing thread's time in the game's own loop, first packs and views' own together, without uploads and draws.
void Bench() {
  stand_in_works = false;
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  for (const auto& [name, shape] : {std::pair{"heaviest", &HEAVIEST}, std::pair{"first minute", &FIRST_MINUTE},
                                    std::pair{"one texture", &ONE_TEXTURE}}) {
    Scenes scenes;
    scenes.push_back(MakeScene(*shape));
    for (const bool rays : {false, true}) {
      for (const SoldierPack soldier_pack : {PACK_OFF, PACK_ON}) {
        std::array<double, 2> milliseconds = {};
        std::array<double, 2> fills = {};
        for (uint32_t arm = 0; arm < 4; ++arm) {  // off, on, on, off
          const bool drawn_only = arm == 1 || arm == 2;
          Begin(scenes, {.drawn_only = drawn_only, .soldier_pack = soldier_pack});
          constexpr uint32_t FRAMES = 40;
          for (uint32_t frame = 0; frame < FRAMES + 4; ++frame) {
            const Pass pass = (rays ? Rays(frame) : Shadows());
            LARGE_INTEGER start = {};
            LARGE_INTEGER end = {};
            QueryPerformanceCounter(&start);
            const Seen run = Play(pass);
            QueryPerformanceCounter(&end);
            if (frame < 4) continue;
            milliseconds[drawn_only] += static_cast<double>(end.QuadPart - start.QuadPart) * 1000 / static_cast<double>(frequency.QuadPart)
                                        / (2 * FRAMES);
            fills[drawn_only] += run.fills / (2.0 * FRAMES);
          }
        }
        std::printf("bench: %s, %s, soldier pack %s: loops %.3f ms and %.2f fills a frame, drawn only %.3f ms and %.2f\n", name,
                    (rays ? "three of four maps left out" : "all maps"), ((soldier_pack == PACK_OFF) ? "off" : "on"),
                    milliseconds[0], fills[0], milliseconds[1], fills[1]);
      }
    }
  }
}

// The ini file the DLL reads: beside this program.
std::wstring FreshIni() {
  std::array<wchar_t, MAX_PATH> path = {};
  GetModuleFileNameW(nullptr, path.data(), MAX_PATH);
  std::wstring ini_path(path.data());
  ini_path = ini_path.substr(0, ini_path.rfind(L'\\')) + L"\\ReShade.ini";
  DeleteFileW(ini_path.c_str());
  return ini_path;
}
// The frames go through the game's own image, whose hooks are the DLL's: its node draw names the thread and the view in
// the hook and ends in front of its lists; its view draw follows.
void PlayWithDll() {
  WriteJump(GAME_DRAW_PARTS, reinterpret_cast<void*>(&DrawParts));
  *reinterpret_cast<uint8_t*>(MODELS_SWITCH) = 0;
  with_dll = true;
  draw_view = reinterpret_cast<ViewDrawFn>(GAME_NODE_DRAW);
}

// Every mix of the two keys with each part of the plugin out, each in a process of its own: a flagged pack whose last
// part has a pose of its own must end. The picking list is there when the picking word is not 0, as in the game.
constexpr std::array<const wchar_t*, 11> INSTALLS = {
    L"whole",        // every row in
    L"off",          // no plugin at all
    L"pass-key",     // the view draw's hook: its key at 0,
    L"pass-foreign", // another mod's byte at its site,
    L"pass-late",    // its site put back between init and the start
    L"pack-key",     // the pack's hook the same
    L"pack-foreign",
    L"pack-late",
    L"picking-foreign",  // the picking lists' hook
    L"picking-late",
    L"changed",      // a byte of the pack's code changed between init and the start
};
int TestMix(const LoaderApi& api, const wchar_t* dll_path, std::wstring_view install, bool drawn_only, bool picking_key) {
  struct Part {
    std::wstring_view name;
    uintptr_t site = 0;
  };
  constexpr std::array<Part, 3> PARTS = {
      {{L"pass", GAME_NODE_DRAW}, {L"pack", GAME_PACK}, {L"picking", pack_window::SCENE_VIEWS}}};
  const auto part = std::ranges::find_if(PARTS, [&](const Part& entry) { return install.starts_with(entry.name); });
  const std::wstring_view how = ((part == PARTS.end()) ? L"" : install.substr(part->name.size()));
  auto* const site = ((part == PARTS.end()) ? nullptr : reinterpret_cast<uint8_t*>(part->site));
  std::array<uint8_t, 16> games_bytes = {};
  if (site != nullptr) {
    std::memcpy(games_bytes.data(), site, games_bytes.size());
  }
  const std::wstring ini_path = FreshIni();
  const auto write_keys = [&](bool drawn_value, bool picking_value) {
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PACK_DRAWN_ONLY, (drawn_value ? L"1" : L"0"), ini_path.c_str());
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PICKING_LISTS, (picking_value ? L"1" : L"0"), ini_path.c_str());
  };
  write_keys(drawn_only, picking_key);
  if (how == L"-key") {
    WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[(part->site == GAME_NODE_DRAW) ? ROW_PASS_DRAW : ROW_BONE_FLUSH],
                               L"0", ini_path.c_str());
  }
  if (how == L"-foreign") {
    site[-1] ^= 1;
  }
  WriteTweakObjects();
  WriteLoaderGuards();
  if (install != L"off") {
    const Plugin plugin = LoadPlugin(dll_path);
    if (plugin.init == nullptr) return failures + 1;
    Expect(plugin.init(&api) == 0, "mix: init");
    if (how == L"-late") {
      std::memcpy(site, games_bytes.data(), games_bytes.size());
    }
    auto* const code = reinterpret_cast<uint8_t*>(GAME_VIEW_DRAW + 0x40);
    if (install == L"changed") *code ^= 1;
    plugin.game_started(&api);
    if (install == L"changed") *code ^= 1;
    // The keys turned in the running game wait for the next start; a second start in the same game changes nothing.
    write_keys(!drawn_only, !picking_key);
    plugin.game_started(&api);
  }
  DeleteFileW(ini_path.c_str());
  const bool picking_off = picking_key && install != L"off" && !install.starts_with(L"pack") && install != L"changed"
                           && !install.starts_with(L"picking");
  const bool listed = PickingWord(RunSceneViews(~uint64_t{0}, false)) != 0;
  Expect(listed != picking_off, "mix: the picking lists are empty only with their key and with every hook they need");
  PlayWithDll();
  Scenes scenes;
  scenes.push_back(MakeOwnPoses(20, listed));
  scenes.push_back(MakeOwnPoses(20, listed));
  Begin(scenes, {});
  // The flagged view as a frame's first pack, and behind another view's.
  const Pass pass = {{.name = BAKE}, {.name = MAP_2, .scene = 1}, {.name = BAKE, .scene = 1}};
  const bool cut = drawn_only && install != L"off" && !install.starts_with(L"pack") && install != L"changed"
                   && !install.starts_with(L"pass");
  bool right = true;
  for (uint32_t frame = 0; frame < 3; ++frame) {
    const Seen run = Play(pass);
    right = right && Right(pass, run);
    // One texture for each node. A flagged pack's last part takes one more, without a picking list behind it. Where the
    // first frame's window leaves the flagged view out, its own pack takes two.
    const uint32_t wanted = 2 + (listed ? 0 : 1) + ((cut && frame == 0) ? 2 : 0);
    Expect(run.fills == wanted, "mix: the textures filled a frame, the flagged view's own pack behind a window without it");
  }
  Expect(right, "mix: every part with its own bones");
  return failures;
}
int StartMixes(const wchar_t* game_file, const wchar_t* dll_path) {
  for (const wchar_t* const install : INSTALLS) {
    for (const uint32_t keys : {3u, 2u, 1u, 0u}) {
      const std::wstring words = std::wstring(install) + ((keys & 2) != 0 ? L" 1" : L" 0") + ((keys & 1) != 0 ? L" 1" : L" 0");
      const Child child = RunChild(L"\"" + std::wstring(game_file) + L"\" dll-mix \"" + dll_path + L"\" " + words, 5);
      if (child.ended && child.code == EXIT_SKIPPED) return EXIT_SKIPPED;
      std::printf("mix %ls: %s\n", words.c_str(), (!child.ended ? "HUNG" : ((child.code == 0) ? "right" : "WRONG")));
      Expect(child.started, "mix: the child process starts");
      Expect(child.ended, "mix: every flagged pack ends");
      Expect(!child.ended || child.code == 0, "mix: the child process's checks");
    }
  }
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}

// The built DLL on the game's image. on: no key, as at a player's first start; drawn-0 and picking-0: that key at 0;
// row-out: the pack's hook refused; pass-out: the view draw's hook out, by its key; changed: a byte of the pack's code
// changed between init and the start.
int TestDll(const LoaderApi& api, const wchar_t* dll_path, std::wstring_view variant) {
  Scenes scenes;
  scenes.push_back(MakeScene(MIDDLE));
  const std::wstring ini_path = FreshIni();
  if (variant == L"pass-out") WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[ROW_PASS_DRAW], L"0", ini_path.c_str());
  if (variant == L"drawn-0") WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PACK_DRAWN_ONLY, L"0", ini_path.c_str());
  if (variant == L"picking-0") WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PICKING_LISTS, L"0", ini_path.c_str());
  WriteTweakObjects();
  WriteLoaderGuards();
  auto* const in_front = reinterpret_cast<uint8_t*>(GAME_PACK - 1);
  if (variant == L"row-out") *in_front ^= 1;
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  Expect(plugin.init(&api) == 0 && ((plugin.block->rows_applied & RowBit(ROW_BONE_FLUSH)) != 0) == (variant != L"row-out"),
         "DLL: init puts the pack's hook in, but where its place differs");
  DeleteFileW(ini_path.c_str());
  Expect(Logged("soldiers: PackDrawnOnly 0 in") == (variant == L"drawn-0")
             && Logged("soldiers: the game packs every list of a frame (the pass draw row is out)") == (variant == L"pass-out"),
         "DLL: the drawn lists' key at 0 is said, and the view draw's hook that is out");
  Expect(Logged("picking lists: the game's (PickingLists 0") == (variant == L"picking-0")
             && Logged("picking lists: the game's (the bone flush row is out)") == (variant == L"row-out"),
         "DLL: the picking lists' key at 0 is said, and a row that is out");
  Expect(PickingWord(RunSceneViews(~uint64_t{0}, false)) == ~uint64_t{0}, "DLL: before the game's start the word stays");
  auto* const code = reinterpret_cast<uint8_t*>(GAME_VIEW_DRAW + 0x40);
  if (variant == L"changed") *code ^= 1;
  plugin.game_started(&api);
  if (variant == L"changed") *code ^= 1;
  const bool guarded = variant != L"row-out" && variant != L"changed";
  const bool picking_off = guarded && variant != L"picking-0";
  const bool window = guarded && variant != L"drawn-0" && variant != L"pass-out";
  Expect(Logged("picking lists: off") == picking_off
             && Logged("picking lists: the game's (code changed since init)") == (variant == L"changed")
             && Logged("soldiers: the game packs every list of a frame (its code changed since init)") == (variant == L"changed"),
         "DLL: the start's lines");
  bool words = true;
  for (const uint64_t before : WORDS_BEFORE) {
    words = words && PickingWord(RunSceneViews(before, false)) == (picking_off ? 0 : before);
  }
  Expect(words, "DLL: the picking word is 0, or as it was without the pack's hook or with the key at 0");
  PlayWithDll();
  Begin(scenes, {});
  uint32_t fills = 0;
  bool right = true;
  for (uint32_t frame = 0; frame < 4; ++frame) {
    const Seen run = Play(Shadows());
    right = right && Right(Shadows(), run);
    fills = run.fills;
  }
  std::printf("  DLL: %u textures a frame\n", fills);
  const uint32_t wanted = (window ? 16 : 24);
  Expect(right && fills + 1 >= wanted && fills <= wanted + 1, "DLL: every part with its own bones, only the drawn lists packed");
  Expect(Logged("listed parts left out of the first big frame") == window, "DLL: the left-out parts' line");
  uint8_t* const node = scenes[0]->node.data();
  At<uint8_t>(node, NODE_PACKED) = 0;
  seen = {};
  refuse_at = 3;
  reinterpret_cast<PrepareFn>(GAME_PREPARE)(node, nullptr, false);
  refuse_at = NONE;
  Expect((At<uint64_t>(node, NODE_WINDOW_FIRST) == 0) == guarded, "DLL: a refused texture leaves an empty window");
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  if (argc < 2) {
    std::printf("SKIPPED: the test needs the game's file\n");
    return EXIT_SKIPPED;
  }
  const std::wstring_view part = ((argc > 2) ? argv[2] : L"");
  if (part == L"dll" && argc > 4 && std::wstring_view(argv[4]) == L"mixes") return StartMixes(argv[1], argv[3]);
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  main_thread = GetCurrentThreadId();
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  view_table[0x80 / 8] = reinterpret_cast<void*>(&ViewKind);
  view_table[0xb0 / 8] = reinterpret_cast<void*>(&ViewIndex);
  view_table[0xb8 / 8] = reinterpret_cast<void*>(&ViewFirstIndex);
  texture_table[0xd8 / 8] = reinterpret_cast<void*>(&TextureRows);
  device_table[0x50 / 8] = reinterpret_cast<void*>(&Map);
  device_table[0x58 / 8] = reinterpret_cast<void*>(&Unmap);
  WriteJump(GAME_MALLOC, reinterpret_cast<void*>(&GameMalloc));
  WriteJump(GAME_FREE, reinterpret_cast<void*>(&GameFree));
  WriteJump(GAME_DEVICE_TEXTURE, reinterpret_cast<void*>(&DeviceTexture));
  WriteJump(GAME_UPLOAD_BODY, reinterpret_cast<void*>(&UploadBody));
  *reinterpret_cast<uint8_t*>(UPLOAD_SWITCH) = 1;
  *reinterpret_cast<uint8_t*>(TASKS_SWITCH) = 0;
  if (part == L"dll" && argc > 4) return TestDll(api, argv[3], argv[4]);
  if (part == L"dll-mix" && argc > 6) {
    return TestMix(api, argv[3], argv[4], std::wstring_view(argv[5]) == L"1", std::wstring_view(argv[6]) == L"1");
  }
  WriteJump(GAME_DRAW_PARTS, reinterpret_cast<void*>(&DrawParts));

  Expect(pack_rows::CheckGameCode(false, nullptr, api), "code: the game's file is the code that was read");
  const std::array<uint8_t, 5> entry = {0x55, 0x41, 0x57, 0x41, 0x56};
  game_pack = FakeHook(GAME_PACK, entry.data(), static_cast<int>(entry.size()), reinterpret_cast<void*>(&PackEntry));
  pack_window::state.scene_views = reinterpret_cast<pack_window::SceneViewsFn>(FakeHook(
      pack_window::SCENE_VIEWS, entry.data(), static_cast<int>(entry.size()), reinterpret_cast<void*>(&pack_window::SceneViewsEntry)));
  Expect(game_pack != nullptr && pack_window::state.scene_views != nullptr, "the two hooks are in");
  if (failures != 0) return failures;
  originals[LABEL_PACK_ENTRY] = reinterpret_cast<void*>(&GamePack);
  originals[LABEL_VIEW_DRAW_ENTRY] = reinterpret_cast<void*>(&GameNodeDraw);
  pack_window::state.loader = &api;
  block.callbacks.store(&CALLBACKS);
  node_clears::state.help = &pack_rows::Help;
  node_clears::StartPool(api);
  pack_rows::state.check = true;  // its memory is made at the start
  pack_rows::Start(reinterpret_cast<PackFn>(&GamePack), api);
  pack_rows::state.min_parts = 1;
  Expect(node_clears::state.pool_threads != 0, "the soldier pack's pool is up");
  if (part == L"flagged") {
    TestFlagged();
  } else if (part == L"bench") {
    Bench();
  } else {
    TestKinds();
    TestDrawn();
    TestWindow();
    TestNodes();
    TestRefused();
    TestPicking();
    TestViewsLine();
    TestNotice();
    StartFlagged(argv[1]);
  }
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
