/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldier pack on the pool's threads (pack_rows.hpp behind hooks.hpp's PackEntry, as shipped) against the game's own
// function, on made-up soldiers: the game's two loops that call it, its record push and its placing run from the game's
// file; its heap and the upload's texture calls are stand-ins. Every byte of the soldiers, the animations, the lists,
// the cache and the heap is compared after every run.
// pack_rows_test.exe [<the game's Linux executable> [rounds [own-class] | dll <the plugin DLL> <variant>]]; exit code = failures.
// Without the game's file a copy of its loop is the referee (checked against the game's where the file is given), and
// the exit code is 77 unless something failed.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../hooks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;

constexpr uint32_t NONE = 0xffffffff;
constexpr uintptr_t GAME_PACK = 0x3416d50;
constexpr uintptr_t GAME_PREPARE = 0x33f5500;
constexpr uintptr_t GAME_VIEW_LOOP = 0x33f5670;
constexpr uintptr_t GAME_PUSH = 0x34f37c0;
constexpr uintptr_t GAME_MALLOC = 0x525f10;
constexpr uintptr_t GAME_FREE = 0x525fd0;
constexpr uintptr_t GAME_DEVICE_TEXTURE = 0x30a9c90;
constexpr uintptr_t GAME_UPLOAD_BODY = 0x34175e0;
constexpr uintptr_t UPLOAD_SWITCH = 0x526e102;
constexpr uintptr_t TASKS_SWITCH = 0x526e1d2;
constexpr size_t PART_BYTES = 0x10c;
constexpr size_t NODE_BYTES = 0xf00;
constexpr size_t NODE_LIST = 0x140;
constexpr size_t NODE_CACHE = 0xe18;
constexpr size_t NODE_CURSOR = 0xe10;
constexpr size_t NODE_PREPARED = 0xd70;
constexpr size_t ARENA_BYTES = size_t{96} << 20;
constexpr uint64_t HANG_MS = 2000;

using PrepareFn = void(ATTILA64_GAME_CALL*)(void* node, void* context, bool flag) noexcept;
using ViewLoopFn = bool(ATTILA64_GAME_CALL*)(void* cache, void* context, bool flag, void* list, uint32_t* cursor,
                                             uint32_t end) noexcept;

uint8_t* arena = nullptr;
uint8_t* dead_page = nullptr;  // never readable
DWORD main_thread = 0;

// The stand-in heap: behind the world in the arena, so its blocks and what is in them are compared too. A freed block is
// filled.
size_t heap_at = 0;
std::vector<uint64_t> heap_events;
ATTILA64_GAME_CALL void* GameMalloc(uint64_t size, uint32_t /*heap*/) noexcept {
  uint8_t* taken = arena + heap_at + 16;
  heap_at += 16 + ((size + 15) & ~uint64_t{15});
  if (heap_at > ARENA_BYTES) std::abort();
  std::memset(taken, 0xcd, size);
  At<std::array<uint64_t, 2>>(taken - 16, 0) = {size, 0};
  heap_events.push_back(size);
  return taken;
}
ATTILA64_GAME_CALL void GameFree(uint8_t* freed) noexcept {
  std::memset(freed, 0xdd, At<uint64_t>(freed - 16, 0));
  heap_events.push_back(static_cast<uint64_t>(freed - arena) << 32);
}

// The upload's stand-ins: what each upload read, and a call of the pack inside one.
struct Upload {
  uint64_t count = 0;
  uint64_t hash = 0;
  uint64_t fail_at = ~uint64_t{0};  // the map that is refused
  uint64_t nested_at = ~uint64_t{0};
  void (*nested)() = nullptr;
  void (*inside)() = nullptr;
  bool in_nested = false;
  bool refused = false;  // a map of the call outside
};
Upload upload;
ATTILA64_GAME_CALL uint32_t TextureRows(uint8_t* texture) noexcept { return At<uint32_t>(texture, 8); }
ATTILA64_GAME_CALL bool Map(void* /*texture*/, void* /*context*/, uint32_t, uint32_t, void** data, uint32_t* pitch) noexcept {
  *data = dead_page;
  *pitch = 4096;
  const bool refused = upload.count++ == upload.fail_at;
  upload.refused = upload.refused || (refused && !upload.in_nested);
  return !refused;
}
ATTILA64_GAME_CALL void Unmap(void* /*texture*/, void* /*context*/, uint32_t) noexcept {}
std::array<void*, 32> texture_table = {};
std::array<void*, 16> device_table = {};
void* device_texture = device_table.data();
ATTILA64_GAME_CALL void* DeviceTexture(void* /*texture*/) noexcept { return &device_texture; }
void UploadRecords(uint8_t* cache) noexcept {
  const uint32_t count = At<uint32_t>(cache, 0x24);
  for (uint32_t index = 0; index < count; ++index) {
    const uint8_t* record = At<uint8_t*>(cache, 0x28) + (size_t{24} * index);
    upload.hash = battle_step::Fnv1a<uint64_t>(record, 24, upload.hash);
    At<uint8_t>(At<uint8_t*>(const_cast<uint8_t*>(record), 8), 1) = 1;
  }
  if (upload.inside != nullptr) upload.inside();
  if (upload.nested != nullptr && upload.count == upload.nested_at + 1) upload.nested();
}
ATTILA64_GAME_CALL void UploadBody(uint8_t* closure, void* /*range*/) noexcept { UploadRecords(At<uint8_t*>(closure, 8)); }

// The bones an animation takes.
uint32_t ReferenceNeed(const uint8_t* animation) noexcept {
  const auto bones = *reinterpret_cast<const uint32_t*>(animation + 4);
  return bones + ((*reinterpret_cast<const uint64_t*>(animation + 0x10) != 0) ? (bones / 12) + 1 : 0);
}
// The game's function, its push and its two loops in C++, for a run without the game's file.
ATTILA64_GAME_CALL void ReferencePush(uint32_t* records, const uint8_t* record) noexcept {
  if (records[1] >= records[0]) {
    uint8_t* old = At<uint8_t*>(records, 8);
    const uint32_t capacity = ((records[0] == 0) ? 1 : records[0] * 2);
    auto* grown = static_cast<uint8_t*>(GameMalloc(uint64_t{24} * capacity, 0));
    std::memcpy(grown, old, size_t{24} * records[1]);
    const bool had = records[0] != 0;
    records[0] = capacity;
    At<uint8_t*>(records, 8) = grown;
    if (had) GameFree(old);
  }
  std::memcpy(At<uint8_t*>(records, 8) + (size_t{24} * records[1]), record, 24);
  ++records[1];
}
ATTILA64_GAME_CALL bool ReferencePack(uint8_t* cache, void* /*context*/, bool flag, void* list, uint32_t texture,
                                      uint32_t* cursor, uint32_t end, uint32_t* written) noexcept {
  const uint32_t limit = std::min(TextureRows(At<uint8_t**>(cache, 8)[texture]), end - *cursor);
  uint32_t row = 0;
  uint32_t used = 0;
  while (limit != 0 && *cursor < end) {
    uint8_t* part = At<uint8_t**>(list, 8)[*cursor];
    uint8_t* animation = At<uint8_t*>(part, 0x70);
    uint32_t place = At<uint32_t>(animation, 0x20);
    if (At<uint32_t>(animation, 0x18) != At<uint32_t>(cache, 0x30) || At<uint32_t>(animation, 0x1c) == NONE
        || At<uint32_t>(animation, 0x1c) != texture || place == NONE) {
      const uint32_t need = ReferenceNeed(animation);
      if (need > At<uint32_t>(cache, 0x10) - used || flag) {
        if (++row == limit) break;
        used = 0;
      }
      place = (At<uint32_t>(cache, 0x14) * row) + (used * 3);
      std::array<uint8_t, 24> record = {};
      At<uint32_t>(record.data(), 0) = row;
      At<uint32_t>(record.data(), 4) = used;
      At<uint8_t*>(record.data(), 8) = animation;
      At<uint64_t>(record.data(), 16) = At<uint64_t>(part, 0x80);
      ReferencePush(&At<uint32_t>(cache, 0x20), record.data());
      At<uint32_t>(animation, 0x18) = At<uint32_t>(cache, 0x30);
      At<uint32_t>(animation, 0x1c) = texture;
      At<uint32_t>(animation, 0x20) = place;
      used += need;
    }
    At<uint32_t>(part, 0x6c) = texture;
    At<float>(part, 0xb8) = _mm_cvtss_f32(_mm_cvtsi64_ss(_mm_setzero_ps(), static_cast<int64_t>(uint64_t{place})));
    ++*cursor;
  }
  bool result = true;
  if (*reinterpret_cast<const uint8_t*>(UPLOAD_SWITCH) != 0) {
    if (At<uint32_t>(cache, 0x24) == 0) return true;
    *written += At<uint32_t>(cache, 0x24);
    void* data = nullptr;
    uint32_t pitch = 0;
    result = Map(nullptr, nullptr, 0, 4, &data, &pitch);
    if (result) UploadRecords(cache);
  }
  At<uint32_t>(cache, 0x24) = 0;
  return result;
}
ATTILA64_GAME_CALL bool ReferenceViewLoop(uint8_t* cache, void* context, bool flag, void* list, uint32_t* cursor,
                                          uint32_t end) noexcept {
  const auto pack = reinterpret_cast<PackFn>(GAME_PACK);
  if (*cursor == end) return true;
  const uint32_t textures = At<uint32_t>(cache, 4);
  const bool uploads = *reinterpret_cast<const uint8_t*>(UPLOAD_SWITCH) != 0;
  uint32_t texture = At<uint32_t>(cache, 0x34);
  if (uploads) {
    At<uint32_t>(cache, 0x34) = ++texture;
    texture %= textures;
  }
  uint32_t written = 0;
  bool result = true;
  for (uint32_t tried = 0; tried < textures; ++tried) {
    result = pack(cache, context, flag, list, texture, cursor, end, &written);
    if (!result || *cursor == end) break;
    texture = (texture + 1) % textures;
  }
  ++At<uint32_t>(cache, 0x30);
  if (uploads) At<uint32_t>(cache, 0x34) = texture;
  return result;
}
ATTILA64_GAME_CALL void ReferencePrepare(uint8_t* node, void* context, bool flag) noexcept {
  if (At<uint8_t>(node, NODE_PREPARED) != 0) return;
  At<uint64_t>(node, 0xe0c) = 0;
  if (At<uint32_t>(node, 0x11c) != 0 && At<uint32_t>(node, NODE_LIST + 4) != 0) {
    ReferenceViewLoop(node + NODE_CACHE, context, flag, node + NODE_LIST, &At<uint32_t>(node, NODE_CURSOR),
                      At<uint32_t>(node, NODE_LIST + 4));
  }
  At<uint8_t>(node, NODE_PREPARED) = 1;
}

