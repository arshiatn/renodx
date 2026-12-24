/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The node clears row (node_clears.hpp, through its hook in hooks.hpp) against the game's scene-node clear: both run
// on the same fake node, lists and meshes in the game's layout and must leave the same memory, byte for byte, with the
// same waits and merges in the same order.
// - Without the game file: the game's function is this file's own copy of its loop (its own literals), and the wait,
//   the merge and the three reviewed clears are fakes at the game's addresses.
// - With the game file: every code range's hash, the table words and instruction operands the row's constants come
//   from, then the game's own function as the referee (its real clears and merges), and last the built DLL on the
//   mapped file: before the game's start, after it, and after a start whose code check does not hold or that finds
//   too few CPUs for a pool.
// One arena at fixed addresses holds everything a run writes: it is restored from the case's seed before every run
// and compared whole after it. In a list that must split, each mesh's fields lie on a guard page: the main thread's
// first touch of one waits until a pool thread has touched one of that list, so a split that was not published, or a
// pool that does no work, ends at the watchdog instead of passing by luck.
// node_clears_test.exe <renodx_attila64.dll> [<game ELF> [stand-down | no-pool | pool-of-2 | key-0]]; exit code =
// failures, 77
// with none when the game-file part did not run, 124 when a case hung.

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../hooks.hpp"
#include "../plugin_block.h"
#include "fake_loader.hpp"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::test;
using battle_step::At;
using node_clears::GameCallFn;

// The game's layout once more, as this file's own literals: the row's constants are what is under test.
struct TestBlock {
  uint32_t flag = 0;
  uint32_t group = 0;
  uint32_t list = 0;
};
constexpr uint32_t BLOCKS = 11;
constexpr std::array<TestBlock, BLOCKS> TEST_BLOCKS = {{
    {0xbd8, 0xbb8, 0xbc8}, {0xc00, 0xbe0, 0xbf0}, {0xd68, 0xd48, 0xd58}, {0xc28, 0xc08, 0xc18},
    {0xc50, 0xc30, 0xc40}, {0xc78, 0xc58, 0xc68}, {0xca0, 0xc80, 0xc90}, {0xcc8, 0xca8, 0xcb8},
    {0xcf0, 0xcd0, 0xce0}, {0xd18, 0xcf8, 0xd08}, {0xd40, 0xd20, 0xd30},
}};
constexpr uintptr_t GAME_NODE_CLEAR = 0x33f6f10;
constexpr uintptr_t GAME_WAIT = 0x30620f0;
constexpr uintptr_t GAME_LIST_MERGE = 0x354aca0;
constexpr uintptr_t GAME_FLAG = 0x4c03918;
constexpr size_t CLEAR_SLOT = 0x268 / 8;
constexpr uint32_t VIEWS = 23;
constexpr uint32_t PARTS = 3;
// A mesh type: its clear, its first view list, its re-arm word (the byte follows it), and its pool's globals: the
// source pointer (the copy goes 8 bytes after it, the count 0x3c, the table pointer 0x40) and the block's dword.
struct TestType {
  uintptr_t clear = 0;
  uint32_t views = 0;
  uint32_t rearm = 0;
  uintptr_t pool = 0;
  uint32_t pool_block_word = 0;
};
constexpr std::array<TestType, 3> TEST_TYPES = {{
    {0x3418500, 0x3a8, 0x3a0, 0x52700d8, 0xf80},
    {0x3512200, 0x358, 0x350, 0x525be80, 0xfa8},
    {0x35170d0, 0x358, 0x350, 0x526ff10, 0xfc8},
}};
constexpr size_t POOL_GLOBALS_BYTES = 0x48;
constexpr uint32_t POOL_TABLE_COUNT = 5;
constexpr uint32_t OTHER_TYPE = 3;  // a mesh whose clear is a function of this file: a type not reviewed

// The fake tables: several per reviewed clear (the game's clears are shared by subclasses' tables), and one whose
// clear is this file's. Their slot holds the game's address in both parts.
constexpr uint32_t TABLES = 6;
constexpr std::array<uint32_t, TABLES> TABLE_TYPES = {0, 1, 2, 0, 1, OTHER_TYPE};
std::array<std::array<void*, CLEAR_SLOT + 1>, TABLES> tables = {};

// A mesh: two pages. Its table pointer and this file's own fields are the last bytes of the first page, everything
// the game's code or the row reads of it lies on the second (the gate's guard page), its part tables behind it.
constexpr size_t PAGE = 0x1000;
constexpr size_t MESH_HEAD = 0x40;
constexpr size_t MESH_CLEARS = 8;   // a uint32_t this file's clears count in
constexpr size_t MESH_BLOCK = 0xc;  // uint32_t
constexpr size_t MESH_INDEX = 0x10;
constexpr size_t MESH_TYPE = 0x14;
constexpr size_t MESH_FIELDS_BYTES = 0x800;

constexpr size_t ARENA_BYTES = size_t{208} << 20;
uint8_t* arena = nullptr;
size_t arena_used = 0;
// Per arena page: the block whose gate it belongs to, or -1.
std::vector<int8_t> page_gate;

enum Expected : uint8_t { EXPECT_ANY, EXPECT_SERIAL, EXPECT_SPLIT };
struct World {
  uint8_t* node = nullptr;
  uint8_t* inner_node = nullptr;  // an empty node, for an entry while a call runs
  std::array<uint8_t*, BLOCKS> lists = {};
  std::array<std::vector<uint8_t*>, BLOCKS> meshes;  // as the clears must meet them, in list order
  std::array<Expected, BLOCKS> expected = {};
  // The fake merge's swap (N2b): the block whose items and count it replaces, and what with.
  int swap_block = -1;
  uint8_t* swap_items = nullptr;
  uint32_t swap_count = 0;
  bool real = false;
  size_t used = 0;
  std::vector<uint8_t> seed;
  std::array<std::array<uint8_t, POOL_GLOBALS_BYTES>, 3> pool_seed = {};
};

struct Event {
  uint8_t wait = 0;  // 1 the wait, 0 the merge
  int8_t block = 0;
  uint8_t flag_seen = 0;
  uint16_t zeroed = 0;  // bit per block: its list's last field is zero
  bool operator==(const Event&) const = default;
};
struct Record {
  uint8_t* mesh = nullptr;
  DWORD thread = 0;
  uint32_t list_count = 0;  // the mesh's list's count when its clear ran
  uint32_t block = 0;
};
struct Result {
  std::vector<uint8_t> arena;
  std::array<std::array<uint8_t, POOL_GLOBALS_BYTES>, 3> pools = {};
  uint8_t flag = 0;
  std::vector<Event> events;
  std::vector<Record> records;
  uint32_t original_calls = 0;
  uint32_t splits = 0;
  uint64_t claim = 0;
  uint32_t done = 0;
  uint32_t dirty_on_pool = 0;
  std::array<bool, BLOCKS> pool_touched = {};
};

enum PauseMode : int { PAUSE_NONE, PAUSE_HOLD_ALL, PAUSE_STALE, PAUSE_FINISHED, PAUSE_WOKEN };
struct RunOptions {
  bool gate = true;
  bool reentry = false;    // this file's clears enter the hook again on the main thread
  bool slow_pool = false;  // they sleep 2 ms on a pool thread
  PauseMode pause = PAUSE_NONE;
};

LoaderApi api;
DWORD main_thread = 0;
const World* current = nullptr;
RunOptions options;
bool reference_mode = false;
std::atomic<uint32_t> original_calls = 0;
std::vector<Event> events;
std::vector<Record> records(1u << 18);
std::atomic<uint32_t> record_count = 0;
std::atomic<uint32_t> dirty_on_pool = 0;
struct Gate {
  std::atomic<bool> pool_touched = false;
  std::atomic<bool> main_passed = false;
};
std::array<Gate, BLOCKS> gates;
std::atomic<ULONGLONG> case_started = 0;
const char* case_name = "start";

// The held thread of the claim-word and wake cases (T) and its steps: 1 held at its first pause, 2 let go, 3 held
// again with the word it loaded while nothing could change it, 4 let go, 5 back at a pause.
std::atomic<int> pause_mode = PAUSE_NONE;
std::atomic<DWORD> held_thread = 0;
std::atomic<int> held_step = 0;
std::atomic<bool> release_first = false;
std::atomic<bool> release_second = false;
std::atomic<int> threads_held = 0;
std::atomic<uint32_t> publishes = 0;
std::atomic<bool> main_stalled_first = false;
std::atomic<bool> main_stalled_late = false;
// N11b: T's step when the main thread stopped waiting for it, right before it published the next split.
std::atomic<int> step_at_publish = 0;

void Begin(const char* name) {
  case_name = name;
  case_started.store(GetTickCount64());
}

void WaitFor(const std::function<bool()>& reached) {
  while (!reached()) {
    Sleep(0);
  }
}

// The same with a bound by the clock: true once reached, false when `limit_ms` passed first.
bool WaitFor(const std::function<bool()>& reached, ULONGLONG limit_ms) {
  for (const ULONGLONG start = GetTickCount64(); !reached();) {
    if (GetTickCount64() - start >= limit_ms) return false;
    Sleep(1);
  }
  return true;
}

// The seam of node_clears.hpp: 0 = a pool thread right after its load of the claim word, 1 = the main thread right
// before it publishes a split.
void Pause(uint32_t point) {
  const int mode = pause_mode.load();
  if (point == 1) {
    // N11b: at the second split of the call the held thread is let go of its first pause; its claim on the word it
    // holds fails, it loads the finished word of the first split and is held with it. Then it is let go while this
    // thread, with the next split written and not yet published, still waits: it must park.
    if (mode == PAUSE_FINISHED && publishes.fetch_add(1) == 1) {
      release_first.store(true);
      WaitFor([] { return held_step.load() == 3; });
      release_second.store(true);
      WaitFor([] { return held_step.load() == 5; }, 1000);
      step_at_publish.store(held_step.load());
    }
    // N19: the parked pool is woken without a split. Each thread loads the parking word, then the finished claim word
    // of the split before, and is held with them: the publish that follows wakes nobody. (Woken again and again: a
    // thread on its way to sleep is not woken by a wake before it.)
    if (mode == PAUSE_WOKEN && publishes.fetch_add(1) == 0) {
      WaitFor([] {
        WakeByAddressAll(&node_clears::state.phase);
        return held_step.load() == 1
               && static_cast<uint32_t>(threads_held.load()) + 1 == node_clears::state.pool_threads;
      });
    }
    return;
  }
  if (mode == PAUSE_HOLD_ALL) {
    ++threads_held;
    WaitFor([] { return pause_mode.load() != PAUSE_HOLD_ALL; });
    --threads_held;
    return;
  }
  if (mode != PAUSE_STALE && mode != PAUSE_FINISHED && mode != PAUSE_WOKEN) return;
  DWORD first = 0;
  const DWORD thread = GetCurrentThreadId();
  if (!held_thread.compare_exchange_strong(first, thread) && first != thread) {
    ++threads_held;
    WaitFor([mode] { return pause_mode.load() != mode; });
    --threads_held;
    return;
  }
  switch (held_step.load()) {
    case 0:
      held_step.store(1);
      WaitFor([] { return release_first.load(); });
      held_step.store(2);
      break;
    case 2:
      held_step.store(3);
      WaitFor([] { return release_second.load(); });
      held_step.store(4);
      break;
    case 4:  held_step.store(5); break;
    default: break;
  }
}

uint8_t* ListOf(uint32_t block) { return At<uint8_t*>(current->node, TEST_BLOCKS[block].list); }

// What this file's clears do before their work, whichever kind.
void OnClear(uint8_t* mesh) {
  const bool on_main = GetCurrentThreadId() == main_thread;
  const uint32_t block = At<uint32_t>(mesh, MESH_BLOCK);
  if (on_main) {
    const uint32_t chunk = At<uint32_t>(mesh, MESH_INDEX) / node_clears::CHUNK;
    const uint32_t chunks = (At<uint32_t>(ListOf(block), 0xc) + node_clears::CHUNK - 1) / node_clears::CHUNK;
    const int mode = options.pause;
    // N11 and N11b: the first clear waits until T is held at its first pause (the word it loaded then is an early
    // one of this split).
    if ((mode == PAUSE_STALE || mode == PAUSE_FINISHED) && !main_stalled_first.exchange(true)) {
      WaitFor([] { return held_step.load() >= 1; });
    }
    // N11: inside the chunk before the last, the claim word names the last chunk and only T is free to load it.
    if (mode == PAUSE_STALE && chunk == chunks - 2 && !main_stalled_late.exchange(true)) {
      release_first.store(true);
      WaitFor([] { return held_step.load() == 3; });
    }
    if (options.reentry) {
      NodeClearsEntry(current->inner_node);
    }
  } else if (options.slow_pool) {
    Sleep(2);
  }
  const uint32_t slot = record_count.fetch_add(1);
  records[slot] = {.mesh = mesh, .thread = GetCurrentThreadId(), .list_count = At<uint32_t>(ListOf(block), 0xc), .block = block};
}

