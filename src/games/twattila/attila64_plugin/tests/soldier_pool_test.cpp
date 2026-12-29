/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The block pools (block_pool.hpp's kernel; the soldier pool's soldier_pool.hpp, the scenery pool's rigid_pool.hpp and
// the vegetation pool's vegetation_pool.hpp, their steps and game-start checks in main.cpp) against the game's
// allocators of soldier, rigid, decal and vegetation draw items: the same scripts of allocations, resets, frees and rebuilds through a referee and through ours, on one
// arena at fixed addresses, so pointers, block words and chain shapes can be compared. Every case runs per pool
// object of ours (OURS); a case of the rigid, the decal or the vegetation list has its list's name in front, the
// soldier pool's none.
// - Part 1, without the game file: this file's own copy of the headers behind a fake loader hook at each of the
//   game's two entries, and as the referee this file's transcription of the game's per-thread path (each line cites
//   its address). The pass-through cases end in a counting fake behind the entry's three pushes.
// - Part 2, with the game file: the code hashes, each list sort at two address layouts (with the grass sort as the
//   control that must differ), then the game's own entry, reset, free and slot resize as the referee, and the built
//   DLL on the mapped file: its init and game-start cases per pool key, and the same scripts entered at the game's
//   address.
// The rigid and the decal list share one entry and one hook: their cases also run with the other list's calls in
// between ("mixed"), and with one list off and the other on. The vegetation list shares its entry with the grass
// list, which stays the game's: in part 1 a grass call must end in the counting fake (K-5); in part 2 the grass
// list's calls with vegetation calls between them must lie where the game alone puts them (D-1a: one thread, by
// chain place and offset), the vegetation scripts run with grass calls between them ("mixed"), and four threads on
// both lists keep each list's chain its own, every grass pointer in the grass chain, none overlapping (K-1 mixed).
// The two detail pools (detail_pool.hpp: the decal-dirt list and the billboard list) have an entry, a hook and a
// pool key row each behind one ini key, so every case of one runs with the other's hook in. Each reads its list's
// sort from one sort call window: "I-2 (w)" has a case per form of the window, and the compare of a later start.
// A failure is one line `FAIL: <case>: <what>`; a fault or a hang names the case it happened in.
// soldier_pool_test.exe <renodx_attila64.dll> [<game ELF>] [-bench [-threads=<n>]]
// [-pool=<soldier|rigid|decal|vegetation|decal-dirt|billboard|grass>] [-only=<script>]; exit code = failures (at
// most 76), 77 with none when the game-file part did not run, 124 when a case hung.
// With -pool=<name> and no -bench: that pool's cases alone (of its pool key's cases those of its own list).
// With -bench: the timing arms only, of the soldier pool or of the one -pool= names; the grass list's arms (its calls
// through the vegetation pool's hook against the game's entry) are recorded, not judged (0 = every bar passed, 1 = a bar
// failed, or a check before the arms did, or -threads= is none of 31, 16, 8, 1; 3 = the run is void, 77 = recorded
// without the game file, not judged; without the game file a failed check gives the failure count and no arm).
// The 31-thread arm (more threads than the 16 CPUs a run is given: ours never slower) runs only with -threads=31.
// With -only=<script> (K-3, K-2m, ...): of the scripts that one alone, in both parts, and none of the cases that are
// no script (a changed build's verdict in a case that an earlier case's fault would hide).

#include <windows.h>

#include <emmintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <numeric>
#include <random>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../block_pool.hpp"
#include "../detail_pool.hpp"
#include "../hooks.hpp"
#include "../patcher.hpp"
#include "../perffix_module.hpp"
#include "../rigid_pool.hpp"
#include "../soldier_pool.hpp"
#include "../vegetation_pool.hpp"
#include "fake_loader.hpp"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::test;
using battle_step::At;
using block_pool::PoolFn;

// A list sort's keys: one uint64_t; the decal list's int32_t, then the float 4 bytes below it; the vegetation list's
// uint64_t, then the float 8 bytes above it; the billboard list's one uint32_t.
enum Keys : uint8_t { KEYS_UINT64, KEYS_DECAL, KEYS_VEGETATION, KEYS_UINT32 };

// A pool object under test: the game's addresses and layout once more, as this file's own literals (the headers'
// constants are under test), and the headers' state for it.
struct Pool {
  const char* name;       // in front of its cases' names (the soldier pool: none)
  const char* list_word;  // its sort's word in the probe's line
  uintptr_t object;
  uintptr_t entry;
  uintptr_t table;
  uintptr_t reset;   // the per-frame reset of a mesh kind of this list
  uintptr_t free;    // the list's free; 0: the list has none (its chain goes in its teardown; this file's own loop)
  uintptr_t resize;  // the slot table's resize, as the list's setup and teardown call it
  uintptr_t sort;
  uintptr_t sort_finish;
  uint32_t data;         // a block's data bytes: the next block's address at +data, the used word at +data + 8
  uint32_t item_bytes;   // an item as the add sites ask for it (`mov esi, <bytes>`, `mov edx, 2`)
  uint32_t frame_items;  // K-2's frame: four takes of blocks
  size_t key_at;         // the sort's first key
  size_t serial_at;      // where the sort cases keep a record's number: bytes the sort does not read
  Keys keys;
  int sibling;  // the other object behind the same entry (an index of POOLS), or -1
  void* replacement;  // null, with every pointer below: an object that stays the game's (no state of ours)
  block_pool::WayBack* way_back;
  std::atomic<bool>* reviewed;
  block_pool::ThreadBatch* batches;
  std::shared_mutex* chain;
};
// Soldier: need 0x10c, 14 to a block. Rigid: need 0xcc, 19 to a block. Decal: need 0xa4, 24 to a block. Vegetation:
// need 0xc4, 20 to a block. Decal dirt: need 0xf4, 16 to a block. Billboard: need 0x5c, 44 to a block. Grass: need
// 0x74, 34 to a block.
const std::array<Pool, 7> POOLS = {{
    {.name = "", .list_word = "list", .object = 0x52700d0, .entry = 0x353dd70, .table = 0x3c7fc10, .reset = 0x3418500, .free = 0x34f40d0, .resize = 0x353e690, .sort = 0x353e120,
     .sort_finish = 0x353e470, .data = 0xf78, .item_bytes = 0x108, .frame_items = 400, .key_at = 0x78, .serial_at = 0,
     .keys = KEYS_UINT64, .sibling = -1, .replacement = reinterpret_cast<void*>(&soldier_pool::PoolEntry),
     .way_back = &soldier_pool::way_back, .reviewed = &block_pool::review<0xf78, 0x52700d0>.reviewed,
     .batches = block_pool::batches<0xf78, 0x52700d0>.data(), .chain = &block_pool::chain_lock<0xf78, 0x52700d0>.chain},
    {.name = "rigid ", .list_word = "rigid list", .object = 0x525be78, .entry = 0x33937a0,
     .table = 0x3c1c4e0, .reset = 0x3512200, .free = 0x34f44f0, .resize = 0x338f900,
     .sort = 0x3392d90, .sort_finish = 0x33931a0, .data = 0xfa0, .item_bytes = 0xc8, .frame_items = 19 * 8 * 4,
     .key_at = 0x50, .serial_at = 0x60, .keys = KEYS_UINT64, .sibling = 2, .replacement = reinterpret_cast<void*>(&rigid_pool::RigidPoolEntry), .way_back = &rigid_pool::way_back,
     .reviewed = &block_pool::review<0xfa0, 0x525be78>.reviewed, .batches = block_pool::batches<0xfa0, 0x525be78>.data(),
     .chain = &block_pool::chain_lock<0xfa0, 0x525be78>.chain},
    {.name = "decal ", .list_word = "decal list", .object = 0x5270200, .entry = 0x33937a0,
     .table = 0x3c1c4e0, .reset = 0x3461430, .free = 0, .resize = 0x338f900, .sort = 0x3538730,
     .sort_finish = 0x3538830, .data = 0xfa0, .item_bytes = 0xa0, .frame_items = 24 * 8 * 4, .key_at = 0x40,
     .serial_at = 0x48, .keys = KEYS_DECAL, .sibling = 1, .replacement = reinterpret_cast<void*>(&rigid_pool::RigidPoolEntry), .way_back = &rigid_pool::way_back,
     .reviewed = &block_pool::review<0xfa0, 0x5270200>.reviewed, .batches = block_pool::batches<0xfa0, 0x5270200>.data(),
     .chain = &block_pool::chain_lock<0xfa0, 0x5270200>.chain},
    {.name = "vegetation ", .list_word = "list", .object = 0x526ff08, .entry = 0x3542c30,
     .table = 0x3c80da0, .reset = 0x35170d0, .free = 0x3524ec0, .resize = 0x35437a0, .sort = 0x35247b0,
     .sort_finish = 0x35248b0, .data = 0xfc0, .item_bytes = 0xc0, .frame_items = 20 * 8 * 4, .key_at = 0,
     .serial_at = 0x10, .keys = KEYS_VEGETATION, .sibling = 6,
     .replacement = reinterpret_cast<void*>(&vegetation_pool::VegetationEntry), .way_back = &vegetation_pool::way_back,
     .reviewed = &block_pool::review<0xfc0, 0x526ff08>.reviewed, .batches = block_pool::batches<0xfc0, 0x526ff08>.data(),
     .chain = &block_pool::chain_lock<0xfc0, 0x526ff08>.chain},
    {.name = "decal-dirt ", .list_word = "list", .object = 0x526fdd8, .entry = 0x3547020,
     .table = 0x3c80f20, .reset = 0x35141a0, .free = 0x35278f0, .resize = 0x3547c10, .sort = 0x3527230,
     .sort_finish = 0x3527580, .data = 0xff0, .item_bytes = 0xf0, .frame_items = 16 * 8 * 4, .key_at = 0x50,
     .serial_at = 0x60, .keys = KEYS_UINT64, .sibling = -1,
     .replacement = reinterpret_cast<void*>(&detail_pool::DecalDirtPoolEntry), .way_back = &detail_pool::decal_dirt::way_back,
     .reviewed = &block_pool::review<0xff0, 0x526fdd8>.reviewed, .batches = block_pool::batches<0xff0, 0x526fdd8>.data(),
     .chain = &block_pool::chain_lock<0xff0, 0x526fdd8>.chain},
    {.name = "billboard ", .list_word = "list", .object = 0x526ffa0, .entry = 0x3541130,
     .table = 0x3c80510, .reset = 0x35187d0, .free = 0x3523080, .resize = 0x3541d80, .sort = 0x35229d0,
     .sort_finish = 0x3522d20, .data = 0xfd0, .item_bytes = 0x58, .frame_items = 44 * 8 * 4, .key_at = 0,
     .serial_at = 0x50, .keys = KEYS_UINT32, .sibling = -1,
     .replacement = reinterpret_cast<void*>(&detail_pool::BillboardPoolEntry), .way_back = &detail_pool::billboard::way_back,
     .reviewed = &block_pool::review<0xfd0, 0x526ffa0>.reviewed, .batches = block_pool::batches<0xfd0, 0x526ffa0>.data(),
     .chain = &block_pool::chain_lock<0xfd0, 0x526ffa0>.chain},
    // The grass list's object, behind the vegetation pool's entry: the game's alone (its sort orders equal keys by
    // address). Its reset here is this file's transcription; it has no script of its own but D-1a's.
    {.name = "grass ", .list_word = "", .object = 0x526fe70, .entry = 0x3542c30,
     .table = 0x3c80da0, .reset = 0, .free = 0, .resize = 0, .sort = 0x3524fb0,
     .sort_finish = 0x35250c0, .data = 0xfc0, .item_bytes = 0x70, .frame_items = 34 * 8 * 4, .key_at = 0,
     .serial_at = 0, .keys = KEYS_UINT64, .sibling = 3, .replacement = nullptr, .way_back = nullptr,
     .reviewed = nullptr, .batches = nullptr, .chain = nullptr},
}};
// The objects whose entry's replacement runs block_pool.hpp's kernel for them: every case runs on each of these.
const std::span<const Pool, 6> OURS = std::span(POOLS).first<6>();
// The pool the helpers below work on; `mixed`: every allocation and reset of a script or a threaded run is followed
// by the same on the sibling object.
const Pool* spec = POOLS.data();
bool mixed = false;

constexpr uintptr_t GAME_HEAP = 0x525f10;
constexpr uintptr_t GAME_HEAP_FREE = 0x525fd0;
constexpr uintptr_t GRASS_SORT = 0x3524fb0;
constexpr uintptr_t GRASS_SORT_FINISH = 0x35250c0;
// The import slots the pools' code calls through: the lock, the unlock, and the list sorts' copy.
constexpr uintptr_t LOCK_SLOT = 0x4bf0a20;
constexpr uintptr_t UNLOCK_SLOT = 0x4bf0a18;
constexpr uintptr_t COPY_SLOT = 0x4bf0650;
constexpr size_t HEAD = 0x8;
constexpr size_t CURRENT = 0x10;
constexpr size_t COUNT = 0x18;
constexpr size_t MODE = 0x30;
constexpr size_t INDEX_OBJECT = 0x38;
constexpr size_t SLOT_CAPACITY = 0x40;
constexpr size_t SLOT_COUNT = 0x44;
constexpr size_t SLOTS = 0x48;
constexpr size_t LOCK_DEPTH = 0x50;
constexpr uint8_t ITEM_ALIGN = 2;
// The bounds and the run rule follow the header's batch size, which is the designs' own number.
constexpr uint32_t TAKE = block_pool::BLOCKS_PER_TAKE;
static_assert(TAKE == 8, "the pools take 8 blocks at a time (a bench variant's DLL is built without this file)");

std::string case_label = "start";
std::atomic<uint64_t> case_started = 0;

// The name of a case of the pool under test.
std::string Named(const std::string& name) {
  return spec->name + name;
}

void Begin(const std::string& name) {
  case_label = name;
  case_started.store(GetTickCount64());
  std::printf("  %s\n", name.c_str());
}

void CheckAs(const char* label, bool ok, const char* what) {
  ++checks;
  if (ok) {
    return;
  }
  ++failures;
  std::printf("FAIL: %s: %s\n", label, what);
}

// The exit code of a run with `failure_count` failures: the count, below the codes the callers read as "skipped" and
// "hung" (124).
int FailureExit(int failure_count) {
  return std::min(failure_count, EXIT_SKIPPED - 1);
}

void Check(bool ok, const char* what) {
  CheckAs(case_label.c_str(), ok, what);
}

LONG CALLBACK FaultHandler(EXCEPTION_POINTERS* exception) {
  const DWORD code = exception->ExceptionRecord->ExceptionCode;
  if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_PRIV_INSTRUCTION
      && code != EXCEPTION_BREAKPOINT && code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_STACK_OVERFLOW) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  std::printf("FAIL: %s: fault %#lx at %p (%d failure(s) before it)\n", case_label.c_str(), code,
              exception->ExceptionRecord->ExceptionAddress, failures);
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), static_cast<UINT>(FailureExit(failures + 1)));
  return EXCEPTION_CONTINUE_SEARCH;
}

DWORD WINAPI Watchdog(void* /*unused*/) {
  for (;;) {
    Sleep(100);
    if (GetTickCount64() - case_started.load() > 120000) {
      std::printf("FAIL: %s: ran past 120 s (a hang)\n", case_label.c_str());
      std::fflush(stdout);
      TerminateProcess(GetCurrentProcess(), 124);
    }
  }
}

uint8_t* At8(uintptr_t address) {
  return reinterpret_cast<uint8_t*>(address);
}

// The heap behind the game's heap function: blocks at a fixed stride from one base, in call order, filled with 0xcd
// (a word the pool's code must write before it reads it shows as 0xcdcd...). Nothing is handed out twice. The stride
// is the largest block of the pools: the decal-dirt pool's.
constexpr size_t STRIDE = 0x1000;
constexpr uint32_t ARENA_BLOCKS = 16384;
uint8_t* arena = nullptr;
std::atomic<uint32_t> arena_next = 0;
std::atomic<uint32_t> free_calls = 0;
// Two threads inside the heap function at once: no lock holds the chain step. The armed call waits for that, 50 ms.
std::atomic<int> in_heap = 0;
std::atomic<bool> heap_overlap = false;
std::atomic<bool> hold_armed = false;

uint8_t* ATTILA64_GAME_CALL ArenaAllocate(uint64_t bytes, uint32_t heap) noexcept {
  if (in_heap.fetch_add(1) != 0) {
    heap_overlap.store(true);
  }
  if (hold_armed.exchange(false)) {
    const uint64_t start = GetTickCount64();
    while (!heap_overlap.load() && GetTickCount64() - start < 50) {
      _mm_pause();
    }
  }
  const uint32_t block = arena_next.fetch_add(1);
  if (bytes > STRIDE || heap != 0 || block >= ARENA_BLOCKS) {
    std::printf("FAIL: %s: the heap fake was asked for %#llx bytes of heap %u as block %u\n", case_label.c_str(), bytes,
                heap, block);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(FailureExit(failures + 1)));
  }
  in_heap.fetch_sub(1);
  return arena + (block * STRIDE);
}

void ATTILA64_GAME_CALL ArenaFree(void* /*block*/) noexcept {
  free_calls.fetch_add(1);
}

// The game's index object: its second virtual gives the calling thread's index.
thread_local uint32_t thread_index = 0;
uint32_t ATTILA64_GAME_CALL IndexCount(void* /*object*/) noexcept {
  return 0;
}
uint32_t ATTILA64_GAME_CALL IndexOfThread(void* /*object*/) noexcept {
  return thread_index;
}
std::array<void*, 2> index_table = {reinterpret_cast<void*>(&IndexCount), reinterpret_cast<void*>(&IndexOfThread)};
void* index_object = index_table.data();

// The game's lock of a pool, as the loader's shim keeps it in the object's own lock bytes: recursive, on an SRW
// lock. The counting pair is for the cases, the quiet pair for the timing arms on the game file (no shared counter
// beside the lock; the recorded arm without the game file runs the Model, which counts its takes).
struct GameLock {
  SRWLOCK lock;
  DWORD owner;
  uint32_t depth;
};
std::atomic<uint32_t> lock_calls = 0;
int ATTILA64_GAME_CALL QuietLock(void* mutex) noexcept {
  auto* lock = static_cast<GameLock*>(mutex);
  if (lock->owner != GetCurrentThreadId()) {
    AcquireSRWLockExclusive(&lock->lock);
    lock->owner = GetCurrentThreadId();
  }
  ++lock->depth;
  return 0;
}
int ATTILA64_GAME_CALL QuietUnlock(void* mutex) noexcept {
  auto* lock = static_cast<GameLock*>(mutex);
  if (--lock->depth == 0) {
    lock->owner = 0;
    ReleaseSRWLockExclusive(&lock->lock);
  }
  return 0;
}
int ATTILA64_GAME_CALL CountingLock(void* mutex) noexcept {
  lock_calls.fetch_add(1);
  return QuietLock(mutex);
}
void* ATTILA64_GAME_CALL CopyImport(void* to, const void* from, size_t bytes) noexcept {
  return std::memmove(to, from, bytes);
}

// A pool object as the game's setup leaves it in thread mode: the table word, the mode byte, the index object, and
// a slot table of `slot_count` zero slots (its storage: this pool's array, capacity all of it). SetUpPool: the pool
// under test and its sibling so, on an empty arena. `table` 0: the game's.
alignas(64) std::array<std::array<uint8_t*, 512>, POOLS.size()> slot_tables = {};
std::array<uint8_t*, 512>& SlotsOf(const Pool& pool) {
  return slot_tables[static_cast<size_t>(&pool - POOLS.data())];
}
void SetUpPool(uint32_t slot_count, uintptr_t table = 0) {
  for (const Pool* pool : {spec, (spec->sibling < 0) ? nullptr : &POOLS[static_cast<size_t>(spec->sibling)]}) {
    if (pool == nullptr) {
      continue;
    }
    uint8_t* object = At8(pool->object);
    std::memset(object - 0x10, 0, 0x90);
    At<uint64_t>(object, 0) = ((table == 0) ? pool->table : table);
    At<uint8_t>(object, MODE) = 1;
    At<void*>(object, INDEX_OBJECT) = &index_object;
    At<uint32_t>(object, SLOT_CAPACITY) = static_cast<uint32_t>(SlotsOf(*pool).size());
    At<uint32_t>(object, SLOT_COUNT) = slot_count;
    At<uint8_t**>(object, SLOTS) = SlotsOf(*pool).data();
    SlotsOf(*pool).fill(nullptr);
  }
  std::memset(arena, 0xcd, arena_next.load() * STRIDE);
  arena_next.store(0);
  free_calls.store(0);
  lock_calls.store(0);
  heap_overlap.store(false);
}