// The referee's side of the hook's cure for a call's one part whose animation is wider than a row: the game leaves it
// out, so the game's function gets a list with the part in it twice. It stands behind the hook, in front of the game's.
bool cure_last_part = false;
PackFn uncured_pack = nullptr;
ATTILA64_GAME_CALL bool RefereePack(void* cache, void* context, bool flag, void* list, uint32_t texture, uint32_t* cursor,
                                    uint32_t end, uint32_t* written) noexcept {
  if (cure_last_part && end - *cursor == 1) {
    uint8_t* const part = At<uint8_t**>(list, 8)[*cursor];
    if (ReferenceNeed(At<uint8_t*>(part, 0x70)) > At<uint32_t>(cache, 0x10)) {
      std::array<uint8_t*, 2> parts = {part, part};
      std::array<uint64_t, 2> twice = {(uint64_t{2} << 32) | 2, reinterpret_cast<uint64_t>(parts.data())};
      uint32_t taken = 0;
      const bool result = uncured_pack(cache, context, flag, twice.data(), texture, &taken, 2, written);
      *cursor += taken / 2;
      return result;
    }
  }
  return uncured_pack(cache, context, flag, list, texture, cursor, end, written);
}

struct View {
  uint32_t first = 0;
  uint32_t end = 0;
  bool flag = false;
};
// A made-up scene in the arena, its bytes before the first run, and what the runs do.
struct World {
  size_t bytes = 0;
  std::vector<uint8_t> seed;
  uint8_t* node = nullptr;
  uint8_t* parts = nullptr;
  uint8_t* animations = nullptr;
  uint32_t part_count = 0;
  uint32_t animation_count = 0;
  uint32_t list_count = 0;
  uint8_t* nested_node = nullptr;
  uint32_t nested_texture = 0;
  uint32_t nested_first = 0;
  std::vector<View> views;
  uint32_t frames = 2;
  bool uploads = false;
  uint64_t fail_at = ~uint64_t{0};
  uint64_t nested_at = ~uint64_t{0};
  uint32_t change_seed = 0;
  uint32_t mxcsr = 0x1f80;
  bool first_part_changes = false;  // each frame the first part's animation is another one
};
constexpr size_t ANIMATION_STRIDE = 0x48;
constexpr size_t ANIMATION_BONES_AT = 4;

struct Shape {
  uint32_t parts = 0;
  uint32_t animations = 1;
  uint32_t textures = 1;
  uint32_t rows = 512;
  bool wide = false;
};
World MakeWorld(const Shape& shape, std::mt19937* random) {
  World world = {.part_count = shape.parts, .animation_count = shape.animations};
  size_t used = 0;
  const auto take = [&](size_t bytes) {
    uint8_t* taken = arena + used;
    used += (bytes + 15) & ~size_t{15};
    if (used > ARENA_BYTES / 2) std::abort();
    std::memset(taken, 0, bytes);
    return taken;
  };
  world.node = take(NODE_BYTES);
  world.nested_node = take(NODE_BYTES);
  world.animations = take(ANIMATION_STRIDE * shape.animations);
  for (uint32_t index = 0; index < shape.animations; ++index) {
    uint8_t* animation = world.animations + (ANIMATION_STRIDE * index);
    constexpr std::array<uint32_t, 6> NEEDS = {40, 56, 64, 1, 12, 23};
    At<uint32_t>(animation, 4) =
        ((shape.wide && (*random)() % 6 == 0) ? 257 + ((*random)() % 600) : NEEDS[(*random)() % NEEDS.size()]);
    At<uint64_t>(animation, 0x10) = (((*random)() % 3 == 0) ? (*random)() | 1 : 0);
    At<uint32_t>(animation, 0x18) = (((*random)() % 8 == 0) ? 1 : 0);
    At<uint32_t>(animation, 0x1c) = NONE;
    At<uint32_t>(animation, 0x20) = NONE;
  }
  world.parts = take(PART_BYTES * shape.parts);
  for (uint32_t index = 0; index < shape.parts; ++index) {
    uint8_t* part = world.parts + (PART_BYTES * index);
    std::memset(part, static_cast<int>(index), PART_BYTES);
    At<uint32_t>(part, 0x6c) = NONE;
    At<uint8_t*>(part, 0x70) = world.animations + (ANIMATION_STRIDE * ((*random)() % shape.animations));
    At<uint64_t>(part, 0x80) = (*random)();
  }
  // Three views' ranges of one list: a part can be in each, and now and then twice in one.
  std::vector<uint8_t*> list;
  for (uint32_t view = 0; view < 3; ++view) {
    const uint32_t first = static_cast<uint32_t>(list.size());
    const uint32_t start = (*random)() % shape.parts;
    const uint32_t count = 1 + ((*random)() % shape.parts);
    for (uint32_t index = 0; index < count; ++index) {
      const uint32_t part = (((*random)() % 16 == 0) ? (*random)() % shape.parts : (start + index) % shape.parts);
      list.push_back(world.parts + (PART_BYTES * part));
    }
    world.views.push_back({.first = first, .end = static_cast<uint32_t>(list.size()), .flag = (*random)() % 40 == 0});
  }
  std::ranges::shuffle(world.views, *random);
  world.list_count = static_cast<uint32_t>(list.size());
  auto** list_memory = reinterpret_cast<uint8_t**>(take(list.size() * sizeof(void*)));
  std::ranges::copy(list, list_memory);
  for (uint8_t* node : {world.node, world.nested_node}) {
    At<uint32_t>(node, 0x11c) = 1;
    At<uint32_t>(node, NODE_LIST) = At<uint32_t>(node, NODE_LIST + 4) = world.list_count;
    At<uint8_t**>(node, NODE_LIST + 8) = list_memory;
    uint8_t* cache = node + NODE_CACHE;
    At<uint32_t>(cache, 0) = At<uint32_t>(cache, 4) = shape.textures;
    auto** textures = reinterpret_cast<uint8_t**>(take(shape.textures * sizeof(void*)));
    for (uint32_t index = 0; index < shape.textures; ++index) {
      textures[index] = take(16);
      At<void*>(textures[index], 0) = texture_table.data();
      At<uint32_t>(textures[index], 8) = shape.rows;
    }
    At<uint8_t**>(cache, 8) = textures;
    At<uint32_t>(cache, 0x10) = 256;
    At<uint32_t>(cache, 0x14) = 768;
    At<uint32_t>(cache, 0x30) = 1;
  }
  world.nested_texture = (*random)() % shape.textures;
  world.nested_first = (*random)() % world.list_count;
  world.uploads = (*random)() % 2 == 0;
  if ((*random)() % 16 == 0) world.fail_at = (*random)() % 6;
  if ((*random)() % 6 == 0) world.nested_at = (*random)() % 4;
  world.change_seed = (*random)();
  world.mxcsr = 0x1f80 | (((*random)() % 4) << 13);
  world.bytes = used;
  world.seed.assign(arena, arena + used);
  return world;
}

struct Result {
  std::vector<uint8_t> bytes;
  std::vector<uint64_t> heap;
  std::vector<uint64_t> answers;
  uint64_t uploads = 0;
  uint64_t hash = 0;
  [[nodiscard]] bool operator==(const Result&) const = default;
};
enum Who { WHO_GAME, WHO_OURS };

std::atomic<uint64_t> run_started = 0;  // GetTickCount64 while a run of ours is on, else 0
std::atomic<bool> hung = false;
const World* running = nullptr;
bool take_memory_away = false;
bool with_game = false;  // the game's own loops run, not their copies
uint32_t refused_window = NONE;  // the window's end the last refused prepare left

void NestedPack() {
  upload.in_nested = true;
  uint32_t cursor = running->nested_first;
  uint32_t written = 0;
  reinterpret_cast<PackFn>(GAME_PACK)(running->nested_node + NODE_CACHE, nullptr, false, running->nested_node + NODE_LIST,
                                      running->nested_texture, &cursor, running->list_count, &written);
  // The game's own loops raise it behind every pack.
  ++At<uint32_t>(running->nested_node, NODE_CACHE + 0x30);
  upload.in_nested = false;
}

Result Run(const World& world, Who who) {
  running = &world;
  std::memcpy(arena, world.seed.data(), world.bytes);
  heap_at = world.bytes;
  heap_events.clear();
  const auto inside = upload.inside;
  upload = {.fail_at = world.fail_at, .nested_at = world.nested_at, .nested = &NestedPack, .inside = inside};
  *reinterpret_cast<uint8_t*>(UPLOAD_SWITCH) = (world.uploads ? 1 : 0);
  *reinterpret_cast<uint8_t*>(TASKS_SWITCH) = 0;
  if (who == WHO_OURS) {
    pack_rows::state.main_tid.store(main_thread);
    run_started.store(GetTickCount64());
  }
  Result result;
  refused_window = NONE;
  std::mt19937 change(world.change_seed);
  _mm_setcsr(world.mxcsr);
  for (uint32_t frame = 0; frame < world.frames; ++frame) {
    At<uint8_t>(world.node, NODE_PREPARED) = 0;
    upload.refused = false;
    // The hook's own cures (pack_window.hpp) are on for ours here and off in the views' loops below, where it would end
    // a flagged pack that the game leaves one part short.
    pack_window::state.on.store(who == WHO_OURS);
    cure_last_part = who == WHO_GAME;
    reinterpret_cast<PrepareFn>(GAME_PREPARE)(world.node, nullptr, false);
    cure_last_part = false;
    pack_window::state.on.store(false);
    // The one place where ours is not the game: after a refused map the hook empties the window, which the game leaves
    // open. The referee gets the empty one.
    if (upload.refused && with_game) {
      refused_window = At<uint32_t>(world.node, NODE_CURSOR);
      if (who == WHO_GAME) {
        At<uint32_t>(world.node, NODE_CURSOR) = 0;
      }
    }
    result.answers.push_back(At<uint32_t>(world.node, NODE_CURSOR));
    for (const View& view : world.views) {
      uint32_t cursor = view.first;
      const bool answer = reinterpret_cast<ViewLoopFn>(GAME_VIEW_LOOP)(world.node + NODE_CACHE, nullptr, view.flag,
                                                                       world.node + NODE_LIST, &cursor, view.end);
      result.answers.push_back((uint64_t{answer} << 32) | cursor);
    }
    // The next frame's soldiers: other animations at the same places.
    for (uint32_t changes = std::min(world.part_count, 1 + (change() % 200)); changes != 0; --changes) {
      uint8_t* part = world.parts + (PART_BYTES * (change() % world.part_count));
      At<uint8_t*>(part, 0x70) = world.animations + (ANIMATION_STRIDE * (change() % world.animation_count));
      At<uint64_t>(part, 0x80) = change();
    }
    if (world.first_part_changes) {
      At<uint8_t*>(world.parts, 0x70) = world.animations + (ANIMATION_STRIDE * (change() % world.animation_count));
    }
  }
  _mm_setcsr(0x1f80);
  if (who == WHO_OURS) {
    if (take_memory_away) {
      // Any helper that still reads or writes ends the test.
      DWORD old = 0;
      VirtualProtect(arena, heap_at, PAGE_NOACCESS, &old);
      for (uint32_t turn = 0; turn < 2000; ++turn) _mm_pause();
      VirtualProtect(arena, heap_at, PAGE_READWRITE, &old);
    }
    run_started.store(0);
    pack_rows::state.main_tid.store(0);
  }
  result.bytes.assign(arena, arena + heap_at);
  result.heap = heap_events;
  result.uploads = upload.count;
  result.hash = upload.hash;
  return result;
}