// The three reviewed clears' model: what the game's clear writes to its mesh, and the same values into the type's pool
// (in the arena here). A dirty list on a pool thread is the one thing the row must never let happen.
void ModelClear(uint8_t* mesh, uint32_t type) {
  const TestType& kind = TEST_TYPES[type];
  bool dirty = false;
  for (uint32_t view = 0; view < VIEWS; ++view) {
    dirty = dirty || mesh[kind.views + 0x28 + (0x30 * view)] != 0;
  }
  if (dirty && GetCurrentThreadId() != main_thread) {
    ++dirty_on_pool;
  }
  OnClear(mesh);
  uint8_t* pool = At<uint8_t*>(current->node, 0x10 + (8 * type));
  At<uint64_t>(pool, 8) = At<uint64_t>(pool, 0);
  for (uint32_t entry = 0; entry < POOL_TABLE_COUNT; ++entry) {
    At<uint64_t>(pool, 0x40 + (8 * entry)) = 0;
  }
  for (uint32_t view = 0; view < VIEWS; ++view) {
    uint8_t* list = mesh + kind.views + (0x30 * view);
    At<uint32_t>(list, 0xc) = 0;
    for (uint32_t part = 0; part < At<uint32_t>(list, 0x1c); ++part) {
      At<uint32_t>(At<uint8_t*>(list, 0x20), 4 + (0x10 * part)) = 0;
    }
    list[0x28] = 0;
  }
  InterlockedExchange(reinterpret_cast<LONG*>(mesh + kind.rearm), 0);
  mesh[kind.rearm + 4] = 1;
  ++At<uint32_t>(mesh, MESH_CLEARS);
}
ATTILA64_GAME_CALL void FakeSoldierClear(void* mesh) noexcept { ModelClear(static_cast<uint8_t*>(mesh), 0); }
ATTILA64_GAME_CALL void FakeRigidClear(void* mesh) noexcept { ModelClear(static_cast<uint8_t*>(mesh), 1); }
ATTILA64_GAME_CALL void FakeVegetationClear(void* mesh) noexcept { ModelClear(static_cast<uint8_t*>(mesh), 2); }
// The clear of a type not reviewed: in both parts this function at its own address.
ATTILA64_GAME_CALL void OtherClear(void* mesh) noexcept {
  OnClear(static_cast<uint8_t*>(mesh));
  ++At<uint32_t>(mesh, MESH_CLEARS);
}

uint16_t ZeroedLists() {
  uint16_t zeroed = 0;
  for (uint32_t block = 0; block < BLOCKS; ++block) {
    zeroed |= static_cast<uint16_t>(((At<uint64_t>(ListOf(block), 0xf0) == 0) ? 1u : 0u) << block);
  }
  return zeroed;
}
ATTILA64_GAME_CALL void FakeWait(void* group) noexcept {
  for (uint32_t block = 0; block < BLOCKS; ++block) {
    if (At<void*>(current->node, TEST_BLOCKS[block].group) != group) continue;
    events.push_back({.wait = 1,
                      .block = static_cast<int8_t>(block),
                      .flag_seen = current->node[TEST_BLOCKS[block].flag],
                      .zeroed = ZeroedLists()});
    return;
  }
  events.push_back({.wait = 1, .block = -1});
}
ATTILA64_GAME_CALL void FakeMerge(void* list) noexcept {
  for (uint32_t block = 0; block < BLOCKS; ++block) {
    if (ListOf(block) != list) continue;
    events.push_back({.wait = 0,
                      .block = static_cast<int8_t>(block),
                      .flag_seen = current->node[TEST_BLOCKS[block].flag],
                      .zeroed = ZeroedLists()});
    if (static_cast<int>(block) == current->swap_block) {
      At<uint8_t*>(list, 0x10) = current->swap_items;
      At<uint32_t>(list, 0xc) = current->swap_count;
    }
    return;
  }
  events.push_back({.wait = 0, .block = -1});
}

// What the hook passes a call on to: counted, and while a reference runs the game's function as this file reads it:
// the flag byte, then per block the wait and its flag, the merge, the meshes' clears in list order and the list's
// zeroing; then the node's own list.
ATTILA64_GAME_CALL void FakeOriginal(void* node_pointer) noexcept {
  ++original_calls;
  if (!reference_mode) return;
  auto* node = static_cast<uint8_t*>(node_pointer);
  *reinterpret_cast<uint8_t*>(GAME_FLAG) = 1;
  for (const TestBlock& block : TEST_BLOCKS) {
    if (node[block.flag] != 0) {
      reinterpret_cast<GameCallFn>(GAME_WAIT)(At<void*>(node, block.group));
      node[block.flag] = 0;
    }
    uint8_t* list = At<uint8_t*>(node, block.list);
    reinterpret_cast<GameCallFn>(GAME_LIST_MERGE)(list);
    const uint32_t count = At<uint32_t>(list, 0xc);
    for (uint32_t index = 0; index < count; ++index) {
      void* mesh = At<void**>(list, 0x10)[index];
      reinterpret_cast<GameCallFn>(At<void**>(mesh, 0)[CLEAR_SLOT])(mesh);
    }
    At<uint32_t>(list, 0xc) = 0;
    for (uint32_t part = 0; part < At<uint32_t>(list, 0x1c); ++part) {
      At<uint32_t>(At<uint8_t*>(list, 0x20), 4 + (0x10 * part)) = 0;
    }
    list[0x28] = 0;
    At<uint32_t>(list, 0x34) = 0;
    std::memset(list + 0x40, 0, 0xb0);
    At<uint64_t>(list, 0xf0) = 0;
  }
  At<uint32_t>(node, 0xdac) = 0;
  for (uint32_t part = 0; part < At<uint32_t>(node, 0xdbc); ++part) {
    At<uint32_t>(At<uint8_t*>(node, 0xdc0), 4 + (0x10 * part)) = 0;
  }
  node[0xdcc] = 0;
}