// The referee of part 1: the game's per-thread path, transcribed from the soldier pool's (0x353e800; the scenery
// pool's 0x31aa610 is the same code with its own block size). Its lock is the model's own.
SRWLOCK model_lock = SRWLOCK_INIT;
ATTILA64_GAME_CALL void* Model(void* pool, uint64_t size, uint32_t align_log2) noexcept {
  const size_t next_at = spec->data;
  const size_t used_at = spec->data + 8;
  const int64_t align = static_cast<int32_t>(1u << (align_log2 & 31));  // 0x353e811..0x353e81a
  const uint64_t need = size + static_cast<uint64_t>(align);            // 0x353e81d
  const uint32_t index = IndexOfThread(At<void*>(pool, INDEX_OBJECT));   // 0x353e820..0x353e82a
  uint8_t** table = At<uint8_t**>(pool, SLOTS);                          // 0x353e82d
  uint8_t* block = table[index];                                         // 0x353e831
  if (block == nullptr || need > uint64_t{spec->data - At<uint32_t>(block, used_at)}) {  // 0x353e836..0x353e84b
    AcquireSRWLockExclusive(&model_lock);                                                 // 0x353e858
    lock_calls.fetch_add(1);
    if (At<uint8_t*>(pool, HEAD) == nullptr) {             // 0x353e8ad
      block = ArenaAllocate(uint64_t{spec->data} + 0x10, 0);  // 0x353e8d0..0x353e8f5
      At<uint8_t*>(block, next_at) = nullptr;
      At<uint32_t>(block, used_at) = 0;
      At<uint8_t*>(pool, HEAD) = block;
      ++At<uint32_t>(pool, COUNT);
    } else {
      block = At<uint8_t*>(At<uint8_t*>(pool, CURRENT), next_at);  // 0x353e8b4..0x353e8b8
      if (block != nullptr) {
        At<uint32_t>(block, used_at) = 0;  // 0x353e8c4
      } else {
        block = ArenaAllocate(uint64_t{spec->data} + 0x10, 0);  // 0x353e8fa..0x353e926
        At<uint8_t*>(block, next_at) = nullptr;
        At<uint32_t>(block, used_at) = 0;
        At<uint8_t*>(At<uint8_t*>(pool, CURRENT), next_at) = block;
        ++At<uint32_t>(pool, COUNT);
      }
    }
    At<uint8_t*>(pool, CURRENT) = block;  // 0x353e929
    table[index] = block;                 // 0x353e92d
    ReleaseSRWLockExclusive(&model_lock);  // 0x353e938
  }
  const uint32_t used = At<uint32_t>(block, used_at);  // 0x353e83b / 0x353e942
  auto address = reinterpret_cast<uintptr_t>(block) + used;  // 0x353e94a
  if ((address & static_cast<uintptr_t>(align - 1)) != 0) {  // 0x353e94e..0x353e956
    address = (address & static_cast<uintptr_t>(-align)) + static_cast<uintptr_t>(align);  // 0x353e958..0x353e961
  }
  At<uint32_t>(block, used_at) = used + static_cast<uint32_t>(need);  // 0x353e964..0x353e967
  return reinterpret_cast<void*>(address);
}

// A pool's per-frame reset (the soldier meshes': 0x3418508..0x3418554; the others' the same stores on their own
// object). `game`: the game's own function on the mapped file, on a zeroed mesh of its own (no lists, no parts);
// else, and for a pool without a reset here (the grass list), this file's transcription.
void ResetPool(const Pool& pool, bool game) {
  uint8_t* object = At8(pool.object);
  if (game && pool.reset != 0) {
    static std::array<uint8_t, 0x800> mesh;
    mesh.fill(0);
    reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*)>(pool.reset)(mesh.data());
    return;
  }
  uint8_t* head = At<uint8_t*>(object, HEAD);
  At<uint8_t*>(object, CURRENT) = head;
  if (head != nullptr) {
    At<uint32_t>(head, pool.data + 8) = 0;
  }
  for (uint32_t slot = 0; slot < At<uint32_t>(object, SLOT_COUNT); ++slot) {
    At<uint8_t**>(object, SLOTS)[slot] = nullptr;
  }
}

// Every call of a script goes through this one function: the entry's caller, whose own range a pass-through must
// return into (the range is found from `call_mark`, an address inside it).
void* call_mark = nullptr;
void* volatile last_result = nullptr;
[[gnu::noinline]] void* Mark() {
  return __builtin_return_address(0);
}
[[gnu::noinline]] void* CallEntry(const Pool& pool, void* object, uint64_t size, uint32_t align_log2) {
  call_mark = Mark();
  void* result = reinterpret_cast<PoolFn>(pool.entry)(object, size, align_log2);
  // A store after the call: the call above is no tail call.
  last_result = result;
  return result;
}

// The game's function behind the copied pushes, in part 1: it counts, records and answers with a scripted pointer.
struct FakeCall {
  uint32_t calls = 0;
  void* pool = nullptr;
  uint64_t size = 0;
  uint32_t align_log2 = 0;
  void* return_address = nullptr;
};
FakeCall fake_call;
void* const SCRIPTED = reinterpret_cast<void*>(uintptr_t{0x7e57ab1e0});
ATTILA64_GAME_CALL void* CountingOriginal(void* pool, uint64_t size, uint32_t align_log2) noexcept {
  fake_call = {.calls = fake_call.calls + 1,
               .pool = pool,
               .size = size,
               .align_log2 = align_log2,
               .return_address = __builtin_return_address(0)};
  return SCRIPTED;
}

enum Engine : uint8_t {
  ENGINE_MODEL,  // this file's transcription
  ENGINE_SITE,   // whatever stands at the game's entry: ours behind the hook, or the game's own bytes
};
enum Op : uint8_t { OP_ALLOCATE, OP_RESET, OP_FREE, OP_REBUILD, OP_PLANTED_REBUILD };
struct Step {
  Op op = OP_ALLOCATE;
  uint8_t align_log2 = ITEM_ALIGN;
  uint16_t index = 0;
  uint32_t size = 0;
};
using Script = std::vector<Step>;
constexpr uint32_t SCRIPT_INDICES = 8;

// Where an allocation lies for the game: the ordinal of its block among its index's own blocks since the last
// reset, and the offset inside the block.
struct Unit {
  uint32_t ordinal = 0;
  uint32_t offset = 0;
  bool operator==(const Unit&) const = default;
};
struct Result {
  std::vector<uint8_t*> pointers;
  std::vector<Unit> units;
  std::vector<uint8_t*> after_reset;  // the first pointer after each reset, free or rebuild
  // Per arena block after the script: its used word, its next block's number + 1 (0: none), and whether a pointer
  // came out of it.
  std::vector<uint32_t> used;
  std::vector<uint32_t> next;
  std::vector<uint8_t> touched;
  uint32_t count = 0;
  const char* unsound = nullptr;  // the first rule of every run that did not hold
};

// A pool's chain from its head: each block's place in it by arena block (-1: not in it). False when it leaves the
// arena, loops, is not `count` long or does not hold `current`.
bool WalkChain(const Pool& pool, std::vector<int32_t>* places) {
  uint8_t* object = At8(pool.object);
  const uint32_t blocks = arena_next.load();
  places->assign(blocks, -1);
  const uint8_t* current = At<uint8_t*>(object, CURRENT);
  bool current_seen = (current == nullptr && At<uint8_t*>(object, HEAD) == nullptr);
  uint32_t length = 0;
  for (uint8_t* block = At<uint8_t*>(object, HEAD); block != nullptr; block = At<uint8_t*>(block, pool.data)) {
    const auto offset = static_cast<size_t>(block - arena);
    if (offset >= blocks * STRIDE || offset % STRIDE != 0 || (*places)[offset / STRIDE] >= 0) {
      return false;
    }
    (*places)[offset / STRIDE] = static_cast<int32_t>(length);
    ++length;
    current_seen = current_seen || block == current;
  }
  return current_seen && length == At<uint32_t>(object, COUNT);
}

Result Run(const Script& script, Engine engine, bool game) {
  Result result;
  uint8_t* pool = At8(spec->object);
  const Pool* sibling = (mixed ? &POOLS[static_cast<size_t>(spec->sibling)] : nullptr);
  std::array<uint8_t*, 512>& slots = SlotsOf(*spec);
  std::array<int64_t, SCRIPT_INDICES> last_block;
  std::array<uint32_t, SCRIPT_INDICES> ordinals = {};
  last_block.fill(-1);
  std::vector<std::pair<uintptr_t, uint32_t>> frame;
  std::vector<int32_t> places;
  bool boundary = false;
  const auto unsound = [&result](const char* what) {
    if (result.unsound == nullptr) {
      result.unsound = what;
    }
  };
  const auto end_frame = [&] {
    if (!WalkChain(*spec, &places)) {
      unsound("the chain is acyclic inside the arena, `count` blocks long, and holds `current`");
    }
    std::ranges::sort(frame);
    for (size_t item = 0; item < frame.size(); ++item) {
      const size_t block = (frame[item].first - reinterpret_cast<uintptr_t>(arena)) / STRIDE;
      if (block >= places.size() || places[block] < 0) {
        unsound("every pointer of a frame lies in a block of the chain");
      }
      if (item + 1 < frame.size() && frame[item].first + frame[item].second > frame[item + 1].first) {
        unsound("no two allocations of a frame overlap");
      }
    }
    if (sibling != nullptr && !WalkChain(*sibling, &places)) {
      unsound("mixed: the other list's chain is whole too");
    }
    frame.clear();
    last_block.fill(-1);
    ordinals.fill(0);
    boundary = true;
  };
  for (const Step& step : script) {
    if (step.op != OP_ALLOCATE) {
      end_frame();
      if (step.op == OP_RESET) {
        ResetPool(*spec, game);
        if (sibling != nullptr) {
          ResetPool(*sibling, game);
        }
      } else if (step.op == OP_FREE) {
        // The game's free (the soldier lists': 0x34f40e2..0x34f4118) on a zeroed object of its own, or this file's
        // transcription (the decal list's chain is freed so only by its teardown).
        if (game && spec->free != 0) {
          static std::array<uint8_t, 0x800> lists;
          lists.fill(0);
          reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*)>(spec->free)(lists.data());
        } else {
          for (uint8_t* block = At<uint8_t*>(pool, HEAD); block != nullptr;) {
            uint8_t* next = At<uint8_t*>(block, spec->data);
            ArenaFree(block);
            block = next;
          }
          At<uint8_t*>(pool, HEAD) = nullptr;
          At<uint8_t*>(pool, CURRENT) = nullptr;
          At<uint32_t>(pool, COUNT) = 0;
        }
        // No leak: a batch's blocks nobody bumped in are in the chain the free walks, so they go back too.
        if (free_calls.load() != arena_next.load()) {
          unsound("the free gives back every block the heap handed out");
        }
      } else {
        // The teardown and rebuild of the slot table (the soldier lists': 0x34f3c57: the size 0, the words stay;
        // 0x34f3d86..0x34f3dc8: resized from 0, every slot zero). The planted one leaves slot 0 as it was (a control).
        uint8_t* slot_0 = slots[0];
        const uint32_t count = At<uint32_t>(pool, SLOT_COUNT);
        At<uint32_t>(pool, SLOT_COUNT) = 0;
        if (game) {
          static uint64_t zero = 0;
          reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*, void*, uint32_t, const uint64_t*)>(spec->resize)(
              pool + SLOT_CAPACITY, slots.data(), count, &zero);
        } else {
          std::fill_n(slots.begin(), count, nullptr);
          At<uint32_t>(pool, SLOT_COUNT) = count;
        }
        if (step.op == OP_PLANTED_REBUILD) {
          slots[0] = slot_0;
        }
      }
      continue;
    }
    thread_index = step.index;
    auto* pointer = static_cast<uint8_t*>((engine == ENGINE_MODEL) ? Model(pool, step.size, step.align_log2)
                                                                   : CallEntry(*spec, pool, step.size, step.align_log2));
    if (sibling != nullptr) {
      CallEntry(*sibling, At8(sibling->object), sibling->item_bytes, ITEM_ALIGN);
    }
    result.pointers.push_back(pointer);
    if (boundary) {
      result.after_reset.push_back(pointer);
      boundary = false;
    }
    const auto offset = static_cast<size_t>(pointer - arena);
    if (offset >= arena_next.load() * STRIDE) {
      unsound("every pointer lies in the arena");
      result.units.push_back({.ordinal = ~0u, .offset = ~0u});
      continue;
    }
    const auto block = static_cast<int64_t>(offset / STRIDE);
    if ((offset % STRIDE) + step.size > spec->data
        || (reinterpret_cast<uintptr_t>(pointer) & ((uintptr_t{1} << step.align_log2) - 1)) != 0) {
      unsound("every allocation lies inside its block's data bytes at its alignment");
    }
    if (block != last_block[step.index]) {
      ordinals[step.index] += ((last_block[step.index] >= 0) ? 1 : 0);
      last_block[step.index] = block;
    }
    result.units.push_back({.ordinal = ordinals[step.index], .offset = static_cast<uint32_t>(offset % STRIDE)});
    frame.emplace_back(reinterpret_cast<uintptr_t>(pointer), step.size);
    if (result.touched.size() <= static_cast<size_t>(block)) {
      result.touched.resize(block + 1, 0);
    }
    result.touched[block] = 1;
  }
  end_frame();
  for (uint32_t block = 0; block < arena_next.load(); ++block) {
    uint8_t* at = arena + (block * STRIDE);
    const uint8_t* next = At<uint8_t*>(at, spec->data);
    result.used.push_back(At<uint32_t>(at, spec->data + 8));
    result.next.push_back((next == nullptr) ? 0 : static_cast<uint32_t>(((next - arena) / STRIDE) + 1));
  }
  result.count = At<uint32_t>(pool, COUNT);
  return result;
}

// A script with what its two runs must share beyond the units (which every case must).
struct Case {
  std::string name;
  Script script;
  // One index from an empty chain: the pointers are the referee's, and so are the used word and the next link of
  // every block the referee gave a pointer out of (a link the referee left empty aside: ours has a batch's tail).
  bool same_pointers = false;
  // The chain is never freed: the first pointer after each reset is the referee's (the block after the head).
  bool same_first = false;
  // No free and more than one index: run once more with the sibling's calls in between.
  bool mixes = false;
};

void Allocate(Script* script, uint16_t index, uint32_t count, uint32_t size, uint8_t align_log2 = ITEM_ALIGN) {
  script->insert(script->end(), count, {.align_log2 = align_log2, .index = index, .size = size});
}

constexpr const char* PLANTED_CASE = "K-4 rebuild";

// `mixed_run`: ours ran with the sibling's calls in between, so its arena blocks are not the referee's.
void Compare(const std::string& prefix, const Case& test_case, const Result& referee, const Result& ours, bool mixed_run = false) {
  const std::string label = prefix + Named(test_case.name) + (mixed_run ? " mixed" : "");
  // Allocations of need 2 that fill a block to exactly its data bytes.
  const uint32_t room_fills = spec->data / 2;
  CheckAs(label.c_str(), referee.unsound == nullptr,
          (referee.unsound != nullptr) ? referee.unsound : "the referee's run holds the rules of every run");
  CheckAs(label.c_str(), ours.unsound == nullptr, (ours.unsound != nullptr) ? ours.unsound : "ours holds the rules of every run");
  CheckAs(label.c_str(), ours.units == referee.units,
          "per index, in its call order: each allocation in the referee's block ordinal at the referee's offset");
  if (mixed_run) {
    return;
  }
  if (test_case.same_first) {
    CheckAs(label.c_str(), ours.after_reset == referee.after_reset,
            "the first allocation after each reset is the referee's pointer (the batch starts at the head's next block)");
  }
  if (test_case.same_pointers) {
    bool blocks_same = ours.used.size() >= referee.used.size();
    for (size_t block = 0; blocks_same && block < referee.touched.size(); ++block) {
      blocks_same = referee.touched[block] == 0
                    || (ours.used[block] == referee.used[block]
                        && (referee.next[block] == 0 || ours.next[block] == referee.next[block]));
    }
    CheckAs(label.c_str(), ours.pointers == referee.pointers, "one index: the referee's pointer sequence");
    CheckAs(label.c_str(), blocks_same, "one index: the referee's used word and next link in every block it gave out of");
  }
  if (test_case.name == "K-6 need == room") {
    CheckAs(label.c_str(),
            ours.units.size() > room_fills && ours.units[room_fills - 1] == Unit{.ordinal = 0, .offset = spec->data - 2}
                && ours.units[room_fills] == Unit{.ordinal = 1, .offset = 0},
            "the allocation that needs exactly the room left bumps in place; the next one takes a block");
  }
  if (test_case.name == "K-6 align-up") {
    CheckAs(label.c_str(), ours.units.size() > 2 && ours.units[1].offset == 8 && ours.units[2].offset == 12,
            "need 5 at alignment 4: the second pointer is rounded up from 5 to 8, the third from 10 to 12");
  }
}

// K-1, K-7, K-8: `threads` threads with their own indices, `frames` frames of `allocations` items each through
// the game's entry, the reset between frames. `referee`: the referee's chain length after its first three frames of
// the same loads (one thread, round robin). `mixed`: every thread's allocation is followed by one of the sibling's.
void RunThreads(const std::string& prefix, uint32_t threads, uint32_t frames, uint32_t allocations,
                const std::array<uint32_t, 3>& referee, bool game) {
  SetUpPool(threads);
  uint8_t* pool = At8(spec->object);
  const Pool* sibling = (mixed ? &POOLS[static_cast<size_t>(spec->sibling)] : nullptr);
  const std::array<uint8_t*, 512>& slots = SlotsOf(*spec);
  const uint32_t item_bytes = spec->item_bytes;
  std::vector<std::vector<uint8_t*>> pointers(threads, std::vector<uint8_t*>(allocations));
  std::vector<std::vector<uint8_t*>> sibling_pointers((sibling != nullptr) ? threads : 0, std::vector<uint8_t*>(allocations));
  std::atomic<uint32_t> go = 0;
  std::atomic<uint32_t> done = 0;
  std::vector<std::thread> crew;
  for (uint32_t thread = 0; thread < threads; ++thread) {
    crew.emplace_back([&, thread] {
      thread_index = thread;
      for (uint32_t frame = 1; frame <= frames; ++frame) {
        while (go.load() < frame) {
          std::this_thread::yield();
        }
        for (uint32_t item = 0; item < allocations; ++item) {
          pointers[thread][item] = static_cast<uint8_t*>(reinterpret_cast<PoolFn>(spec->entry)(pool, item_bytes, ITEM_ALIGN));
          if (sibling != nullptr) {
            sibling_pointers[thread][item] = static_cast<uint8_t*>(
                reinterpret_cast<PoolFn>(sibling->entry)(At8(sibling->object), sibling->item_bytes, ITEM_ALIGN));
          }
        }
        done.fetch_add(1);
      }
    });
  }
  bool sound = true;
  bool runs = true;
  bool bound = true;
  bool sibling_sound = true;
  uint32_t count_at_3 = 0;
  std::vector<int32_t> places;
  std::vector<int32_t> sibling_places;
  std::vector<uintptr_t> all;
  for (uint32_t frame = 1; frame <= frames; ++frame) {
    go.store(frame);
    while (done.load() < threads * frame) {
      std::this_thread::yield();
    }
    // K-1: the chain, every pointer in a chain block at its alignment, no overlap.
    sound = sound && WalkChain(*spec, &places);
    all.clear();
    for (uint32_t thread = 0; sound && thread < threads; ++thread) {
      // K-7: this index's blocks in the order it got them, each run of TAKE consecutive in the chain, and the
      // game's slot on the first block of its last run.
      std::vector<size_t> blocks;
      for (const uint8_t* pointer : pointers[thread]) {
        const auto offset = static_cast<size_t>(pointer - arena);
        sound = sound && offset < places.size() * STRIDE && places[offset / STRIDE] >= 0
                && (offset % STRIDE) + item_bytes <= spec->data && (offset % STRIDE) % (1u << ITEM_ALIGN) == 0;
        if (!sound) {
          break;
        }
        if (blocks.empty() || blocks.back() != offset / STRIDE) {
          blocks.push_back(offset / STRIDE);
        }
        all.push_back(reinterpret_cast<uintptr_t>(pointer));
      }
      for (size_t ordinal = 0; sound && ordinal < blocks.size(); ++ordinal) {
        runs = runs && places[blocks[ordinal]] == places[blocks[ordinal - (ordinal % TAKE)]] + static_cast<int32_t>(ordinal % TAKE);
      }
      runs = runs && sound && !blocks.empty() && slots[thread] == arena + (blocks[(blocks.size() - 1) - ((blocks.size() - 1) % TAKE)] * STRIDE);
    }
    std::ranges::sort(all);
    sound = sound && std::ranges::adjacent_find(all, [item_bytes](uintptr_t low, uintptr_t high) { return low + item_bytes > high; })
                         == all.end();
    // K-8: the exact block bound, and no growth from the third frame on.
    const uint32_t count = At<uint32_t>(pool, COUNT);
    if (frame == 3) {
      count_at_3 = count;
    }
    bound = bound && count >= referee[std::min<uint32_t>(frame, 3) - 1]
            && count <= referee[std::min<uint32_t>(frame, 3) - 1] + ((TAKE - 1) * threads)
            && (frame <= 3 || count == count_at_3);
    ResetPool(*spec, game);
    if (sibling != nullptr) {
      // The other list's chain is its own: whole, in use, and no block of it in this list's chain; and every pointer
      // the other list gave out lies in a block of its chain, none overlapping another.
      sibling_sound = sibling_sound && sound && WalkChain(*sibling, &sibling_places)
                      && At<uint32_t>(At8(sibling->object), COUNT) >= TAKE;
      for (size_t block = 0; sibling_sound && block < places.size(); ++block) {
        sibling_sound = places[block] < 0 || sibling_places[block] < 0;
      }
      all.clear();
      for (uint32_t thread = 0; sibling_sound && thread < threads; ++thread) {
        for (const uint8_t* pointer : sibling_pointers[thread]) {
          const auto offset = static_cast<size_t>(pointer - arena);
          sibling_sound = sibling_sound && offset < sibling_places.size() * STRIDE && sibling_places[offset / STRIDE] >= 0
                          && (offset % STRIDE) + sibling->item_bytes <= sibling->data;
          all.push_back(reinterpret_cast<uintptr_t>(pointer));
        }
      }
      std::ranges::sort(all);
      sibling_sound = sibling_sound
                      && std::ranges::adjacent_find(all, [bytes = sibling->item_bytes](uintptr_t low, uintptr_t high) {
                           return low + bytes > high;
                         }) == all.end();
      ResetPool(*sibling, game);
    }
  }
  for (std::thread& thread : crew) {
    thread.join();
  }
  const std::string tail = (mixed ? " mixed" : "");
  CheckAs((prefix + Named("K-1") + tail).c_str(), sound,
          "threads: the chain is whole with `count` its length, every pointer lies in a chain block at its alignment, "
          "no two allocations of a frame overlap");
  CheckAs((prefix + Named("K-7") + tail).c_str(), runs,
          "each index's blocks come in runs of a take's consecutive chain blocks, its slot on the last run's first");
  CheckAs((prefix + Named("K-8") + tail).c_str(), bound,
          "the chain is at least the referee's length and at most that + (a take - 1) blocks per index, and stops "
          "growing at frame 3");
  if (mixed) {
    CheckAs((prefix + Named("K-1") + tail).c_str(), sibling_sound,
            "mixed: the other list's chain is whole, has taken blocks, shares no block with this list's, and holds "
            "every pointer the other list gave out, none overlapping");
  }
}