// The seam: one piece of a run is slow, and who did what.
struct Slow {
  int point = -1;
  uint32_t block = 0;
  uint32_t microseconds = 0;
  bool sleeps = false;
};
Slow slow;
std::array<std::atomic<uint64_t>, 5> pool_pieces;
std::atomic<int> raised_priority = 0;
void (*at_piece)(pack_rows::PausePoint point, uint32_t block) = nullptr;
int64_t ticks_a_second = 0;
void Pause(pack_rows::PausePoint point, uint32_t block) {
  const bool on_pool = GetCurrentThreadId() != main_thread;
  if (on_pool) pool_pieces[point].fetch_add(1, std::memory_order_relaxed);
  if (at_piece != nullptr) at_piece(point, block);
  if (point != slow.point || block != slow.block) return;
  if (slow.sleeps) {
    if (on_pool) {
      Sleep(slow.microseconds / 1000);
      raised_priority.store(GetThreadPriority(GetCurrentThread()));
    }
    return;
  }
  const int64_t end = pack_rows::Now() + (int64_t{slow.microseconds} * ticks_a_second / 1000000);
  while (pack_rows::Now() < end) _mm_pause();
}

// The row as a player's start leaves it, between two cases.
struct Setup {
  uint32_t helpers = 3;
  bool keep = false;
  bool check = false;
  pack_rows::WaitArm wait_arm = pack_rows::WAIT_LEND;
  uint32_t min_parts = 1;
};
void Set(const Setup& setup) {
  pack_rows::state.helper_count = std::min(setup.helpers, node_clears::state.pool_threads);
  pack_rows::state.keep = setup.keep;
  pack_rows::state.check = setup.check;
  pack_rows::state.wait_arm = setup.wait_arm;
  pack_rows::state.min_parts = setup.min_parts;
  pack_rows::state.key = {};
  slow = {};
  at_piece = nullptr;
  upload.inside = nullptr;
  take_memory_away = false;
}
// No loan is out: a mark left alone would keep its helper from the next one.
bool PrioritiesNormal() {
  return std::ranges::all_of(std::span(node_clears::state.threads).first(node_clears::state.pool_threads),
                             [](HANDLE thread) { return GetThreadPriority(thread) == THREAD_PRIORITY_NORMAL; })
         && std::ranges::none_of(pack_rows::helpers, [](const auto& helper) { return helper.lent.load(); });
}
uint64_t RanMs(HANDLE thread) {
  FILETIME created = {};
  FILETIME ended = {};
  ULARGE_INTEGER kernel = {};
  ULARGE_INTEGER user = {};
  GetThreadTimes(thread, &created, &ended, reinterpret_cast<FILETIME*>(&kernel), reinterpret_cast<FILETIME*>(&user));
  return (kernel.QuadPart + user.QuadPart) / 10000;
}
void ResetCheck() {
  pack_rows::check.calls = 0;
  pack_rows::check.parts = 0;
  for (auto& calls : pack_rows::check.game_calls) calls.store(0);
  log_lines.clear();
}
bool LineWith(std::string_view text) {
  return std::ranges::any_of(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; });
}
// A checked run fills what the game leaves unwritten in the record list's buffer, so there the uploads' hash and the check
// itself speak for the records.
bool Same(const Result& game, const Result& ours, bool checked) {
  if (!checked || game.bytes.size() != ours.bytes.size()) return game == ours;
  Result games = game;
  Result checks = ours;
  for (const uint8_t* node : {running->node, running->nested_node}) {
    const size_t records = static_cast<size_t>(node - arena) + NODE_CACHE + 0x20;
    const uint32_t capacity = At<uint32_t>(games.bytes.data(), records);
    if (capacity == 0) continue;
    const auto buffer = static_cast<size_t>(At<uint8_t*>(games.bytes.data(), records + 8) - arena);
    std::memset(games.bytes.data() + buffer, 0, size_t{24} * capacity);
    std::memset(checks.bytes.data() + buffer, 0, size_t{24} * capacity);
  }
  return games == checks;
}
void Report(const Result& game, const Result& ours) {
  static int reports = 0;
  if (++reports > 5) return;
  const size_t shared = std::min(game.bytes.size(), ours.bytes.size());
  size_t at = 0;
  size_t bytes = 0;
  for (size_t index = 0; index < shared; ++index) {
    if (game.bytes[index] == ours.bytes[index]) continue;
    if (bytes++ == 0) at = index;
  }
  std::printf("  differs: %zu bytes, the first at %#zx; sizes %zu and %zu, heap %d, answers %d, uploads %d\n", bytes, at,
              game.bytes.size(), ours.bytes.size(), game.heap == ours.heap, game.answers == ours.answers,
              game.hash == ours.hash && game.uploads == ours.uploads);
}

Shape RandomShape(std::mt19937* random) {
  constexpr std::array<uint32_t, 4> TEXTURES = {1, 2, 3, 6};
  constexpr std::array<uint32_t, 5> ROWS = {2, 4, 9, 60, 512};
  const uint32_t kind = (*random)() % 100;
  uint32_t parts = 0;
  if (kind < 30) {
    parts = 1 + ((*random)() % 13);
  } else if (kind < 75) {
    parts = 20 + ((*random)() % 580);
  } else if (kind < 98) {
    parts = 600 + ((*random)() % 3400);
  } else {
    parts = 20000 + ((*random)() % 10000);
  }
  constexpr std::array<uint32_t, 4> PARTS_AN_ANIMATION = {1, 3, 8, 14};
  return {.parts = parts,
          .animations = std::max(1u, parts / PARTS_AN_ANIMATION[(*random)() % 4]),
          .textures = TEXTURES[(*random)() % TEXTURES.size()],
          .rows = ((kind >= 98) ? 512 : ROWS[(*random)() % ROWS.size()]),
          .wide = (*random)() % 5 == 0};
}

// Random scenes on real threads: every byte is the referee's.
void TestRandom(uint32_t rounds, uint32_t seed) {
  std::mt19937 random(seed);
  uint64_t wrong = 0;
  uint64_t parts = 0;
  uint64_t raised = 0;
  uint64_t check_reports = 0;
  for (auto& pieces : pool_pieces) pieces.store(0);
  pack_rows::times = {};
  for (uint32_t round = 0; round < rounds && wrong < 10; ++round) {
    const World world = MakeWorld(RandomShape(&random), &random);
    const Result game = Run(world, WHO_GAME);
    Set({.helpers = ((random() % 8 == 0) ? static_cast<uint32_t>(random() % 3) : 3),
         .keep = random() % 2 == 0,
         .check = random() % 8 == 0,
         .wait_arm = ((random() % 2 == 0) ? pack_rows::WAIT_LEND : pack_rows::WAIT_ONLY),
         // In every eighth scene the row takes whole lists only: the later calls, the views' too, are the game's.
         .min_parts = ((round % 8 == 7) ? world.list_count : 1)});
    ResetCheck();
    if (random() % 2 == 0) {
      slow = {.point = static_cast<int>(random() % 5), .microseconds = 5u << (random() % 6)};
      slow.block = ((slow.point >= pack_rows::PAUSE_ENTER) ? random() % 3
                                                           : random() % std::max(1u, (world.list_count / 512) + 1));
    }
    // A pool that never wakes for the row.
    node_clears::state.help = ((random() % 32 == 0) ? nullptr : &pack_rows::Help);
    take_memory_away = random() % 8 == 0;
    const bool checked = pack_rows::state.check;
    const Result ours = Run(world, WHO_OURS);
    parts += world.list_count;
    if (!Same(game, ours, checked)) {
      ++wrong;
      Report(game, ours);
    }
    check_reports += ((checked && LineWith("differs")) ? 1 : 0);
    raised += (PrioritiesNormal() ? 0 : 1);
  }
  node_clears::state.help = &pack_rows::Help;
  std::printf("  random: %u scenes, %llu parts, %llu wrong; pool pieces: %llu gathers, %llu write-backs; priority lent %llu\n",
              rounds, parts, wrong, pool_pieces[pack_rows::PAUSE_GATHER].load(), pool_pieces[pack_rows::PAUSE_WRITE].load(),
              pack_rows::times.lends);
  Expect(wrong == 0, "random scenes: every byte, heap call, upload and answer is the referee's");
  Expect(check_reports == 0, "random scenes: the check mode reports no difference");
  Expect(raised == 0, "random scenes: no pool thread keeps a lent priority");
  Expect(pool_pieces[pack_rows::PAUSE_GATHER].load() > rounds / 8 && pool_pieces[pack_rows::PAUSE_WRITE].load() > rounds / 16,
         "random scenes: the pool's threads gathered and wrote back");
}

// The first and the second map of a frame's own loop refused: the game leaves the refused page's parts in the window its
// views draw from, the hook an empty window, whoever packs; the frame after it is the game's again.
void TestRefusedMap() {
  std::mt19937 random(56);
  constexpr Shape SHAPE = {.parts = 4000, .animations = 3000, .textures = 3, .rows = 60};
  World world = MakeWorld(SHAPE, &random);
  while (world.list_count < 6000) world = MakeWorld(SHAPE, &random);
  world.views.clear();
  world.uploads = true;
  world.nested_at = ~uint64_t{0};
  std::array<uint32_t, 2> game_windows = {};
  uint32_t open = 0;
  uint32_t wrong = 0;
  for (const uint32_t map : {0u, 1u}) {
    world.fail_at = map;
    const Result game = Run(world, WHO_GAME);
    game_windows[map] = refused_window;
    // With the list's length as the least the row takes, the second call (map 1) has too few parts for it.
    for (const Setup& setup : {Setup{}, Setup{.keep = true}, Setup{.min_parts = world.list_count}}) {
      Set(setup);
      const Result ours = Run(world, WHO_OURS);
      open += ((refused_window == 0) ? 0 : 1);
      if (!(game == ours)) {
        ++wrong;
        Report(game, ours);
      }
    }
    Set({.check = true});
    ResetCheck();
    const Result checked = Run(world, WHO_OURS);
    open += ((refused_window == 0) ? 0 : 1);
    wrong += ((Same(game, checked, true) && !LineWith("differs")) ? 0 : 1);
  }
  Expect(game_windows[0] != 0 && game_windows[1] > game_windows[0] && game_windows[1] < world.list_count,
         "refused map: the game's own loop leaves the refused page's parts to its views");
  Expect(open == 0, "refused map: the views get an empty window, behind a checked call too");
  Expect(wrong == 0, "refused map: every other byte is the game's, the next frame's too");
}