// The gate: the first touch of a gated mesh's fields. A pool thread's opens its list's gate; the main thread's first
// one of a list waits for that.
LONG CALLBACK GuardHandler(EXCEPTION_POINTERS* exception) {
  if (exception->ExceptionRecord->ExceptionCode != STATUS_GUARD_PAGE_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
  const uintptr_t offset = exception->ExceptionRecord->ExceptionInformation[1] - reinterpret_cast<uintptr_t>(arena);
  if (offset >= ARENA_BYTES) return EXCEPTION_CONTINUE_SEARCH;
  const int block = page_gate[offset / PAGE];
  if (block >= 0) {
    if (GetCurrentThreadId() != main_thread) {
      gates[block].pool_touched.store(true);
    } else if (!gates[block].main_passed.exchange(true)) {
      WaitFor([block] { return gates[block].pool_touched.load(); });
    }
  }
  return EXCEPTION_CONTINUE_EXECUTION;
}

DWORD WINAPI Watchdog(void* /*unused*/) {
  for (;;) {
    Sleep(100);
    if (GetTickCount64() - case_started.load() > 10000) {
      std::printf("FAIL: %s ran past 10 s (a hang)\n", case_name);
      std::fflush(stdout);
      TerminateProcess(GetCurrentProcess(), 124);
    }
  }
}

uint8_t* Allocate(size_t bytes, uint8_t fill) {
  const size_t aligned = (bytes + 0xf) & ~size_t{0xf};
  if (arena_used + aligned > ARENA_BYTES) {
    std::printf("FAIL: the arena is full\n");
    TerminateProcess(GetCurrentProcess(), 1);
  }
  uint8_t* memory = arena + arena_used;
  arena_used += aligned;
  std::memset(memory, fill, aligned);
  return memory;
}

// A node with its 11 lists as the game leaves them before the clear, every field the function zeroes holding
// something else.
uint8_t* NewNode(bool real) {
  uint8_t* node = Allocate(0x1000, 0x5a);
  for (uint32_t block = 0; block < BLOCKS; ++block) {
    node[TEST_BLOCKS[block].flag] = 0;
    At<uint8_t*>(node, TEST_BLOCKS[block].group) = Allocate(0x10, 0x33);
    uint8_t* list = Allocate(0x100, 0x5a);
    At<uint32_t>(list, 0xc) = 0;
    At<uint8_t*>(list, 0x10) = nullptr;
    At<uint32_t>(list, 0x1c) = PARTS;
    At<uint8_t*>(list, 0x20) = Allocate(0x10 * PARTS, 0x77);
    // The fake merge leaves the byte; the game's would work on a set one.
    list[0x28] = (real ? 0 : 1);
    At<uint8_t*>(node, TEST_BLOCKS[block].list) = list;
  }
  At<uint32_t>(node, 0xdac) = 7;
  At<uint32_t>(node, 0xdbc) = PARTS;
  At<uint8_t*>(node, 0xdc0) = Allocate(0x10 * PARTS, 0x77);
  node[0xdcc] = 1;
  return node;
}

// A new world: the arena from its start, a node with 11 empty lists, the pools, and the empty inner node.
World NewWorld(bool real) {
  arena_used = 0;
  std::ranges::fill(page_gate, int8_t{-1});
  World world;
  world.real = real;
  world.node = NewNode(real);
  for (uint32_t block = 0; block < BLOCKS; ++block) {
    world.lists[block] = At<uint8_t*>(world.node, TEST_BLOCKS[block].list);
    world.expected[block] = EXPECT_SERIAL;
  }
  for (uint32_t type = 0; type < TEST_TYPES.size(); ++type) {
    if (real) {
      // The game's globals: a block whose dword is not 0, another value where the copy goes, and a table of words
      // that are not 0.
      auto* globals = reinterpret_cast<uint8_t*>(TEST_TYPES[type].pool);
      uint8_t* pool_block = Allocate(0x1000, 0x44);
      At<uint8_t*>(globals, 0) = pool_block;
      At<uint64_t>(globals, 8) = 0x1111;
      At<uint32_t>(globals, 0x3c) = POOL_TABLE_COUNT;
      At<uint8_t*>(globals, 0x40) = Allocate(8 * POOL_TABLE_COUNT, 0x66);
      std::memcpy(world.pool_seed[type].data(), globals, POOL_GLOBALS_BYTES);
    } else {
      // The model's pool, found through a field of the node no code under test reads.
      uint8_t* pool = Allocate(0x40 + (8 * POOL_TABLE_COUNT), 0x66);
      At<uint64_t>(pool, 8) = 0x1111;
      At<uint8_t*>(world.node, 0x10 + (8 * type)) = pool;
    }
  }
  world.inner_node = NewNode(real);
  return world;
}

struct MeshSpec {
  uint32_t table = 0;
  int dirty_view = -1;
};

uint8_t* NewMesh(const MeshSpec& spec, uint32_t block, uint32_t index, bool gated) {
  arena_used = (arena_used + PAGE - 1) & ~(PAGE - 1);
  uint8_t* pages = Allocate(2 * PAGE, 0);
  uint8_t* mesh = pages + PAGE - MESH_HEAD;
  std::memset(pages + PAGE, 0x6b, MESH_FIELDS_BYTES);
  At<void*>(mesh, 0) = tables[spec.table].data();
  At<uint32_t>(mesh, MESH_BLOCK) = block;
  At<uint32_t>(mesh, MESH_INDEX) = index;
  const uint32_t type = TABLE_TYPES[spec.table];
  At<uint32_t>(mesh, MESH_TYPE) = type;
  if (type != OTHER_TYPE) {
    const TestType& kind = TEST_TYPES[type];
    for (uint32_t view = 0; view < VIEWS; ++view) {
      uint8_t* list = mesh + kind.views + (0x30 * view);
      uint8_t* parts = pages + PAGE + MESH_FIELDS_BYTES + (0x10 * PARTS * view);
      std::memset(parts, 0x77, 0x10 * PARTS);
      At<uint32_t>(list, 0xc) = 5 + view;
      At<uint32_t>(list, 0x1c) = PARTS;
      At<uint8_t*>(list, 0x20) = parts;
      list[0x28] = ((static_cast<int>(view) == spec.dirty_view) ? 1 : 0);
    }
    At<uint32_t>(mesh, kind.rearm) = 9;
    mesh[kind.rearm + 4] = 0;
  }
  if (gated) {
    page_gate[(pages + PAGE - arena) / PAGE] = static_cast<int8_t>(block);
  }
  return mesh;
}

// `count` meshes into a block's list; `spec` says each one's table and dirty list.
void Fill(World* world, uint32_t block, uint32_t count, Expected expected,
          const std::function<MeshSpec(uint32_t)>& spec) {
  auto** items = reinterpret_cast<uint8_t**>(Allocate(8 * size_t{count}, 0));
  world->expected[block] = expected;
  for (uint32_t index = 0; index < count; ++index) {
    items[index] = NewMesh(spec(index), block, index, expected == EXPECT_SPLIT);
    world->meshes[block].push_back(items[index]);
  }
  At<uint32_t>(world->lists[block], 0xc) = count;
  At<uint8_t**>(world->lists[block], 0x10) = items;
}

void Seal(World* world) {
  world->used = (arena_used + PAGE - 1) & ~(PAGE - 1);
  world->seed.assign(arena, arena + world->used);
}

enum RunKind { RUN_REFERENCE, RUN_ROW, RUN_GAME, RUN_GAME_SITE };

// One run from the world's seed. RUN_REFERENCE: the hook before the game's start, passing on to this file's copy of
// the game's loop. RUN_ROW: the hook on the main thread. RUN_GAME: the game's own function (the game-file part).
// RUN_GAME_SITE: the same address once the DLL's hook is in it; `on_thread`: from a second thread.
Result Run(const World& world, RunKind kind, const RunOptions& run_options = {}, bool on_thread = false) {
  std::memcpy(arena, world.seed.data(), world.used);
  if (world.real) {
    for (uint32_t type = 0; type < TEST_TYPES.size(); ++type) {
      std::memcpy(reinterpret_cast<void*>(TEST_TYPES[type].pool), world.pool_seed[type].data(), POOL_GLOBALS_BYTES);
    }
  }
  *reinterpret_cast<uint8_t*>(GAME_FLAG) = 0;
  current = &world;
  options = run_options;
  reference_mode = (kind == RUN_REFERENCE);
  original_calls.store(0);
  events.clear();
  record_count.store(0);
  dirty_on_pool.store(0);
  held_thread.store(0);
  held_step.store(0);
  release_first.store(false);
  release_second.store(false);
  publishes.store(0);
  step_at_publish.store(0);
  main_stalled_first.store(false);
  main_stalled_late.store(false);
  for (Gate& gate : gates) {
    gate.pool_touched.store(false);
    gate.main_passed.store(false);
  }
  const bool gated = run_options.gate && (kind == RUN_ROW || kind == RUN_GAME_SITE);
  if (gated) {
    for (size_t page = 0; page < world.used / PAGE; ++page) {
      DWORD old_protection = 0;
      if (page_gate[page] >= 0) {
        VirtualProtect(arena + (page * PAGE), PAGE, PAGE_READWRITE | PAGE_GUARD, &old_protection);
      }
    }
  }
  const uint32_t generation = node_clears::state.generation;
  node_clears::state.main_tid.store((kind == RUN_ROW) ? main_thread : 0);
  pause_mode.store(run_options.pause);
  const auto call = [&] {
    if (kind == RUN_GAME || kind == RUN_GAME_SITE) {
      reinterpret_cast<GameCallFn>(GAME_NODE_CLEAR)(world.node);
    } else {
      NodeClearsEntry(world.node);
    }
  };
  if (on_thread) {
    std::thread(call).join();
  } else {
    call();
  }
  node_clears::state.main_tid.store(0);
  DWORD old_protection = 0;
  VirtualProtect(arena, world.used, PAGE_READWRITE, &old_protection);
  Result result;
  result.arena.assign(arena, arena + world.used);
  if (world.real) {
    for (uint32_t type = 0; type < TEST_TYPES.size(); ++type) {
      std::memcpy(result.pools[type].data(), reinterpret_cast<void*>(TEST_TYPES[type].pool), POOL_GLOBALS_BYTES);
    }
  }
  result.flag = *reinterpret_cast<uint8_t*>(GAME_FLAG);
  result.events = events;
  result.records.assign(records.begin(), records.begin() + record_count.load());
  result.original_calls = original_calls.load();
  result.splits = node_clears::state.generation - generation;
  result.claim = node_clears::state.claim.load();
  result.done = node_clears::state.done.load();
  result.dirty_on_pool = dirty_on_pool.load();
  for (uint32_t block = 0; block < BLOCKS; ++block) {
    result.pool_touched[block] = gates[block].pool_touched.load();
  }
  return result;
}

// The held threads let go, and back out of the seam.
void ReleasePool() {
  pause_mode.store(PAUSE_NONE);
  WaitFor([] { return threads_held.load() == 0; });
}

// The same memory, pools, flag byte and calls of the wait and the merge as the reference run.
bool Same(const Result& reference, const Result& result) {
  const auto first_difference = std::ranges::mismatch(reference.arena, result.arena);
  if (first_difference.in1 != reference.arena.end()) {
    std::printf("  %s: the arena differs first at +%#zx (%#x, the reference %#x)\n", case_name,
                static_cast<size_t>(first_difference.in1 - reference.arena.begin()), uint32_t{*first_difference.in2},
                uint32_t{*first_difference.in1});
  }
  return reference.arena == result.arena && reference.pools == result.pools && reference.flag == result.flag
         && reference.events == result.events;
}

// What holds for every run of the row: no clear after its list's zeroing, the lists' clears in block order, no dirty
// mesh on a pool thread, the claim word closed, each list that must split published and worked on by a pool thread,
// each list that must not on the main thread in list order.
bool Sound(const World& world, const Result& result) {
  bool sound = (result.dirty_on_pool == 0);
  const uint64_t chunks = (result.claim >> node_clears::CLAIM_COUNT_SHIFT) & node_clears::CLAIM_FIELD_MASK;
  sound = sound && (result.claim & node_clears::CLAIM_FIELD_MASK) == chunks && (result.splits == 0 || result.done == chunks);
  uint32_t must_split = 0;
  bool any = false;
  std::array<uint32_t, BLOCKS> serial_seen = {};
  for (size_t at = 0; at < result.records.size(); ++at) {
    const Record& record = result.records[at];
    sound = sound && record.list_count != 0 && (at == 0 || result.records[at - 1].block <= record.block);
    if (world.expected[record.block] == EXPECT_SERIAL) {
      const std::vector<uint8_t*>& meshes = world.meshes[record.block];
      sound = sound && record.thread == main_thread && serial_seen[record.block] < meshes.size()
              && meshes[serial_seen[record.block]] == record.mesh;
      ++serial_seen[record.block];
    }
  }
  for (uint32_t block = 0; block < BLOCKS; ++block) {
    any = any || world.expected[block] == EXPECT_ANY;
    if (world.expected[block] == EXPECT_SPLIT) {
      ++must_split;
      sound = sound && result.pool_touched[block];
    } else if (world.expected[block] == EXPECT_SERIAL) {
      sound = sound && serial_seen[block] == world.meshes[block].size();
    }
  }
  return sound && (any || result.splits == must_split);
}

size_t LinesWith(const char* text) {
  const std::shared_lock lock(log_mutex);
  return std::ranges::count_if(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; });
}

uint32_t Clears(const uint8_t* mesh) {
  uint32_t clears = 0;
  std::memcpy(&clears, mesh + MESH_CLEARS, sizeof(clears));
  return clears;
}