// The referee's chain length after each of three frames of `allocations` items per index, round robin.
std::array<uint32_t, 3> RefereeCounts(uint32_t threads, uint32_t allocations, Engine engine, bool game) {
  SetUpPool(threads);
  uint8_t* pool = At8(spec->object);
  std::array<uint32_t, 3> counts = {};
  for (uint32_t& count : counts) {
    for (uint32_t item = 0; item < allocations * threads; ++item) {
      thread_index = item % threads;
      if (engine == ENGINE_MODEL) {
        Model(pool, spec->item_bytes, ITEM_ALIGN);
      } else {
        CallEntry(*spec, pool, spec->item_bytes, ITEM_ALIGN);
      }
    }
    count = At<uint32_t>(pool, COUNT);
    ResetPool(*spec, game);
  }
  thread_index = 0;
  return counts;
}

// A timing run: `threads` threads (this one is index 0, so no thread spins beside the ones that are timed), FRAMES
// frames of ALLOCATIONS items each, every item filled as the add function fills it, the reset between
// frames. Nanoseconds per allocation, the frames' own time only.
// S-1 (and one point of S-2): the game's arm, ours, and the game's once more (the A/A), interleaved, the median of
// seven rounds each. `arm`: makes the entry the game's (false) or ours (true) before a run. Returns 0 when every
// bar passed, 1 when one failed, 3 when an A/A was past its limit (the run is void); `judged` false: recorded only.
int Bench(uint32_t only_threads, bool judged, bool game, const auto& arm) {
  constexpr size_t ROUNDS = 7;
  constexpr uint32_t FRAMES = 200;
  constexpr uint32_t ALLOCATIONS = 3000;
  struct alignas(64) Lane {
    int64_t ticks = 0;
  };
  LARGE_INTEGER frequency;
  QueryPerformanceFrequency(&frequency);
  uint8_t* pool = At8(spec->object);
  const uint32_t item_bytes = spec->item_bytes;
  int verdict = 0;
  for (const uint32_t threads : {31u, 16u, 8u, 1u}) {
    // The 31-thread arm only when it is asked for by number.
    if (threads != only_threads && (only_threads != 0 || threads == 31)) {
      continue;
    }
    std::array<std::array<double, ROUNDS>, 3> times = {};
    for (size_t round = 0; round < ROUNDS; ++round) {
      for (size_t run = 0; run < times.size(); ++run) {
        case_started.store(GetTickCount64());
        const PoolFn entry = arm(run == 1);
        SetUpPool(threads);
        std::vector<Lane> lanes(threads);
        std::atomic<uint32_t> go = 0;
        std::atomic<uint32_t> done = 0;
        const auto fill_frame = [&](uint32_t thread, uint32_t frame) {
          LARGE_INTEGER start;
          LARGE_INTEGER end;
          QueryPerformanceCounter(&start);
          for (uint32_t item = 0; item < ALLOCATIONS; ++item) {
            std::memset(entry(pool, item_bytes, ITEM_ALIGN), static_cast<int>(frame), item_bytes);
          }
          QueryPerformanceCounter(&end);
          lanes[thread].ticks += end.QuadPart - start.QuadPart;
        };
        std::vector<std::thread> crew;
        for (uint32_t thread = 1; thread < threads; ++thread) {
          crew.emplace_back([&, thread] {
            thread_index = thread;
            for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
              while (go.load(std::memory_order_acquire) < frame) {
                _mm_pause();
              }
              fill_frame(thread, frame);
              done.fetch_add(1, std::memory_order_release);
            }
          });
        }
        thread_index = 0;
        for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
          go.store(frame, std::memory_order_release);
          fill_frame(0, frame);
          while (done.load(std::memory_order_acquire) < (threads - 1) * frame) {
            _mm_pause();
          }
          ResetPool(*spec, game);
        }
        int64_t ticks = lanes[0].ticks;
        for (uint32_t thread = 1; thread < threads; ++thread) {
          crew[thread - 1].join();
          ticks += lanes[thread].ticks;
        }
        times[run][round] =
            (static_cast<double>(ticks) * 1e9) / (static_cast<double>(frequency.QuadPart) * threads * FRAMES * ALLOCATIONS);
      }
    }
    for (auto& runs : times) {
      std::ranges::sort(runs);
    }
    const double game_ns = times[0][ROUNDS / 2];
    const double ours_ns = times[1][ROUNDS / 2];
    const double again_ns = times[2][ROUNDS / 2];
    const double same = std::abs(again_ns - game_ns) / game_ns;
    double limit = 0.50;
    if (threads == 8) {
      limit = 0.60;
    } else if (threads == 1) {
      limit = 1.05 + same;
    } else if (threads == 31) {
      limit = 1.00 + same;
    }
    const char* word = "recorded";
    if (judged && same > 0.03) {
      word = "VOID (A/A past 3 %)";
      verdict = 3;
    } else if (judged) {
      word = ((ours_ns <= limit * game_ns) ? "PASS" : "FAIL");
      verdict = ((verdict == 0 && ours_ns > limit * game_ns) ? 1 : verdict);
    }
    // The soldier pool's line has no name in front: the form its bench script reads.
    std::printf("bench: %s%2u threads: game %.2f ns, ours %.2f ns, game again %.2f ns per allocation; ours / game %.3f "
                "(bar %.3f), A/A %.1f %%: %s\n",
                spec->name, threads, game_ns, ours_ns, again_ns, ours_ns / game_ns, limit, same * 100.0, word);
  }
  return verdict;
}

// A list sort's order, as this file reads the game's compares: ascending by the uint64_t key; the decal list's
// descending by its dword, then ascending by its float; the vegetation list's ascending by its uint64_t (0x35248fb),
// then ascending by its float (0x3524905); the billboard list's ascending by its uint32_t, unsigned
// (0x3522d5d). `sort_spec`: the pool whose records are being sorted.
const Pool* sort_spec = POOLS.data();
constexpr size_t DECAL_DEPTH_BELOW = 4;
constexpr size_t VEGETATION_DEPTH_ABOVE = 8;
bool KeyLess(void* low, void* high) {
  switch (sort_spec->keys) {
    case KEYS_DECAL: {
      const int32_t low_key = At<int32_t>(low, sort_spec->key_at);
      const int32_t high_key = At<int32_t>(high, sort_spec->key_at);
      return low_key > high_key
             || (low_key == high_key
                 && At<float>(low, sort_spec->key_at - DECAL_DEPTH_BELOW) < At<float>(high, sort_spec->key_at - DECAL_DEPTH_BELOW));
    }
    case KEYS_VEGETATION: {
      const uint64_t low_key = At<uint64_t>(low, sort_spec->key_at);
      const uint64_t high_key = At<uint64_t>(high, sort_spec->key_at);
      return low_key < high_key
             || (low_key == high_key
                 && At<float>(low, sort_spec->key_at + VEGETATION_DEPTH_ABOVE)
                        < At<float>(high, sort_spec->key_at + VEGETATION_DEPTH_ABOVE));
    }
    case KEYS_UINT32:
      return At<uint32_t>(low, sort_spec->key_at) < At<uint32_t>(high, sort_spec->key_at);
    case KEYS_UINT64:
      break;
  }
  return At<uint64_t>(low, sort_spec->key_at) < At<uint64_t>(high, sort_spec->key_at);
}
// A record's keys by rank, 0..3, in the sort's order; equal ranks are equal keys.
constexpr uint32_t RANKS = 4;
void WriteKeys(uint8_t* record, uint32_t rank) {
  static constexpr std::array<uint64_t, RANKS> KEYS = {0x0000000100000000, 0x2000080000000001, 0x4000000000000300,
                                                       0x8000000000000000};
  switch (sort_spec->keys) {
    case KEYS_DECAL:
      At<int32_t>(record, sort_spec->key_at) = ((rank < 2) ? 3 : 0);
      At<float>(record, sort_spec->key_at - DECAL_DEPTH_BELOW) = ((rank % 2 == 0) ? 0.25F : 2.0F);
      break;
    case KEYS_VEGETATION:
      At<uint64_t>(record, sort_spec->key_at) = KEYS[(rank < 2) ? 0 : 2];
      At<float>(record, sort_spec->key_at + VEGETATION_DEPTH_ABOVE) = ((rank % 2 == 0) ? 0.25F : 2.0F);
      break;
    case KEYS_UINT32: {
      // The two upper ranks have the top bit set: a signed compare would put them first.
      static constexpr std::array<uint32_t, RANKS> KEYS_32 = {0x00000001, 0x00010000, 0x80000000, 0xffffffff};
      At<uint32_t>(record, sort_spec->key_at) = KEYS_32[rank];
      break;
    }
    case KEYS_UINT64:
      At<uint64_t>(record, sort_spec->key_at) = KEYS[rank];
      break;
  }
}

// The stand-ins for a list sort's two entries in the probe cases (I-2 (h)), and for a rewritten sort call's one
// function (TestWholeSort).
// SORT_TWO_METHODS: this file's own sort in the shape of a sort another mod puts at the decal-dirt list's sort
// entry, written from what that sort does and from no byte of it: up to 32 items a strict insertion sort, above that
// a least-significant-byte radix sort of (key, pointer) pairs by the uint64_t key; both stable.
enum SortMode : uint8_t { SORT_STABLE, SORT_TIES_BY_ADDRESS, SORT_NOTHING, SORT_COPIES, SORT_TWO_METHODS };
SortMode sort_mode = SORT_STABLE;
void ATTILA64_GAME_CALL TestSort(void** first, void** last, uint64_t /*depth*/) noexcept {
  if (sort_mode == SORT_NOTHING) {
    return;
  }
  if (sort_mode == SORT_TWO_METHODS) {
    const auto count = static_cast<size_t>(last - first);
    const auto key_of = [](void* item) { return At<uint64_t>(item, sort_spec->key_at); };
    if (count <= 32) {
      for (size_t index = 1; index < count; ++index) {
        void* moved = first[index];
        size_t place = index;
        for (; place > 0 && key_of(first[place - 1]) > key_of(moved); --place) {
          first[place] = first[place - 1];
        }
        first[place] = moved;
      }
      return;
    }
    std::vector<std::pair<uint64_t, void*>> pairs(count);
    std::vector<std::pair<uint64_t, void*>> scattered(count);
    for (size_t index = 0; index < count; ++index) {
      pairs[index] = {key_of(first[index]), first[index]};
    }
    for (uint32_t shift = 0; shift < 64; shift += 8) {
      std::array<size_t, 257> starts = {};
      for (const auto& [key, item] : pairs) {
        ++starts[((key >> shift) & 0xff) + 1];
      }
      std::partial_sum(starts.begin(), starts.end(), starts.begin());
      for (const auto& pair : pairs) {
        scattered[starts[(pair.first >> shift) & 0xff]++] = pair;
      }
      pairs.swap(scattered);
    }
    for (size_t index = 0; index < count; ++index) {
      first[index] = pairs[index].second;
    }
    return;
  }
  if (sort_mode == SORT_TIES_BY_ADDRESS) {
    std::sort(first, last, [](void* low, void* high) { return KeyLess(low, high) || (!KeyLess(high, low) && low < high); });
    return;
  }
  std::stable_sort(first, last, &KeyLess);
  if (sort_mode == SORT_COPIES && last - first >= 2) {
    first[1] = first[0];
  }
}
void ATTILA64_GAME_CALL TestSortFinish(void** /*first*/, void** /*last*/) noexcept {}
void ATTILA64_GAME_CALL TestWholeSort(void** first, void** last) noexcept {
  TestSort(first, last, 0);
}
void ATTILA64_GAME_CALL TestWholeSortByAddress(void** first, void** last) noexcept {
  const SortMode kept = sort_mode;
  sort_mode = SORT_TIES_BY_ADDRESS;
  TestSort(first, last, 0);
  sort_mode = kept;
}
// A rewritten window's one function whatever `sort_mode` says (which the stand-ins at the two entries follow): a
// stable key sort, and one that orders equal keys by address.
void ATTILA64_GAME_CALL TestStableEntry(void** first, void** last, uint64_t /*depth*/) noexcept {
  std::stable_sort(first, last, &KeyLess);
}
void ATTILA64_GAME_CALL TestAddressEntry(void** first, void** last, uint64_t /*depth*/) noexcept {
  std::sort(first, last, [](void* low, void* high) { return KeyLess(low, high) || (!KeyLess(high, low) && low < high); });
}

size_t LinesWith(const std::string& text) {
  const std::shared_lock lock(log_mutex);
  return static_cast<size_t>(
      std::ranges::count_if(log_lines, [&text](const std::string& line) { return line.find(text) != std::string::npos; }));
}

constexpr std::array<uint8_t, 5> ENTRY_BYTES = {0x55, 0x41, 0x57, 0x41, 0x56};  // push rbp; push r15; push r14
// This file's own list of each pool key's code ranges (address, length).
using OwnRange = std::pair<uint32_t, uint32_t>;
constexpr std::array<OwnRange, 17> SOLDIER_RANGES = {{
    {0x353dd75, 0xe7},  {0x353de60, 0xdf},  {0x353e800, 0x192}, {0x3418500, 0xd7},  {0x353df40, 0x1e0},
    {0x34f40d0, 0xe6},  {0x34185e0, 0xc},   {0x34f3940, 0x2e0}, {0x34f3c20, 0x4a4}, {0x351eea0, 0x88},
    {0x4d5930, 0xa7},   {0x341877f, 0x14},  {0x3418970, 0x14},  {0x3418b84, 0x3e},  {0x3418ee1, 0x95},
    {0x34183a2, 0x64},  {0x341845a, 0x7f},
}};
constexpr std::array<OwnRange, 58> SCENERY_RANGES = {{
    {0x33937a5, 0xe7},  {0x3393890, 0xdf},  {0x31aa610, 0x192}, {0x317dce0, 0x88},  {0x32ac7c8, 0x14},
    {0x3406d96, 0x14},  {0x34072fa, 0x14},  {0x3407fd1, 0x14},  {0x3408739, 0x14},  {0x3408f41, 0x14},
    {0x340943a, 0x14},  {0x3409980, 0x14},  {0x3409e5f, 0x14},  {0x340bd2c, 0x14},  {0x340c229, 0x14},
    {0x341f3c5, 0x14},  {0x3511fc2, 0x14},  {0x3461838, 0x14},  {0x3512200, 0xd7},  {0x32acad0, 0xd7},
    {0x341f1c0, 0xd7},  {0x3461430, 0xd7},  {0x34f44f0, 0xe6},  {0x35122e0, 0xc},   {0x341f2a0, 0xc},
    {0x3336de0, 0x2e0}, {0x33370c0, 0x4a4}, {0x34f86d0, 0x2e0}, {0x34f89b0, 0x4a4}, {0x338f690, 0x1e0},
    {0x3537130, 0x1e0}, {0x35122f0, 0x4d},  {0x351234d, 0x9},   {0x32a97b0, 0x46},  {0x32a9806, 0xa},
    {0x32ac990, 0x4d},  {0x32ac9ed, 0x9},   {0x341f0a0, 0x4d},  {0x341f0fd, 0x9},   {0x3461300, 0x60},
    {0x4c7900, 0xa7},   {0x4cd9a0, 0xa7},   {0x4d5340, 0xa7},   {0x4d5af0, 0xa7},   {0x3406dd3, 0x107},
    {0x3407343, 0xe0},  {0x3407ff5, 0xda},  {0x3408758, 0xcb},  {0x3408f7e, 0xef},  {0x3409483, 0xe0},
    {0x34099bc, 0xa3},  {0x3409ea7, 0xff},  {0x340bd68, 0xc0},  {0x340c271, 0x11d}, {0x341f3b5, 0xf3},
    {0x3511fe1, 0xda},  {0x33f5760, 0x8b},  {0x34618c8, 0x17},
}};
constexpr std::array<OwnRange, 21> VEGETATION_RANGES = {{
    {0x3542c35, 0xe7},  {0x3542d20, 0xdf},  {0x35462f0, 0x192}, {0x351ecf0, 0x88},  {0x340d69e, 0x14},
    {0x340ece5, 0x14},  {0x340ed95, 0x14},  {0x340c9db, 0x14},  {0x35170d0, 0xd7},  {0x3524ec0, 0xe6},
    {0x35171b0, 0xc},   {0x3542f10, 0x4a4}, {0x3543910, 0x2e0}, {0x35171c0, 0x66},  {0x3524ce0, 0x1e0},
    {0x4d56c0, 0xa7},   {0x340d6eb, 0xe},   {0x340dc1c, 0xe},   {0x340dca4, 0x19},  {0x340ed21, 0xe},
    {0x340f222, 0xcd},
}};
constexpr std::array<OwnRange, 21> DECAL_DIRT_RANGES = {{
    {0x3547025, 0xe7},  {0x3547110, 0xdf},  {0x35471f0, 0x192}, {0x351ec60, 0x88},  {0x340a41c, 0x14},
    {0x340a944, 0x1a},  {0x340b04c, 0x14},  {0x340b5dc, 0x1a},  {0x340a430, 0x150}, {0x340b060, 0x16d},
    {0x34f1810, 0x1a3}, {0x34f1b40, 0x1b3}, {0x3547390, 0x2e0}, {0x3547670, 0x4a4}, {0x35278f0, 0xe6},
    {0x35141a0, 0xd7},  {0x3527710, 0x1e0}, {0x3514290, 0x4d},  {0x35142ed, 0x9},   {0x4d5500, 0x1f},
    {0x4d5520, 0xa7},
}};
constexpr std::array<OwnRange, 15> BILLBOARD_RANGES = {{
    {0x3541135, 0xe7},  {0x3541220, 0xdf},  {0x3541ef0, 0x192}, {0x351ed80, 0x88},  {0x340fe62, 0x14},
    {0x340fe76, 0x57},  {0x3542090, 0x2e0}, {0x3541410, 0x4a4}, {0x3523080, 0xe6},  {0x35187d0, 0xd7},
    {0x3522ea0, 0x1e0}, {0x35188c0, 0x4d},  {0x351891d, 0x9},   {0x4d5770, 0x1f},   {0x4d5790, 0xa7},
}};
// The rigid list's four sort call windows, 16 bytes each, and a rewrite's head in front of its function's address.
constexpr std::array<uintptr_t, 4> RIGID_WINDOWS = {0x351233d, 0x32a97f6, 0x32ac9dd, 0x341f0ed};
constexpr std::array<uint8_t, 8> REWRITE_HEAD = {0xff, 0x15, 0x02, 0x00, 0x00, 0x00, 0xeb, 0x08};