// More than the ring holds in one call, twice in a frame, with one slow write-back or gather.
void TestRing(uint32_t rounds) {
  std::mt19937 random(64);
  uint32_t wrong = 0;
  uint32_t made = 0;
  while (made < rounds) {
    World world = MakeWorld({.parts = 24000, .animations = 1500, .textures = 2}, &random);
    if (world.list_count < 45000) continue;
    ++made;
    world.uploads = false;
    const Result game = Run(world, WHO_GAME);
    for (const int point : {pack_rows::PAUSE_WRITE, pack_rows::PAUSE_GATHER, pack_rows::PAUSE_WRITE}) {
      Set({.keep = made % 2 == 0});
      slow = {.point = point, .block = static_cast<uint32_t>(random() % 20), .microseconds = 1500};
      const Result ours = Run(world, WHO_OURS);
      if (!(game == ours)) {
        ++wrong;
        Report(game, ours);
      }
    }
  }
  Expect(wrong == 0, "ring: a list of more than 64 blocks with one slow piece leaves the game's bytes");
}

// The world's bytes changed before the runs.
template <typename Change>
void Edit(World* world, Change&& change) {
  std::memcpy(arena, world->seed.data(), world->bytes);
  change();
  world->seed.assign(arena, arena + world->bytes);
}
uint8_t** ListOf(const World& world) { return At<uint8_t**>(world.node, NODE_LIST + 8); }

// Behind the place where the rows end: parts whose animation cannot be read, and empty entries. The game never gets
// there, and a helper may only prefetch.
void TestUnreached() {
  std::mt19937 random(5);
  uint32_t wrong = 0;
  for (uint32_t round = 0; round < 200; ++round) {
    World world = MakeWorld({.parts = 6000, .animations = 3000, .textures = 1, .rows = 8}, &random);
    if (world.list_count < 5000) continue;
    world.views.clear();
    world.frames = 1;
    world.uploads = false;  // no call inside one, which would start anywhere
    uint8_t* const ghost = world.parts;  // no list entry in front of the stop names it
    Edit(&world, [&] {
      std::ranges::replace(std::span(ListOf(world), world.list_count), ghost, world.parts + PART_BYTES);
    });
    const auto stop = static_cast<uint32_t>(Run(world, WHO_GAME).answers[0]);
    Edit(&world, [&] {
      At<uint8_t*>(ghost, 0x70) = dead_page;
      for (uint32_t index = stop + 1; index < world.list_count; ++index) {
        ListOf(world)[index] = ((random() % 4 == 0) ? nullptr : ghost);
      }
    });
    const Result game = Run(world, WHO_GAME);
    Set({.keep = round % 2 == 0});
    if (round % 2 == 0) slow = {.point = pack_rows::PAUSE_PLACE, .block = 1, .microseconds = 100};
    wrong += ((game == Run(world, WHO_OURS)) ? 0 : 1);
  }
  Expect(wrong == 0, "unreached: parts behind the last row are never followed");
}

// One call of the pack itself: from `first` to `end` of the node's list in `texture`.
struct Call {
  uint32_t first = 0;
  uint32_t end = 0;
  uint32_t texture = 0;
  bool flag = false;
  bool other_thread = false;
};
bool row_on = false;  // behind the last call
Result RunCall(const World& world, const Call& call, Who who) {
  running = &world;
  std::memcpy(arena, world.seed.data(), world.bytes);
  heap_at = world.bytes;
  heap_events.clear();
  *reinterpret_cast<uint8_t*>(UPLOAD_SWITCH) = 0;
  if (who == WHO_OURS) pack_rows::state.main_tid.store(main_thread);
  uint32_t cursor = call.first;
  uint32_t written = 0;
  bool answer = false;
  const auto pack = [&] {
    run_started.store(GetTickCount64());
    _mm_setcsr(world.mxcsr);
    answer = reinterpret_cast<PackFn>(GAME_PACK)(world.node + NODE_CACHE, nullptr, call.flag, world.node + NODE_LIST,
                                                 call.texture, &cursor, call.end, &written);
    _mm_setcsr(0x1f80);
    run_started.store(0);
  };
  if (call.other_thread) {
    std::thread(pack).join();
  } else {
    pack();
  }
  row_on = pack_rows::state.main_tid.load() != 0;
  pack_rows::state.main_tid.store(0);
  return {.bytes = std::vector<uint8_t>(arena, arena + heap_at), .heap = heap_events, .answers = {cursor, answer, written}};
}

// The calls the row leaves to the game, each for its own reason and with the game's bytes.
void TestStaysOut() {
  std::mt19937 random(9);
  World world = MakeWorld({.parts = 3000, .animations = 400, .textures = 2, .rows = 60}, &random);
  while (world.list_count < 2500) world = MakeWorld({.parts = 3000, .animations = 400, .textures = 2, .rows = 60}, &random);
  const auto expect = [&](const World& scene, const Call& call, uint32_t reason, const char* what) {
    const Result game = RunCall(scene, call, WHO_GAME);
    Set({.check = true, .min_parts = pack_rows::MIN_PARTS});
    ResetCheck();
    const Result ours = RunCall(scene, call, WHO_OURS);
    uint64_t others = pack_rows::check.calls;
    for (uint32_t index = 1; index < pack_rows::REASON_COUNT; ++index) {
      others += ((index == reason) ? 0 : pack_rows::check.game_calls[index].load());
    }
    Expect(game == ours && pack_rows::check.game_calls[reason].load() == 1 && others == 0 && !pack_rows::job.open.load(), what);
  };
  const Call all = {.first = 0, .end = world.list_count};
  Call call = all;
  call.flag = true;
  expect(world, call, pack_rows::REASON_FORCED, "stays out: a forced call");
  call = all;
  call.other_thread = true;
  expect(world, call, pack_rows::REASON_THREAD, "stays out: another thread");
  expect(world, {.first = 700, .end = 700}, pack_rows::REASON_AT_END, "stays out: nothing left");
  expect(world, {.first = 100, .end = 100 + pack_rows::MIN_PARTS - 1}, pack_rows::REASON_FEW, "stays out: few parts");
  World scene = world;
  Edit(&scene, [&] { At<uint32_t>(scene.node, NODE_LIST + 4) = world.list_count - 1; });
  expect(scene, all, pack_rows::REASON_PAST_LIST, "stays out: an end past the list");
  scene = world;
  Edit(&scene, [&] { At<uint32_t>(scene.node, NODE_CACHE + 4) = 1; });
  call = all;
  call.texture = 1;
  expect(scene, call, pack_rows::REASON_TEXTURE, "stays out: a texture outside the cache's");
  scene = world;
  Edit(&scene, [&] { At<uint32_t>(At<uint8_t**>(scene.node, NODE_CACHE + 8)[0], 8) = 0; });
  expect(scene, all, pack_rows::REASON_NO_ROWS, "stays out: a texture without rows");
  scene = world;
  Edit(&scene, [&] {
    // Room for one record in the nested node, which this case does not use.
    At<uint32_t>(scene.node, NODE_CACHE + 0x20) = At<uint32_t>(scene.node, NODE_CACHE + 0x24) = 1;
    At<uint8_t*>(scene.node, NODE_CACHE + 0x28) = scene.nested_node + 16;
    At<uint64_t>(scene.nested_node, 0) = 24;
  });
  expect(scene, all, pack_rows::REASON_RECORDS, "stays out: records are left from before");
  // At the limit the row takes the call.
  const Call least = {.first = 100, .end = 100 + pack_rows::MIN_PARTS};
  Set({.check = true, .min_parts = pack_rows::MIN_PARTS});
  ResetCheck();
  RunCall(world, least, WHO_OURS);
  Expect(pack_rows::check.calls == 1 && pack_rows::check.parts == pack_rows::MIN_PARTS && log_lines.empty(),
         "the row takes a call of the least size");
}

// A part, or its animation, that is not there: main ends the job and hands the game the rest from that part on.
uint32_t handed_cursor = 0;
uint32_t handed_end = 0;
bool handed_shut = false;
ATTILA64_GAME_CALL bool HandedPack(void* /*self*/, void* /*context*/, bool /*flag*/, void* /*list*/, uint32_t /*first*/,
                                   uint32_t* cursor, uint32_t end, uint32_t* /*written*/) noexcept {
  handed_cursor = *cursor;
  handed_end = end;
  handed_shut = !pack_rows::job.open.load();
  // A helper that wakes only now shows itself for a moment and leaves at the shut job. One that main did not wait for is
  // still in its piece (`slow`) and ends the test here.
  DWORD old = 0;
  VirtualProtect(arena, heap_at, PAGE_NOACCESS, &old);
  while (std::ranges::any_of(pack_rows::helpers, [](const auto& helper) { return helper.inside.load(); })) _mm_pause();
  VirtualProtect(arena, heap_at, PAGE_READWRITE, &old);
  return true;
}
void TestBadPart() {
  std::mt19937 random(11);
  bool same = true;
  bool handed = true;
  for (uint32_t round = 0; round < 100; ++round) {
    World world = MakeWorld({.parts = 4000, .animations = 300, .textures = 1}, &random);
    if (world.list_count < 1500) continue;
    // Enough parts in front of it for the reference's rows, which are never more than its parts.
    const uint32_t bad = 1000 + (random() % (world.list_count - 1000));
    // The part without an animation is one of its own: no earlier entry names it.
    Edit(&world, [&] {
      std::ranges::replace(std::span(ListOf(world), world.list_count), world.parts, world.parts + PART_BYTES);
    });
    const Result game = RunCall(world, {.first = 0, .end = bad}, WHO_GAME);
    Edit(&world, [&] {
      if (round % 2 == 0) {
        ListOf(world)[bad] = nullptr;
      } else {
        At<uint8_t*>(world.parts, 0x70) = nullptr;
        ListOf(world)[bad] = world.parts;
      }
    });
    Set({});
    slow = {.point = pack_rows::PAUSE_WRITE, .block = 0, .microseconds = 200};
    const PackFn game_pack = pack_rows::state.game;
    pack_rows::state.game = &HandedPack;
    const Result ours = RunCall(world, {.first = 0, .end = world.list_count}, WHO_OURS);
    pack_rows::state.game = game_pack;
    handed = handed && handed_cursor == bad && handed_end == world.list_count && handed_shut;
    for (uint32_t index = 0; index < bad; ++index) {
      const uint8_t* part = ListOf(world)[index];
      const auto at = static_cast<size_t>(part - arena);
      same = same && std::memcmp(&game.bytes[at], &ours.bytes[at], PART_BYTES) == 0;
    }
  }
  Expect(handed, "bad part: the game gets the rest, from that part to the call's own end, with no helper inside");
  Expect(same, "bad part: everything in front of it is written back");
}