// The cases on the fakes. `pool`: the row's pool is up.
void RunFakeCases(bool pool) {
  const Expected big = (pool ? EXPECT_SPLIT : EXPECT_SERIAL);
  const auto soldier = [](uint32_t /*index*/) { return MeshSpec{}; };
  const auto mixed = [](uint32_t index) { return MeshSpec{.table = index % 5}; };
  // Each compared case: the reference, the row, the same state and a sound run.
  const auto compare = [](const World& world, const RunOptions& run_options, const char* what) {
    const Result reference = Run(world, RUN_REFERENCE);
    Result result = Run(world, RUN_ROW, run_options);
    Expect(reference.original_calls == 1 && reference.splits == 0 && Same(reference, result) && Sound(world, result), what);
    return result;
  };

  Begin("N1");
  {
    World world = NewWorld(false);
    Fill(&world, 0, 300, big, soldier);
    Seal(&world);
    const Result result = compare(world, {}, "N1: a big list has the reference's bytes, waits and merges");
    std::vector<DWORD> threads;
    bool once = result.records.size() == 300;
    for (const Record& record : result.records) {
      threads.push_back(record.thread);
      once = once && Clears(result.arena.data() + (record.mesh - arena)) == 1;
    }
    std::ranges::sort(threads);
    Expect(once && result.original_calls == 0
               && (!pool || std::ranges::unique(threads).begin() - threads.begin() >= 2),
           "N1: each mesh cleared once, by two threads or more");
  }

  Begin("N1r");
  {
    std::mt19937 random(0x6e636c31);
    bool rounds_ok = true;
    for (uint32_t round = 0; round < 200 && rounds_ok; ++round) {
      case_started.store(GetTickCount64());
      World world = NewWorld(false);
      std::array<uint32_t, BLOCKS> order = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
      std::ranges::shuffle(order, random);
      const uint32_t lists = 1 + (random() % 4);
      for (uint32_t list = 0; list < lists; ++list) {
        uint32_t count = 64 + (random() % 937);
        if ((random() & 1) != 0) {
          // A chunk edge: one short of a whole number of chunks, exactly one, one over.
          count = ((9 + (random() % 117)) * node_clears::CHUNK) + (random() % 3) - 1;
        }
        const uint32_t dirty_percent = random() % 51;
        Fill(&world, order[list], count, big, [&](uint32_t index) {
          MeshSpec spec = {.table = static_cast<uint32_t>(random() % 5)};
          // The first and the last mesh stay clean. (The gate does not need them: it opens on the pre-check's read of
          // a mesh's dirty bytes, clean or dirty.)
          if (index != 0 && index != count - 1 && random() % 100 < dirty_percent) {
            spec.dirty_view = static_cast<int>(random() % VIEWS);
          }
          return spec;
        });
      }
      Seal(&world);
      const Result reference = Run(world, RUN_REFERENCE);
      const Result result = Run(world, RUN_ROW);
      rounds_ok = Same(reference, result) && Sound(world, result);
      if (!rounds_ok) {
        std::printf("  N1r: round %u differs\n", round);
      }
    }
    Expect(rounds_ok, "N1r: 200 seeded rounds, each equal to its reference and sound");
  }

  Begin("N2");
  {
    World world = NewWorld(false);
    const std::array<uint32_t, BLOCKS> counts = {100, 3, 70, 5, 1, 64, 2, 9, 130, 4, 7};
    for (uint32_t block = 0; block < BLOCKS; ++block) {
      Fill(&world, block, counts[block], ((counts[block] >= 64) ? big : EXPECT_SERIAL), mixed);
    }
    for (const uint32_t flagged : {1u, 5u, 8u}) {
      world.node[TEST_BLOCKS[flagged].flag] = 1;
    }
    Seal(&world);
    const Result result = compare(world, {}, "N2: 11 lists, 3 waits: the reference's bytes and calls");
    // The calls themselves, not only their equality: block by block, a wait that saw its flag set where one is due,
    // then the merge, with exactly the earlier blocks' lists zeroed.
    std::vector<Event> expected_events;
    for (uint32_t block = 0; block < BLOCKS; ++block) {
      const auto zeroed = static_cast<uint16_t>((1u << block) - 1);
      const bool flagged = (block == 1 || block == 5 || block == 8);
      if (flagged) {
        expected_events.push_back({.wait = 1, .block = static_cast<int8_t>(block), .flag_seen = 1, .zeroed = zeroed});
      }
      expected_events.push_back({.wait = 0, .block = static_cast<int8_t>(block), .flag_seen = 0, .zeroed = zeroed});
    }
    bool zeroed = (result.flag == 1);
    const uint8_t* node = result.arena.data() + (world.node - arena);
    for (uint32_t block = 0; block < BLOCKS; ++block) {
      const uint8_t* list = result.arena.data() + (world.lists[block] - arena);
      const std::array<uint8_t, 0xb0> zeros = {};
      uint32_t count = 0;
      uint32_t merged = 0;
      uint64_t last = 0;
      std::memcpy(&count, list + 0xc, sizeof(count));
      std::memcpy(&merged, list + 0x34, sizeof(merged));
      std::memcpy(&last, list + 0xf0, sizeof(last));
      zeroed = zeroed && node[TEST_BLOCKS[block].flag] == 0 && count == 0 && list[0x28] == 0 && merged == 0
               && std::memcmp(list + 0x40, zeros.data(), zeros.size()) == 0 && last == 0 && list[0xff] == 0x5a;
    }
    Expect(result.events == expected_events && zeroed && node[0xdcc] == 0,
           "N2: the waits, merges and zeroing in the game's block order, each flag cleared after its wait");
  }

  Begin("N2b");
  {
    World world = NewWorld(false);
    Fill(&world, 0, 350, big, mixed);
    // The list's own items are 300 other meshes; its merge swaps the 350 in.
    world.swap_block = 0;
    world.swap_items = At<uint8_t*>(world.lists[0], 0x10);
    world.swap_count = 350;
    auto** before = reinterpret_cast<uint8_t**>(Allocate(8 * 300, 0));
    for (uint32_t index = 0; index < 300; ++index) {
      before[index] = NewMesh({}, 0, index, false);
    }
    At<uint32_t>(world.lists[0], 0xc) = 300;
    At<uint8_t**>(world.lists[0], 0x10) = before;
    Seal(&world);
    const Result result = compare(world, {}, "N2b: a merge that replaces the items and the count");
    bool only_merged = result.records.size() == 350;
    for (uint32_t index = 0; index < 300; ++index) {
      only_merged = only_merged && Clears(result.arena.data() + (before[index] - arena)) == 0;
    }
    for (const uint8_t* mesh : world.meshes[0]) {
      only_merged = only_merged && Clears(result.arena.data() + (mesh - arena)) == 1;
    }
    Expect(only_merged, "N2b: the 350 merged meshes cleared once each, none of the 300 before");
  }

  Begin("N3");
  {
    World world = NewWorld(false);
    Fill(&world, 0, node_clears::SPLIT_MIN - 1, EXPECT_SERIAL, soldier);
    Seal(&world);
    compare(world, {}, "N3: a list below the split size: one thread, list order, nothing published");
  }

  Begin("N4");
  {
    World world = NewWorld(false);
    Fill(&world, 0, 300, EXPECT_SERIAL, [](uint32_t index) { return MeshSpec{.table = (index == 150) ? 5u : 0u}; });
    Seal(&world);
    compare(world, {}, "N4: one mesh of a type not reviewed: one thread, list order, nothing published");
    compare(world, {}, "N4: again");
    Expect(LinesWith("renodx_attila64: node clears: the game's loop for a list (a type not reviewed)") == (pool ? 1u : 0u),
           "N4: the type line once");
  }

  Begin("N5");
  {
    World world = NewWorld(false);
    Fill(&world, 0, 300, big, soldier);
    Fill(&world, 3, 10, EXPECT_SERIAL, soldier);
    Seal(&world);
    const Result result = compare(world, {.reentry = true}, "N5: the hook entered again from the main thread's clears");
    Expect(result.original_calls != 0
               && result.original_calls
                      == std::ranges::count(result.records, main_thread, &Record::thread),
           "N5: each inner entry is passed on to the game's function");
  }

  Begin("N6");
  {
    World world = NewWorld(false);
    Fill(&world, 0, 300, EXPECT_ANY, soldier);
    Seal(&world);
    // Off the main thread the row's main thread must be set: Run sets it only for RUN_ROW, on this thread.
    const auto off_main = [&world] {
      std::memcpy(arena, world.seed.data(), world.used);
      original_calls.store(0);
      events.clear();
      record_count.store(0);
      reference_mode = false;
      current = &world;
      node_clears::state.main_tid.store(main_thread);
      std::thread([&world] { NodeClearsEntry(world.node); }).join();
      node_clears::state.main_tid.store(0);
      return original_calls.load() == 1 && events.empty() && record_count.load() == 0
             && std::memcmp(arena, world.seed.data(), world.used) == 0;
    };
    constexpr const char* OFF_THREAD_LINE = "renodx_attila64: node clears: off the render thread (thread ";
    Expect(off_main() && LinesWith(OFF_THREAD_LINE) == 1, "N6: off the main thread the game's function, once, with the line");
    Expect(off_main() && LinesWith(OFF_THREAD_LINE) == 1, "N6: a second call: the game's function, no second line");
  }

  if (pool) {
    Begin("N7");
    {
      World world = NewWorld(false);
      Fill(&world, 0, 300, EXPECT_ANY, mixed);
      Seal(&world);
      const Result result = compare(world, {.gate = false, .pause = PAUSE_HOLD_ALL}, "N7: every pool thread held");
      Expect(result.splits == 1 && result.records.size() == 300
                 && std::ranges::all_of(result.records, [](const Record& record) { return record.thread == main_thread; }),
             "N7: the main thread clears every mesh and returns");
      ReleasePool();
      Sleep(20);
      Expect(node_clears::state.claim.load() == result.claim && node_clears::state.done.load() == result.done
                 && record_count.load() == 300,
             "N7: let go, the pool's threads find the split finished and run nothing");
    }
  }

  Begin("N8");
  {
    World world = NewWorld(false);
    Fill(&world, 0, 300, EXPECT_ANY, soldier);
    Seal(&world);
    const size_t lines = LinesWith("");
    // Before the game's start (or after a code check that did not hold): the game's function and nothing else.
    std::memcpy(arena, world.seed.data(), world.used);
    current = &world;
    reference_mode = false;
    original_calls.store(0);
    events.clear();
    record_count.store(0);
    NodeClearsEntry(world.node);
    Expect(original_calls.load() == 1 && events.empty() && record_count.load() == 0 && LinesWith("") == lines
               && std::memcmp(arena, world.seed.data(), world.used) == 0,
           "N8 / N16: without the row's main thread the game's function once, no wait, merge, clear or line");
    const Result result = compare(world, {.gate = false}, "N16: with it the transcription");
    Expect(result.original_calls == 0 && !result.events.empty() && result.records.size() == 300,
           "N16: the transcription ran the merge and the clears itself");
  }

  if (pool) {
    Begin("N10");
    {
      World world = NewWorld(false);
      Fill(&world, 0, 400, big, mixed);
      Fill(&world, 1, 200, big, mixed);
      Fill(&world, 2, 100, big, mixed);
      Seal(&world);
      const Result result = compare(world, {.slow_pool = true}, "N10: three big lists back to back, slow pool threads");
      Expect(result.records.size() == 700 && result.splits == 3, "N10: each mesh once, each list its own split");
    }

    // The lab build's count (wait_count.hpp): the joins that a slow pool thread holds past the pauses, and none of those
    // the main thread finishes alone.
    if constexpr (wait_count::ON) {
      Begin("wait count");
      World world = NewWorld(false);
      Fill(&world, 0, 400, big, mixed);
      Fill(&world, 1, 200, big, mixed);
      Seal(&world);
      const wait_count::Totals& join = wait_count::node_join;
      const uint64_t frames = join.frames.load();
      const uint64_t waits = join.waits.load();
      const uint64_t past = join.past_pauses.load();
      const int64_t past_ticks = join.past_ticks.load();
      compare(world, {.slow_pool = true}, "wait count: two lists with slow pool threads");
      LARGE_INTEGER frequency = {};
      QueryPerformanceFrequency(&frequency);
      // A pool thread's chunk is 8 clears of 2 ms: the main thread is through its own long before.
      Expect(join.frames.load() == frames + 1 && join.waits.load() == waits + 2 && join.past_pauses.load() == past + 2
                 && join.past_ticks.load() - past_ticks > frequency.QuadPart / 500
                 && join.ticks.load() >= join.past_ticks.load() && join.past_longest.load() <= join.past_ticks.load(),
             "wait count: both joins counted as past the pauses, for more than 2 ms");
      World free = NewWorld(false);
      Fill(&free, 0, 400, EXPECT_ANY, mixed);
      Fill(&free, 1, 200, EXPECT_ANY, mixed);
      Seal(&free);
      compare(free, {.gate = false, .pause = PAUSE_HOLD_ALL}, "wait count: the pool held");
      ReleasePool();
      Expect(join.frames.load() == frames + 2 && join.waits.load() == waits + 4 && join.past_pauses.load() == past + 2,
             "wait count: a join with nothing in flight is not past the pauses");
      const size_t lines = LinesWith("wait count: node join: frames ");
      wait_count::next_line.store(1);
      compare(free, {.gate = false}, "wait count: the call that writes the line");
      char counted[96];
      std::snprintf(counted, sizeof(counted), "wait count: node join: frames %llu, waits %llu (", frames + 3, waits + 4);
      Expect(LinesWith("wait count: node join: frames ") == lines + 1 && LinesWith(counted) == 1,
             "wait count: the line with the totals before this call's joins");
    }

    Begin("N11");
    {
      World world = NewWorld(false);
      Fill(&world, 0, 300, EXPECT_ANY, soldier);
      Seal(&world);
      const Result result = compare(world, {.gate = false, .pause = PAUSE_STALE}, "N11: a thread holds the last chunk's word");
      const uint32_t chunks = (300 + node_clears::CHUNK - 1) / node_clears::CHUNK;
      const uint64_t closed = (result.claim & ~node_clears::CLAIM_FIELD_MASK) | chunks;
      Expect(held_step.load() == 3 && result.claim == closed && result.done == chunks && result.records.size() == 300,
             "N11: the split joined with the main thread's claim of the last chunk, the thread still held");
      release_second.store(true);
      WaitFor([] { return held_step.load() == 5; });
      Expect(node_clears::state.claim.load() == closed && node_clears::state.done.load() == chunks
                 && record_count.load() == 300,
             "N11: let go, its claim fails and it runs nothing: the word's index is its count");
      ReleasePool();
      World next = NewWorld(false);
      Fill(&next, 0, 300, big, mixed);
      Seal(&next);
      compare(next, {}, "N11: the next split is complete, no mesh skipped or doubled");
    }

    Begin("N11b");
    {
      World world = NewWorld(false);
      Fill(&world, 0, 64, EXPECT_ANY, soldier);
      Fill(&world, 1, 300, EXPECT_ANY, soldier);
      Seal(&world);
      const Result result = compare(world, {.gate = false, .pause = PAUSE_FINISHED}, "N11b: a thread holds the finished word");
      const uint32_t chunks = (300 + node_clears::CHUNK - 1) / node_clears::CHUNK;
      bool once = result.records.size() == 364 && result.splits == 2;
      for (const Record& record : result.records) {
        once = once && Clears(result.arena.data() + (record.mesh - arena)) == 1;
      }
      Expect(step_at_publish.load() == 4 && once && result.done == chunks
                 && (result.claim & node_clears::CLAIM_FIELD_MASK) == chunks,
             "N11b: it parks without a chunk of the split being prepared; that split clears each mesh once");
      ReleasePool();
    }

    Begin("N19");
    {
      // The pool parked, as after N7.
      Sleep(20);
      World world = NewWorld(false);
      Fill(&world, 0, 300, EXPECT_ANY, soldier);
      Seal(&world);
      const Result result = compare(world, {.gate = false, .pause = PAUSE_WOKEN}, "N19: a split whose wake finds nobody");
      Expect(held_step.load() == 1 && result.splits == 1 && result.records.size() == 300
                 && std::ranges::all_of(result.records, [](const Record& record) { return record.thread == main_thread; }),
             "N19: published with every pool thread held awake, the split is the main thread's alone");
      // T holds a finished claim word and the parking word of before the publish: it finds no chunk, and its wait
      // must come back at once (the parking word has changed), not sleep until the next split's wake.
      release_first.store(true);
      Expect(WaitFor([] { return held_step.load() == 3; }, 2000), "N19: let go, the thread does not sleep through the split it missed: back at the claim word");
      release_second.store(true);
      ReleasePool();
    }

    Begin("N12");
    {
      World world = NewWorld(false);
      const auto is_dirty = [](uint32_t index) { return index % 7 == 3 && index < 280; };
      Fill(&world, 0, 300, big, [&](uint32_t index) {
        return MeshSpec{.table = index % 3, .dirty_view = (is_dirty(index) ? std::array{0, 11, 22}[index % 3] : -1)};
      });
      Seal(&world);
      const Result result = compare(world, {}, "N12: 40 meshes with a dirty list");
      // The 40 on the main thread, after every clean clear, in list order.
      bool deferred_last = result.records.size() == 300;
      uint32_t dirty_seen = 0;
      uint32_t last_dirty_index = 0;
      for (const Record& record : result.records) {
        const uint32_t index = At<uint32_t>(record.mesh, MESH_INDEX);
        if (is_dirty(index)) {
          deferred_last = deferred_last && record.thread == main_thread && (dirty_seen == 0 || index > last_dirty_index);
          last_dirty_index = index;
          ++dirty_seen;
        } else {
          deferred_last = deferred_last && dirty_seen == 0;
        }
      }
      Expect(deferred_last && dirty_seen == 40, "N12: the 40 on the main thread, after every clean clear, in list order");
    }
  }

  Begin("N13");
  {
    World world = NewWorld(false);
    Fill(&world, 0, 300, EXPECT_ANY, soldier);
    At<uint8_t**>(world.lists[0], 0x10)[200] = world.meshes[0][100];
    Seal(&world);
    const Result result = compare(world, {.gate = false}, "N13: one mesh twice in a list");
    Expect(result.splits == 0 && result.records.size() == 300 && result.records[200].mesh == world.meshes[0][100]
               && std::ranges::all_of(result.records, [](const Record& record) { return record.thread == main_thread; })
               && Clears(result.arena.data() + (world.meshes[0][100] - arena)) == 2,
           "N13: the game's loop for that list, that mesh twice as the game");
    compare(world, {.gate = false}, "N13: again");
    Expect(LinesWith("renodx_attila64: node clears: the game's loop for a list (a mesh twice)") == (pool ? 1u : 0u),
           "N13: the line once");
  }

  Begin("N14");
  {
    World world = NewWorld(false);
    Fill(&world, 0, 300, big, [](uint32_t index) { return MeshSpec{.table = std::array{0u, 3u, 1u, 4u}[index % 4]}; });
    Seal(&world);
    compare(world, {}, "N14: four tables that share two reviewed clears: split");
  }

  Begin("N15");
  {
    World world = NewWorld(false);
    Fill(&world, 0, node_clears::MAX_SPLIT + 1, EXPECT_SERIAL, soldier);
    Seal(&world);
    compare(world, {}, "N15: a list above the size limit: one thread, nothing published");
    case_started.store(GetTickCount64());
    compare(world, {}, "N15: again");
    Expect(LinesWith("renodx_attila64: node clears: the game's loop for a list (over 16384 meshes)") == (pool ? 1u : 0u),
           "N15: the size line once");
  }
  if (pool) {
    // The list trace (node_clears.hpp), on memory of its own. A node clear here is two node lists: a small one (a
    // soldier mesh and 7 of a type not reviewed) and one of 64 (a rigid mesh, a vegetation mesh, 62 not reviewed).
    // Four view lists have parts: each a table of four headers with arrays of eight entries, and a ninth word after
    // each array that no fill and no count may reach.
    Begin("T1");
    constexpr uint64_t AFTER_ARRAY = 0xa11a11a11a11a11a;
    struct Parts {
      alignas(64) std::array<uint8_t, 4 * 0x10> table = {};
      std::array<std::array<uint64_t, 9>, 4> data = {};
    };
    // `first_array`: the parts before it have no array (a null pointer, capacity 0).
    const auto attach = [](uint8_t* record, Parts* parts, uint32_t first_array) {
      At<uint32_t>(record, 0x1c) = 4;
      At<uint8_t*>(record, 0x20) = parts->table.data();
      for (uint32_t part = first_array; part < 4; ++part) {
        At<uint32_t>(&parts->table[part * 0x10], 0) = 8;
        At<uint64_t*>(&parts->table[part * 0x10], 8) = parts->data[part].data();
        parts->data[part][8] = AFTER_ARRAY;
      }
    };
    const auto used = [](Parts* parts, uint32_t part) -> uint32_t& { return At<uint32_t>(&parts->table[part * 0x10], 4); };
    const auto all_free = [](const Parts& parts, uint32_t part, uint32_t from) {
      return std::ranges::all_of(parts.data[part].begin() + from, parts.data[part].begin() + 8,
                                 [](uint64_t entry) { return entry == node_clears::TRACE_FREE; })
             && parts.data[part][8] == AFTER_ARRAY;
    };
    std::vector<uint8_t> soldier_mesh(0x3a8 + (23 * 0x30));
    std::vector<uint8_t> rigid_mesh(0x358 + (23 * 0x30));
    std::vector<uint8_t> vegetation_mesh(0x358 + (23 * 0x30));
    std::vector<uint8_t> other_mesh(8);
    At<void*>(soldier_mesh.data(), 0) = tables[0].data();
    At<void*>(rigid_mesh.data(), 0) = tables[1].data();
    At<void*>(vegetation_mesh.data(), 0) = tables[2].data();
    At<void*>(other_mesh.data(), 0) = tables[5].data();
    std::array<void*, 8> small_items;
    small_items.fill(other_mesh.data());
    small_items[3] = soldier_mesh.data();
    std::array<void*, 64> big_items;
    big_items.fill(other_mesh.data());
    big_items[7] = rigid_mesh.data();
    big_items[63] = vegetation_mesh.data();
    std::array<uint8_t, 0x40> small_list = {};
    std::array<uint8_t, 0x40> big_list = {};
    At<void*>(small_list.data(), 0x10) = small_items.data();
    At<void*>(big_list.data(), 0x10) = big_items.data();
    Parts soldier_parts;  // the soldier mesh's view list 2
    Parts open_parts;     // its view list 5: only thread 3 has an array
    Parts rigid_parts;    // the rigid mesh's view list 0
    Parts vegetation_parts;  // the vegetation mesh's last view list
    uint8_t* soldier_record = soldier_mesh.data() + 0x3a8 + (2 * 0x30);
    uint8_t* open_record = soldier_mesh.data() + 0x3a8 + (5 * 0x30);
    uint8_t* rigid_record = rigid_mesh.data() + 0x358;
    uint8_t* vegetation_record = vegetation_mesh.data() + 0x358 + (22 * 0x30);
    attach(soldier_record, &soldier_parts, 0);
    attach(open_record, &open_parts, 3);
    attach(rigid_record, &rigid_parts, 0);
    attach(vegetation_record, &vegetation_parts, 0);
    const auto small_clear = [&small_list] {
      node_clears::TraceMeshLists(node_clears::LIST_BLOCKS.front(), small_list.data(), 8, api);
      node_clears::TraceMeshLists(node_clears::LIST_BLOCKS.back(), small_list.data(), 8, api);
    };
    const auto big_clear = [&small_list, &big_list] {
      node_clears::TraceMeshLists(node_clears::LIST_BLOCKS.front(), small_list.data(), 8, api);
      node_clears::TraceMeshLists(node_clears::LIST_BLOCKS.back(), big_list.data(), 64, api);
    };
    const size_t lines_before = LinesWith("");
    // Before the fills: a big clear is counted and nothing is read or written.
    soldier_parts.data[0] = {0x1000, 0x1008, 0x1010, 0x1018, 0x1020, 0, 0, 0, AFTER_ARRAY};
    const auto data_before = soldier_parts.data;
    node_clears::list_trace.frames_left = node_clears::TRACE_MARK_FRAMES + 2;
    big_clear();
    Expect(node_clears::list_trace.frames_left == node_clears::TRACE_MARK_FRAMES + 1 && soldier_parts.data == data_before
               && LinesWith("") == lines_before,
           "T1: a big clear before the fills is counted, with no store and no line");
    // A small clear is not counted, and fills: every entry past the used field, an open part's entries stay, the
    // word after an array too.
    soldier_parts.data[1] = {0x2000, 0x2008, 0x2010, 0x2018, 0, 0, 0, 0, AFTER_ARRAY};
    used(&soldier_parts, 1) = 2;
    small_clear();
    Expect(node_clears::list_trace.frames_left == node_clears::TRACE_MARK_FRAMES + 1, "T1: a small clear is not counted");
    Expect(all_free(soldier_parts, 0, 0) && soldier_parts.data[1][0] == 0x2000 && soldier_parts.data[1][1] == 0x2008
               && all_free(soldier_parts, 1, 2) && all_free(open_parts, 3, 0) && open_parts.data[0][0] == 0
               && LinesWith("") == lines_before,
           "T1: a fill marks each part past its used field and inside its array, without a line");
    used(&soldier_parts, 1) = 0;
    for (uint32_t fills = 0; fills < node_clears::TRACE_MARK_FRAMES; ++fills) {
      big_clear();
    }
    Expect(node_clears::list_trace.frames_left == 1 && all_free(soldier_parts, 1, 0) && all_free(rigid_parts, 2, 0)
               && all_free(vegetation_parts, 0, 0),
           "T1: the big clears with fills leave the traced one next, every type's arrays marked");
    // The frame to trace. Soldier list: thread 0 appended 3, thread 1 filled its array (8), thread 2 appended 2, all
    // merged (count 13). The open list: thread 3 has one open entry and an older word behind it, nothing merged.
    // Rigid list: thread 2 appended 4, merged. Vegetation list: 5 entries where the merged count says 2.
    const auto append_frame = [&] {
    soldier_parts.data[0] = {0x1000, 0x1008, 0x1010, node_clears::TRACE_FREE, node_clears::TRACE_FREE,
                             node_clears::TRACE_FREE, node_clears::TRACE_FREE, node_clears::TRACE_FREE, AFTER_ARRAY};
    soldier_parts.data[1] = {0x2000, 0x2008, 0x2010, 0x2018, 0x2020, 0x2028, 0x2030, 0x2038, AFTER_ARRAY};
    soldier_parts.data[2][0] = 0x3000;
    soldier_parts.data[2][1] = 0x3008;
    At<uint32_t>(soldier_record, 0xc) = 13;
    open_parts.data[3][0] = 0x4000;
    open_parts.data[3][1] = 0x4008;
    used(&open_parts, 3) = 1;
    for (uint32_t entry = 0; entry < 4; ++entry) {
      rigid_parts.data[2][entry] = 0x5000 + (8 * entry);
    }
    At<uint32_t>(rigid_record, 0xc) = 4;
    for (uint32_t entry = 0; entry < 5; ++entry) {
      vegetation_parts.data[0][entry] = 0x6000 + (8 * entry);
    }
    At<uint32_t>(vegetation_record, 0xc) = 2;
    };
    // After a traced clear, small or big: the soldier mesh's arrays marked again past their used fields.
    const auto soldier_marked = [&] {
      return all_free(soldier_parts, 0, 0) && all_free(soldier_parts, 1, 0) && all_free(soldier_parts, 2, 0)
             && open_parts.data[3][0] == 0x4000 && all_free(open_parts, 3, 1);
    };
    // A small clear first, in a frame where thread 2 appended 6: it is not the traced one, nothing of it is logged,
    // then or later, and it fills, so the next clear counts its own frame's appends only (thread 2: 2).
    append_frame();
    for (uint32_t entry = 0; entry < 6; ++entry) {
      soldier_parts.data[2][entry] = 0x3000 + (8 * entry);
    }
    small_clear();
    Expect(node_clears::list_trace.frames_left == 1 && LinesWith("") == lines_before,
           "T1: a small clear in the traced one's place logs nothing and leaves the trace waiting");
    Expect(soldier_marked(), "T1 refill: a small clear in the traced one's place marks the arrays again");
    append_frame();
    big_clear();
    const auto record_line = [](char type, const std::vector<uint8_t>& mesh, uint32_t view, const Parts& parts,
                                const char* counts) {
      char line[256];
      std::snprintf(line, sizeof(line), "renodx_attila64: list trace: rec type=%c mesh=%llx view=%u table=%llx stride=16 parts=4 %s",
                    type, static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(mesh.data())), view,
                    static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(parts.table.data())), counts);
      return LinesWith(line);
    };
    Expect(record_line('s', soldier_mesh, 2, soldier_parts, "appends=13 attributed=13 sizes=0:3,1:8,2:2") == 1,
           "T1 soldier: each thread's appends, a full array counted to its end and no further");
    Expect(record_line('s', soldier_mesh, 5, open_parts, "appends=1 attributed=1 sizes=3:1") == 1,
           "T1 open: an open part counts its used field, not the older words behind it");
    Expect(record_line('r', rigid_mesh, 0, rigid_parts, "appends=4 attributed=4 sizes=2:4") == 1,
           "T1 rigid: a rigid mesh's view list, with its letter");
    Expect(record_line('v', vegetation_mesh, 22, vegetation_parts, "appends=2 attributed=5 sizes=0:5") == 1,
           "T1 vegetation: a vegetation mesh's view list, with its letter, its counts as they are");
    Expect(LinesWith("renodx_attila64: list trace: done meshes=3 other=69 records=4 lines=4 appends=20 unresolved=2 big=1") == 1
               && LinesWith("") == lines_before + 5 && soldier_marked() && all_free(rigid_parts, 2, 0)
               && all_free(vegetation_parts, 0, 0) && node_clears::list_trace.frames_left == 0,
           "T1: the totals (more counted than appended is unresolved), the small list's lines too, the arrays marked "
           "again, the trace over");
    // Fewer counted than appended, and a list merged and then appended to again: both unresolved.
    append_frame();
    At<uint32_t>(soldier_record, 0xc) = 20;
    At<uint32_t>(open_record, 0xc) = 3;
    node_clears::list_trace = {.frames_left = 1};
    big_clear();
    Expect(record_line('s', soldier_mesh, 2, soldier_parts, "appends=20 attributed=13 sizes=0:3,1:8,2:2") == 1,
           "T1 under: fewer counted than appended is logged as it is");
    Expect(record_line('s', soldier_mesh, 5, open_parts, "appends=4 attributed=0 sizes=3:1") == 1,
           "T1 again: a list merged and then appended to again is attributed to no thread");
    Expect(LinesWith("done meshes=3 other=69 records=4 lines=4 appends=30 unresolved=26 big=1") == 1,
           "T1: both summed as unresolved");
    node_clears::list_trace = {};

    // T2: the trace through the hook, on the fake world: a list whose merge swaps 70 meshes in for 65.
    // Without the guard pages' gate: the trace reads a mesh before the pool is asked. The fake meshes' parts are
    // full (used == capacity), so no fill stores here: the fill's and the count's bounds are T1's.
    Begin("T2");
    World world = NewWorld(false);
    Fill(&world, 0, 70, EXPECT_ANY, mixed);
    world.swap_block = 0;
    world.swap_items = At<uint8_t*>(world.lists[0], 0x10);
    world.swap_count = 70;
    auto** before = reinterpret_cast<uint8_t**>(Allocate(8 * 65, 0));
    for (uint32_t index = 0; index < 65; ++index) {
      before[index] = NewMesh({}, 0, index, false);
    }
    At<uint32_t>(world.lists[0], 0xc) = 65;
    At<uint8_t**>(world.lists[0], 0x10) = before;
    Seal(&world);
    const size_t trace_lines = LinesWith("list trace: ");
    const size_t record_lines = LinesWith("list trace: rec type=");
    compare(world, {.gate = false}, "T2 off: the key off leaves the reference's bytes");
    Expect(node_clears::list_trace.frames_left == 0 && LinesWith("list trace: ") == trace_lines,
           "T2 off: no line, and the trace stays off");
    node_clears::list_trace.frames_left = 2;
    compare(world, {.gate = false}, "T2 fill: a clear with fills leaves the reference's bytes");
    Expect(node_clears::list_trace.frames_left == 1 && LinesWith("list trace: ") == trace_lines,
           "T2 fill: counted (the list is big after its merge), without a line");
    compare(world, {.gate = false}, "T2 traced: the traced clear leaves the reference's bytes");
    Expect(node_clears::list_trace.frames_left == 0
               && LinesWith("renodx_attila64: list trace: done meshes=70 other=0 records=1610 lines=1610 ") == 1
               && LinesWith("list trace: rec type=") == record_lines + 1610,
           "T2 traced: one totals line for the merged list's 70 meshes, a line for each of their 23 view lists");
    node_clears::list_trace = {};
  }
  Expect(LinesWith("renodx_attila64: NODE_CLEARS_ENTRY: first call (thread ") == 1, "N9: one first-call line for all calls");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // First, before anything else can map there. Execute: the fakes at the game's addresses, then the game's own code.
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("FAIL: the game range 0x400000..0x527d000 is taken\n");
    return 1;
  }
  if (argc < 2) {
    std::printf("FAIL: node_clears_test.exe <renodx_attila64.dll> [<game ELF> [stand-down | no-pool | pool-of-2 | key-0]]\n");
    return 1;
  }
  const std::wstring_view variant = ((argc >= 4) ? argv[3] : L"");
  for (uintptr_t base = 0x10000000; arena == nullptr && base < 0x70000000; base += 0x10000000) {
    arena = static_cast<uint8_t*>(
        VirtualAlloc(reinterpret_cast<void*>(base), ARENA_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  }
  if (arena == nullptr) {
    std::printf("FAIL: no memory for the test's arena (error %lu)\n", GetLastError());
    return 1;
  }
  page_gate.assign(ARENA_BYTES / PAGE, -1);
  main_thread = GetCurrentThreadId();
  Begin("start");
  CloseHandle(CreateThread(nullptr, 0, &Watchdog, nullptr, 0, nullptr));
  AddVectoredExceptionHandler(1, &GuardHandler);

  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  *std::strrchr(exe_dir, '\\') = '\0';
  api = MakeApi(exe_dir, GAME_HI_MIN);
  // The plugin's hook as its init leaves it: the loader, and the game's function it passes on to.
  loader = &api;
  originals[LABEL_NODE_CLEARS_ENTRY] = reinterpret_cast<void*>(&FakeOriginal);
  for (uint32_t table = 0; table < TABLES; ++table) {
    tables[table][CLEAR_SLOT] = ((TABLE_TYPES[table] == OTHER_TYPE)
                                     ? reinterpret_cast<void*>(&OtherClear)
                                     : reinterpret_cast<void*>(TEST_TYPES[TABLE_TYPES[table]].clear));
  }
  const auto write_fakes = [](bool clears_too) {
    WriteJump(GAME_WAIT, reinterpret_cast<void*>(&FakeWait));
    if (clears_too) {
      WriteJump(GAME_LIST_MERGE, reinterpret_cast<void*>(&FakeMerge));
      WriteJump(TEST_TYPES[0].clear, reinterpret_cast<void*>(&FakeSoldierClear));
      WriteJump(TEST_TYPES[1].clear, reinterpret_cast<void*>(&FakeRigidClear));
      WriteJump(TEST_TYPES[2].clear, reinterpret_cast<void*>(&FakeVegetationClear));
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
  };
  write_fakes(true);

  // N18: the DLL file holds the row's word and its site's word as whole strings (the batch tool's literals).
  {
    using std::string_view_literals::operator""sv;
    std::ifstream dll_file(argv[1], std::ios::binary);
    const std::string dll_bytes{std::istreambuf_iterator<char>(dll_file), std::istreambuf_iterator<char>()};
    Expect(dll_bytes.find("\0node clears\0"sv) != std::string::npos
               && dll_bytes.find("\0NODE_CLEARS_ENTRY\0"sv) != std::string::npos,
           "N18: the DLL file holds the row's word and its site's word as whole strings");
    Expect(ROW_NODE_CLEARS == 18 && ROW_COUNT == 30 && std::wstring_view(ROW_INI_KEYS[ROW_NODE_CLEARS]) == L"NodeClears"
               && SITES[LABEL_NODE_CLEARS_ENTRY].address == node_clears::NODE_CLEAR
               && SITES[LABEL_NODE_CLEARS_ENTRY].length == node_clears::HOOK_BYTES
               && SITES[LABEL_NODE_CLEARS_ENTRY].row == ROW_NODE_CLEARS && SITES[LABEL_NODE_CLEARS_ENTRY].kind == SITE_HOOK,
           "the row, its key and its one site: the node clear's first bytes, which the code check leaves out");
  }

  // The fake part never checks the game's code (its jumps sit in checked ranges): the seam, the pool, and the main
  // thread set per run.
  node_clears::state.pause = &Pause;
  constexpr const char* NO_POOL_LINE =
      "renodx_attila64: node clears: no pool (4 logical CPUs), the game's own clears run";
  // N17, in processes of their own: the pool's size where the process has four logical CPUs (none) or eight (two
  // threads), and no CPU sets of its own.
  const uint32_t variant_cpus = ((variant == L"no-pool") ? 4 : ((variant == L"pool-of-2") ? 8 : 0));
  const bool with_pool = (variant.empty() || variant == L"pool-of-2");
  if (variant_cpus != 0) {
    Begin("N17");
    DWORD_PTR process_affinity = 0;
    DWORD_PTR system_affinity = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &process_affinity, &system_affinity);
    DWORD_PTR narrowed = 0;
    for (uint32_t cpu = 0; cpu < 64 && static_cast<uint32_t>(std::popcount(narrowed)) < variant_cpus; ++cpu) {
      narrowed |= process_affinity & (DWORD_PTR{1} << cpu);
    }
    SetProcessDefaultCpuSets(GetCurrentProcess(), nullptr, 0);
    Expect(SetProcessAffinityMask(GetCurrentProcess(), narrowed) != FALSE
               && static_cast<uint32_t>(std::popcount(narrowed)) == variant_cpus,
           "N17: the process on four or eight logical CPUs");
  }
  // The plugin's threads by their name (the pool's unless another is asked for), as a trace of the game finds them.
  // COULD_NOT_LOOK when the list or a thread of this process could not be read, so that no count (0 included) can mean
  // "could not look". `priority`: the last one's.
  constexpr uint32_t COULD_NOT_LOOK = UINT32_MAX;
  const auto named_threads = [](std::wstring_view name = L"renodx_attila64 node clears", int* priority = nullptr) {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return COULD_NOT_LOOK;
    uint32_t named = 0;
    THREADENTRY32 entry = {.dwSize = sizeof(entry)};
    for (BOOL more = Thread32First(snapshot, &entry); more != FALSE; more = Thread32Next(snapshot, &entry)) {
      if (entry.th32OwnerProcessID != GetCurrentProcessId()) continue;
      const HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
      if (thread == nullptr) {
        // A thread that ended after the list was taken: never one of the pool's, which do not end.
        if (GetLastError() == ERROR_INVALID_PARAMETER) continue;
        named = COULD_NOT_LOOK;
        break;
      }
      wchar_t* description = nullptr;
      const bool read = SUCCEEDED(GetThreadDescription(thread, &description));
      const int thread_priority = GetThreadPriority(thread);
      CloseHandle(thread);
      if (!read) {
        named = COULD_NOT_LOOK;
        break;
      }
      if (description == name) {
        ++named;
        if (priority != nullptr) {
          *priority = thread_priority;
        }
      }
      LocalFree(description);
    }
    CloseHandle(snapshot);
    return named;
  };
  char pool_line[64] = "";
  if (variant == L"no-pool") {
    // The row then never has a main thread; Run sets one, so the transcription is still compared, every list its
    // game's loop.
    node_clears::StartPool(api);
    Expect(node_clears::state.pool_threads == 0 && LinesWith(NO_POOL_LINE) == 1 && LinesWith("node clears: ") == 1
               && named_threads() == 0,
           "N17: too few CPUs for a pool: its line, once, and no thread");
    RunFakeCases(false);
    Expect(node_clears::state.generation == 0 && LinesWith("the game's loop for a list") == 0,
           "N17: every list ran the game's loop, without a line");
  } else if (with_pool) {
    node_clears::StartPool(api);
    std::snprintf(pool_line, sizeof(pool_line), "renodx_attila64: node clears: pool of %u threads",
                  node_clears::state.pool_threads);
    Expect(node_clears::state.pool_threads >= 2 && node_clears::state.pool_threads <= node_clears::POOL_THREADS_CAP
               && (variant_cpus == 0 || node_clears::state.pool_threads == 2) && LinesWith(pool_line) == 1
               && LinesWith("node clears: ") == 1,
           "the pool: two threads or more on this PC (the split cases need them), exactly two on eight logical CPUs; "
           "its line");
    Expect(named_threads() == node_clears::state.pool_threads, "the pool's threads, each with the row's name");
    RunFakeCases(true);
  }

  Begin("game file");
  GameImage image;
  if (argc < 3 || MapGameElf(argv[2], &image) != 0) {
    std::printf("SKIPPED: the game-file part (node_clears_test.exe <renodx_attila64.dll> <game ELF>)\n");
    std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
    return ((failures == 0) ? EXIT_SKIPPED : failures);
  }
  api.game_hi = image.end;
  const auto at = [](uintptr_t address) { return reinterpret_cast<uint8_t*>(address); };
  const auto dword_at = [](uintptr_t address) { return *reinterpret_cast<const uint32_t*>(address); };
  const auto qword_at = [](uintptr_t address) { return *reinterpret_cast<const uint64_t*>(address); };

  // G1: each range's hash in memory, the check with the hook's jump in the site, and a changed byte at each end of
  // each range.
  Begin("G1");
  {
    using battle_step::CodeRange;
    using battle_step::Fnv1a;
    constexpr std::array<CodeRange, 8> RANGES = {{
        {0x33f6f16, 0xaac, 0x85ece068e109b1d8}, {0x3418500, 0xd7, 0x7ccfb2929bd2eaa8},
        {0x3512200, 0xd7, 0x9d6eb0636a5b1d0f},  {0x35170d0, 0xd7, 0xfee85593743a6a68},
        {0x353df40, 0x1e0, 0xe19543c6b4e8a4ca}, {0x338f690, 0x1e0, 0xcc06d9a62ca0d378},
        {0x3524ce0, 0x1e0, 0xf01c0fd1ae612ed0}, {0x354aca0, 0x1e0, 0xeff847d965c04b8b},
    }};
    for (size_t range = 0; range < RANGES.size(); ++range) {
      const CodeRange& row_range = node_clears::CODE_RANGES[range];
      Expect(Fnv1a<uint64_t>(at(RANGES[range].address), RANGES[range].length) == RANGES[range].hash
                 && row_range.address == RANGES[range].address && row_range.length == RANGES[range].length
                 && row_range.hash == RANGES[range].hash,
             "G1: each range's hash is the game's, in memory, and the row's table holds it");
    }
    const size_t lines = LinesWith("");
    Expect(node_clears::CheckGameCode(api) && LinesWith("") == lines, "G1: the game file passes the row's check, without a line");
    std::array<uint8_t, node_clears::HOOK_BYTES> game_bytes = {};
    std::memcpy(game_bytes.data(), at(GAME_NODE_CLEAR), game_bytes.size());
    const std::array<uint8_t, node_clears::HOOK_BYTES> jump = {0xe9, 0x12, 0x34, 0x56, 0x00, 0x54};
    std::memcpy(at(GAME_NODE_CLEAR), jump.data(), jump.size());
    Expect(node_clears::CheckGameCode(api) && LinesWith("") == lines, "G1: the check passes with the hook's jump in the site's bytes");
    std::memcpy(at(GAME_NODE_CLEAR), game_bytes.data(), game_bytes.size());
    for (const CodeRange& range : RANGES) {
      for (const uint32_t offset : {0u, range.length - 1}) {
        *at(range.address + offset) ^= 1;
        char line[96];
        std::snprintf(line, sizeof(line), "renodx_attila64: node clears: game code differs (%#x+%#x)", range.address,
                      range.length);
        const size_t before = LinesWith(line);
        const size_t all_before = LinesWith("");
        Expect(!node_clears::CheckGameCode(api) && LinesWith(line) == before + 1 && LinesWith("") == all_before + 1,
               "G1: a changed byte in a range is found, with the line that names the range");
        *at(range.address + offset) ^= 1;
      }
    }
  }

  // G2: the row's constants in the game's own code and tables.
  Begin("G2");
  {
    bool flags = node_clears::LIST_BLOCKS.size() == BLOCKS;
    constexpr std::array<uint32_t, BLOCKS> STARTS = {0x33f6f22, 0x33f7015, 0x33f7105, 0x33f71f5, 0x33f72e5, 0x33f73d5,
                                                     0x33f74c5, 0x33f75b5, 0x33f76a5, 0x33f7795, 0x33f7885};
    for (uint32_t block = 0; block < BLOCKS && flags; ++block) {
      const node_clears::ListBlock& row_block = node_clears::LIST_BLOCKS[block];
      // cmp byte [r14 + flag], 0; (je;) mov rdi, [r14 + group]; ... mov r15, [r14 + list]
      flags = row_block.start == STARTS[block] && dword_at(STARTS[block] + 3) == TEST_BLOCKS[block].flag
              && dword_at(STARTS[block] + 0xa + 3) == TEST_BLOCKS[block].group
              && dword_at(STARTS[block] + 0x1e + 3) == TEST_BLOCKS[block].list && row_block.flag == TEST_BLOCKS[block].flag
              && row_block.group == TEST_BLOCKS[block].group && row_block.list == TEST_BLOCKS[block].list;
    }
    Expect(flags, "G2: each block's flag, group and list offsets are its own instructions' operands, in the game's order");
    constexpr std::array<std::array<uintptr_t, 10>, 3> SLOT_WORDS = {{
        {0x3c58448, 0x3c58758, 0x3c58a68, 0x3c58d78, 0x3c59088, 0x3c59398, 0x3c596a8, 0x3c599b8, 0x3c59cc8, 0x3c59fd8},
        {0x3c55738, 0x3c55a38, 0x3c55d38, 0x3c56038, 0x3c56338, 0x3c56638, 0x3c56f38, 0x3c81608},
        {0x3c57538, 0x3c57838, 0x3c808f8},
    }};
    uint32_t slot_words = 0;
    for (uint32_t type = 0; type < SLOT_WORDS.size(); ++type) {
      for (const uintptr_t word : SLOT_WORDS[type]) {
        slot_words += (word != 0 && qword_at(word) == TEST_TYPES[type].clear) ? 1 : 0;
      }
    }
    Expect(slot_words == 21, "G2: the 21 table words that hold the three reviewed clears");
    Expect(qword_at(0x3c54638) == GAME_NODE_CLEAR && 0x33f6f1b + 7 + dword_at(0x33f6f1b + 2) == GAME_FLAG
               && node_clears::CLEAR_FLAG == GAME_FLAG && node_clears::MESH_CLEAR_SLOT == CLEAR_SLOT
               && node_clears::GROUP_WAIT == GAME_WAIT && node_clears::LIST_MERGE == GAME_LIST_MERGE,
           "G2: the node clear's one table word, its flag byte's address, the slot and the two calls");
    bool apart = true;
    for (const battle_step::CodeRange& range : node_clears::CODE_RANGES) {
      for (const Foreign& foreign : FOREIGN) {
        apart = apart && (foreign.address + std::max<uint32_t>(foreign.length, 1) <= range.address
                          || foreign.address >= range.address + range.length);
      }
      for (const Site& site : SITES) {
        apart = apart && (site.address + site.length <= range.address || site.address >= range.address + range.length);
      }
    }
    Expect(apart, "G2: no foreign row and no site of the plugin lies in a checked range");
    // The mesh offsets the row reads, in the clears' own code (one template three times).
    constexpr std::array<uint8_t, 8> TIMES_48 = {0x4b, 0x8d, 0x1c, 0x7f, 0x48, 0xc1, 0xe3, 0x04};
    constexpr std::array<uint8_t, 5> EARLY_RETURN_TEST = {0x41, 0x80, 0x7e, 0x28, 0x00};
    bool offsets = node_clears::VIEW_LISTS == VIEWS && node_clears::VIEW_STRIDE == 0x30 && node_clears::LIST_DIRTY == 0x28;
    for (uint32_t type = 0; type < TEST_TYPES.size(); ++type) {
      const uintptr_t clear = TEST_TYPES[type].clear;
      const node_clears::ReviewedClear& reviewed = node_clears::REVIEWED_CLEARS[type];
      offsets = offsets && reviewed.clear == clear && dword_at(clear + 0x6c) == TEST_TYPES[type].views
                && reviewed.view_lists == TEST_TYPES[type].views && dword_at(clear + 0xb2) == TEST_TYPES[type].views + 0x28
                && reviewed.dirty == TEST_TYPES[type].views + 0x28 && *at(clear + 0xbd) == VIEWS
                && std::memcmp(at(clear + 0x60), TIMES_48.data(), TIMES_48.size()) == 0
                && dword_at(clear + 0x1d) == TEST_TYPES[type].pool_block_word;
    }
    for (const uintptr_t merge : {uintptr_t{0x353df40}, uintptr_t{0x338f690}, uintptr_t{0x3524ce0}, GAME_LIST_MERGE}) {
      offsets = offsets && std::memcmp(at(merge + 0xb), EARLY_RETURN_TEST.data(), EARLY_RETURN_TEST.size()) == 0;
    }
    Expect(offsets, "G2: the view lists' base, stride and count, the dirty bytes and each merge's early return, as the "
                    "clears' and merges' own code has them");
    // A part header as the list trace reads it: the append's load of the capacity, and each merge's loads of a
    // part's used field and array.
    constexpr std::array<uint8_t, 4> CAPACITY_LOAD = {0x41, 0x8b, 0x14, 0x24};    // mov edx, [r12]
    constexpr std::array<uint8_t, 4> USED_LOAD = {0x8b, 0x5c, 0x11, 0x04};        // mov ebx, [rcx + rdx + 4]
    constexpr std::array<uint8_t, 5> DATA_LOAD = {0x48, 0x8b, 0x74, 0x11, 0x08};  // mov rsi, [rcx + rdx + 8]
    constexpr std::array<uint8_t, 4> TIMES_16 = {0x48, 0xc1, 0xe2, 0x04};         // shl rdx, 4
    bool headers = std::memcmp(at(0x353dc3e), CAPACITY_LOAD.data(), CAPACITY_LOAD.size()) == 0
                   && node_clears::PART_CAPACITY == 0 && node_clears::PART_USED == USED_LOAD.back()
                   && node_clears::PART_DATA == DATA_LOAD.back() && node_clears::PART_BYTES == (size_t{1} << TIMES_16.back());
    for (const uintptr_t merge : {uintptr_t{0x353df40}, uintptr_t{0x338f690}, uintptr_t{0x3524ce0}, GAME_LIST_MERGE}) {
      headers = headers && std::memcmp(at(merge + 0x149), TIMES_16.data(), TIMES_16.size()) == 0
                && std::memcmp(at(merge + 0x14d), USED_LOAD.data(), USED_LOAD.size()) == 0
                && std::memcmp(at(merge + 0x15b), DATA_LOAD.data(), DATA_LOAD.size()) == 0;
    }
    Expect(headers, "G2: a part header's capacity, used field, array and size, as the append's and each merge's loads "
                    "have them");
  }

  // G3: the game's own function as the referee, on its real clears and merges with clean lists.
  write_fakes(false);
  World world = NewWorld(true);
  Fill(&world, 0, 300, EXPECT_SPLIT, [](uint32_t /*index*/) { return MeshSpec{.table = 0}; });
  Fill(&world, 1, 300, EXPECT_SPLIT, [](uint32_t index) { return MeshSpec{.table = (index % 2 == 0) ? 1u : 4u}; });
  Fill(&world, 2, 300, EXPECT_SPLIT, [](uint32_t /*index*/) { return MeshSpec{.table = 2}; });
  Fill(&world, 3, 200, EXPECT_SPLIT, [](uint32_t index) { return MeshSpec{.table = index % 5}; });
  Fill(&world, 4, node_clears::SPLIT_MIN - 1, EXPECT_SERIAL, [](uint32_t /*index*/) { return MeshSpec{.table = 3}; });
  Fill(&world, 5, 300, EXPECT_SERIAL, [](uint32_t index) { return MeshSpec{.table = (index == 77) ? 5u : 0u}; });
  for (uint32_t block = 6; block < BLOCKS; ++block) {
    Fill(&world, block, 1 + (block % 3), EXPECT_SERIAL, [](uint32_t index) { return MeshSpec{.table = index % 3}; });
  }
  for (const uint32_t flagged : {1u, 5u, 8u}) {
    world.node[TEST_BLOCKS[flagged].flag] = 1;
  }
  Seal(&world);
  Begin("G3");
  const Result game = Run(world, RUN_GAME);
  {
    // The referee did the work: the three waits, the one mesh of this file's type, and every list zeroed.
    bool worked = game.events.size() == 3 && game.records.size() == 1 && game.flag == 1;
    for (uint32_t block = 0; block < BLOCKS; ++block) {
      uint64_t last = 1;
      std::memcpy(&last, game.arena.data() + (world.lists[block] - arena) + 0xf0, sizeof(last));
      worked = worked && last == 0;
    }
    Expect(worked && game.arena != world.seed, "G3: the game's own function ran on the arena");
  }
  if (with_pool) {
    Result split = Run(world, RUN_ROW);
    // The real clears keep no record: the split lists' order is the gate's to prove, the others' not recorded.
    Expect(Same(game, split) && split.splits == 4 && split.pool_touched[0] && split.pool_touched[1]
               && split.pool_touched[2] && split.pool_touched[3]
               && (split.claim & node_clears::CLAIM_FIELD_MASK)
                      == ((split.claim >> node_clears::CLAIM_COUNT_SHIFT) & node_clears::CLAIM_FIELD_MASK),
           "G3: the row with its pool leaves the game's bytes, pools, flag byte and waits");
    Begin("G3 held");
    const Result held = Run(world, RUN_ROW, {.gate = false, .pause = PAUSE_HOLD_ALL});
    Expect(Same(game, held) && held.splits == 4, "G3: the row with every pool thread held leaves them too");
    ReleasePool();
    // The lab build's count on the game's own clears, on a free PC and with every logical CPU busy twice over.
    if constexpr (wait_count::ON) {
      LARGE_INTEGER frequency = {};
      QueryPerformanceFrequency(&frequency);
      const wait_count::Totals& join = wait_count::node_join;
      for (const uint32_t load : {0u, 2 * std::thread::hardware_concurrency()}) {
        std::atomic<bool> stop = false;
        std::vector<std::thread> busy;
        for (uint32_t index = 0; index < load; ++index) {
          busy.emplace_back([&] {
            while (!stop.load(std::memory_order_relaxed)) _mm_pause();
          });
        }
        const uint64_t waits = join.waits.load();
        const uint64_t past = join.past_pauses.load();
        const uint64_t past_yields = join.past_yields.load();
        const int64_t ticks = join.ticks.load();
        const int64_t past_ticks = join.past_ticks.load();
        wait_count::node_join.past_longest.store(0);
        constexpr uint32_t ROUNDS = 1000;
        for (uint32_t round = 0; round < ROUNDS; ++round) {
          Begin("G3 wait count");
          Run(world, RUN_ROW, {.gate = false});
        }
        stop.store(true);
        for (std::thread& thread : busy) thread.join();
        const auto milliseconds = [&](int64_t counted) {
          return static_cast<double>(counted) * 1000.0 / static_cast<double>(frequency.QuadPart);
        };
        std::printf("  wait count, %u busy threads: %llu joins (%.3f ms), past the pauses %llu (%.3f ms, longest %.4f ms), "
                    "past the yields %llu\n",
                    load, join.waits.load() - waits, milliseconds(join.ticks.load() - ticks),
                    join.past_pauses.load() - past, milliseconds(join.past_ticks.load() - past_ticks),
                    milliseconds(join.past_longest.load()), join.past_yields.load() - past_yields);
        Expect(join.waits.load() - waits == uint64_t{4} * ROUNDS, "G3 wait count: every split's join is counted once");
      }
    }
  }

  // G4: through the built DLL, last: its hooks change the image. The flags clear: the DLL's handler is entered at
  // the game's address, and the waits were G3's to compare.
  Begin("G4");
  for (const uint32_t flagged : {1u, 5u, 8u}) {
    world.seed[(world.node - arena) + TEST_BLOCKS[flagged].flag] = 0;
  }
  const std::string ini_path = std::string(exe_dir) + "\\ReShade.ini";
  DeleteFileA(ini_path.c_str());
  // `key-0`: the add-on's value key ParallelNodeClears=0 (plugin_block.h INI_PARALLEL_NODE_CLEARS): the row is in and
  // checked, its one line comes at init, and no start makes a pool. The soldier pack, on without a key, would make the
  // same pool for itself (pack_rows_test.cpp has its cases): off where this row stays off.
  constexpr const char* KEY_0_LINE = "renodx_attila64: node clears: ParallelNodeClears 0, the game's own clears run";
  const std::wstring wide_ini_path(ini_path.begin(), ini_path.end());
  if (variant == L"key-0") {
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PARALLEL_NODE_CLEARS, L"0", wide_ini_path.c_str());
  }
  if (!with_pool) {
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_PACK_ROWS, L"0", wide_ini_path.c_str());
  }
  // The particle sum row has no key here, as at a player's first start: on, for its thread's start (`ahead_is`, below).
  WriteTweakObjects();
  WriteLoaderGuards();
  const Plugin plugin = LoadPlugin(argv[1]);
  if (plugin.init == nullptr) return failures + 1;
  {
    const std::scoped_lock lock(log_mutex);
    log_lines.clear();
  }
  constexpr const char* LIST_LINE = "renodx_attila64: node clears: the game's loop for a list";
  constexpr const char* TYPE_LINE = "renodx_attila64: node clears: the game's loop for a list (a type not reviewed)";
  constexpr const char* OFF_THREAD_LINE = "renodx_attila64: node clears: off the render thread (thread ";
  Expect(plugin.init(&api) == 0 && (plugin.block->rows_applied & RowBit(ROW_NODE_CLEARS)) != 0
             && Logged("renodx_attila64: site NODE_CLEARS_ENTRY 0x33f6f10: applied") && Logged(", node clears on")
             && *at(GAME_NODE_CLEAR) == 0xe9 && LinesWith(KEY_0_LINE) == ((variant == L"key-0") ? 1u : 0u)
             && LinesWith("node clears: ") == LinesWith(KEY_0_LINE),
         "G4: the DLL's init puts the row in on the game's code, without a line of the row (with the value key 0: "
         "that key's line)");
  DeleteFileA(ini_path.c_str());
  // particle_ahead.hpp's thread, which the DLL makes at the game's start: `line` alone of its lines, once, and the
  // thread with its priority, or no thread.
  const auto ahead_is = [&](const char* line, int expected_priority) {
    int priority = THREAD_PRIORITY_ERROR_RETURN;
    const bool made = expected_priority != THREAD_PRIORITY_ERROR_RETURN;
    return LinesWith(line) == 1 && LinesWith("particles ahead: ") == 1
           && named_threads(L"renodx_attila64 particles ahead", &priority) == (made ? 1u : 0u)
           && priority == expected_priority;
  };
  constexpr const char* AHEAD_LINE = "renodx_attila64: particles ahead: on";
  Expect(LinesWith("particles ahead: ") == 0 && named_threads(L"renodx_attila64 particles ahead") == 0,
         "G4 particles ahead: no line and no thread before the game's start");
  const auto same_bytes = [&game](const Result& result) {
    return result.arena == game.arena && result.pools == game.pools && result.flag == game.flag;
  };
  Begin("G4 before the start");
  Expect(same_bytes(Run(world, RUN_GAME_SITE, {.gate = false})) && LinesWith(LIST_LINE) == 0
             && LinesWith("renodx_attila64: NODE_CLEARS_ENTRY: first call (thread ") == 1,
         "G4: before the game's start the hook passes on to the game's function");
  if (with_pool) {
    plugin.game_started(&api);
    // The same rule in the same process: the DLL's pool is as large as this file's, beside it.
    Expect(LinesWith(pool_line) == 1 && LinesWith("node clears: ") == 1
               // The soldier pool's, the scenery pool's, the vegetation pool's and the two detail pools' lines are their unbuilt objects'
               // (fake_loader.hpp); no other row has one.
               && LinesWith("game code differs")
                      == LinesWith("soldier pool: game code differs (0x52700d0+0x8)")
                             + LinesWith("scenery pool: game code differs (0x525be78+0x8)")
                             + LinesWith("vegetation pool: game code differs (0x526ff08+0x8)")
                             + LinesWith("decal-dirt pool: game code differs (0x526fdd8+0x8)")
                             + LinesWith("billboard pool: game code differs (0x526ffa0+0x8)")
               && named_threads() == 2 * node_clears::state.pool_threads,
           "G4: the start checks the code again and makes the pool: its line, once, and its named threads");
    Expect(ahead_is(AHEAD_LINE, THREAD_PRIORITY_ABOVE_NORMAL),
           "G4 particles ahead: the start makes the thread, above normal beside a normal main thread");
    Begin("G4 after the start");
    const Result after = Run(world, RUN_GAME_SITE);
    Expect(same_bytes(after) && LinesWith(TYPE_LINE) == 1 && LinesWith(LIST_LINE) == 1 && after.pool_touched[0]
               && after.pool_touched[1] && after.pool_touched[2] && after.pool_touched[3],
           "G4: after the start the DLL's transcription with its pool leaves the game's bytes; the type line once");
    Expect(same_bytes(Run(world, RUN_GAME_SITE, {.gate = false}, true)) && LinesWith(OFF_THREAD_LINE) == 1
               && same_bytes(Run(world, RUN_GAME_SITE, {.gate = false}, true)) && LinesWith(OFF_THREAD_LINE) == 1,
           "G4: from a second thread the game's function, with the off-thread line once");
    plugin.game_started(&api);
    Expect(LinesWith("node clears: ") == 3 && same_bytes(Run(world, RUN_GAME_SITE)) && LinesWith(LIST_LINE) == 1,
           "G4: a second start makes no second pool and no line; the row goes on");
    Expect(ahead_is(AHEAD_LINE, THREAD_PRIORITY_ABOVE_NORMAL), "G4 particles ahead: a second start makes no second thread");
  } else {
    // The two starts that leave the row off, each with its one line. `stand-down`: a byte the clean lists never run
    // (the first of the vegetation merge's working path, past its early return's jump), changed after init, which
    // the start's re-check finds. `no-pool`: the process is on N17's four logical CPUs. `key-0`: the row's line came
    // at init, and the start adds none (its code is not read again, no pool is asked for).
    // The particle sums' thread beside it: stood down by a byte of its own code, not made on four logical CPUs, and with
    // `key-0`, where nothing is wrong for it, made at the main thread's priority, here a higher one than its own.
    const char* start_line = NO_POOL_LINE;
    const char* ahead_line = "renodx_attila64: particles ahead: no thread (4 logical CPUs), ";
    int ahead_priority = THREAD_PRIORITY_ERROR_RETURN;
    if (variant == L"stand-down") {
      *at(0x3524ce0 + 0x16) ^= 1;
      start_line = "renodx_attila64: node clears: game code differs (0x3524ce0+0x1e0)";
      *at(particle_ahead::TYPE_COUNT) ^= 1;
      ahead_line = "renodx_attila64: particles ahead: game code differs (0x34ace20+0xa4)";
    } else if (variant == L"key-0") {
      start_line = KEY_0_LINE;
      ahead_line = AHEAD_LINE;
      ahead_priority = THREAD_PRIORITY_HIGHEST;
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    }
    plugin.game_started(&api);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    Expect(ahead_is(ahead_line, ahead_priority), "G4 particles ahead: its one line, and the thread only with nothing in its way");
    Expect(LinesWith(start_line) == 1 && LinesWith("node clears: ") == 1,
           "G4 off: the row's one line (the changed range, no pool, or the value key 0), and no pool line");
    Begin("G4 off");
    Expect(same_bytes(Run(world, RUN_GAME_SITE, {.gate = false})) && LinesWith(LIST_LINE) == 0,
           "G4 off: the call after the start is the game's function");
    Expect(same_bytes(Run(world, RUN_GAME_SITE, {.gate = false}, true)) && LinesWith(OFF_THREAD_LINE) == 0
               && LinesWith("node clears: ") == 1,
           "G4 off: a call from a second thread too, without the off-thread line (the row has no main thread)");
    plugin.game_started(&api);
    Expect(LinesWith("node clears: ") == 1, "G4 off: a second start adds no line of the row");
    Expect(ahead_is(ahead_line, ahead_priority), "G4 particles ahead: a second start changes nothing");
    Expect(named_threads() == 0, "G4 off: no thread with the row's name (the DLL made no pool, not a part of one)");
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