// A pool key: one entry, one hook, one step of the plugin's, the lines of one word; its pool objects.
struct Group {
  const char* word;
  const wchar_t* key;
  uintptr_t entry;
  uintptr_t table;
  uintptr_t thread_path;
  const Site* site;
  std::span<const battle_step::CodeRange> ranges;
  std::span<const battle_step::TableWord> table_words;
  std::span<const OwnRange> own_ranges;
  std::vector<const Pool*> pools;
  size_t functions;  // the code line's ranges: the entry's replacement and a take function per object
  // A detail pool's: its list's one sort call window (the start's line is a probes line with one word), and whether
  // the pool knows a rewrite of the window; 0: no window of its own here.
  uintptr_t window = 0;
  bool rewrite_known = false;
};

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // First, before anything else can map there. Execute: the fakes at the game's addresses, then the game's own code.
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("FAIL: start: the game range 0x400000..0x527d000 is taken\n");
    return 1;
  }
  const wchar_t* elf_path = nullptr;
  bool bench = false;
  uint32_t bench_threads = 0;
  // -pool=: the one pool whose cases, or timing arms, run.
  const Pool* only_pool = nullptr;
  std::string only;
  for (int argument = 2; argument < argc; ++argument) {
    const std::wstring_view text = argv[argument];
    if (text == L"-bench") {
      bench = true;
    } else if (text.starts_with(L"-threads=")) {
      bench_threads = static_cast<uint32_t>(std::wcstoul(argv[argument] + 9, nullptr, 10));
      if (bench_threads != 31 && bench_threads != 16 && bench_threads != 8 && bench_threads != 1) {
        std::printf("FAIL: start: %ls: the timing arms run on 16, 8 or 1 threads\n", argv[argument]);
        return 1;
      }
    } else if (text.starts_with(L"-pool=")) {
      constexpr std::array<std::wstring_view, POOLS.size()> NAMES = {L"soldier",    L"rigid",     L"decal", L"vegetation",
                                                                     L"decal-dirt", L"billboard", L"grass"};
      const auto named = std::ranges::find(NAMES, text.substr(6));
      if (named == NAMES.end()) {
        std::printf("FAIL: start: %ls: the pools are soldier, rigid, decal, vegetation, decal-dirt, billboard and (with "
                    "-bench) grass\n",
                    argv[argument]);
        return 1;
      }
      only_pool = &POOLS[static_cast<size_t>(named - NAMES.begin())];
    } else if (text.starts_with(L"-only=")) {
      std::ranges::transform(text.substr(6), std::back_inserter(only), [](wchar_t unit) { return static_cast<char>(unit); });
    } else if (!text.empty() && elf_path == nullptr) {
      elf_path = argv[argument];
    }
  }
  if (argc < 2 || (!bench && only_pool != nullptr && only_pool->replacement == nullptr)) {
    std::printf("FAIL: start: soldier_pool_test.exe <renodx_attila64.dll> [<game ELF>] [-bench [-threads=<n>]] "
                "[-pool=<soldier|rigid|decal|vegetation|decal-dirt|billboard|grass>] [-only=<script>]; the grass list has "
                "timing arms only\n");
    return 1;
  }
  const Pool* bench_pool = ((only_pool != nullptr) ? only_pool : POOLS.data());
  for (uintptr_t base = 0x10000000; arena == nullptr && base < 0x70000000; base += 0x10000000) {
    arena = static_cast<uint8_t*>(
        VirtualAlloc(reinterpret_cast<void*>(base), ARENA_BLOCKS * STRIDE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  }
  if (arena == nullptr) {
    std::printf("FAIL: start: no memory for the test's arena (error %lu)\n", GetLastError());
    return 1;
  }
  std::memset(arena, 0xcd, ARENA_BLOCKS * STRIDE);
  Begin("start");
  CloseHandle(CreateThread(nullptr, 0, &Watchdog, nullptr, 0, nullptr));
  AddVectoredExceptionHandler(1, &FaultHandler);

  char exe_dir[MAX_PATH];
  GetModuleFileNameA(nullptr, exe_dir, MAX_PATH);
  *std::strrchr(exe_dir, '\\') = '\0';
  LoaderApi api = MakeApi(exe_dir, GAME_HI_MIN);
  loader = &api;
  const std::array<Group, 5> groups = {{
      {.word = "soldier", .key = INI_SOLDIER_POOL, .entry = 0x353dd70, .table = 0x3c7fc10, .thread_path = 0x353e800,
       .site = &soldier_pool::SITE, .ranges = soldier_pool::CODE_RANGES, .table_words = soldier_pool::TABLE_WORDS,
       .own_ranges = SOLDIER_RANGES, .pools = {&POOLS[0]}, .functions = 2},
      {.word = "scenery", .key = INI_SCENERY_POOL, .entry = 0x33937a0, .table = 0x3c1c4e0, .thread_path = 0x31aa610,
       .site = &rigid_pool::SITE, .ranges = rigid_pool::CODE_RANGES, .table_words = rigid_pool::TABLE_WORDS,
       .own_ranges = SCENERY_RANGES, .pools = {&POOLS[1], &POOLS[2]}, .functions = 3},
      {.word = "vegetation", .key = INI_VEGETATION_POOL, .entry = 0x3542c30, .table = 0x3c80da0, .thread_path = 0x35462f0,
       .site = &vegetation_pool::SITE, .ranges = vegetation_pool::CODE_RANGES, .table_words = vegetation_pool::TABLE_WORDS,
       .own_ranges = VEGETATION_RANGES, .pools = {&POOLS[3]}, .functions = 2},
      {.word = "decal-dirt", .key = INI_DETAIL_POOL, .entry = 0x3547020, .table = 0x3c80f20, .thread_path = 0x35471f0,
       .site = &detail_pool::decal_dirt::SITE, .ranges = detail_pool::decal_dirt::CODE_RANGES,
       .table_words = detail_pool::decal_dirt::TABLE_WORDS, .own_ranges = DECAL_DIRT_RANGES, .pools = {&POOLS[4]},
       .functions = 2, .window = 0x35142dd, .rewrite_known = true},
      {.word = "billboard", .key = INI_DETAIL_POOL, .entry = 0x3541130, .table = 0x3c80510, .thread_path = 0x3541ef0,
       .site = &detail_pool::billboard::SITE, .ranges = detail_pool::billboard::CODE_RANGES,
       .table_words = detail_pool::billboard::TABLE_WORDS, .own_ranges = BILLBOARD_RANGES, .pools = {&POOLS[5]},
       .functions = 2, .window = 0x351890d, .rewrite_known = false},
  }};
  // The pool keys that share `group`'s ini key (the two detail pools): on and off together.
  const auto shares_key = [](const Group& group, const Group& other) { return &other != &group && other.key == group.key; };
  // -pool=: a pool key with no case to run.
  const auto left_out = [only_pool](const Group& group) {
    return only_pool != nullptr && std::ranges::find(group.pools, only_pool) == group.pools.end();
  };
  // The scripts of both parts, for the pool under test.
  const auto build_cases = [] {
    std::vector<Case> cases;
    const uint32_t item_bytes = spec->item_bytes;
    std::mt19937 script_random(1552);
    // K-2: a growth frame from an empty chain, then two reuse frames; a frame is four takes (the soldier pool's 400
    // allocations: 29 blocks).
    {
      Script script;
      for (uint32_t frame = 0; frame < 3; ++frame) {
        if (frame != 0) {
          script.push_back({.op = OP_RESET});
        }
        Allocate(&script, 0, spec->frame_items, item_bytes);
      }
      cases.push_back({.name = "K-2", .script = script, .same_pointers = true, .same_first = true});
    }
    // K-2m: four indices interleaved on one thread, 20 seeded orders: round robin, bursts, random.
    for (uint32_t order = 0; order < 20; ++order) {
      Script script;
      for (uint32_t frame = 0; frame < 3; ++frame) {
        if (frame != 0) {
          script.push_back({.op = OP_RESET});
        }
        std::array<uint32_t, 4> left = {400, 400, 400, 400};
        for (uint32_t turn = 0; std::ranges::any_of(left, [](uint32_t count) { return count != 0; }); ++turn) {
          const auto index = static_cast<uint16_t>((order % 3 == 0) ? (turn % left.size()) : (script_random() % left.size()));
          const uint32_t burst = std::min<uint32_t>(left[index], (order % 3 == 1) ? (1 + (script_random() % 40)) : 1);
          Allocate(&script, index, burst, item_bytes);
          left[index] -= burst;
        }
      }
      cases.push_back({.name = "K-2m", .script = script, .same_first = true, .mixes = order < 3});
    }
    // K-3: resets at random frame lengths, three indices.
    {
      Script script;
      for (uint32_t frame = 0; frame < 12; ++frame) {
        if (frame != 0) {
          script.push_back({.op = OP_RESET});
        }
        for (uint32_t left = 1 + (script_random() % 600); left != 0; --left) {
          Allocate(&script, static_cast<uint16_t>(script_random() % 3), 1, item_bytes);
        }
      }
      cases.push_back({.name = "K-3", .script = script, .same_first = true, .mixes = true});
    }
    // K-4: the free, then the reset, then allocations (a list with a free of its own); and the teardown's rebuild of
    // the slot table after the chain's free.
    if (spec->free != 0) {
      Script script;
      for (uint32_t turn = 0; turn < 900; ++turn) {
        Allocate(&script, static_cast<uint16_t>(turn % 3), 1, item_bytes);
      }
      script.push_back({.op = OP_FREE});
      script.push_back({.op = OP_RESET});
      for (uint32_t turn = 0; turn < 900; ++turn) {
        Allocate(&script, static_cast<uint16_t>(turn % 3), 1, item_bytes);
      }
      cases.push_back({.name = "K-4 free", .script = script});
    }
    // 310 items: no pool's whole blocks (the vegetation pool's 20 to a block), so an index that went on in its old
    // batch after the rebuild shows in the next item's offset.
    {
      Script script;
      Allocate(&script, 0, 310, item_bytes);
      Allocate(&script, 1, 310, item_bytes);
      script.push_back({.op = OP_FREE});
      script.push_back({.op = OP_REBUILD});
      Allocate(&script, 0, 310, item_bytes);
      Allocate(&script, 1, 310, item_bytes);
      script.push_back({.op = OP_RESET});
      Allocate(&script, 0, 100, item_bytes);
      cases.push_back({.name = PLANTED_CASE, .script = script});
    }
    // K-6: the alignments and sizes, the no-room-check bump after a take included (0xf00: every call takes).
    for (uint8_t align_log2 = 0; align_log2 <= 5; ++align_log2) {
      for (const uint32_t size : {1u, item_bytes, 0xf00u}) {
        Script script;
        Allocate(&script, 0, 40, size, align_log2);
        script.push_back({.op = OP_RESET});
        Allocate(&script, 0, 40, size, align_log2);
        cases.push_back({.name = "K-6", .script = script, .same_pointers = true, .same_first = true});
      }
    }
    // need == room: the allocation that fills a block to its last byte bumps in place, the next one takes.
    {
      Script script;
      Allocate(&script, 0, (spec->data / 2) + 20, 1, 0);
      cases.push_back({.name = "K-6 need == room", .script = script, .same_pointers = true});
    }
    // Align-up: need 5 at alignment 4, every pointer after the first is rounded up.
    {
      Script script;
      Allocate(&script, 0, 100, 1, 2);
      cases.push_back({.name = "K-6 align-up", .script = script, .same_pointers = true});
    }
    return cases;
  };
  const auto planted_of = [](const std::vector<Case>& cases) {
    Script planted = std::ranges::find(cases, PLANTED_CASE, &Case::name)->script;
    std::ranges::find(planted, OP_REBUILD, &Step::op)->op = OP_PLANTED_REBUILD;
    return planted;
  };

  // Part 1. Each pool site's own window first, for the site check; then the hook as the pool's step leaves it, the
  // pops and the counting fake behind the copied pushes, and the heap fakes.
  for (const Group& group : groups) {
    Begin(std::string(group.pools[0]->name) + "I-2 (g) site check");
    const Site& site = *group.site;
    std::memcpy(At8(site.address - SITE_MARGIN), site.window.data(), site.length + (2 * SITE_MARGIN));
    const auto window_end = static_cast<uint32_t>(site.address + site.length + SITE_MARGIN);
    const std::array<Foreign, 1> inside = {
        {{.address = window_end - 1, .length = 4, .owner = OWNER_OTHER, .kind = FOREIGN_RANGE}}};
    const std::array<Foreign, 1> behind = {{{.address = window_end, .length = 4, .owner = OWNER_OTHER, .kind = FOREIGN_RANGE}}};
    const std::array<Foreign, 1> target = {
        {{.address = site.address + 2, .length = 0, .owner = OWNER_LOADER, .kind = FOREIGN_TARGET}}};
    Check(site.address == group.entry && site.length == ENTRY_BYTES.size() && site.kind == SITE_HOOK && site.row == ROW_GAME_CODE
              && std::memcmp(site.window.data() + SITE_MARGIN, ENTRY_BYTES.data(), ENTRY_BYTES.size()) == 0,
          "the pool's site: the entry's three pushes, a hook of the game code row");
    Check(CheckSite(site, {}).refusal == REFUSAL_NONE && CheckSite(site, FOREIGN).refusal == REFUSAL_NONE
              && CheckSite(site, behind).refusal == REFUSAL_NONE,
          "the site's window is accepted, with the build's foreign table and with a foreign row right behind the margin");
    const SiteCheck refused = CheckSite(site, inside);
    Check(refused.refusal == REFUSAL_FOREIGN && refused.owner == OWNER_OTHER
              && CheckSite(site, target).refusal == REFUSAL_FOREIGN,
          "a FOREIGN row within the margin, or a foreign target inside the site, refuses the pool's site");
    *At8(site.address + site.length) ^= 1;
    Check(CheckSite(site, FOREIGN).refusal == REFUSAL_NEIGHBOUR, "a changed window byte refuses it (NEIGHBOUR)");
    *At8(site.address + site.length) ^= 1;
    *At8(site.address) ^= 1;
    Check(CheckSite(site, FOREIGN).refusal == REFUSAL_DIFFERS, "a changed site byte refuses it (DIFFERS)");
    *At8(site.address) ^= 1;
    const Pool& first = *group.pools[0];
    first.way_back->original = reinterpret_cast<PoolFn>(
        FakeHook(group.entry, ENTRY_BYTES.data(), static_cast<int>(ENTRY_BYTES.size()), first.replacement));
    Check(first.way_back->original != nullptr && *At8(group.entry) == 0xe9, "the fake loader's hook at the entry");
    constexpr std::array<uint8_t, 5> POPS = {0x41, 0x5e, 0x41, 0x5f, 0x5d};  // pop r14; pop r15; pop rbp
    std::memcpy(At8(group.entry + ENTRY_BYTES.size()), POPS.data(), POPS.size());
    WriteJump(group.entry + ENTRY_BYTES.size() + POPS.size(), reinterpret_cast<void*>(&CountingOriginal));
  }
  WriteJump(GAME_HEAP, reinterpret_cast<void*>(&ArenaAllocate));
  WriteJump(GAME_HEAP_FREE, reinterpret_cast<void*>(&ArenaFree));
  FlushInstructionCache(GetCurrentProcess(), At8(GAME_LO), GAME_RESERVE_END - GAME_LO);
  for (const Pool& pool : OURS) {
    pool.reviewed->store(true);
  }

  uint32_t only_runs = 0;
  for (const Pool& pool : OURS) {
    if (only_pool != nullptr && &pool != only_pool) {
      continue;
    }
    spec = &pool;
    // The entry's other object runs ours too (the rigid and the decal list); the grass list's is the game's alone.
    const bool sibling_ours = pool.sibling >= 0 && POOLS[static_cast<size_t>(pool.sibling)].replacement != nullptr;
    fake_call = {};  // the pool before this one counted its pass-throughs (K-5)
    uint8_t* object = At8(pool.object);
    const std::vector<Case> cases = build_cases();
    const Script planted = planted_of(cases);
    if (!bench && only.empty()) {
      // The first take from an empty chain, by the object's own words: a kernel that leaves one of them wrong would
      // fault in a later take, inside a script, before any compare is made.
      Begin(Named("K-2 first take"));
      SetUpPool(SCRIPT_INDICES);
      const auto* first = static_cast<uint8_t*>(CallEntry(pool, object, pool.item_bytes, ITEM_ALIGN));
      std::vector<int32_t> places;
      Check(WalkChain(pool, &places) && first == arena && At<uint8_t*>(object, HEAD) == arena
                && At<uint32_t>(object, COUNT) == TAKE && At<uint8_t*>(object, CURRENT) == arena + ((TAKE - 1) * STRIDE)
                && SlotsOf(pool)[0] == arena,
            "the first take: a chain of one batch from the head, `current` on its last block, the slot on its first");
      // A batch's end with another index's batch behind it in the chain: the index that fills its batch takes a new
      // one behind both, it does not walk on into the other index's blocks.
      Begin(Named("K-2 batch end"));
      thread_index = 1;
      const auto* other_first = static_cast<uint8_t*>(CallEntry(pool, object, pool.item_bytes, ITEM_ALIGN));
      thread_index = 0;
      const uint32_t batch_items = (pool.data / (pool.item_bytes + (1u << ITEM_ALIGN))) * TAKE;
      const uint8_t* beyond = first;
      for (uint32_t item = 1; item <= batch_items; ++item) {
        beyond = static_cast<uint8_t*>(CallEntry(pool, object, pool.item_bytes, ITEM_ALIGN));
      }
      Check(other_first == arena + (TAKE * STRIDE) && beyond == arena + (2 * TAKE * STRIDE)
                && At<uint32_t>(object, COUNT) == 3 * TAKE,
            "a full batch: the next allocation is the first of a new batch behind the other index's, not a block of "
            "the other index's batch");
    }
    for (const Case& test_case : cases) {
      if (bench || (!only.empty() && test_case.name != only)) {
        continue;
      }
      ++only_runs;
      Begin(Named(test_case.name));
      SetUpPool(SCRIPT_INDICES);
      const Result model = Run(test_case.script, ENGINE_MODEL, false);
      Check(lock_calls.load() != 0, "the referee takes its lock");
      SetUpPool(SCRIPT_INDICES);
      const Result ours = Run(test_case.script, ENGINE_SITE, false);
      Compare("", test_case, model, ours);
      Check(fake_call.calls == 0 && lock_calls.load() == 0, "ours runs every call itself, without the game's lock");
      if (test_case.name == PLANTED_CASE) {
        // The control: a rebuild that leaves slot 0 on its old batch must show against the referee's proper one.
        SetUpPool(SCRIPT_INDICES);
        const Result stale = Run(planted, ENGINE_SITE, false);
        Check(stale.units != model.units, "control: a planted rebuild that keeps a slot's old word is reported");
      }
      if (test_case.mixes && sibling_ours) {
        // The other list's calls in between: each list keeps its own batches, so the units are the referee's still.
        mixed = true;
        SetUpPool(SCRIPT_INDICES);
        const Result both = Run(test_case.script, ENGINE_SITE, false);
        mixed = false;
        Compare("", test_case, model, both, true);
        Check(fake_call.calls == 0 && lock_calls.load() == 0, "mixed: ours runs every call of both lists itself");
      }
    }
    if (bench || !only.empty()) {
      continue;
    }
    // K-5: every mode but the reviewed thread mode of the game's object is the game's function, as a tail call.
    Begin(Named("K-5"));
    {
      DWORD64 image_base = 0;
      SetUpPool(SCRIPT_INDICES);
      CallEntry(pool, object, pool.item_bytes, ITEM_ALIGN);
      const RUNTIME_FUNCTION* caller = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(call_mark), &image_base, nullptr);
      const auto caller_base = static_cast<uintptr_t>(image_base);
      const RUNTIME_FUNCTION* entry =
          RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(pool.replacement), &image_base, nullptr);
      Check(caller != nullptr && entry != nullptr && fake_call.calls == 0, "the caller's and the entry's code ranges");
      if (caller == nullptr || entry == nullptr) {
        return FailureExit(failures);
      }
      static std::array<uint8_t, 0x80> other_pool;
      const auto passes_on = [&](const char* what, void* called, uint32_t index) {
        const std::vector<uint8_t> batches_before(
            reinterpret_cast<const uint8_t*>(pool.batches),
            reinterpret_cast<const uint8_t*>(pool.batches + block_pool::MAX_THREADS));
        const std::vector<uint8_t> pool_before(object - 0x10, object + 0x80);
        const uint32_t calls_before = fake_call.calls;
        thread_index = index;
        void* result = CallEntry(pool, called, pool.item_bytes + index, ITEM_ALIGN);
        thread_index = 0;
        const auto back = reinterpret_cast<uintptr_t>(fake_call.return_address);
        const bool lock_free = pool.chain->try_lock();
        if (lock_free) {
          pool.chain->unlock();
        }
        Check(fake_call.calls == calls_before + 1 && fake_call.pool == called && fake_call.size == pool.item_bytes + index
                  && fake_call.align_log2 == ITEM_ALIGN && result == SCRIPTED,
              what);
        Check(back >= caller_base + caller->BeginAddress && back < caller_base + caller->EndAddress
                  && !(back >= image_base + entry->BeginAddress && back < image_base + entry->EndAddress),
              "the game's function returns into the entry's caller: the pass-through left no frame of ours");
        Check(std::memcmp(batches_before.data(), pool.batches, batches_before.size()) == 0
                  && std::memcmp(pool_before.data(), object - 0x10, pool_before.size()) == 0 && arena_next.load() == 0
                  && lock_free && SlotsOf(pool)[index] == nullptr,
              "a pass-through leaves our batches, our lock, the object, its slots and the heap untouched");
      };
      SetUpPool(SCRIPT_INDICES);
      At<uint8_t>(object, MODE) = 0;
      passes_on("mode byte 0: the game's function, once, with the call's arguments", object, 0);
      SetUpPool(SCRIPT_INDICES);
      At<void*>(object, INDEX_OBJECT) = nullptr;
      passes_on("no index object: the game's function", object, 0);
      SetUpPool(300);
      passes_on("300 slots, index 280: the game's function", object, 280);
      SetUpPool(block_pool::MAX_THREADS + 1);
      passes_on("257 slots, index 0: the game's function", object, 0);
      SetUpPool(SCRIPT_INDICES);
      std::memcpy(other_pool.data(), object, other_pool.size());
      passes_on("another object in thread mode: the game's function", other_pool.data(), 0);
      if (pool.sibling >= 0 && !sibling_ours) {
        passes_on("the entry's other object, the game's alone, in thread mode: the game's function",
                  At8(POOLS[static_cast<size_t>(pool.sibling)].object), 0);
      }
      pool.reviewed->store(false);
      passes_on("not reviewed: the game's function", object, 0);
      if (sibling_ours) {
        // One list off: the other list of the same entry still runs ours.
        const Pool& sibling = POOLS[static_cast<size_t>(pool.sibling)];
        const uint32_t calls_before = fake_call.calls;
        auto* first = static_cast<uint8_t*>(CallEntry(sibling, At8(sibling.object), sibling.item_bytes, ITEM_ALIGN));
        Check(fake_call.calls == calls_before && first == arena && SlotsOf(sibling)[0] == arena && sibling.batches[0].token == arena
                  && SlotsOf(pool)[0] == nullptr,
              "this list not reviewed: the other list of the entry runs ours, in its own state");
      }
      pool.reviewed->store(true);
      SetUpPool(block_pool::MAX_THREADS);
      const uint32_t calls_before = fake_call.calls;
      thread_index = block_pool::MAX_THREADS - 1;
      auto* last = static_cast<uint8_t*>(CallEntry(pool, object, pool.item_bytes, ITEM_ALIGN));
      thread_index = 0;
      Check(fake_call.calls == calls_before && last == arena && SlotsOf(pool)[block_pool::MAX_THREADS - 1] == arena
                && pool.batches[block_pool::MAX_THREADS - 1].token == arena,
            "256 slots, index 255: ours runs");
    }

    // K-1's lock, before the threaded runs (without the lock those may fault): the first heap call of a take waits
    // inside the heap until a second thread is inside it too (no lock holds the chain step) or 50 ms have passed.
    Begin(Named("K-1"));
    for (uint32_t round = 0; round < 4; ++round) {
      SetUpPool(2);
      hold_armed.store(true);
      std::atomic<bool> go = false;
      std::array<std::thread, 2> pair;
      for (uint32_t thread = 0; thread < pair.size(); ++thread) {
        pair[thread] = std::thread([&go, &pool, object, thread] {
          thread_index = thread;
          while (!go.load()) {
            _mm_pause();
          }
          reinterpret_cast<PoolFn>(pool.entry)(object, pool.item_bytes, ITEM_ALIGN);
        });
      }
      go.store(true);
      for (std::thread& thread : pair) {
        thread.join();
      }
      Check(!heap_overlap.load() && arena_next.load() == 2 * TAKE && At<uint32_t>(object, COUNT) == 2 * TAKE,
            "the chain lock: no second thread steps the chain while one is inside the heap for it");
    }
    // K-1 with K-7 and K-8, on 8 and on 16 threads; the two lists of one entry also with each other's calls between
    // (4 threads).
    for (const uint32_t threads : {8u, 16u}) {
      Begin(Named((threads == 8) ? "K-1 (8 threads)" : "K-1 (16 threads)"));
      const std::array<uint32_t, 3> referee = RefereeCounts(threads, 3000, ENGINE_MODEL, false);
      RunThreads("", threads, 50, 3000, referee, false);
    }
    if (sibling_ours) {
      Begin(Named("K-1 mixed (4 threads)"));
      const std::array<uint32_t, 3> referee = RefereeCounts(4, 3000, ENGINE_MODEL, false);
      mixed = true;
      RunThreads("", 4, 20, 3000, referee, false);
      mixed = false;
    }
  }

  if (!only.empty() && only_runs == 0) {
    std::printf("FAIL: start: -only=%s names no script (of the pools run)\n", only.c_str());
    return 1;
  }

  Begin("game file");
  GameImage image;
  if (elf_path == nullptr || MapGameElf(elf_path, &image) != 0) {
    if (bench && failures == 0) {
      // Without the game's bytes the game's arm is this file's transcription: recorded, not judged.
      spec = bench_pool;
      Bench(bench_threads, false, false, [](bool ours) { return ours ? reinterpret_cast<PoolFn>(spec->entry) : &Model; });
    }
    std::printf("SKIPPED: the game-file part (soldier_pool_test.exe <renodx_attila64.dll> <game ELF>)\n");
    std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
    return ((failures == 0) ? EXIT_SKIPPED : FailureExit(failures));
  }
  api.game_hi = image.end;

  // E-3: every range's hash and the table word in memory, by this file's own list of the ranges.
  for (const Group& group : groups) {
    if (left_out(group)) {
      continue;
    }
    Begin(std::string(group.pools[0]->name) + "E-3");
    bool ranges_hold = group.ranges.size() == group.own_ranges.size();
    for (size_t range = 0; ranges_hold && range < group.own_ranges.size(); ++range) {
      const battle_step::CodeRange& row = group.ranges[range];
      ranges_hold = row.address == group.own_ranges[range].first && row.length == group.own_ranges[range].second
                    && battle_step::Fnv1a<uint64_t>(At8(row.address), row.length) == row.hash;
    }
    Check(ranges_hold, "each of the code ranges: this file's address and length, the header's hash of the game's bytes");
    Check(At<uint64_t>(At8(group.table), 0) == group.thread_path
              && battle_step::CheckCodeRanges(group.ranges, group.table_words, "%#x+%#x", api)
              && std::memcmp(At8(group.entry), ENTRY_BYTES.data(), ENTRY_BYTES.size()) == 0
              && CheckSite(*group.site, FOREIGN).refusal == REFUSAL_NONE,
          "the table's first slot is the per-thread path; the header's check holds; the site's window is the game's");
  }
  // The rigid list's four sort call windows hold the game's two calls, and no held range reaches into one.
  if (!left_out(groups[1])) {
    Begin("rigid E-3 windows");
    for (const uintptr_t window : RIGID_WINDOWS) {
      int32_t to_sort = 0;
      int32_t to_finish = 0;
      std::memcpy(&to_sort, At8(window + 1), sizeof(to_sort));
      std::memcpy(&to_finish, At8(window + 12), sizeof(to_finish));
      Check(*At8(window) == 0xe8 && window + 5 + to_sort == POOLS[1].sort && *At8(window + 11) == 0xe8
                && window + 16 + to_finish == POOLS[1].sort_finish
                && std::ranges::none_of(SCENERY_RANGES, [window](const OwnRange& range) {
                     return range.first < window + 16 && range.first + range.second > window;
                   }),
            "a sort call window: the sort's call, two register moves, the final pass's call; in no code range");
    }
  }

  // A detail pool's one sort call window holds the game's two calls of its list's sort, and no held range of its
  // pool reaches into it.
  for (const Group& group : groups) {
    if (group.window == 0 || left_out(group)) {
      continue;
    }
    Begin(std::string(group.pools[0]->name) + "E-3 window");
    int32_t to_sort = 0;
    int32_t to_finish = 0;
    std::memcpy(&to_sort, At8(group.window + 1), sizeof(to_sort));
    std::memcpy(&to_finish, At8(group.window + 12), sizeof(to_finish));
    Check(*At8(group.window) == 0xe8 && group.window + 5 + to_sort == group.pools[0]->sort && *At8(group.window + 11) == 0xe8
              && group.window + 16 + to_finish == group.pools[0]->sort_finish
              && std::ranges::none_of(group.own_ranges, [&group](const OwnRange& range) {
                   return range.first < group.window + 16 && range.first + range.second > group.window;
                 }),
          "the sort call window: the sort's call, two register moves, the final pass's call; in no code range");
  }
  // No code range of one hook's pools reaches into a range of another's (the same range in two lists, as the reset
  // and merge rows the pools take from node_clears.hpp would be, is none of these: no two hooks share one); the two
  // detail pools, behind one key, are held apart too.
  if (only_pool == nullptr) {
    Begin("E-3 disjoint");
    bool disjoint = true;
    for (const Group& group : groups) {
      for (const Group& other : groups) {
        if (&other == &group) {
          continue;
        }
        for (const OwnRange& range : group.own_ranges) {
          disjoint = disjoint && std::ranges::none_of(other.own_ranges, [&range](const OwnRange& theirs) {
            return range.first < theirs.first + theirs.second && theirs.first < range.first + range.second;
          });
        }
      }
    }
    Check(disjoint, "the pools' code ranges are pairwise disjoint, hook by hook");
  }

  // The set-up of every case below: the heap and its free at the game's addresses, the lock, unlock and copy imports
  // bound, the pool objects in thread mode. The image as it is now is put back before every DLL case.
  WriteJump(GAME_HEAP, reinterpret_cast<void*>(&ArenaAllocate));
  WriteJump(GAME_HEAP_FREE, reinterpret_cast<void*>(&ArenaFree));
  At<void*>(At8(LOCK_SLOT), 0) = reinterpret_cast<void*>(bench ? &QuietLock : &CountingLock);
  At<void*>(At8(UNLOCK_SLOT), 0) = reinterpret_cast<void*>(&QuietUnlock);
  At<void*>(At8(COPY_SLOT), 0) = reinterpret_cast<void*>(&CopyImport);
  for (const Pool& pool : POOLS) {
    spec = &pool;
    SetUpPool(SCRIPT_INDICES);
  }
  FlushInstructionCache(GetCurrentProcess(), At8(GAME_LO), image.end - GAME_LO);
  const std::vector<uint8_t> image_bytes(At8(GAME_LO), At8(image.end));

  wchar_t exe_dir_wide[MAX_PATH];
  GetModuleFileNameW(nullptr, exe_dir_wide, MAX_PATH);
  *std::wcsrchr(exe_dir_wide, L'\\') = L'\0';
  const std::wstring cases_dir = std::wstring(exe_dir_wide) + L"\\dll_cases";
  const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
  std::error_code removed;
  std::filesystem::remove_all(cases_dir, removed);
  Check(!removed, "the plugin DLL copies of the run before are deleted");
  CreateDirectoryW(cases_dir.c_str(), nullptr);
  uint32_t copies = 0;
  // One module of the DLL (its own globals) on the image as set up above: only the game code row installed (`row`),
  // the engine values off, `group`'s value key written when `pool_key` is not negative, the other pools' keys 0 unless
  // `both` (a pool that shares `group`'s key goes with it); `change` runs before the init. The module, freed when the
  // caller's binding of it goes out of scope (CaseCopy), and its init's result (-1: not loaded).
  const auto load = [&](const Group& group, bool row, int pool_key, const auto& change, bool both = false) {
    std::memcpy(At8(GAME_LO), image_bytes.data(), image_bytes.size());
    FlushInstructionCache(GetCurrentProcess(), At8(GAME_LO), image.end - GAME_LO);
    near_code_used = 0;
    failing_hook_calls = 0;
    sort_mode = SORT_STABLE;
    for (const Pool& pool : POOLS) {
      spec = &pool;
      SetUpPool(SCRIPT_INDICES);
    }
    DeleteFileW(ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_TWEAKS, L"0", ini_path.c_str());
    // The row's blocks from the fake loader's page, emptied for every case, so two cases' sites hold the same bytes
    // (the test key OwnNearCodeArm 0; in the plugin's own region each case's copy has a region of its own).
    WritePrivateProfileStringW(INI_SECTION, INI_OWN_NEAR_CODE_ARM, L"0", ini_path.c_str());
    for (uint32_t other = 0; other < ROW_COUNT; ++other) {
      if (other != ROW_GAME_CODE || !row) {
        WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[other], L"0", ini_path.c_str());
      }
    }
    // The list sort's windows (on without a key) are only checked: these cases read the game's own sorts there, and a
    // written window holds an address of its case's copy of the DLL. The I-2 (w) cases of our list sort's windows
    // delete the key in `change`.
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_OBJECT_LIST_SORT, L"0", ini_path.c_str());
    // The fatigue memo (on without a key; fatigue_memo_test.cpp has its cases) hooks two of the game's functions behind
    // the pools, in blocks whose place moves with the pools' own: off, so a case's game code is its pools' and rows'.
    // The init order case below sets the key in `change`.
    WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FATIGUE_MEMO, L"0", ini_path.c_str());
    for (const Group& other : groups) {
      if (&other == &group && pool_key >= 0) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, other.key, std::to_wstring(pool_key).c_str(), ini_path.c_str());
      } else if (&other != &group && !both && !shares_key(group, other)) {
        WritePrivateProfileStringW(INI_VALUES_SECTION, other.key, L"0", ini_path.c_str());
      }
    }
    change();
    const std::wstring directory = cases_dir + L"\\pool_" + std::to_wstring(copies++);
    CreateDirectoryW(directory.c_str(), nullptr);
    const std::wstring target = directory + L"\\" + MODULE_NAME;
    // A copy per case, not a hard link: the system's loader gives two paths of one file the same module, with the
    // globals of the case before.
    Check(CopyFileW(argv[1], target.c_str(), FALSE) != FALSE, "a copy of the plugin DLL");
    const Plugin plugin = LoadUnpinnedPlugin(target.c_str());
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    const int result = ((plugin.init != nullptr) ? plugin.init(&api) : -1);
    DeleteFileW(ini_path.c_str());
    return CaseCopy(plugin, result);
  };
  const auto nothing = [] {};
  const auto holds_game_bytes = [](const Group& group) {
    return std::memcmp(At8(group.entry), ENTRY_BYTES.data(), ENTRY_BYTES.size()) == 0;
  };
  // A pool key's lines.
  const auto line_of = [](const Group& group, const char* tail) {
    return std::string("renodx_attila64: ") + group.word + " pool: " + tail;
  };
  const auto applied_line = [&line_of](const Group& group) {
    char site[32];
    std::snprintf(site, sizeof(site), "site %#zx: applied", group.entry);
    return line_of(group, site);
  };
  // The start's line of a pool key whose lists are on or off: the soldier pool's sort line (none when off), the
  // scenery pool's probes line with a word per list (`rigid_word`: the rigid list's when on), a detail pool's probes
  // line with its list's word (`rigid_word` when on).
  const auto start_line = [&line_of](const Group& group, std::span<const bool> on, const char* rigid_word = "game") {
    if (group.window != 0) {
      return line_of(group, "probes: ") + (on[0] ? rigid_word : "off");
    }
    if (group.pools.size() == 1) {
      return line_of(group, "list sort checked (24 / 300 items, order free of addresses)");
    }
    return line_of(group, "probes: rigid ") + (on[0] ? rigid_word : "off") + ", decal " + (on[1] ? "game" : "off");
  };
  const auto pool_lines = [](const Group& group) { return LinesWith(std::string(group.word) + " pool"); };

  if (bench) {
    Begin("bench");
    if (failures != 0) {
      std::printf("FAIL: bench: %d failure(s) in the checks before the timing arms: no arm was run\n", failures);
      return 1;
    }
    const Group& group = *std::ranges::find(groups, bench_pool->entry, &Group::entry);
    const auto [plugin, result] = load(group, true, -1, nothing);
    if (result != 0 || LinesWith(applied_line(group)) != 1) {
      std::printf("FAIL: bench: the DLL's init did not put the pool's hook in\n");
      return 1;
    }
    plugin.game_started(&api);
    const std::array<bool, 2> all_on = {true, true};
    if (LinesWith(start_line(group, all_on)) != 1) {
      std::printf("FAIL: bench: the DLL's game start did not turn the pool on\n");
      return 1;
    }
    spec = bench_pool;
    std::array<uint8_t, ENTRY_BYTES.size()> hook_bytes;
    std::memcpy(hook_bytes.data(), At8(spec->entry), hook_bytes.size());
    return Bench(bench_threads, bench_pool->replacement != nullptr, true, [&hook_bytes](bool ours) {
      const std::array<uint8_t, ENTRY_BYTES.size()>& entry_bytes = (ours ? hook_bytes : ENTRY_BYTES);
      std::memcpy(At8(spec->entry), entry_bytes.data(), entry_bytes.size());
      FlushInstructionCache(GetCurrentProcess(), At8(spec->entry), ENTRY_BYTES.size());
      return reinterpret_cast<PoolFn>(spec->entry);
    });
  }

  // E-1: each game list sort, as its list's callers call it, on the same records at two address layouts. Every
  // output must be its input's records in key order, and the two layouts' outputs the same records in the same
  // order. The grass sort (which orders by address) on the same cases is the control that the harness sees a layout;
  // the same cases without the two calls are the control that the sort ran.
  for (const Pool& pool : OURS) {
    if (only_pool != nullptr && &pool != only_pool) {
      continue;
    }
    spec = &pool;
    sort_spec = &pool;
    Begin(Named("E-1"));
    constexpr size_t RECORD_STRIDE = 0x110;
    constexpr uint32_t MOST = 1000;
    static std::array<std::array<uint8_t, MOST * RECORD_STRIDE>, 2> records;
    static std::array<std::array<void*, MOST>, 2> lists;
    std::vector<uint32_t> sizes(39);
    std::iota(sizes.begin(), sizes.end(), 2);
    sizes.push_back(100);
    sizes.push_back(MOST);
    std::mt19937 random(34183);
    enum Sort : uint8_t { GAME, GRASS, NONE };
    std::array<uint32_t, 3> passes = {};
    uint32_t large_cases = 0;
    uint32_t grass_differs = 0;
    constexpr uint32_t SORT_CASES = 500;
    for (uint32_t sort_case = 0; sort_case < SORT_CASES; ++sort_case) {
      const uint32_t count = sizes[sort_case % sizes.size()];
      std::vector<uint32_t> ranks(count);
      // Three ranks of the four: equal keys in every case of more than three records.
      do {
        std::ranges::generate(ranks, [&random] { return random() % (RANKS - 1); });
      } while (std::ranges::is_sorted(ranks));
      std::vector<uint32_t> order(count);
      std::iota(order.begin(), order.end(), 0);
      do {
        std::ranges::shuffle(order, random);
      } while (std::ranges::is_sorted(order));
      large_cases += ((count >= 8) ? 1 : 0);
      for (const Sort sort : {GAME, GRASS, NONE}) {
        // Each layout's output as serial numbers (`count`: not a record of the layout's).
        std::array<std::vector<uint32_t>, 2> outputs;
        bool in_order = true;
        for (uint32_t layout = 0; layout < 2; ++layout) {
          for (uint32_t item = 0; item < count; ++item) {
            uint8_t* record = records[layout].data() + (((layout == 0) ? item : order[item]) * RECORD_STRIDE);
            std::memset(record, 0, RECORD_STRIDE);
            At<uint32_t>(record, pool.serial_at) = item;
            WriteKeys(record, ranks[item]);
            lists[layout][item] = record;
          }
          void** first = lists[layout].data();
          if (sort != NONE) {
            reinterpret_cast<block_pool::ListSortFn>((sort == GAME) ? pool.sort : GRASS_SORT)(
                first, first + count, 2 * static_cast<uint64_t>(std::bit_width(count) - 1));
            reinterpret_cast<block_pool::ListSortFinishFn>((sort == GAME) ? pool.sort_finish : GRASS_SORT_FINISH)(
                first, first + count);
          }
          std::vector<uint8_t> seen(count, 0);
          uint32_t rank_before = 0;
          for (uint32_t item = 0; item < count; ++item) {
            const auto offset = static_cast<size_t>(static_cast<uint8_t*>(first[item]) - records[layout].data());
            const uint32_t serial =
                ((offset < MOST * RECORD_STRIDE && offset % RECORD_STRIDE == 0) ? At<uint32_t>(first[item], pool.serial_at) : count);
            outputs[layout].push_back(serial);
            if (serial >= count || seen[serial] != 0 || ranks[serial] < rank_before) {
              in_order = false;
              continue;
            }
            seen[serial] = 1;
            rank_before = ranks[serial];
          }
        }
        passes[sort] += ((in_order && outputs[0] == outputs[1]) ? 1 : 0);
        grass_differs += ((sort == GRASS && count >= 8 && outputs[0] != outputs[1]) ? 1 : 0);
      }
    }
    Check(passes[GAME] == SORT_CASES,
          "the list sort: every case's output is its records in key order, the same order at both address layouts");
    Check(grass_differs * 100 >= large_cases * 95 && passes[GRASS] == 0,
          "control: the grass sort's outputs differ between the layouts (in 95 % of the cases of 8 items or more)");
    Check(passes[NONE] == 0, "control: without the two calls no case passes");
  }

  // The game's own code as the referee, before any DLL is in: every script, the unlocked mode's pointers, and the
  // chain lengths K-8's bound is taken from; per pool object.
  struct GameRuns {
    std::vector<Case> cases;
    Script planted;
    std::vector<Result> runs;
    Result short_run;
    Result unlocked;
    std::array<uint32_t, 3> counts = {};
    std::array<uint32_t, 3> mixed_counts = {};
    // D-1a, for a pool whose entry's other object is the game's alone: that object's calls on their own.
    Script other_script;
    Result other_run;
    std::vector<Unit> other_units;
    uint32_t other_count = 0;
  };
  // Where each allocation of a run on `spec` lies in the pool's chain as it is now: its block's place in the chain
  // and its offset in the block (an object the game runs on both sides of a compare: the chain is the game's).
  const auto chain_units = [](const Result& run) {
    std::vector<int32_t> places;
    std::vector<Unit> units;
    const bool whole = WalkChain(*spec, &places);
    for (const uint8_t* pointer : run.pointers) {
      const auto offset = static_cast<size_t>(pointer - arena);
      units.push_back((whole && offset < places.size() * STRIDE)
                          ? Unit{.ordinal = static_cast<uint32_t>(places[offset / STRIDE]), .offset = static_cast<uint32_t>(offset % STRIDE)}
                          : Unit{.ordinal = ~0u, .offset = ~0u});
    }
    return units;
  };
  std::array<GameRuns, OURS.extent> game;
  Script short_script;
  for (size_t index = 0; index < OURS.size(); ++index) {
    if (only_pool != nullptr && &OURS[index] != only_pool) {
      continue;
    }
    spec = &OURS[index];
    uint8_t* object = At8(spec->object);
    Begin(Named("E-2 the game's runs"));
    GameRuns& mine = game[index];
    mine.cases = build_cases();
    mine.planted = planted_of(mine.cases);
    for (const Case& test_case : mine.cases) {
      SetUpPool(SCRIPT_INDICES);
      mine.runs.push_back(Run(test_case.script, ENGINE_SITE, true));
      Check(lock_calls.load() != 0 && At<uint32_t>(object, LOCK_DEPTH) == 0, "the game's path takes the pool's lock and leaves it");
    }
    short_script.clear();
    Allocate(&short_script, 0, 60, spec->item_bytes);
    SetUpPool(SCRIPT_INDICES);
    mine.short_run = Run(short_script, ENGINE_SITE, true);
    SetUpPool(SCRIPT_INDICES);
    At<uint8_t>(object, MODE) = 0;
    mine.unlocked = Run(short_script, ENGINE_SITE, true);
    Check(lock_calls.load() == 0 && mine.unlocked.pointers.size() == 60 && mine.short_run.pointers.size() == 60,
          "the game's unlocked mode takes no lock");
    mine.counts = RefereeCounts(8, 3000, ENGINE_SITE, true);
    mine.mixed_counts = RefereeCounts(4, 3000, ENGINE_SITE, true);
    if (spec->sibling >= 0 && POOLS[static_cast<size_t>(spec->sibling)].replacement == nullptr) {
      // 10000 calls of the other object's, four indices in random turns, three frames.
      const Pool& other = POOLS[static_cast<size_t>(spec->sibling)];
      std::mt19937 other_random(1595);
      for (uint32_t call = 0; call < 10000; ++call) {
        if (call == 4000 || call == 7000) {
          mine.other_script.push_back({.op = OP_RESET});
        }
        Allocate(&mine.other_script, static_cast<uint16_t>(other_random() % 4), 1, other.item_bytes);
      }
      spec = &other;
      SetUpPool(SCRIPT_INDICES);
      mine.other_run = Run(mine.other_script, ENGINE_SITE, true);
      mine.other_units = chain_units(mine.other_run);
      mine.other_count = At<uint32_t>(At8(other.object), COUNT);
      Check(mine.other_run.unsound == nullptr && lock_calls.load() != 0 && mine.other_count > 4,
            "the entry's other object alone: the game's path, sound, on the pool's lock");
    }
  }
  Check(std::ranges::all_of(groups, holds_game_bytes), "no hook stood at an entry in these runs");
  // Calls of the short script on a pool object reach the game's per-thread path (its lock is taken, its pointers come
  // back), or run ours (the same pointers without the lock). `table`: the object's first word for the run, 0: the
  // game's.
  const auto short_run_is = [&](const Pool& pool, bool ours, uintptr_t table = 0) {
    spec = &pool;
    SetUpPool(SCRIPT_INDICES, table);
    short_script.clear();
    Allocate(&short_script, 0, 60, pool.item_bytes);
    const Result run = Run(short_script, ENGINE_SITE, true);
    return run.unsound == nullptr && run.pointers == game[static_cast<size_t>(&pool - POOLS.data())].short_run.pointers
           && (lock_calls.load() == 0) == ours;
  };
  const auto group_runs = [&short_run_is](const Group& group, bool ours, uintptr_t table = 0) {
    return std::ranges::all_of(group.pools, [&](const Pool* pool) { return short_run_is(*pool, ours, table); });
  };
  const std::array<bool, 2> all_on = {true, true};
  // Every code range a code line printed, for the last case.
  std::vector<std::pair<uintptr_t, uintptr_t>> printed_ranges;

  for (const Group& group : groups) {
    if (left_out(group)) {
      continue;
    }
    const Group& other_group = groups[(&group == groups.data()) ? 1 : 0];
    const std::string tag = group.pools[0]->name;
    const std::string differs_line = line_of(group, "game code differs (");
    const std::string after_start_line = line_of(group, "not used after game start");
    // I-2 (a) with E-2: all in; the scripts entered at the game's address after the start equal the game's runs.
    Begin(tag + "I-2 (a)");
    {
      const auto [plugin, result] = load(group, true, -1, nothing);
      if (result != 0 || plugin.game_started == nullptr) {
        Check(false, "the DLL's init accepts the game");
        return FailureExit(failures);
      }
      Check(LinesWith(applied_line(group)) == 1 && LinesWith(std::string("renodx_attila64: game code: ") + group.word + " pool ") == 1
                && pool_lines(group) == 2 && *At8(group.entry) == 0xe9 && (plugin.block->rows_applied & RowBit(ROW_GAME_CODE)) != 0,
            "init: the applied line and the code line, no other line of the pool, the hook in");
      Check(LinesWith(line_of(other_group, "off (key)")) == 1 && pool_lines(other_group) == 1 && holds_game_bytes(other_group),
            "the other pool's key 0: its one line, its entry the game's bytes");
      // (i): the code line's ranges are the DLL's own unwind entries of the entry's replacement and of the take
      // functions it calls, without chained unwind info, and its trampoline is the loader's block for the entry.
      Begin(tag + "I-2 (i)");
      {
        unsigned blocks = 0;
        unsigned most = 0;
        std::vector<std::pair<size_t, unsigned>> ranges;
        size_t trampoline = 0;
        size_t trampoline_bytes = 0;
        int fields = 0;
        {
          const std::shared_lock lock(log_mutex);
          for (const std::string& line : log_lines) {
            const size_t code = line.find(", code renodx_attila64");
            const size_t tail = line.find(", trampoline ");
            if (!line.starts_with(std::string("renodx_attila64: game code: ") + group.word + " pool ") || code == std::string::npos
                || tail == std::string::npos || line.find(", threads up to ") == std::string::npos) {
              continue;
            }
            fields = sscanf_s(line.c_str() + std::strlen("renodx_attila64: game code: ") + std::strlen(group.word),
                              " pool %u blocks per take", &blocks);
            fields += sscanf_s(line.c_str() + line.find(", threads up to "), ", threads up to %u", &most);
            fields += sscanf_s(line.c_str() + tail, ", trampoline %zx+%zu", &trampoline, &trampoline_bytes);
            for (size_t at = line.find('+', code); at != std::string::npos && at < tail; at = line.find(", +", at)) {
              size_t offset = 0;
              unsigned bytes = 0;
              at += ((line[at] == ',') ? 2 : 0);
              if (sscanf_s(line.c_str() + at, "+%zx+%x", &offset, &bytes) == 2) {
                ranges.emplace_back(offset, bytes);
              }
            }
          }
        }
        int32_t way_in = 0;
        std::memcpy(&way_in, At8(group.entry + 1), sizeof(way_in));
        const uint8_t* block = At8(group.entry + 5 + way_in) - 16;
        uintptr_t function = 0;
        std::memcpy(&function, block + 18, sizeof(function));
        DWORD64 dll_base = 0;
        const RUNTIME_FUNCTION* entry = RtlLookupFunctionEntry(function, &dll_base, nullptr);
        Check(fields == 4 && blocks == TAKE && most == block_pool::MAX_THREADS && entry != nullptr && ranges.size() == group.functions,
              "the code line's fields, a range per function, and an unwind entry for the hook's function");
        if (fields == 4 && entry != nullptr && ranges.size() == group.functions) {
          constexpr uint8_t CHAINED = 0x4 << 3;  // UNW_FLAG_CHAININFO in an UNWIND_INFO's first byte
          Check(function == dll_base + ranges[0].first && entry->BeginAddress == ranges[0].first
                    && entry->EndAddress - entry->BeginAddress == ranges[0].second
                    && (*reinterpret_cast<const uint8_t*>(dll_base + entry->UnwindData) & CHAINED) == 0,
                "the first range is the hook's function as the DLL's unwind table has it, one range");
          for (size_t index = 1; index < ranges.size(); ++index) {
            DWORD64 take_base = 0;
            const RUNTIME_FUNCTION* take = RtlLookupFunctionEntry(dll_base + ranges[index].first, &take_base, nullptr);
            bool calls_take = false;
            for (uint32_t at = 0; at + 5 <= ranges[0].second; ++at) {
              int32_t displacement = 0;
              std::memcpy(&displacement, reinterpret_cast<const uint8_t*>(function) + at + 1, sizeof(displacement));
              calls_take = calls_take
                           || (*(reinterpret_cast<const uint8_t*>(function) + at) == 0xe8
                               && function + at + 5 + displacement == dll_base + ranges[index].first);
            }
            Check(take != nullptr && take_base == dll_base && take->BeginAddress == ranges[index].first
                      && take->EndAddress - take->BeginAddress == ranges[index].second && calls_take
                      && (*reinterpret_cast<const uint8_t*>(dll_base + take->UnwindData) & CHAINED) == 0,
                  "a further range is a function the hook's function calls, as the unwind table has it, one range");
          }
          Check(trampoline == reinterpret_cast<uintptr_t>(block) && trampoline_bytes == LOADER_HOOK_BYTES
                    && std::memcmp(block, ENTRY_BYTES.data(), ENTRY_BYTES.size()) == 0,
                "the trampoline is the loader's block for the entry: 32 bytes that start with the entry's own");
          for (const auto& [offset, bytes] : ranges) {
            printed_ranges.emplace_back(offset, offset + bytes);
          }
        }
      }
      Begin(tag + "I-2 (a)");
      plugin.game_started(&api);
      Check(LinesWith(start_line(group, all_on)) == 1 && LinesWith(differs_line) == 0 && pool_lines(group) == 3
                && plugin.block->rows_changed.load() == 0 && pool_lines(other_group) == 1,
            "the start: the pool's line on the game's own sorts, no other line of the pool, none of the other pool");
      uint32_t locks = 0;
      for (const Pool* pool : group.pools) {
        if (only_pool != nullptr && pool != only_pool) {
          continue;
        }
        spec = pool;
        const GameRuns& mine = game[static_cast<size_t>(pool - POOLS.data())];
        const bool sibling_ours = pool->sibling >= 0 && POOLS[static_cast<size_t>(pool->sibling)].replacement != nullptr;
        if (pool->sibling >= 0 && !sibling_ours && only.empty()) {
          // D-1a: the other object's calls, each followed by one of this pool's on the same index (which runs ours and
          // takes its blocks out of the same heap): every one in the chain place and at the offset of the run alone,
          // the chain as long.
          Begin("E-2 " + Named("D-1a"));
          const Pool& other = POOLS[static_cast<size_t>(pool->sibling)];
          spec = &other;
          mixed = true;
          // The script's first 200 calls on their own first (no reset among them, so the chain places are the whole
          // run's): an other object that ran ours would take a batch per call and use the test's heap up in the
          // whole script, before any compare.
          constexpr size_t HEAD_CALLS = 200;
          SetUpPool(SCRIPT_INDICES);
          const Result head_run =
              Run(Script(mine.other_script.begin(), mine.other_script.begin() + HEAD_CALLS), ENGINE_SITE, true);
          Check(head_run.unsound == nullptr
                    && chain_units(head_run)
                           == std::vector<Unit>(mine.other_units.begin(), mine.other_units.begin() + HEAD_CALLS)
                    && lock_calls.load() != 0,
                "the entry's other object, the script's first calls with this pool's between: each in the chain place "
                "and at the offset of its run alone, on the game's lock");
          SetUpPool(SCRIPT_INDICES);
          const Result between = Run(mine.other_script, ENGINE_SITE, true);
          mixed = false;
          Check(between.unsound == nullptr && chain_units(between) == mine.other_units
                    && At<uint32_t>(At8(other.object), COUNT) == mine.other_count && between.units == mine.other_run.units,
                "the entry's other object with this pool's calls between: each allocation in the chain place and at the "
                "offset of its run alone, the same chain length");
          const uint32_t count = At<uint32_t>(At8(pool->object), COUNT);
          Check(lock_calls.load() != 0 && count >= TAKE && count % TAKE == 0,
                "control: the other object's calls took the game's lock, and this pool's took whole batches between them");
          spec = pool;
        }
        for (size_t index = 0; index < mine.cases.size(); ++index) {
          if (!only.empty() && mine.cases[index].name != only) {
            continue;
          }
          Begin("E-2 " + Named(mine.cases[index].name));
          SetUpPool(SCRIPT_INDICES);
          const Result ours = Run(mine.cases[index].script, ENGINE_SITE, true);
          locks += lock_calls.load();
          Compare("E-2 ", mine.cases[index], mine.runs[index], ours);
          if (mine.cases[index].name == PLANTED_CASE) {
            SetUpPool(SCRIPT_INDICES);
            const Result stale = Run(mine.planted, ENGINE_SITE, true);
            Check(stale.units != mine.runs[index].units, "control: a planted rebuild that keeps a slot's old word is reported");
          }
          if (mine.cases[index].mixes && pool->sibling >= 0) {
            mixed = true;
            SetUpPool(SCRIPT_INDICES);
            const Result both = Run(mine.cases[index].script, ENGINE_SITE, true);
            mixed = false;
            if (sibling_ours) {
              locks += lock_calls.load();
            } else {
              Check(lock_calls.load() != 0, "mixed: the entry's other object is the game's path, on the pool's lock");
            }
            Compare("E-2 ", mine.cases[index], mine.runs[index], both, true);
          }
        }
      }
      Begin(tag + "I-2 (a)");
      Check(locks == 0 && group_runs(group, true), "after the start no call takes the game's lock: ours runs");
      if (!only.empty()) {
        continue;
      }
      for (const Pool* pool : group.pools) {
        if (only_pool != nullptr && pool != only_pool) {
          continue;
        }
        spec = pool;
        const GameRuns& mine = game[static_cast<size_t>(pool - POOLS.data())];
        Begin("E-2 " + Named("K-1"));
        RunThreads("E-2 ", 8, 10, 3000, mine.counts, true);
        Check(lock_calls.load() == 0, "eight threads through the DLL: the game's lock is never taken");
        if (pool->sibling >= 0) {
          Begin("E-2 " + Named("K-1 mixed"));
          mixed = true;
          RunThreads("E-2 ", 4, 10, 3000, mine.mixed_counts, true);
          mixed = false;
          Check((lock_calls.load() == 0) == (POOLS[static_cast<size_t>(pool->sibling)].replacement != nullptr),
                "four threads on both lists through the DLL: the game's lock is taken only for a list that is the game's "
                "alone");
        }
        // (b): the unlocked mode through the hook's way back.
        Begin(tag + "I-2 (b)");
        SetUpPool(SCRIPT_INDICES);
        At<uint8_t>(At8(pool->object), MODE) = 0;
        short_script.clear();
        Allocate(&short_script, 0, 60, pool->item_bytes);
        // One index gets the game's pointers from ours too, and neither takes the game's lock: the chain's length
        // tells them apart (ours takes a whole batch for the first block).
        const Result unlocked = Run(short_script, ENGINE_SITE, true);
        Check(unlocked.pointers == mine.unlocked.pointers && lock_calls.load() == 0
                  && unlocked.count == mine.unlocked.count && mine.unlocked.count % TAKE != 0,
              "mode byte 0: the game's unlocked path through the way back: the game's pointers and the game's chain "
              "length, which is no whole number of batches");
      }
    }

    // I-2 (c) and (d): one byte of each range, the table word and each object's word changed, before the init (no
    // hook, the range's line) or between the init and the start (the range's line, the start's line, the game's path
    // from then on). The call part runs where the short script does not execute the changed bytes: not for the
    // entry, the unlocked path and the per-thread path. The table word is changed with the objects on a copy of the
    // table, so the game's entry still reaches its path.
    static std::array<uint64_t, 4> table_copy = {};
    table_copy = {group.thread_path, 0, 0, 0};
    const size_t table_case = group.ranges.size();
    for (size_t changed = 0; changed <= table_case + group.pools.size(); ++changed) {
      char range_line[128];
      uintptr_t byte = group.table;
      uintptr_t table = reinterpret_cast<uintptr_t>(table_copy.data());
      // An object case: that object's first word is the changed one.
      const Pool* changed_object = ((changed > table_case) ? group.pools[changed - table_case - 1] : nullptr);
      if (changed < table_case) {
        const battle_step::CodeRange& range = group.ranges[changed];
        byte = range.address + range.length - 1;
        table = 0;
        std::snprintf(range_line, sizeof(range_line), "%s%#x+%#x)", differs_line.c_str(), range.address, range.length);
      } else {
        std::snprintf(range_line, sizeof(range_line), "%s%#zx+0x8)", differs_line.c_str(),
                      (changed_object == nullptr) ? group.table : changed_object->object);
      }
      const bool calls = (changed >= 3);
      const auto change = [&] {
        if (changed_object != nullptr) {
          At<uint64_t>(At8(changed_object->object), 0) = table;
        } else {
          *At8(byte) ^= 1;
        }
      };
      // The game's path for the run after an object's word changed: that object on the table's copy.
      const auto runs_game = [&] {
        return std::ranges::all_of(group.pools, [&](const Pool* pool) {
          return short_run_is(*pool, false, (changed == table_case || pool == changed_object) ? table : 0);
        });
      };
      if (changed_object == nullptr) {
        Begin(tag + "I-2 (c) init " + std::to_string(changed));
        const auto [plugin, result] = load(group, true, -1, change);
        Check(result == 0 && LinesWith(range_line) == 1 && LinesWith(line_of(group, "not used (DIFFERS)")) == 1
                  && pool_lines(group) == 2 && holds_game_bytes(group),
              "changed before the init: the range's line, the pool not used, the entry the game's bytes");
        if (plugin.game_started != nullptr) {
          plugin.game_started(&api);
          Check(pool_lines(group) == 2 && holds_game_bytes(group) && (!calls || runs_game()),
                "the start adds no line of the pool; calls run the game's path");
        }
      }
      Begin(tag + "I-2 (c) (d) start " + std::to_string(changed));
      const auto [plugin, result] = load(group, true, -1, nothing);
      Check(result == 0 && LinesWith(applied_line(group)) == 1 && *At8(group.entry) == 0xe9, "the init puts the hook in");
      if (plugin.game_started == nullptr) {
        continue;
      }
      change();
      plugin.game_started(&api);
      Check(LinesWith(range_line) == 1 && LinesWith(after_start_line) == 1 && pool_lines(group) == 4
                && plugin.block->rows_changed.load() == 0,
            "changed between the init and the start: the range's line and the start's line, no sort or probes line");
      if (calls) {
        Check(runs_game(), "from then on every call is the game's path, through the hook");
      }
    }

    // I-2 (e), (f): the row refused by a site of its own, the pool's key 0, the row's key 0.
    Begin(tag + "I-2 (e)");
    {
      // A refused site takes out its own group alone: the row is refused once every group is, here by the loader
      // refusing every write of the row (the list sort's windows, only checked with their own key 0, hold no row).
      refused_patch = [](uintptr_t) { return true; };
      const auto [plugin, result] = load(group, true, -1, nothing);
      refused_patch = nullptr;
      Check(result == 0 && (plugin.block->rows_refused & RowBit(ROW_GAME_CODE)) != 0 && pool_lines(group) == 0
                && holds_game_bytes(group),
            "the game code row refused (every group of it out): no line of the pool, the entry the game's bytes");
    }
    Begin(tag + "I-2 (f)");
    uint32_t rows_applied = 0;
    uint32_t rows_refused = 0;
    std::vector<uint8_t> code_without;
    // The game's code, with the game's bytes at the ground's two sites (a step without a key behind the pools): their jumps lead to blocks
    // whose place moves with the pools' own.
    const auto game_code_but_ground = [&] {
      std::vector<uint8_t> code(At8(GAME_LO), At8(image.writable_lo));
      for (const Site& site : {ground_tiles::PLAIN_SITE, ground_tiles::CUSTOM_SITE}) {
        std::memcpy(code.data() + (site.address - GAME_LO), site.window.data() + SITE_MARGIN, site.length);
      }
      return code;
    };
    {
      const auto [plugin, result] = load(group, true, 0, nothing);
      Check(result == 0 && LinesWith(line_of(group, "off (key)")) == 1 && pool_lines(group) == 1 && holds_game_bytes(group),
            "the pool's key 0: its one line, the entry the game's bytes");
      if (plugin.game_started != nullptr) {
        plugin.game_started(&api);
        Check(pool_lines(group) == 1 && plugin.block->rows_changed.load() == 0 && group_runs(group, false),
              "the pool's key 0: the start adds no line; calls run the game's path");
        rows_applied = plugin.block->rows_applied;
        rows_refused = plugin.block->rows_refused;
        code_without = game_code_but_ground();
      }
      const auto [off, off_result] = load(group, false, -1, nothing);
      Check(off_result == 0 && (off.block->rows_applied & RowBit(ROW_GAME_CODE)) == 0 && pool_lines(group) == 0
                && holds_game_bytes(group),
            "the row's key 0: no line of the pool, the entry the game's bytes");
    }

    // I-2 (g): the pool's own refusals. Each gives its word, and the rows and every byte of the game's code are those
    // of the run without the pool (the key 0 run above), but for the hook of a pool that shares the key, which is in.
    const auto rows_as_without = [&](const Plugin& plugin, uintptr_t changed) {
      if (plugin.game_started == nullptr) {
        return false;
      }
      plugin.game_started(&api);
      if (changed != 0) {
        *At8(changed) ^= 1;
      }
      std::vector<uint8_t> code = game_code_but_ground();
      bool sharers_in = true;
      for (const Group& other : groups) {
        if (shares_key(group, other)) {
          sharers_in = sharers_in && *At8(other.entry) == 0xe9;
          std::memcpy(code.data() + (other.entry - GAME_LO), ENTRY_BYTES.data(), ENTRY_BYTES.size());
        }
      }
      return plugin.block->rows_applied == rows_applied && plugin.block->rows_refused == rows_refused
             && plugin.block->rows_changed.load() == 0 && (rows_applied & RowBit(ROW_GAME_CODE)) != 0 && sharers_in
             && code == code_without;
    };
    Begin(tag + "I-2 (g)");
    {
      // The first byte behind the site: inside the site's window, where the site check refuses before the code check
      // (which holds the same byte in its first range) is asked.
      const uintptr_t byte = group.entry + ENTRY_BYTES.size();
      const auto [plugin, result] = load(group, true, -1, [byte] { *At8(byte) ^= 1; });
      Check(result == 0 && LinesWith(line_of(group, "not used (NEIGHBOUR)")) == 1 && pool_lines(group) == 1,
            "a changed window byte: not used (NEIGHBOUR), no code line");
      Check(rows_as_without(plugin, byte), "a changed window byte: the rows and the game's code as without the pool");
    }
    {
      const battle_step::CodeRange& range = group.ranges[5];
      const uintptr_t byte = range.address + range.length - 1;
      const auto [plugin, result] = load(group, true, -1, [byte] { *At8(byte) ^= 1; });
      Check(result == 0 && LinesWith(line_of(group, "not used (DIFFERS)")) == 1 && LinesWith(differs_line) == 1,
            "a changed range: not used (DIFFERS) with the range's line");
      Check(rows_as_without(plugin, byte), "a changed range: the rows and the game's code as without the pool");
    }
    {
      // The loader has no code memory left for the pool's hook: the one of the init's hook calls that is the pool's.
      bool found = false;
      for (uint32_t call = 0; !found && call < 8; ++call) {
        const auto [plugin, result] = load(group, true, -1, [call] { failing_hook_calls = uint64_t{1} << call; });
        found = result == 0 && LinesWith(line_of(group, "not used (NO_MEMORY)")) == 1;
        if (found) {
          Check(pool_lines(group) == 1 && holds_game_bytes(group), "the loader's page full: not used (NO_MEMORY), one line");
          Check(rows_as_without(plugin, 0), "the loader's page full: the rows and the game's code as without the pool");
        }
      }
      Check(found, "the loader's page full for the pool's hook: not used (NO_MEMORY)");
    }

    // I-2 (h): the probe on stand-ins at a list sort's two entries (the sort bodies are in no range), per list of the
    // pool key: a list whose sort's output depends on addresses stays the game's, the key's other list runs ours.
    constexpr std::array<SortMode, 4> SORT_MODES = {SORT_STABLE, SORT_TIES_BY_ADDRESS, SORT_NOTHING, SORT_COPIES};
    constexpr std::array<const char*, 4> SORT_NAMES = {"I-2 (h) stable", "I-2 (h) ties by address", "I-2 (h) sorts nothing",
                                                      "I-2 (h) copies an item"};
    for (size_t list = 0; list < group.pools.size(); ++list) {
      const Pool& pool = *group.pools[list];
      const std::string address_line = line_of(group, "the ") + pool.list_word + " sort orders by address (";
      for (size_t mode = 0; mode < SORT_MODES.size(); ++mode) {
        Begin(pool.name + std::string(SORT_NAMES[mode]));
        const auto [plugin, result] = load(group, true, -1, [&pool] {
          WriteJump(pool.sort, reinterpret_cast<void*>(&TestSort));
          WriteJump(pool.sort_finish, reinterpret_cast<void*>(&TestSortFinish));
        });
        Check(result == 0 && LinesWith(applied_line(group)) == 1, "the init puts the hook in with another sort at the two entries");
        if (plugin.game_started == nullptr) {
          continue;
        }
        sort_mode = SORT_MODES[mode];
        sort_spec = &pool;
        plugin.game_started(&api);
        const bool free_of_addresses = (SORT_MODES[mode] == SORT_STABLE);
        std::array<bool, 2> on = {true, true};
        on[list] = free_of_addresses;
        Check(LinesWith(start_line(group, on))
                      == ((free_of_addresses || group.pools.size() > 1 || group.window != 0) ? 1u : 0u)
                  && LinesWith(address_line) == (free_of_addresses ? 0u : 1u) && LinesWith(differs_line) == 0,
              free_of_addresses ? "a stable key sort: the pool's line with every list on"
                                : "a sort whose output depends on addresses, or is not the records in key order: its line, "
                                  "that list off in the pool's line");
        for (size_t other = 0; other < group.pools.size(); ++other) {
          Check(short_run_is(*group.pools[other], on[other]),
                "the list with that sort runs ours only when the sort is free of addresses; the pool key's other list "
                "runs ours");
        }
      }
    }

    // I-2 (j): init without a start, the start, a second start that finds a range changed.
    Begin(tag + "I-2 (j)");
    {
      const auto [plugin, result] = load(group, true, -1, nothing);
      Check(result == 0 && LinesWith(applied_line(group)) == 1 && *At8(group.entry) == 0xe9 && group_runs(group, false),
            "before the game's start the hook is in and every call is the game's path");
      if (plugin.game_started != nullptr) {
        plugin.game_started(&api);
        Check(LinesWith(start_line(group, all_on)) == 1 && group_runs(group, true), "the start turns ours on");
        plugin.game_started(&api);
        Check(LinesWith(start_line(group, all_on)) == 2 && pool_lines(group) == 4 && group_runs(group, true),
              "a second start of a pool that is on checks again and leaves ours on");
        const battle_step::CodeRange& range = group.ranges[5];
        *At8(range.address + range.length - 1) ^= 1;
        plugin.game_started(&api);
        Check(LinesWith(differs_line) == 1 && LinesWith(after_start_line) == 1 && group_runs(group, false),
              "a later start that finds a range changed: its two lines, the game's path from then on");
        *At8(range.address + range.length - 1) ^= 1;
        plugin.game_started(&api);
        Check(LinesWith(start_line(group, all_on)) == 2 && pool_lines(group) == 6 && group_runs(group, false),
              "no later start turns the pool on again, and it prints no line");
      }
    }

    // I-2 (k): another writer at the entry between the init and the start (here: the game's own bytes back).
    Begin(tag + "I-2 (k)");
    {
      const auto [plugin, result] = load(group, true, -1, nothing);
      Check(result == 0 && LinesWith(applied_line(group)) == 1 && *At8(group.entry) == 0xe9, "the init puts the hook in");
      if (plugin.game_started != nullptr) {
        std::array<uint8_t, ENTRY_BYTES.size()> hook_bytes;
        std::memcpy(hook_bytes.data(), At8(group.entry), hook_bytes.size());
        std::memcpy(At8(group.entry), ENTRY_BYTES.data(), ENTRY_BYTES.size());
        FlushInstructionCache(GetCurrentProcess(), At8(group.entry), ENTRY_BYTES.size());
        plugin.game_started(&api);
        char changed_line[64];
        std::snprintf(changed_line, sizeof(changed_line), "site %#zx changed after we wrote it: not used", group.entry);
        Check(LinesWith(line_of(group, changed_line)) == 1 && LinesWith(after_start_line) == 0 && pool_lines(group) == 3
                  && plugin.block->rows_changed.load() == 0,
              "the entry's bytes changed between the init and the start: the site's line, no sort line, no other line");
        std::memcpy(At8(group.entry), hook_bytes.data(), hook_bytes.size());
        FlushInstructionCache(GetCurrentProcess(), At8(group.entry), ENTRY_BYTES.size());
        Check(group_runs(group, false), "with the hook's bytes back the pool is still off: every call is the game's path");
      }
    }

    // I-2 (l): the game code row in with Faster Game CPU Code 0 and no key of the pool's: off, with its own line.
    Begin(tag + "I-2 (l)");
    {
      const auto [plugin, result] = load(group, true, -1, [&ini_path] {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FASTER_GAME_CODE, L"0", ini_path.c_str());
      });
      Check(result == 0 && (plugin.block->rows_applied & RowBit(ROW_GAME_CODE)) != 0
                && LinesWith(line_of(group, "off (Faster Game CPU Code 0)")) == 1 && pool_lines(group) == 1 && holds_game_bytes(group),
            "Faster Game CPU Code 0: the pool's one line, the entry the game's bytes");
      if (plugin.game_started != nullptr) {
        plugin.game_started(&api);
        Check(pool_lines(group) == 1 && group_runs(group, false),
              "Faster Game CPU Code 0: the start adds no line; calls run the game's path");
      }
    }
  }

  if (!only.empty()) {
    std::printf("%s: %d checks, %d failure(s) (-only=%s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures, only.c_str());
    return FailureExit(failures);
  }
  // I-2 (w): the rigid list's sort call windows as the start reads them. A known rewrite (its head, then the address
  // of one function for the whole list) in one window or in all four is probed through that function; with all four
  // rewritten the game's code check still holds (no held range reaches into a window). Any other bytes in a window
  // (each byte of the game's two calls and two moves, in the first, a middle or the last window), or a rewrite whose
  // function orders by address (also a second function behind the first), leave the rigid list the game's and the
  // decal list ours.
  if (!left_out(groups[1])) {
    const Group& group = groups[1];
    const auto rewrite = [](uintptr_t window, void* function) {
      std::memcpy(At8(window), REWRITE_HEAD.data(), REWRITE_HEAD.size());
      std::memcpy(At8(window + REWRITE_HEAD.size()), &function, sizeof(function));
    };
    struct WindowCase {
      const char* name;
      size_t rewritten;  // the windows rewritten, from the first
      SortMode mode;
      bool second_function;  // windows 2 and 3 rewritten to a function that orders by address
      size_t changed_window;
      size_t changed_at;  // that window's byte xored with `changed_bits` (0: no byte changed)
      uint8_t changed_bits;
      const char* rigid_word;  // nullptr: the rigid list is off
    };
    // The game's window: e8 <rel32 sort>, REX.W 89 <mov rdi, r>, REX.W 89 <mov rsi, r>, e8 <rel32 finish>.
    constexpr std::array<WindowCase, 19> WINDOW_CASES = {{
        {.name = "rigid I-2 (w) one window rewritten", .rewritten = 1, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 0, .changed_bits = 0, .rigid_word = "game + R5"},
        {.name = "rigid I-2 (w) four windows rewritten", .rewritten = 4, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 0, .changed_bits = 0, .rigid_word = "R5"},
        {.name = "rigid I-2 (w) rewrite orders by address", .rewritten = 4, .mode = SORT_TIES_BY_ADDRESS, .second_function = false,
         .changed_window = 0, .changed_at = 0, .changed_bits = 0, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) a second rewrite function orders by address", .rewritten = 4, .mode = SORT_STABLE,
         .second_function = true, .changed_window = 0, .changed_at = 0, .changed_bits = 0, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) rewrite without a function", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 0, .changed_bits = 0, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) a jump for the sort call", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 1, .changed_at = 0, .changed_bits = 0x01, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) a jump for the finish call", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 2, .changed_at = 11, .changed_bits = 0x01, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) a call to another function", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 2, .changed_bits = 0x01, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) first move without REX.W", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 5, .changed_bits = 0x08, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) unknown bytes", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 6, .changed_bits = 0x10, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) first move to rsi", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 7, .changed_bits = 0x01, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) first move from memory", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 7, .changed_bits = 0x80, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) second move without REX.W", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 8, .changed_bits = 0x08, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) second move a load", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 9, .changed_bits = 0x02, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) second move to rdi", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 10, .changed_bits = 0x01, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) second move from memory", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 0, .changed_at = 10, .changed_bits = 0x80, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) a finish call to another function", .rewritten = 0, .mode = SORT_STABLE,
         .second_function = false, .changed_window = 0, .changed_at = 13, .changed_bits = 0x01, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) the last window's bytes", .rewritten = 0, .mode = SORT_STABLE, .second_function = false,
         .changed_window = 3, .changed_at = 6, .changed_bits = 0x10, .rigid_word = nullptr},
        {.name = "rigid I-2 (w) the last window's finish call", .rewritten = 0, .mode = SORT_STABLE,
         .second_function = false, .changed_window = 3, .changed_at = 13, .changed_bits = 0x01, .rigid_word = nullptr},
    }};
    for (const WindowCase& window_case : WINDOW_CASES) {
      Begin(window_case.name);
      const auto [plugin, result] = load(group, true, -1, nothing);
      Check(result == 0 && LinesWith(applied_line(group)) == 1, "the init puts the hook in");
      if (plugin.game_started == nullptr) {
        continue;
      }
      for (size_t window = 0; window < window_case.rewritten; ++window) {
        rewrite(RIGID_WINDOWS[window], ((window_case.second_function && window >= 2) ? reinterpret_cast<void*>(&TestWholeSortByAddress)
                                                                                      : reinterpret_cast<void*>(&TestWholeSort)));
      }
      if (window_case.changed_bits != 0) {
        *At8(RIGID_WINDOWS[window_case.changed_window] + window_case.changed_at) ^= window_case.changed_bits;
      } else if (window_case.rewritten == 0) {
        rewrite(RIGID_WINDOWS[0], nullptr);
      }
      sort_mode = window_case.mode;
      sort_spec = &POOLS[1];
      plugin.game_started(&api);
      const std::array<bool, 2> on = {window_case.rigid_word != nullptr, true};
      const bool orders_by_address = window_case.mode != SORT_STABLE || window_case.second_function;
      char unknown_line[96];
      std::snprintf(unknown_line, sizeof(unknown_line), "the rigid list's sort call at %#zx is not a known one",
                    RIGID_WINDOWS[window_case.changed_window]);
      Check(LinesWith(start_line(group, on, (window_case.rigid_word != nullptr) ? window_case.rigid_word : "")) == 1
                && LinesWith(line_of(group, "game code differs (")) == 0 && LinesWith(line_of(group, "not used after game start")) == 0
                && LinesWith(line_of(group, unknown_line)) == ((window_case.rewritten == 0) ? 1u : 0u)
                && LinesWith(line_of(group, "the rigid list sort orders by address (")) == (orders_by_address ? 1u : 0u),
            "the probes line says what the rigid list's windows call; a window that is no known form, or a rewrite "
            "that orders by address, has its own line");
      Check(short_run_is(POOLS[1], on[0]) && short_run_is(POOLS[2], true),
            "the rigid list runs ours only behind sorts that passed; the decal list runs ours");
    }
    // Without the ObjectListSort key (the sort on by default) the init writes the four windows itself, each with the
    // address of its list sort entry (list_sort.hpp): the start probes the rigid list through our sort.
    Begin("rigid I-2 (w) our list sort's windows (no ObjectListSort key)");
    const auto [plugin, result] = load(group, true, -1, [&ini_path] {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_OBJECT_LIST_SORT, nullptr, ini_path.c_str());
    });
    Check(result == 0 && LinesWith(applied_line(group)) == 1
              && LinesWith("renodx_attila64: scenery sort: 7 of 7 windows") == 1
              && std::ranges::all_of(RIGID_WINDOWS, [](uintptr_t window) {
                   return std::memcmp(At8(window), REWRITE_HEAD.data(), REWRITE_HEAD.size()) == 0;
                 }),
          "the init puts the hook in and writes every list sort window");
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      const std::array<bool, 2> on = {true, true};
      Check(LinesWith(start_line(group, on, "R5")) == 1 && LinesWith(line_of(group, "probes: ")) == 1
                && LinesWith(line_of(group, "the rigid list's sort call at ")) == 0
                && LinesWith(line_of(group, "the rigid list sort orders by address (")) == 0
                && LinesWith(line_of(group, "game code differs (")) == 0
                && LinesWith(line_of(group, "not used after game start")) == 0,
            "the probes line says R5: the four windows call our sort, which keeps the order free of addresses");
      Check(short_run_is(POOLS[1], true) && short_run_is(POOLS[2], true), "both lists run ours");
    }
  }

  // I-2 (w), the detail pools: the list's one sort call window as the start reads it, and the compare of a later
  // start. With the game's two calls the two-part sort is probed, whatever stands at the two entries; a known rewrite
  // (the decal-dirt list's alone) is probed through its function and through the two-part sort it falls back to; any
  // other bytes leave the list the game's. A later start that finds the window or the first bytes of a function the
  // first start's probe called changed turns the list off.
  for (const Group& group : groups) {
    if (group.window == 0 || left_out(group)) {
      continue;
    }
    const Pool& pool = *group.pools[0];
    // WINDOW_OUR_SORT: no ObjectListSort key (the sort on by default), so the init writes the window with the address
    // of its list sort entry (list_sort.hpp), a known rewrite.
    enum Window : uint8_t {
      WINDOW_GAME,
      WINDOW_REWRITTEN,
      WINDOW_REWRITTEN_BY_ADDRESS,
      WINDOW_GARBAGE,
      WINDOW_OTHER_CALL,
      WINDOW_OUR_SORT
    };
    enum Later : uint8_t { LATER_NONE, LATER_ENTRY_BYTE, LATER_WINDOW };
    struct WindowCase {
      const char* name;
      Window window;
      bool entries_stand_in;  // the test's sort stands at the list sort's two entries, in `mode`
      SortMode mode;
      bool second_start;  // a second and a third start follow
      Later later;  // what changes between the first start and the second
      const char* word;  // the first start's word; nullptr: the list is off
      bool decal_dirt_only;
    };
    constexpr std::array<WindowCase, 10> WINDOW_CASES = {{
        {.name = "I-2 (w) T-PS-P another stable sort at the entries", .window = WINDOW_GAME, .entries_stand_in = true,
         .mode = SORT_TWO_METHODS, .second_start = false, .later = LATER_NONE, .word = "game", .decal_dirt_only = true},
        {.name = "I-2 (w) T-PS-R window rewritten", .window = WINDOW_REWRITTEN, .entries_stand_in = false, .mode = SORT_STABLE,
         .second_start = false, .later = LATER_NONE, .word = "game + R5", .decal_dirt_only = false},
        {.name = "I-2 (w) T-PS-R our list sort's window", .window = WINDOW_OUR_SORT, .entries_stand_in = false,
         .mode = SORT_STABLE, .second_start = true, .later = LATER_NONE, .word = "game + R5", .decal_dirt_only = true},
        {.name = "I-2 (w) T-PS-R the rewrite's fallback orders by address", .window = WINDOW_REWRITTEN, .entries_stand_in = true,
         .mode = SORT_TIES_BY_ADDRESS, .second_start = false, .later = LATER_NONE, .word = nullptr, .decal_dirt_only = true},
        {.name = "I-2 (w) T-PA the rewrite orders by address", .window = WINDOW_REWRITTEN_BY_ADDRESS, .entries_stand_in = false,
         .mode = SORT_STABLE, .second_start = false, .later = LATER_NONE, .word = nullptr, .decal_dirt_only = true},
        {.name = "I-2 (w) T-PS-X unknown bytes", .window = WINDOW_GARBAGE, .entries_stand_in = false, .mode = SORT_STABLE,
         .second_start = false, .later = LATER_NONE, .word = nullptr, .decal_dirt_only = false},
        {.name = "I-2 (w) XM-W3 a call to another function", .window = WINDOW_OTHER_CALL, .entries_stand_in = false,
         .mode = SORT_STABLE, .second_start = false, .later = LATER_NONE, .word = nullptr, .decal_dirt_only = false},
        {.name = "I-2 (w) T-PC an entry's bytes changed between two starts", .window = WINDOW_GAME, .entries_stand_in = true,
         .mode = SORT_STABLE, .second_start = true, .later = LATER_ENTRY_BYTE, .word = "game", .decal_dirt_only = false},
        {.name = "I-2 (w) T-PC the window rewritten between two starts", .window = WINDOW_GAME, .entries_stand_in = false,
         .mode = SORT_STABLE, .second_start = true, .later = LATER_WINDOW, .word = "game", .decal_dirt_only = true},
        {.name = "I-2 (w) T-PC nothing changed between two starts", .window = WINDOW_GAME, .entries_stand_in = false,
         .mode = SORT_STABLE, .second_start = true, .later = LATER_NONE, .word = "game", .decal_dirt_only = false},
    }};
    const auto rewrite = [&group](void* function) {
      std::memcpy(At8(group.window), REWRITE_HEAD.data(), REWRITE_HEAD.size());
      std::memcpy(At8(group.window + REWRITE_HEAD.size()), &function, sizeof(function));
    };
    char unknown_text[96];
    std::snprintf(unknown_text, sizeof(unknown_text), "the list's sort call at %#zx is not a known one: not used", group.window);
    const std::string unknown_line = line_of(group, unknown_text);
    const std::string address_line = line_of(group, "the list sort orders by address (");
    const std::string changed_line = line_of(group, "sort changed since the first start: not used");
    for (const WindowCase& window_case : WINDOW_CASES) {
      if (window_case.decal_dirt_only && !group.rewrite_known) {
        continue;
      }
      Begin(pool.name + std::string(window_case.name));
      const auto [plugin, result] = load(group, true, -1, [&window_case, &ini_path] {
        if (window_case.window == WINDOW_OUR_SORT) {
          WritePrivateProfileStringW(INI_VALUES_SECTION, INI_OBJECT_LIST_SORT, nullptr, ini_path.c_str());
        }
      });
      Check(result == 0 && LinesWith(applied_line(group)) == 1
                && (window_case.window != WINDOW_OUR_SORT
                    || std::memcmp(At8(group.window), REWRITE_HEAD.data(), REWRITE_HEAD.size()) == 0),
            "the init puts the hook in (and, without the ObjectListSort key, writes the list's sort call window)");
      if (plugin.game_started == nullptr) {
        continue;
      }
      switch (window_case.window) {
        case WINDOW_REWRITTEN:            rewrite(reinterpret_cast<void*>(&TestStableEntry)); break;
        case WINDOW_REWRITTEN_BY_ADDRESS: rewrite(reinterpret_cast<void*>(&TestAddressEntry)); break;
        case WINDOW_GARBAGE:              *At8(group.window + 6) ^= 0x10; break;  // the first move's opcode: no register move
        case WINDOW_OTHER_CALL:           At<int32_t>(At8(group.window), 1) += 0x40; break;  // a target behind the sort's entry
        case WINDOW_OUR_SORT:
        case WINDOW_GAME:                 break;
      }
      if (window_case.entries_stand_in) {
        WriteJump(pool.sort, reinterpret_cast<void*>(&TestSort));
        WriteJump(pool.sort_finish, reinterpret_cast<void*>(&TestSortFinish));
      }
      sort_mode = window_case.mode;
      sort_spec = &pool;
      plugin.game_started(&api);
      // A window form the pool knows; the billboard pool knows no rewrite.
      const bool known = window_case.window == WINDOW_GAME || (window_case.window != WINDOW_GARBAGE
                                                             && window_case.window != WINDOW_OTHER_CALL && group.rewrite_known);
      const bool on = window_case.word != nullptr && known;
      const bool by_address = known && (window_case.window == WINDOW_REWRITTEN_BY_ADDRESS
                                        || (window_case.entries_stand_in && window_case.mode == SORT_TIES_BY_ADDRESS));
      const std::string probes_line = line_of(group, "probes: ") + (on ? window_case.word : "off");
      Check(LinesWith(probes_line) == 1 && LinesWith(line_of(group, "probes: ")) == 1
                && LinesWith(line_of(group, "probes: game + R5"))
                       == ((on && (window_case.window == WINDOW_REWRITTEN || window_case.window == WINDOW_OUR_SORT))
                               ? 1u
                               : 0u)
                && LinesWith(unknown_line) == (known ? 0u : 1u) && LinesWith(address_line) == (by_address ? 1u : 0u)
                && LinesWith(changed_line) == 0 && LinesWith(line_of(group, "game code differs (")) == 0
                && LinesWith(line_of(group, "not used after game start")) == 0,
            "the probes line says what the window calls; a window that is no known form, and a sort that orders by "
            "address (the rewrite's function or the two-part sort behind it), has its own line");
      Check(short_run_is(pool, on), "the list runs ours only behind a window and sorts that passed");
      if (!on || !window_case.second_start) {
        continue;
      }
      switch (window_case.later) {
        case LATER_ENTRY_BYTE: *At8(pool.sort + 14) ^= 1; break;  // the last byte the first start kept (behind the test's jump: never run)
        case LATER_WINDOW:     rewrite(reinterpret_cast<void*>(&TestStableEntry)); break;
        case LATER_NONE:       break;
      }
      plugin.game_started(&api);
      const bool still_on = window_case.later == LATER_NONE;
      Check(LinesWith(changed_line) == (still_on ? 0u : 1u) && LinesWith(line_of(group, "probes: game")) == (still_on ? 2u : 1u)
                && LinesWith(line_of(group, "probes: off")) == (still_on ? 0u : 1u) && LinesWith(address_line) == 0,
            "a second start: the same bytes leave the list on; a changed window or entry gives its line and the list "
            "off, without a probe");
      if (window_case.later == LATER_ENTRY_BYTE) {
        *At8(pool.sort + 14) ^= 1;
      }
      Check(short_run_is(pool, still_on), "after the second start the list runs ours only when nothing changed");
      plugin.game_started(&api);
      Check(still_on || (LinesWith(line_of(group, "probes: ")) == 2 && LinesWith(changed_line) == 1 && short_run_is(pool, false)),
            "a list that a start turned off stays off: a third start with the bytes back prints no line of it");
    }
  }

  // I-2 (w) PerfFix's rewrite of the decal-dirt window (detail_pool.hpp PERFFIX_SORT_TAIL), in the window before the
  // init as on a real start, with a stand-in for his module (a copy of the plugin's DLL, mapped without its imports)
  // and 16-byte stubs of ours, outside every module and in reach of the window's call, in place of his. Taken only as a
  // whole and only while the module is loaded; everything else about it that could differ leaves the list the game's.
  if (!left_out(groups[3])) {
    constexpr std::span<const uint8_t> TAIL = detail_pool::decal_dirt::PERFFIX_SORT_TAIL;
    Begin("decal-dirt I-2 (w) PerfFix's window: the form against the fingerprints of our own logs");
    // The three windows he rewrites, as list_sort.hpp OtherSortAt's lines gave them on ATN's setup (12-20 and 12-21): the
    // fingerprint of the 48 bytes at each and where its call goes.
    struct LoggedWindow {
      SiteLabel label;
      uint32_t target;
      uint64_t fingerprint;
    };
    constexpr std::array<LoggedWindow, 3> LOGGED = {{
        {.label = LABEL_SORT_CALL_35142DD, .target = 0x7ff00020, .fingerprint = 0x9c0f34c84c733b5e},
        {.label = LABEL_SORT_CALL_350E86D, .target = 0x7ff00030, .fingerprint = 0x8fa8f73e47f388a7},
        {.label = LABEL_SORT_CALL_351A97D, .target = 0x7ff00040, .fingerprint = 0xc9020cb5d3e8860d},
    }};
    // A window of his: the call (or another opcode) to `target`, then the tail.
    const auto his_window = [&TAIL](uintptr_t window, uintptr_t target, uint8_t opcode) {
      std::array<uint8_t, rigid_pool::SORT_WINDOW_BYTES> bytes = {opcode};
      const auto displacement = static_cast<int32_t>(target - (window + trampoline::JUMP_BYTES));
      std::memcpy(bytes.data() + 1, &displacement, sizeof(displacement));
      std::ranges::copy(TAIL, bytes.begin() + trampoline::JUMP_BYTES);
      return bytes;
    };
    Check(std::ranges::all_of(LOGGED, [&his_window](const LoggedWindow& logged) {
            auto bytes = SITES[logged.label].window;
            std::ranges::copy(his_window(SITES[logged.label].address, logged.target, 0xe8), bytes.begin() + SITE_MARGIN);
            return battle_step::Fnv1a<uint64_t>(bytes.data(), (2 * SITE_MARGIN) + rigid_pool::SORT_WINDOW_BYTES)
                   == logged.fingerprint;
          }),
          "the call, the game's two moves and the nop give the logged fingerprint of each of his three windows");

    enum Target : uint8_t {
      TARGET_STUB,
      TARGET_STUB_BY_ADDRESS,
      TARGET_PAGE_END,
      TARGET_GAME,
      TARGET_NO_CODE,
      TARGET_GUARD_PAGE,
      TARGET_OTHER_IMAGE,
      TARGET_FREE
    };
    enum Change : uint8_t { CHANGE_NONE, CHANGE_STUB, CHANGE_GAME_WINDOW };
    struct PerfFixCase {
      const char* name;
      bool module_loaded = true;
      bool version_771 = true;  // the module's text is the version's whose sort was read
      uint8_t opcode = 0xe8;
      size_t changed_tail_byte = SIZE_MAX;
      Target target = TARGET_STUB;
      bool fallback_by_address = false;  // the sort at the list's two entries orders equal keys by address
      bool on = false;
      bool by_address = false;
      Change change = CHANGE_NONE;  // between the first start and the second
      size_t group = 3;             // whose list's window: the decal-dirt pool's; the billboard pool takes no rewrite
    };
    constexpr std::array<PerfFixCase, 18> PERFFIX_CASES = {{
        {.name = "his sort", .on = true},
        {.name = "his stub changed between two starts", .on = true, .change = CHANGE_STUB},
        {.name = "the game's window back between two starts", .on = true, .change = CHANGE_GAME_WINDOW},
        {.name = "his sort orders by address", .target = TARGET_STUB_BY_ADDRESS, .by_address = true},
        {.name = "the game's sort behind his orders by address", .fallback_by_address = true, .by_address = true},
        {.name = "no module of his", .module_loaded = false},
        {.name = "another version of his", .version_771 = false},
        {.name = "a jump, no call", .opcode = 0xe9},
        {.name = "another first move", .changed_tail_byte = 2},
        {.name = "another second move", .changed_tail_byte = 5},
        {.name = "no nop at the end", .changed_tail_byte = 10},
        {.name = "a call into the game", .target = TARGET_GAME},
        {.name = "a call to memory that is no code", .target = TARGET_NO_CODE},
        {.name = "a call to the last bytes of a code page", .target = TARGET_PAGE_END},
        {.name = "a call to a guard page", .target = TARGET_GUARD_PAGE},
        {.name = "a call into another image", .target = TARGET_OTHER_IMAGE},
        {.name = "a call to no memory", .target = TARGET_FREE},
        {.name = "the billboard list's window", .group = 4},
    }};
    // Four pages in reach of the window's call: the stubs, memory that is no code, a guard page, no memory. And the
    // test's DLL file mapped as an image there, which is no loaded module.
    uint8_t* pages = nullptr;
    for (uintptr_t base = 0x70000000; pages == nullptr && base < 0x7ff00000; base += 0x100000) {
      pages = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(base), 4 * PAGE_BYTES, MEM_RESERVE, PAGE_NOACCESS));
    }
    Check(pages != nullptr && VirtualAlloc(pages, PAGE_BYTES, MEM_COMMIT, PAGE_EXECUTE_READWRITE) != nullptr
              && VirtualAlloc(pages + PAGE_BYTES, PAGE_BYTES, MEM_COMMIT, PAGE_READWRITE) != nullptr
              && VirtualAlloc(pages + (2 * PAGE_BYTES), PAGE_BYTES, MEM_COMMIT, PAGE_EXECUTE_READ | PAGE_GUARD) != nullptr,
          "pages in reach of the window");
    HANDLE file = CreateFileW(argv[1], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    HANDLE section = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE, 0, 0, nullptr);
    uint8_t* image = nullptr;
    for (uintptr_t base = 0x70000000; image == nullptr && base < 0x7ff00000; base += 0x100000) {
      image = static_cast<uint8_t*>(MapViewOfFileEx(section, FILE_MAP_READ, 0, 0, 0, reinterpret_cast<void*>(base)));
    }
    MEMORY_BASIC_INFORMATION image_code = {};
    // The image's first page is its headers, the next region its code.
    Check(image != nullptr && VirtualQuery(image + PAGE_BYTES, &image_code, sizeof(image_code)) != 0
              && image_code.Type == MEM_IMAGE && image_code.Protect == PAGE_EXECUTE_READ,
          "an image in reach of the window that is not his module");
    const std::wstring stand_in_dir = cases_dir + L"\\perffix_stand_in";
    CreateDirectoryW(stand_in_dir.c_str(), nullptr);
    const std::wstring stand_in_path = stand_in_dir + L"\\perffix64.dll";
    Check(CopyFileW(argv[1], stand_in_path.c_str(), FALSE) != FALSE, "a stand-in for PerfFix's module");

    for (const PerfFixCase& perffix_case : PERFFIX_CASES) {
      if (pages == nullptr || image == nullptr) break;
      const Group& group = groups[perffix_case.group];
      const Pool& pool = *group.pools[0];
      const std::string probes = line_of(group, "probes: ");
      const std::string changed_line = line_of(group, "sort changed since the first start: not used");
      const std::string unknown_line = line_of(group, "the list's sort call at ");
      Begin(std::string("decal-dirt I-2 (w) PerfFix's window: ") + perffix_case.name);
      const HMODULE stand_in =
          (perffix_case.module_loaded ? LoadLibraryExW(stand_in_path.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES) : nullptr);
      Check(GetModuleHandleW(L"perffix64.dll") == stand_in && (stand_in != nullptr) == perffix_case.module_loaded,
            "the module is loaded where the case says so");
      // mov rax, <function>; jmp rax: one stub per 16 bytes.
      const auto write_stub = [pages](size_t offset, decltype(&TestStableEntry) function) {
        std::array<uint8_t, 12> stub = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
        std::memcpy(stub.data() + 2, &function, sizeof(function));
        std::ranges::copy(stub, pages + offset);
      };
      write_stub(0x20, &TestStableEntry);
      write_stub(0x30, &TestAddressEntry);
      uintptr_t target = 0;
      switch (perffix_case.target) {
        case TARGET_STUB:            target = reinterpret_cast<uintptr_t>(pages) + 0x20; break;
        case TARGET_STUB_BY_ADDRESS: target = reinterpret_cast<uintptr_t>(pages) + 0x30; break;
        case TARGET_PAGE_END:        target = reinterpret_cast<uintptr_t>(pages) + PAGE_BYTES - 8; break;
        case TARGET_GAME:            target = pool.sort; break;
        case TARGET_NO_CODE:         target = reinterpret_cast<uintptr_t>(pages) + PAGE_BYTES; break;
        case TARGET_OTHER_IMAGE:     target = reinterpret_cast<uintptr_t>(image) + PAGE_BYTES; break;
        case TARGET_GUARD_PAGE:      target = reinterpret_cast<uintptr_t>(pages) + (2 * PAGE_BYTES); break;
        case TARGET_FREE:            target = reinterpret_cast<uintptr_t>(pages) + (3 * PAGE_BYTES); break;
      }
      auto window = his_window(group.window, target, perffix_case.opcode);
      if (perffix_case.changed_tail_byte < TAIL.size()) {
        window[trampoline::JUMP_BYTES + perffix_case.changed_tail_byte] ^= 1;
      }
      std::array<uint8_t, rigid_pool::SORT_WINDOW_BYTES> game_window = {};
      const auto [plugin, result] = load(group, true, -1, [&] {
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_OBJECT_LIST_SORT, nullptr, ini_path.c_str());
        std::memcpy(game_window.data(), At8(group.window), game_window.size());
        std::memcpy(At8(group.window), window.data(), window.size());
      });
      const bool stands_aside = perffix_case.module_loaded && perffix_case.group == 3 && perffix_case.target != TARGET_GAME
                                && perffix_case.target != TARGET_NO_CODE && perffix_case.target != TARGET_GUARD_PAGE
                                && perffix_case.target != TARGET_OTHER_IMAGE && perffix_case.target != TARGET_FREE;
      Check(result == 0 && LinesWith(applied_line(group)) == 1
                && std::memcmp(At8(group.window), window.data(), window.size()) == 0
                && LinesWith("SORT_CALL_35142DD 0x35142dd: checked (another party's sort kept)") == (stands_aside ? 1u : 0u),
            "the init puts the pool's hook in and leaves his window as it is");
      if (plugin.game_started != nullptr) {
        // The stand-in's text counts as 7.7.1's from here: this copy of the DLL compares with the stand-in's hash.
        if (uint64_t stand_in_hash = 0; perffix_case.version_771) {
          const auto state = perffix_module::PerfFixModuleState(&stand_in_hash);
          const std::vector<uint8_t*> hashes = FindInCopy(plugin, &PERFFIX_771_TEXT_HASH, sizeof(PERFFIX_771_TEXT_HASH));
          Check(!hashes.empty() && state != perffix_module::PERFFIX_771, "the copy holds the version's text hash");
          for (uint8_t* hash : hashes) {
            WriteCopy(hash, &stand_in_hash, sizeof(stand_in_hash));
          }
        }
        if (perffix_case.fallback_by_address) {
          WriteJump(pool.sort, reinterpret_cast<void*>(&TestSort));
          WriteJump(pool.sort_finish, reinterpret_cast<void*>(&TestSortFinish));
          sort_mode = SORT_TIES_BY_ADDRESS;
        }
        sort_spec = &pool;
        plugin.game_started(&api);
        const bool known = perffix_case.on || perffix_case.by_address;
        Check(LinesWith(probes) == 1 && LinesWith(probes + (perffix_case.on ? "game + PerfFix" : "off")) == 1
                  && LinesWith(unknown_line) == (known ? 0u : 1u)
                  && LinesWith(line_of(group, "asking PerfFix's sort at ")) == ((known && !perffix_case.fallback_by_address) ? 1u : 0u)
                  && LinesWith(line_of(group, "the list sort orders by address (")) == (perffix_case.by_address ? 1u : 0u)
                  && LinesWith(changed_line) == 0,
              "his window is taken as a whole or not at all, and only with sorts that pass the probe");
        Check(short_run_is(pool, perffix_case.on), "the list runs ours only behind his window and sorts that passed");
        if (perffix_case.on) {
          switch (perffix_case.change) {
            case CHANGE_STUB:        pages[0x20 + 14] ^= 1; break;  // behind the stub's jump: never run
            case CHANGE_GAME_WINDOW: std::memcpy(At8(group.window), game_window.data(), game_window.size()); break;
            case CHANGE_NONE:        break;
          }
          plugin.game_started(&api);
          const bool still_on = perffix_case.change == CHANGE_NONE;
          Check(LinesWith(changed_line) == (still_on ? 0u : 1u)
                    && LinesWith(probes + "game + PerfFix") == (still_on ? 2u : 1u) && short_run_is(pool, still_on),
                "a second start: the same bytes leave the list on, a change turns it off");
          if (perffix_case.change == CHANGE_STUB) {
            pages[0x20 + 14] ^= 1;
          }
        }
      }
      if (stand_in != nullptr) {
        FreeLibrary(stand_in);
      }
    }
    UnmapViewOfFile(image);
    CloseHandle(section);
    CloseHandle(file);
    VirtualFree(pages, 0, MEM_RELEASE);
  }

  // I-2 (o): the order in which the init asks the loader for code near the game. One hook call fails per run, each
  // in turn: the pools' steps lose their hook in the order soldier, scenery, vegetation, decal dirt, billboard, and
  // the fatigue memo, the last taker of the loader's page, after all of them.
  if (only_pool == nullptr) {
    Begin("I-2 (o) order");
    std::vector<size_t> refused;
    for (uint32_t call = 0; call < 16; ++call) {
      const auto [plugin, result] = load(groups[0], true, -1, [call, &ini_path] {
        failing_hook_calls = uint64_t{1} << call;
        WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FATIGUE_MEMO, L"1", ini_path.c_str());
      }, true);
      size_t who = groups.size() + 1;
      for (size_t index = 0; index < groups.size(); ++index) {
        if (LinesWith(line_of(groups[index], "not used (NO_MEMORY)")) == 1) {
          who = index;
        }
      }
      if (LinesWith("renodx_attila64: fatigue memo: off (no hook memory at ") == 1) {
        who = groups.size();
      }
      // A hook call of the row's own sites, or one past the init's last: no line of a pool or of the memo.
      if (result == 0 && who <= groups.size()) {
        refused.push_back(who);
      }
    }
    Check(refused == std::vector<size_t>{0, 1, 2, 3, 4, 5, 5},
          "the hook calls of the init, refused one at a time: each pool's in the steps' order, then the fatigue memo's two");
    const auto [plugin, result] = load(groups[0], true, -1, [&ini_path] {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FATIGUE_MEMO, L"1", ini_path.c_str());
    }, true);
    Check(result == 0 && LinesWith("renodx_attila64: fatigue memo: on (") == 1
              && std::ranges::all_of(groups, [&applied_line](const Group& group) { return LinesWith(applied_line(group)) == 1; }),
          "with nothing refused every pool's hook and the fatigue memo are in");
  }

  // I-2 (m): every pool key on in one module: every hook in, every pool on after the start, and every code range the
  // code lines printed apart from every other.
  if (only_pool == nullptr) {
    Begin("I-2 (m) every pool");
    const auto [plugin, result] = load(groups[0], true, -1, nothing, true);
    Check(result == 0 && std::ranges::all_of(groups, [&applied_line](const Group& group) {
            return LinesWith(applied_line(group)) == 1 && *At8(group.entry) == 0xe9;
          }),
          "every key on: every hook in");
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Check(plugin.block->rows_changed.load() == 0 && std::ranges::all_of(groups, [&](const Group& group) {
              return LinesWith(start_line(group, all_on)) == 1 && group_runs(group, true);
            }),
            "every key on: the start turns every pool on");
    }
    std::ranges::sort(printed_ranges);
    Check(printed_ranges.size()
                  == std::accumulate(groups.begin(), groups.end(), size_t{0},
                                     [](size_t sum, const Group& group) { return sum + group.functions; })
              && std::ranges::adjacent_find(printed_ranges, [](const auto& low, const auto& high) { return low.second > high.first; })
                     == printed_ranges.end(),
          "the pools' printed code ranges (two of the soldier pool, three of the scenery pool, two each of the "
          "vegetation pool and the two detail pools) are pairwise disjoint");
  }

  std::printf("%s: %d checks, %d failure(s)%s\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures,
              (only_pool != nullptr) ? " (-pool=)" : "");
  return FailureExit(failures);
}