// The check mode: silent on ours, and every kind of difference is seen, with the game's bytes left in place.
uint32_t spoil = 0;
const World* spoiled = nullptr;
void Spoil(pack_rows::PausePoint point, uint32_t block) {
  // Before block 3 the record list has room left.
  if (block != ((spoil == 2) ? 3u : 1u) || point != ((spoil == 4) ? pack_rows::PAUSE_WRITE : pack_rows::PAUSE_PLACE)) return;
  uint8_t* cache = spoiled->node + NODE_CACHE;
  uint8_t* record = At<uint8_t*>(cache, 0x28);
  switch (spoil) {
    case 1:
      At<uint32_t>(record, 4) ^= 1;
      break;
    case 2:  // one record more at the end than the game's
      std::memcpy(record + (size_t{24} * At<uint32_t>(cache, 0x24)), record, 24);
      ++At<uint32_t>(cache, 0x24);
      break;
    case 3:
      At<uint32_t>(At<uint8_t*>(record, 8), 0x20) += 3;
      break;
    default:  // two parts swapped
      std::swap(pack_rows::ring.places[1][7], pack_rows::ring.places[1][8]);
      break;
  }
}
void TestCheckMode() {
  std::mt19937 random(13);
  World world = MakeWorld({.parts = 6000, .animations = 6000, .textures = 3}, &random);
  while (world.list_count < 5000) world = MakeWorld({.parts = 6000, .animations = 6000, .textures = 3}, &random);
  Edit(&world, [&] {
    // Every part once, each with an animation of its own.
    for (uint32_t index = 0; index < world.list_count; ++index) {
      uint8_t* part = world.parts + (PART_BYTES * (index % world.part_count));
      ListOf(world)[index] = part;
      At<uint8_t*>(part, 0x70) = world.animations + (ANIMATION_STRIDE * (index % world.part_count));
    }
  });
  const Call all = {.first = 0, .end = std::min(world.list_count, world.part_count)};
  const Result game = RunCall(world, all, WHO_GAME);
  const auto checked = [&] {
    ResetCheck();
    const Result ours = RunCall(world, all, WHO_OURS);
    const bool same = Same(game, ours, true);
    if (!same) Report(game, ours);
    return same;
  };
  Set({.check = true});
  Expect(checked() && pack_rows::check.calls == 1 && log_lines.empty() && row_on, "check mode: silent when nothing differs");
  constexpr std::array<const char*, 4> FIELDS = {"a record differs at 0", "a record differs at", "an animation differs at 0",
                                                 "a part differs at 519"};
  spoiled = &world;
  for (spoil = 1; spoil <= FIELDS.size(); ++spoil) {
    Set({.check = true});
    at_piece = &Spoil;
    const bool same = checked();
    if (spoil == 2) {
      Expect(same && log_lines.size() == 2 && !row_on, "check mode: a record too many is seen");
    } else {
      Expect(same && log_lines.size() == 2 && LineWith(FIELDS[spoil - 1]) && LineWith("the row is off")
                 && LineWith("check: 1 calls and"),
             "check mode: a wrong record, animation or pair of swapped parts is seen, and the game's bytes stay");
      Expect(!row_on, "check mode: a difference ends the row");
    }
  }
  // The last record missing: only the bytes behind ours show it.
  Set({.check = true});
  static uint32_t last_block;
  last_block = (static_cast<uint32_t>(game.answers[0]) - 1) / pack_rows::BLOCK_PARTS;
  at_piece = [](pack_rows::PausePoint point, uint32_t block) {
    if (point == pack_rows::PAUSE_WRITE && block == last_block) --At<uint32_t>(spoiled->node, NODE_CACHE + 0x24);
  };
  Expect(checked() && LineWith("the record count differs"), "check mode: a missing last record is seen");
  // A place of all ones is no place: its animation is placed once more, so the words before both have to come back in
  // reverse. The game's own caches cannot reach it.
  Edit(&world, [&] {
    At<uint32_t>(world.node, NODE_CACHE + 0x14) = NONE;
    for (uint32_t index = 0; index < world.list_count; ++index) {
      ListOf(world)[index] = world.parts + (PART_BYTES * (index % world.part_count));
      At<uint8_t*>(world.parts, (PART_BYTES * (index % world.part_count)) + 0x70) =
          world.animations + (ANIMATION_STRIDE * ((index / 3) % 7));
    }
    At<uint32_t>(world.node, NODE_CACHE + 0x10) = 100;
  });
  const Call once = {.first = 0, .end = std::min(world.list_count, world.part_count)};
  bool same = true;
  std::vector<std::vector<uint8_t>> modes;
  for (uint32_t mode = 0; mode < 4; ++mode) {
    // Places of this size are no whole floats: the thread's rounding mode shows in them.
    world.mxcsr = 0x1f80 | (mode << 13);
    modes.push_back(RunCall(world, once, WHO_GAME).bytes);
    Set({});
    same = same && modes.back() == RunCall(world, once, WHO_OURS).bytes;
  }
  Expect(same && modes[0] != modes[1] && modes[1] != modes[2], "a place of all ones, in every rounding mode: the game's bytes");
  const Result twice = RunCall(world, once, WHO_GAME);
  Set({.check = true});
  ResetCheck();
  Expect(Same(twice, RunCall(world, once, WHO_OURS), true) && log_lines.empty() && pack_rows::check.calls == 1,
         "check mode: an animation placed twice in one call is put back in order");
}

// A helper that loses its core inside a piece: main lends its priority, once, and takes it back.
void TestLend() {
  std::mt19937 random(17);
  World world = MakeWorld({.parts = 8000, .animations = 800, .textures = 1}, &random);
  while (world.list_count < 8000) world = MakeWorld({.parts = 8000, .animations = 800, .textures = 1}, &random);
  const Call all = {.first = 0, .end = world.list_count};
  const Result game = RunCall(world, all, WHO_GAME);
  uint32_t same = 0;
  uint32_t lent = 0;
  uint32_t normal = 0;
  uint32_t unlent = 0;
  uint32_t given_back = 0;
  uint64_t most_lends = 0;
  static bool back_in_time;
  constexpr uint32_t ROUNDS = 42;
  for (uint32_t round = 0; round < ROUNDS; ++round) {
    for (const pack_rows::WaitArm arm : {pack_rows::WAIT_LEND, pack_rows::WAIT_ONLY}) {
      Set({.keep = round % 4 == 3, .wait_arm = arm});
      pack_rows::times = {};
      raised_priority.store(THREAD_PRIORITY_NORMAL);
      // ENTER: a helper that comes late and has only to leave; block is then its index.
      constexpr std::array<pack_rows::PausePoint, 3> POINTS = {pack_rows::PAUSE_WRITE, pack_rows::PAUSE_GATHER, pack_rows::PAUSE_ENTER};
      slow = {.point = static_cast<int>(POINTS[round % POINTS.size()]),
              .block = 1 + (round / 3 % 2),
              .microseconds = 5000,
              .sleeps = true};
      // Main has the block it waited for and goes on: the loan is over, long before the job is.
      back_in_time = false;
      at_piece = [](pack_rows::PausePoint point, uint32_t block) {
        if (slow.point != pack_rows::PAUSE_GATHER || point != pack_rows::PAUSE_PLACE || block != slow.block) return;
        for (const uint64_t end = GetTickCount64() + 500; !back_in_time && GetTickCount64() < end;) {
          back_in_time = PrioritiesNormal();
        }
      };
      same += ((game == RunCall(world, all, WHO_OURS)) ? 1 : 0);
      normal += (PrioritiesNormal() ? 1 : 0);
      given_back += ((slow.point != pack_rows::PAUSE_GATHER || back_in_time) ? 1 : 0);
      if (slow.point == pack_rows::PAUSE_GATHER) most_lends = std::max(most_lends, pack_rows::times.lends);
      const bool was_lent = pack_rows::times.lends != 0 && raised_priority.load() == THREAD_PRIORITY_HIGHEST;
      if (arm == pack_rows::WAIT_LEND) {
        lent += (was_lent ? 1 : 0);
      } else {
        unlent += ((pack_rows::times.lends == 0) ? 1 : 0);
      }
    }
  }
  std::printf("  lend: main lent its priority in %u of %u rounds with a sleeping helper, at most %llu times beside a sleeping gather\n",
              lent, ROUNDS, most_lends);
  Expect(same == 2 * ROUNDS, "lend: the game's bytes with a helper asleep inside a piece");
  Expect(lent != 0 && unlent == ROUNDS, "lend: a sleeping helper runs at the highest priority in its arm alone");
  Expect(given_back == 2 * ROUNDS, "lend: a helper gives the priority back with the piece, not at the job's end");
  // One loan for the sleeper and some for helpers that lost their core; a helper that only looks for work would get and
  // return it hundreds of times in the 5 ms.
  Expect(most_lends <= 50, "lend: only a thread that holds a piece gets the priority");
  Expect(normal == 2 * ROUNDS, "lend: every pool thread is back at normal priority after the call");
}

// Main loses its core between the raise and its mark. Here main raises the helpers in the open job and leaves the mark out:
// each goes back by itself, but not in the arm that raises them for good.
void TestRaiseWithoutMark() {
  std::mt19937 random(23);
  World world = MakeWorld({.parts = 8000, .animations = 800, .textures = 1}, &random);
  while (world.list_count < 8000) world = MakeWorld({.parts = 8000, .animations = 800, .textures = 1}, &random);
  const Call all = {.first = 0, .end = world.list_count};
  const Result game = RunCall(world, all, WHO_GAME);
  static uint32_t raised;
  static uint32_t went_back;
  static uint32_t kept;
  uint32_t same = 0;
  constexpr uint32_t ROUNDS = 10;
  for (const pack_rows::WaitArm arm : {pack_rows::WAIT_LEND, pack_rows::WAIT_RAISED}) {
    raised = went_back = kept = 0;
    for (uint32_t round = 0; round < ROUNDS; ++round) {
      Set({.wait_arm = arm});
      at_piece = [](pack_rows::PausePoint point, uint32_t block) {
        if (point != pack_rows::PAUSE_PLACE || block != 1) return;
        const bool lends = pack_rows::state.wait_arm == pack_rows::WAIT_LEND;
        const int priority = (lends ? THREAD_PRIORITY_HIGHEST : THREAD_PRIORITY_ABOVE_NORMAL);
        std::vector<HANDLE> threads;
        for (uint32_t index = 0; index < pack_rows::state.helper_count; ++index) {
          const auto& inside = pack_rows::helpers[index].inside;
          for (const uint64_t end = GetTickCount64() + 200; !inside.load() && GetTickCount64() < end;) Sleep(0);
          // One that is inside stays until main goes on.
          if (!inside.load()) continue;
          threads.push_back(node_clears::state.threads[index]);
          SetThreadPriority(threads.back(), priority);
        }
        const auto all_at = [&](int wanted) {
          return std::ranges::all_of(threads, [&](HANDLE thread) { return GetThreadPriority(thread) == wanted; });
        };
        for (const uint64_t end = GetTickCount64() + (lends ? 500 : 20);
             (!lends || !all_at(THREAD_PRIORITY_NORMAL)) && GetTickCount64() < end;) {
          _mm_pause();
        }
        raised += static_cast<uint32_t>(threads.size());
        went_back += (all_at(THREAD_PRIORITY_NORMAL) ? 1 : 0);
        kept += (all_at(priority) ? 1 : 0);
        for (HANDLE thread : threads) SetThreadPriority(thread, THREAD_PRIORITY_NORMAL);
      };
      same += ((game == RunCall(world, all, WHO_OURS)) ? 1 : 0);
    }
    if (arm == pack_rows::WAIT_LEND) {
      Expect(raised != 0 && went_back == ROUNDS, "lend: a helper raised without the mark goes back by itself");
    } else {
      Expect(raised != 0 && kept == ROUNDS, "lend: the arm that raises the helpers for good keeps them raised");
    }
  }
  Expect(same == 2 * ROUNDS, "lend: the game's bytes with helpers raised without the mark");
  Set({});
}

// The mark that main sets once it has its core again finds the helper at normal priority. Here a helper marks itself so in
// its piece and sleeps: main raises it all the same.
void TestMarkBehindTheWayBack() {
  std::mt19937 random(29);
  World world = MakeWorld({.parts = 8000, .animations = 800, .textures = 1}, &random);
  while (world.list_count < 8000) world = MakeWorld({.parts = 8000, .animations = 800, .textures = 1}, &random);
  const Call all = {.first = 0, .end = world.list_count};
  const Result game = RunCall(world, all, WHO_GAME);
  static std::atomic<bool> once;
  static std::atomic<uint32_t> marked;
  static std::atomic<uint32_t> raised;
  marked = raised = 0;
  uint32_t same = 0;
  uint32_t normal = 0;
  constexpr uint32_t ROUNDS = 20;
  for (uint32_t round = 0; round < ROUNDS; ++round) {
    Set({});
    once = true;
    at_piece = [](pack_rows::PausePoint point, uint32_t /*block*/) {
      if (point != pack_rows::PAUSE_GATHER || GetCurrentThreadId() == main_thread || !once.exchange(false)) return;
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
      for (uint32_t index = 0; index < node_clears::state.pool_threads; ++index) {
        if (GetThreadId(node_clears::state.threads[index]) == GetCurrentThreadId()) pack_rows::helpers[index].lent.store(true);
      }
      ++marked;
      // Main waits for this block as soon as it gets there.
      for (const uint64_t end = GetTickCount64() + 200; GetTickCount64() < end;) {
        Sleep(1);
        if (GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_NORMAL) continue;
        ++raised;
        return;
      }
    };
    same += ((game == RunCall(world, all, WHO_OURS)) ? 1 : 0);
    normal += (PrioritiesNormal() ? 1 : 0);
  }
  Expect(marked != 0 && raised == marked, "lend: a helper with an old mark at normal priority is raised");
  Expect(same == ROUNDS && normal == ROUNDS, "lend: the game's bytes and normal priorities behind an old mark");
  Set({});
}

// No helper stays inside beside the upload once nothing is open.
uint32_t helpers_left = 0;
void WaitUntilAlone() {
  for (const uint64_t end = GetTickCount64() + 500; GetTickCount64() < end;) {
    if (std::ranges::none_of(pack_rows::helpers, [](const auto& helper) { return helper.inside.load(); })) {
      ++helpers_left;
      return;
    }
    Sleep(0);
  }
}
void TestLeaves() {
  std::mt19937 random(19);
  World world = MakeWorld({.parts = 9000, .animations = 900, .textures = 1}, &random);
  world.uploads = true;
  world.fail_at = world.nested_at = ~uint64_t{0};
  world.views.clear();
  const Result game = Run(world, WHO_GAME);
  bool same = true;
  for (const bool keep : {false, true}) {
    helpers_left = 0;
    Set({.keep = keep});
    upload.inside = &WaitUntilAlone;
    const Result ours = Run(world, WHO_OURS);
    same = same && game == ours && helpers_left == ours.uploads && ours.uploads != 0;
  }
  Expect(same, "leaves: the helpers leave the job during the upload, in both forms");
}

// A list of more than the ring holds, no views, and a first texture whose rows end in one of the first blocks: the frame's
// loop calls the pack twice, the second time from the middle of that block on.
World TwoCalls(std::mt19937* random, bool uploads, uint32_t rows, uint32_t* stop) {
  const Shape shape = {.parts = 24000, .animations = 1500, .textures = 2};
  World world = MakeWorld(shape, random);
  while (world.list_count < 45000) world = MakeWorld(shape, random);
  world.views.clear();
  world.frames = 1;
  world.uploads = uploads;
  world.nested_at = world.fail_at = ~uint64_t{0};
  Edit(&world, [&] {
    At<uint32_t>(At<uint8_t**>(world.node, NODE_CACHE + 8)[0], 8) = rows;
    // With uploads on the loop starts one texture further than this word says.
    At<uint32_t>(world.node, NODE_CACHE + 0x34) = (uploads ? 1 : 0);
  });
  *stop = static_cast<uint32_t>(RunCall(world, {.first = 0, .end = world.list_count}, WHO_GAME).answers[0]);
  return world;
}

// The same with the first stop in block 66: an animation wider than a row comes there for the first time, and the texture's
// rows end with the one in use.
World LateStop(std::mt19937* random, uint32_t* stop) {
  World world = TwoCalls(random, true, 512, stop);
  constexpr uint32_t STOP = (66 * pack_rows::BLOCK_PARTS) + 100;
  Edit(&world, [&] {
    std::ranges::replace(std::span(ListOf(world), world.list_count), world.parts, world.parts + PART_BYTES);
    for (uint32_t index = 0; index < world.part_count; ++index) {
      uint8_t*& animation = At<uint8_t*>(world.parts + (PART_BYTES * index), 0x70);
      animation += ((animation == world.animations) ? ANIMATION_STRIDE : 0);
    }
    At<uint32_t>(world.animations, ANIMATION_BONES_AT) = 400;
    At<uint8_t*>(world.parts, 0x70) = world.animations;
    ListOf(world)[STOP] = world.parts;
  });
  const Result front = RunCall(world, {.first = 0, .end = STOP}, WHO_GAME);
  uint32_t rows = 0;
  for (uint32_t index = 1; index < world.animation_count; ++index) {
    const uint8_t* animation = &front.bytes[static_cast<size_t>(world.animations - arena) + (ANIMATION_STRIDE * index)];
    if (const auto place = *reinterpret_cast<const uint32_t*>(animation + 0x20); place != NONE) {
      rows = std::max(rows, (place / 768) + 1);
    }
  }
  Edit(&world, [&] { At<uint32_t>(At<uint8_t**>(world.node, NODE_CACHE + 8)[0], 8) = rows; });
  *stop = static_cast<uint32_t>(RunCall(world, {.first = 0, .end = world.list_count}, WHO_GAME).answers[0]);
  Expect(*stop == STOP, "keep: the late stop is where it was put");
  return world;
}

// The rest form (PackRowsKeep): the block two calls share, and what the next call may keep.
void TestKeep() {
  std::mt19937 random(31);
  uint32_t scenes = 0;
  bool same = true;
  static uint32_t stop;
  // R2: main is a whole ring further while the second half of the shared block is still being written back.
  for (uint32_t round = 0; round < 20; ++round) {
    const World world = TwoCalls(&random, false, 100 + (random() % 60), &stop);
    if (stop % pack_rows::BLOCK_PARTS == 0 || stop > 12 * pack_rows::BLOCK_PARTS) continue;
    ++scenes;
    const Result game = Run(world, WHO_GAME);
    Set({.keep = true});
    slow = {.point = pack_rows::PAUSE_WRITE, .block = stop / pack_rows::BLOCK_PARTS, .microseconds = 3000, .sleeps = true};
    same = same && game == Run(world, WHO_OURS);
  }
  Expect(same && scenes >= 10, "keep: a block shared by two calls stays in the ring until its last part is written back");
  // R7 and R6: call 1 ends with one gather half done and the three blocks behind it gathered. In call 2 main comes past
  // them alone (R7), or a helper has written the first of them back before anybody claims the next one (R6). Behind
  // block 64, where a slot has to be free.
  same = true;
  static std::atomic<bool> second;
  static std::atomic<bool> let_in;
  static bool with_helper;
  for (uint32_t round = 0; round < 10; ++round) {
    const World world = LateStop(&random, &stop);
    const Result game = Run(world, WHO_GAME);
    Set({.keep = true});
    second.store(false);
    let_in.store(false);
    with_helper = round % 2 == 0;
    upload.inside = [] { second.store(true); };
    at_piece = [](pack_rows::PausePoint point, uint32_t block) {
      const uint32_t half = (stop / pack_rows::BLOCK_PARTS) + 2;
      const bool on_pool = GetCurrentThreadId() != main_thread;
      const auto wait_for = [](auto&& done) {
        for (const uint64_t end = GetTickCount64() + 200; !done() && GetTickCount64() < end;) _mm_pause();
      };
      const auto is_at = [](const auto& flags, uint32_t of_block) {
        return flags[of_block % pack_rows::RING_SLOTS].block.load() == of_block + 1;
      };
      if (!second.load()) {
        if (point == pack_rows::PAUSE_GATHER && on_pool && (block == half || block > half + 3)) {
          wait_for([] { return pack_rows::job.closing.load(); });
        } else if (point == pack_rows::PAUSE_PLACE && block == half - 2) {
          wait_for([&] {
            return is_at(pack_rows::ring.gathered, half + 1) && is_at(pack_rows::ring.gathered, half + 2)
                   && is_at(pack_rows::ring.gathered, half + 3);
          });
        }
      } else if (point == pack_rows::PAUSE_ENTER) {
        while (!pack_rows::job.stopped.load() && !let_in.load()) _mm_pause();
      } else if (with_helper && point == pack_rows::PAUSE_PLACE && block == half + 3) {
        let_in.store(true);
        wait_for([&] { return is_at(pack_rows::ring.written, half + 1); });
      }
    };
    same = same && game == Run(world, WHO_OURS);
  }
  Expect(same, "keep: a block that is gathered already is passed over, by main alone and behind a write-back");
  // R5: the cursor moved between the two calls by more than a block, forward and back.
  same = true;
  for (const int32_t step : {1700, 5000, -300}) {
    for (uint32_t round = 0; round < 4; ++round) {
      const World world = TwoCalls(&random, true, 200, &stop);
      static int32_t cursor_step;
      static bool moved;
      cursor_step = step;
      const auto move_cursor = [] {
        if (std::exchange(moved, true)) return;
        At<uint32_t>(running->node, NODE_CURSOR) += static_cast<uint32_t>(cursor_step);
      };
      Set({.keep = true});
      upload.inside = move_cursor;
      moved = false;
      const Result game = Run(world, WHO_GAME);
      moved = false;
      same = same && game == Run(world, WHO_OURS);
    }
  }
  Expect(same, "keep: a cursor that was moved between two calls empties the ring");
  // R5: a frame that placed nothing (its first animation is wider than a row, and there is one row) leaves the cursor at
  // the next frame's start; the soldiers have changed since.
  same = true;
  for (uint32_t round = 0; round < 20; ++round) {
    World world = MakeWorld({.parts = 3000, .animations = 400, .textures = 1, .rows = 1}, &random);
    world.views.clear();
    world.uploads = false;
    world.frames = 6;
    world.nested_at = ~uint64_t{0};
    // Every second animation is too wide, so a frame's first part changes between the two kinds.
    Edit(&world, [&] {
      for (uint32_t index = 0; index < world.animation_count; index += 2) {
        At<uint32_t>(world.animations, (ANIMATION_STRIDE * index) + ANIMATION_BONES_AT) = 400;
      }
      std::fill_n(ListOf(world), 3, world.parts);
      At<uint8_t*>(world.parts, 0x70) = world.animations;
    });
    world.first_part_changes = true;
    const Result game = Run(world, WHO_GAME);
    Set({.keep = true});
    same = same && game == Run(world, WHO_OURS);
  }
  Expect(same, "keep: a new frame's call gathers again, also when the last frame placed nothing");
}

// R11: a pack inside the upload over the parts of the open job, while a helper is still inside a write-back. In every
// second round of one part alone, whose animation is wider than a row: the hook's cure packs it, the game would not.
void TestNested() {
  std::mt19937 random(37);
  bool same = true;
  bool cured = true;
  uint32_t nested = 0;
  for (uint32_t round = 0; round < 40; ++round) {
    World world = MakeWorld({.parts = 6000, .animations = 600, .textures = 2}, &random);
    if (world.list_count < 5000) continue;
    ++nested;
    world.views.clear();
    world.frames = 1;
    world.uploads = true;
    world.fail_at = ~uint64_t{0};
    world.nested_at = 0;
    world.nested_first = 0;
    world.nested_texture = 0;  // the frame's own call is in texture 1
    const bool last_part = round % 2 == 1;
    if (last_part) {
      world.nested_first = world.list_count - 1;
      Edit(&world, [&] { At<uint32_t>(At<uint8_t*>(ListOf(world)[world.nested_first], 0x70), ANIMATION_BONES_AT) = 400; });
    }
    const Result game = Run(world, WHO_GAME);
    // An upload of its own: the part was packed.
    cured = cured && (!last_part || game.uploads == 2);
    Set({.keep = round % 4 < 2});
    slow = {.point = pack_rows::PAUSE_WRITE, .block = static_cast<uint32_t>(round % 4), .microseconds = 5000, .sleeps = true};
    same = same && game == Run(world, WHO_OURS);
  }
  Expect(same && nested >= 10, "nested: a call inside the upload waits for the helpers before it writes the same parts");
  Expect(cured, "nested: one part whose animation is wider than a row is packed");
}

// Enter and leave: a helper that read `open` just before main shut the job. It has shown its flag by then, so main waits for it: the
// first steps of the next call (block numbers from 0 again, `stopped` still set) never meet a helper of this one.
void TestLateHelper() {
  std::mt19937 random(41);
  World world = MakeWorld({.parts = 3000, .animations = 300, .textures = 1}, &random);
  while (world.list_count < 3000) world = MakeWorld({.parts = 3000, .animations = 300, .textures = 1}, &random);
  const Call all = {.first = 0, .end = world.list_count};
  const Result game = RunCall(world, all, WHO_GAME);
  static std::atomic<bool> entered;
  static std::atomic<bool> main_out;
  bool same = true;
  uint32_t rounds_held = 0;  // on a full PC a helper may come too late to be held
  for (uint32_t round = 0; round < 20; ++round) {
    Set({});
    entered.store(false);
    main_out.store(false);
    at_piece = [](pack_rows::PausePoint point, uint32_t /*index*/) {
      if (point == pack_rows::PAUSE_ENTER && !entered.exchange(true)) {
        for (const uint64_t end = GetTickCount64() + 40; !main_out.load() && GetTickCount64() < end;) _mm_pause();
      } else if (point == pack_rows::PAUSE_PLACE) {
        for (const uint64_t end = GetTickCount64() + 200; !entered.load() && GetTickCount64() < end;) _mm_pause();
      }
    };
    same = same && game == RunCall(world, all, WHO_OURS);
    rounds_held += (entered.load() ? 1 : 0);
    pack_rows::job.next_write.store(0);
    DWORD old = 0;
    VirtualProtect(arena, heap_at, PAGE_NOACCESS, &old);
    main_out.store(true);
    Sleep(5);
    VirtualProtect(arena, heap_at, PAGE_READWRITE, &old);
  }
  Expect(same && rounds_held != 0, "late helper: main waits for a helper that has read the open job");
}

// A helper woken for a call with three helpers that comes to the next one, which has one: it stays out, or main waits
// for it.
void TestFewerHelpers() {
  std::mt19937 random(43);
  World world = MakeWorld({.parts = 3000, .animations = 300, .textures = 1}, &random);
  while (world.list_count < 3000) world = MakeWorld({.parts = 3000, .animations = 300, .textures = 1}, &random);
  const Call all = {.first = 0, .end = world.list_count};
  const Result game = RunCall(world, all, WHO_GAME);
  static std::atomic<int> step;  // 1: helper 2 is held, 2: let in, 3: it left or took a piece, 4: main is out
  static std::atomic<DWORD> held;
  const auto wait_for = [](int wanted, uint64_t milliseconds) {
    for (const uint64_t end = GetTickCount64() + milliseconds; step.load() < wanted && GetTickCount64() < end;) _mm_pause();
  };
  static auto wait = wait_for;
  bool same = true;
  uint32_t rounds_held = 0;
  for (uint32_t round = 0; round < 20; ++round) {
    Set({});
    step.store(0);
    held.store(0);
    at_piece = [](pack_rows::PausePoint point, uint32_t block) {
      if (point == pack_rows::PAUSE_WAKE && block == 2 && step.load() == 0) {
        held.store(GetCurrentThreadId());
        step.store(1);
        wait(2, 1000);
      } else if (point == pack_rows::PAUSE_PLACE && block == 0) {
        wait(1, 200);
      }
    };
    same = same && game == RunCall(world, all, WHO_OURS);
    if (step.load() != 1) continue;
    ++rounds_held;
    pack_rows::state.helper_count = 1;
    at_piece = [](pack_rows::PausePoint point, uint32_t block) {
      if (point == pack_rows::PAUSE_PLACE && block == 1) {
        step.store(2);
        wait(3, 20);
      } else if (GetCurrentThreadId() == held.load() && (point == pack_rows::PAUSE_GATHER || point == pack_rows::PAUSE_WRITE)) {
        step.store(3);
        wait(4, 100);
      }
    };
    same = same && game == RunCall(world, all, WHO_OURS);
    DWORD old = 0;
    VirtualProtect(arena, heap_at, PAGE_NOACCESS, &old);
    step.store(4);
    Sleep(2);
    VirtualProtect(arena, heap_at, PAGE_READWRITE, &old);
  }
  Expect(same && rounds_held != 0, "fewer helpers: main waits for one that comes late, whatever the count is now");
}

// The code the row rests on: each range, the push's record copy and the loop's top.
void TestCode(const LoaderApi& api) {
  const Site& push = SITES[LABEL_STLF_34F37F6];
  const auto byte = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  const auto refused = [&](bool perffix, const uint8_t* push_bytes) {
    log_lines.clear();
    return !pack_rows::CheckGameCode(perffix, push_bytes, api) && log_lines.size() == 1
           && log_lines[0].starts_with("renodx_attila64: pack rows: game code differs (");
  };
  const auto passes = [&](bool perffix, const uint8_t* push_bytes) {
    log_lines.clear();
    return pack_rows::CheckGameCode(perffix, push_bytes, api) && log_lines.empty();
  };
  Expect(passes(false, nullptr) && passes(true, nullptr), "code: the game's file is the code that was read");
  bool seen = true;
  for (const battle_step::CodeRange& range : pack_rows::CODE_RANGES) {
    for (const uint32_t offset : {0u, range.length - 1}) {
      *byte(range.address + offset) ^= 1;
      seen = seen && refused(true, nullptr);
      *byte(range.address + offset) ^= 1;
    }
  }
  Expect(seen, "code: a changed byte in any range is seen, one line");
  // Our own call in the push, written and not.
  std::array<uint8_t, 7> game_push = {};
  std::memcpy(game_push.data(), byte(push.address), game_push.size());
  const std::array<uint8_t, 7> own_call = {0xe8, 0x12, 0x34, 0x56, 0x02, 0x66, 0x90};
  Expect(push.length == own_call.size() && refused(false, own_call.data()), "code: our call is gone from the push");
  std::memcpy(byte(push.address), own_call.data(), own_call.size());
  Expect(passes(false, own_call.data()) && refused(false, nullptr), "code: our call in the push, known and foreign");
  std::memcpy(byte(push.address), game_push.data(), game_push.size());
  // PerfFix's two forms: a jump in front of the loop's top, or behind its first instruction.
  std::array<uint8_t, 7> game_top = {};
  std::memcpy(game_top.data(), byte(pack_rows::LOOP_TOP), game_top.size());
  void* outside = FakeCodeNearGame(16);
  const auto jump = [&](uint32_t offset, uintptr_t target) {
    std::memcpy(byte(pack_rows::LOOP_TOP), game_top.data(), game_top.size());
    const uintptr_t at = pack_rows::LOOP_TOP + offset;
    const auto distance = static_cast<int32_t>(target - (at + 5));
    *byte(at) = 0xe9;
    std::memcpy(byte(at + 1), &distance, sizeof(distance));
  };
  for (const uint32_t offset : {0u, 2u}) {
    jump(offset, reinterpret_cast<uintptr_t>(outside));
    Expect(passes(true, nullptr) && refused(false, nullptr), "code: PerfFix's jump passes with his module in, and only then");
    jump(offset, 0x3416e00);
    Expect(refused(true, nullptr), "code: a jump inside the game is not his");
  }
  jump(2, reinterpret_cast<uintptr_t>(outside));
  *byte(pack_rows::LOOP_TOP) ^= 1;
  Expect(refused(true, nullptr), "code: another first instruction in front of his jump");
  std::memcpy(byte(pack_rows::LOOP_TOP), game_top.data(), game_top.size());
  *byte(pack_rows::LOOP_TOP + 6) ^= 1;
  Expect(refused(true, nullptr), "code: a changed byte at the loop's top");
  std::memcpy(byte(pack_rows::LOOP_TOP), game_top.data(), game_top.size());
}

// The built DLL on the game's image. on: PackRows=1 with ParallelNodeClears=0; both: with the node clears row on, as
// shipped, on one pool; no-key: neither key, as at a player's first start; check: PackRows=2; plain: the game code row
// off, so the push has the game's own bytes; foreign: a byte of the push changed between init and the start; key-0:
// PackRows=0.
int TestDll(const LoaderApi& api, const wchar_t* dll_path, std::wstring_view variant) {
  std::mt19937 random(23);
  World world = MakeWorld({.parts = 1200, .animations = 150, .textures = 2}, &random);
  while (world.list_count < pack_rows::MIN_PARTS + 200) {
    world = MakeWorld({.parts = 1200, .animations = 150, .textures = 2}, &random);
  }
  const Call all = {.first = 0, .end = world.list_count};
  const Result game = RunCall(world, all, WHO_GAME);
  std::array<wchar_t, MAX_PATH> ini = {};
  GetModuleFileNameW(nullptr, ini.data(), MAX_PATH);
  std::wstring ini_path(ini.data());
  ini_path = ini_path.substr(0, ini_path.rfind(L'\\')) + L"\\ReShade.ini";
  DeleteFileW(ini_path.c_str());
  const auto key = [&](const wchar_t* section, const wchar_t* name, const wchar_t* value) {
    WritePrivateProfileStringW(section, name, value, ini_path.c_str());
  };
  const bool off = variant == L"key-0";
  const bool pack_alone = !off && variant != L"both" && variant != L"no-key";
  if (variant != L"no-key") {
    key(INI_VALUES_SECTION, INI_PACK_ROWS, (off ? L"0" : ((variant == L"check") ? L"2" : L"1")));
  }
  if (pack_alone) key(INI_VALUES_SECTION, INI_PARALLEL_NODE_CLEARS, L"0");
  key(INI_SECTION, pack_rows::INI_TIMES, L"1");
  if (variant == L"plain") key(INI_VALUES_SECTION, INI_FASTER_GAME_CODE, L"0");
  WriteTweakObjects();
  WriteLoaderGuards();
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  Expect(plugin.init(&api) == 0 && (plugin.block->rows_applied & RowBit(ROW_BONE_FLUSH)) != 0
             && LineWith("pack rows: PackRows 0 in [Attila64Plugin.Values], the game's own loop runs") == off
             && LineWith("pack rows") == off && LineWith("ParallelNodeClears 0") == pack_alone,
         "DLL: init puts the hook in; the row says something only when it is off");
  log_lines.clear();
  DeleteFileW(ini_path.c_str());
  const Site& push = SITES[LABEL_STLF_34F37F6];
  auto* const push_bytes = reinterpret_cast<uint8_t*>(uintptr_t{push.address});
  Expect((std::memcmp(push_bytes, push.window.data() + SITE_MARGIN, push.length) == 0) == (variant == L"plain"),
         "DLL: the game code row's call is in the push, but with its key 0");
  Expect(RunCall(world, all, WHO_GAME) == game, "DLL: before the game's start the call is the game's");
  if (variant == L"foreign") push_bytes[2] ^= 1;
  plugin.game_started(&api);
  if (variant == L"foreign") push_bytes[2] ^= 1;
  const bool on = !off && variant != L"foreign";
  Expect(std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("node clears: pool of ") != std::string::npos; }) <= 1,
         "DLL: one pool for both rows");
  Expect(LineWith("pack rows: on, ") == on && LineWith("pack rows: game code differs (0x34f37f6+0x7)") == (variant == L"foreign")
             && LineWith("node clears: pool of ") == (variant != L"foreign") && (!off || !LineWith("pack rows")),
         "DLL: the start's line, and a pool for the pack alone; none when neither row wants it");
  bool same = true;
  for (uint32_t turn = 0; turn < pack_rows::TIMES_CALLS; ++turn) {
    same = same && Same(game, RunCall(world, all, WHO_GAME), variant == L"check");
  }
  const std::string calls = std::to_string(pack_rows::TIMES_CALLS);
  Expect(same, "DLL: every call leaves the game's bytes");
  Expect(LineWith("pack rows: check: " + calls + " calls and ") == (variant == L"check")
             && LineWith("pack rows: " + calls + " calls, ") == (on && variant != L"check") && !LineWith("differs at"),
         "DLL: after the start the row takes the calls");
  for (const std::string& line : log_lines) {
    if (line.find("pack rows") != std::string::npos) std::printf("  %s\n", line.c_str());
  }
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return (hung.load() ? 124 : failures);
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  // The class the game runs in: below it, main gets no core for seconds beside a full PC, and that looks like a hang.
  // `own-class` keeps the starter's.
  if (argc <= 3 || std::wstring_view(argv[3]) != L"own-class") {
    SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
  }
  // Memory touched that must not be: a line that says where, then the process ends with the error.
  AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* error) -> LONG {
    if (error->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
      const auto at = static_cast<uintptr_t>(error->ExceptionRecord->ExceptionInformation[1]);
      std::printf("FAIL: access violation at %#llx (arena %+lld, dead page %+lld) by %s, code at exe %+lld\n",
                  static_cast<unsigned long long>(at), static_cast<long long>(at - reinterpret_cast<uintptr_t>(arena)),
                  static_cast<long long>(at - reinterpret_cast<uintptr_t>(dead_page)),
                  ((GetCurrentThreadId() == main_thread) ? "main" : "another thread"),
                  static_cast<long long>(error->ContextRecord->Rip - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))));
      TerminateProcess(GetCurrentProcess(), EXCEPTION_ACCESS_VIOLATION);
    }
    return EXCEPTION_CONTINUE_SEARCH;
  });
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  with_game = argc > 1;
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  main_thread = GetCurrentThreadId();
  battle_core::state.drawing_tid = main_thread;
  ticks_a_second = [] {
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    return frequency.QuadPart;
  }();
  arena = static_cast<uint8_t*>(VirtualAlloc(nullptr, ARENA_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  dead_page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS));
  texture_table.fill(nullptr);
  texture_table[0xd8 / 8] = reinterpret_cast<void*>(&TextureRows);
  device_table.fill(nullptr);
  device_table[0x50 / 8] = reinterpret_cast<void*>(&Map);
  device_table[0x58 / 8] = reinterpret_cast<void*>(&Unmap);
  // A hang of a run is a failure. What it says then tells a lock-up (the same numbers later, the threads busy) from a
  // thread without a core (it ran for 0 ms).
  HANDLE main_handle = nullptr;
  DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &main_handle, 0, FALSE, DUPLICATE_SAME_ACCESS);
  std::thread([main_handle] {
    for (;;) {
      Sleep(100);
      const uint64_t started = run_started.load();
      if (started == 0 || GetTickCount64() - started <= HANG_MS) continue;
      hung.store(true);
      std::printf("FAIL: a run did not end in %llu ms\n", HANG_MS);
      for (uint32_t look = 0; look < 4; ++look) {
        const auto& job = pack_rows::job;
        std::printf("  %llu ms%s: %u blocks from part %u, main at %u, gather %u, write %u, placed %u, stop %u, stopped %d, closing %d, "
                    "open %d; ran ms main %llu",
                    GetTickCount64() - started, ((run_started.load() == started) ? "" : " (it has ended)"), job.blocks, job.base,
                    job.main_block.load(), job.next_gather.load(), job.next_write.load(), job.placed.load(), job.stop,
                    job.stopped.load(), job.closing.load(), job.open.load(), RanMs(main_handle));
        for (uint32_t index = 0; index < node_clears::state.pool_threads; ++index) {
          std::printf(", helper %llu%s", RanMs(node_clears::state.threads[index]),
                      (pack_rows::helpers[index].inside.load() ? " (inside)" : ""));
        }
        std::printf("\n");
        Sleep(1500);
      }
      ExitProcess(124);
    }
  }).detach();

  if (with_game) {
    GameImage image;
    if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  }
  WriteJump(GAME_MALLOC, reinterpret_cast<void*>(&GameMalloc));
  WriteJump(GAME_FREE, reinterpret_cast<void*>(&GameFree));
  WriteJump(GAME_DEVICE_TEXTURE, reinterpret_cast<void*>(&DeviceTexture));
  WriteJump(GAME_UPLOAD_BODY, reinterpret_cast<void*>(&UploadBody));
  if (with_game) {
    if (argc > 4 && std::wstring_view(argv[2]) == L"dll") return TestDll(api, argv[3], argv[4]);
    TestCode(api);
    const std::array<uint8_t, 5> entry = {0x55, 0x41, 0x57, 0x41, 0x56};
    originals[LABEL_PACK_ENTRY] = FakeHook(GAME_PACK, entry.data(), static_cast<int>(entry.size()),
                                           reinterpret_cast<void*>(&PackEntry));
    log_lines.clear();
    Expect(originals[LABEL_PACK_ENTRY] != nullptr && pack_rows::CheckGameCode(false, nullptr, api),
           "code: passes with our hook in");
    if (originals[LABEL_PACK_ENTRY] == nullptr) return failures;
  } else {
    originals[LABEL_PACK_ENTRY] = reinterpret_cast<void*>(&ReferencePack);
    WriteJump(GAME_PACK, reinterpret_cast<void*>(&PackEntry));
    WriteJump(GAME_PUSH, reinterpret_cast<void*>(&ReferencePush));
    WriteJump(GAME_VIEW_LOOP, reinterpret_cast<void*>(&ReferenceViewLoop));
    WriteJump(GAME_PREPARE, reinterpret_cast<void*>(&ReferencePrepare));
  }
  const uint32_t rounds = (argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 100000;
  if (with_game) {
    // The referee of a run without the game's file against the game.
    std::mt19937 random(3);
    uint32_t wrong = 0;
    for (uint32_t round = 0; round < 2000; ++round) {
      const World world = MakeWorld(RandomShape(&random), &random);
      const Result game = Run(world, WHO_GAME);
      void* const game_pack = std::exchange(originals[LABEL_PACK_ENTRY], reinterpret_cast<void*>(&ReferencePack));
      const Result copy = Run(world, WHO_GAME);
      originals[LABEL_PACK_ENTRY] = game_pack;
      wrong += ((game == copy) ? 0 : 1);
    }
    Expect(wrong == 0, "the loop's copy is the game's");
  }
  log_lines.clear();
  node_clears::state.help = &pack_rows::Help;
  node_clears::StartPool(api);
  pack_rows::state.check = true;
  uncured_pack = reinterpret_cast<PackFn>(originals[LABEL_PACK_ENTRY]);
  pack_rows::Start(uncured_pack, api);
  originals[LABEL_PACK_ENTRY] = reinterpret_cast<void*>(&RefereePack);
  Expect(node_clears::state.pool_threads >= 2 && LineWith("pack rows: on, ") && LineWith(", wait arm 2, check"),
         "the pool is up, the row's line");
  if (node_clears::state.pool_threads == 0) return failures + 1;
  pack_rows::state.main_tid.store(0);
  pack_rows::state.pause = &Pause;
  if (with_game) TestRefusedMap();
  TestStaysOut();
  TestBadPart();
  TestCheckMode();
  TestUnreached();
  TestLeaves();
  TestKeep();
  TestNested();
  TestLateHelper();
  TestFewerHelpers();
  TestLend();
  TestRaiseWithoutMark();
  TestMarkBehindTheWayBack();
  TestRing(40);
  TestRandom(rounds, 1222);
  std::printf("%s: %d checks, %d failure(s)%s\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures,
              (with_game ? "" : ", without the game's file"));
  if (hung.load()) return 124;
  return ((with_game || failures != 0) ? failures : EXIT_SKIPPED);
}
