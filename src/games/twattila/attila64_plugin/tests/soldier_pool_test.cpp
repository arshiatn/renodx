/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldier pool (soldier_pool.hpp; its step and its game-start checks in main.cpp) against the game's allocator of
// soldier draw instances: the same scripts of allocations, resets, frees and rebuilds through a referee and through
// ours, on one arena at fixed addresses, so pointers, block words and chain shapes can be compared.
// - Part 1, without the game file: this file's own copy of the header behind a fake loader hook at the game's entry,
//   and as the referee this file's transcription of the game's per-thread path (each line cites its address). The
//   pass-through cases end in a counting fake behind the entry's three pushes.
// - Part 2, with the game file: the code hashes, the list sort at two address layouts (with the grass sort as the
//   control that must differ), then the game's own entry, reset, free and slot resize as the referee, and the built
//   DLL on the mapped file: its init and game-start cases, and the same scripts entered at the game's address.
// A failure is one line `FAIL: <case>: <what>`; a fault or a hang names the case it happened in.
// soldier_pool_test.exe <renodx_attila64.dll> [<game ELF>] [-bench [-threads=<n>]] [-only=<script>]; exit code =
// failures, 77 with none when the game-file part did not run, 124 when a case hung. With -bench: the timing arms
// only (0 = every bar passed, 1 = a bar failed, or a check before the arms did, or -threads= is none of 16, 8, 1;
// 3 = the run is void, 77 = recorded without the game file, not judged; without the game file a failed check gives
// the failure count and no arm).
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
#include <iterator>
#include <numeric>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../hooks.hpp"
#include "../patcher.hpp"
#include "../soldier_pool.hpp"
#include "fake_loader.hpp"

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::test;
using battle_step::At;
using soldier_pool::PoolFn;

// The game's addresses and layout once more, as this file's own literals: the header's constants are under test.
constexpr uintptr_t GAME_POOL = 0x52700d0;
constexpr uintptr_t GAME_ENTRY = 0x353dd70;
constexpr uintptr_t GAME_THREAD_PATH = 0x353e800;
constexpr uintptr_t GAME_TABLE = 0x3c7fc10;
constexpr uintptr_t GAME_HEAP = 0x525f10;
constexpr uintptr_t GAME_HEAP_FREE = 0x525fd0;
constexpr uintptr_t GAME_RESET = 0x3418500;
constexpr uintptr_t GAME_FREE = 0x34f40d0;
constexpr uintptr_t GAME_RESIZE = 0x353e690;
constexpr uintptr_t GAME_SORT = 0x353e120;
constexpr uintptr_t GAME_SORT_FINISH = 0x353e470;
constexpr uintptr_t GRASS_SORT = 0x3524fb0;
constexpr uintptr_t GRASS_SORT_FINISH = 0x35250c0;
// The import slots the pool's code calls through: the lock, the unlock, and the list sort's copy.
constexpr uintptr_t LOCK_SLOT = 0x4bf0a20;
constexpr uintptr_t UNLOCK_SLOT = 0x4bf0a18;
constexpr uintptr_t COPY_SLOT = 0x4bf0650;
constexpr uint32_t DATA = 0xf78;
constexpr size_t NEXT = 0xf78;
constexpr size_t USED = 0xf80;
constexpr uint64_t BLOCK_BYTES = 0xf88;
constexpr size_t HEAD = 0x8;
constexpr size_t CURRENT = 0x10;
constexpr size_t COUNT = 0x18;
constexpr size_t MODE = 0x30;
constexpr size_t INDEX_OBJECT = 0x38;
constexpr size_t SLOT_CAPACITY = 0x40;
constexpr size_t SLOT_COUNT = 0x44;
constexpr size_t SLOTS = 0x48;
constexpr size_t LOCK_DEPTH = 0x50;
// A soldier instance as the two add sites ask for it (`mov esi, 0x108`, `mov edx, 2`): need 0x10c, 14 to a block.
constexpr uint32_t INSTANCE_BYTES = 0x108;
constexpr uint8_t INSTANCE_ALIGN = 2;
// The bounds and the run rule follow the header's batch size.
constexpr uint32_t TAKE = soldier_pool::BLOCKS_PER_TAKE;

const char* case_name = "start";
std::atomic<uint64_t> case_started = 0;

void Begin(const char* name) {
  case_name = name;
  case_started.store(GetTickCount64());
  std::printf("  %s\n", name);
}

void CheckAs(const char* label, bool ok, const char* what) {
  ++checks;
  if (ok) {
    return;
  }
  ++failures;
  std::printf("FAIL: %s: %s\n", label, what);
}

void Check(bool ok, const char* what) {
  CheckAs(case_name, ok, what);
}

LONG CALLBACK FaultHandler(EXCEPTION_POINTERS* exception) {
  const DWORD code = exception->ExceptionRecord->ExceptionCode;
  if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_PRIV_INSTRUCTION
      && code != EXCEPTION_BREAKPOINT && code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_STACK_OVERFLOW) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  std::printf("FAIL: %s: fault %#lx at %p (%d failure(s) before it)\n", case_name, code,
              exception->ExceptionRecord->ExceptionAddress, failures);
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), static_cast<UINT>(failures + 1));
  return EXCEPTION_CONTINUE_SEARCH;
}

DWORD WINAPI Watchdog(void* /*unused*/) {
  for (;;) {
    Sleep(100);
    if (GetTickCount64() - case_started.load() > 120000) {
      std::printf("FAIL: %s: ran past 120 s (a hang)\n", case_name);
      std::fflush(stdout);
      TerminateProcess(GetCurrentProcess(), 124);
    }
  }
}

uint8_t* At8(uintptr_t address) {
  return reinterpret_cast<uint8_t*>(address);
}

// The heap behind the game's heap function: blocks at a fixed stride from one base, in call order, filled with 0xcd
// (a word the pool's code must write before it reads it shows as 0xcdcd...). Nothing is handed out twice.
constexpr size_t STRIDE = 0xf90;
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
    std::printf("FAIL: %s: the heap fake was asked for %#llx bytes of heap %u as block %u\n", case_name, bytes, heap, block);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(failures + 1));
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

// The game's lock of the pool, as the loader's shim keeps it in the object's own lock bytes: recursive, on an SRW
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

// The pool object as the game's setup leaves it in thread mode, on an empty arena: the table word, the mode byte, the
// index object, and a slot table of `slot_count` zero slots (its storage: this array, capacity all of it).
alignas(64) std::array<uint8_t*, 512> slots = {};
void SetUpPool(uint32_t slot_count, uintptr_t table = GAME_TABLE) {
  uint8_t* pool = At8(GAME_POOL);
  std::memset(pool - 0x10, 0, 0x90);
  At<uint64_t>(pool, 0) = table;
  At<uint8_t>(pool, MODE) = 1;
  At<void*>(pool, INDEX_OBJECT) = &index_object;
  At<uint32_t>(pool, SLOT_CAPACITY) = static_cast<uint32_t>(slots.size());
  At<uint32_t>(pool, SLOT_COUNT) = slot_count;
  At<uint8_t**>(pool, SLOTS) = slots.data();
  slots.fill(nullptr);
  std::memset(arena, 0xcd, arena_next.load() * STRIDE);
  arena_next.store(0);
  free_calls.store(0);
  lock_calls.store(0);
  heap_overlap.store(false);
}

// The referee of part 1: the game's per-thread path 0x353e800, transcribed. Its lock is the model's own.
SRWLOCK model_lock = SRWLOCK_INIT;
ATTILA64_GAME_CALL void* Model(void* pool, uint64_t size, uint32_t align_log2) noexcept {
  const int64_t align = static_cast<int32_t>(1u << (align_log2 & 31));  // 0x353e811..0x353e81a
  const uint64_t need = size + static_cast<uint64_t>(align);            // 0x353e81d
  const uint32_t index = IndexOfThread(At<void*>(pool, INDEX_OBJECT));   // 0x353e820..0x353e82a
  uint8_t** table = At<uint8_t**>(pool, SLOTS);                          // 0x353e82d
  uint8_t* block = table[index];                                         // 0x353e831
  if (block == nullptr || need > uint64_t{DATA - At<uint32_t>(block, USED)}) {  // 0x353e836..0x353e84b
    AcquireSRWLockExclusive(&model_lock);                                        // 0x353e858
    lock_calls.fetch_add(1);
    if (At<uint8_t*>(pool, HEAD) == nullptr) {  // 0x353e8ad
      block = ArenaAllocate(BLOCK_BYTES, 0);    // 0x353e8d0..0x353e8f5
      At<uint8_t*>(block, NEXT) = nullptr;
      At<uint32_t>(block, USED) = 0;
      At<uint8_t*>(pool, HEAD) = block;
      ++At<uint32_t>(pool, COUNT);
    } else {
      block = At<uint8_t*>(At<uint8_t*>(pool, CURRENT), NEXT);  // 0x353e8b4..0x353e8b8
      if (block != nullptr) {
        At<uint32_t>(block, USED) = 0;  // 0x353e8c4
      } else {
        block = ArenaAllocate(BLOCK_BYTES, 0);  // 0x353e8fa..0x353e926
        At<uint8_t*>(block, NEXT) = nullptr;
        At<uint32_t>(block, USED) = 0;
        At<uint8_t*>(At<uint8_t*>(pool, CURRENT), NEXT) = block;
        ++At<uint32_t>(pool, COUNT);
      }
    }
    At<uint8_t*>(pool, CURRENT) = block;  // 0x353e929
    table[index] = block;                 // 0x353e92d
    ReleaseSRWLockExclusive(&model_lock);  // 0x353e938
  }
  const uint32_t used = At<uint32_t>(block, USED);  // 0x353e83b / 0x353e942
  auto address = reinterpret_cast<uintptr_t>(block) + used;  // 0x353e94a
  if ((address & static_cast<uintptr_t>(align - 1)) != 0) {  // 0x353e94e..0x353e956
    address = (address & static_cast<uintptr_t>(-align)) + static_cast<uintptr_t>(align);  // 0x353e958..0x353e961
  }
  At<uint32_t>(block, USED) = used + static_cast<uint32_t>(need);  // 0x353e964..0x353e967
  return reinterpret_cast<void*>(address);
}

// The game's per-frame reset (0x3418508..0x3418554). `game`: the game's own function on the mapped file, on a zeroed
// object of its own (no lists, no parts); else this file's transcription.
void ResetPool(bool game) {
  uint8_t* pool = At8(GAME_POOL);
  if (game) {
    static std::array<uint8_t, 0x800> mesh;
    mesh.fill(0);
    reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*)>(GAME_RESET)(mesh.data());
    return;
  }
  uint8_t* head = At<uint8_t*>(pool, HEAD);
  At<uint8_t*>(pool, CURRENT) = head;
  if (head != nullptr) {
    At<uint32_t>(head, USED) = 0;
  }
  for (uint32_t slot = 0; slot < At<uint32_t>(pool, SLOT_COUNT); ++slot) {
    At<uint8_t**>(pool, SLOTS)[slot] = nullptr;
  }
}

// Every call of a script goes through this one function: the entry's caller, whose own range a pass-through must
// return into (the range is found from `call_mark`, an address inside it).
void* call_mark = nullptr;
void* volatile last_result = nullptr;
[[gnu::noinline]] void* Mark() {
  return __builtin_return_address(0);
}
[[gnu::noinline]] void* CallEntry(void* pool, uint64_t size, uint32_t align_log2) {
  call_mark = Mark();
  void* result = reinterpret_cast<PoolFn>(GAME_ENTRY)(pool, size, align_log2);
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
  uint8_t align_log2 = INSTANCE_ALIGN;
  uint16_t index = 0;
  uint32_t size = INSTANCE_BYTES;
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

// The pool's chain from its head: each block's place in it by arena block (-1: not in it). False when it leaves the
// arena, loops, is not `count` long or does not hold `current`.
bool WalkChain(std::vector<int32_t>* places) {
  uint8_t* pool = At8(GAME_POOL);
  const uint32_t blocks = arena_next.load();
  places->assign(blocks, -1);
  const uint8_t* current = At<uint8_t*>(pool, CURRENT);
  bool current_seen = (current == nullptr && At<uint8_t*>(pool, HEAD) == nullptr);
  uint32_t length = 0;
  for (uint8_t* block = At<uint8_t*>(pool, HEAD); block != nullptr; block = At<uint8_t*>(block, NEXT)) {
    const auto offset = static_cast<size_t>(block - arena);
    if (offset >= blocks * STRIDE || offset % STRIDE != 0 || (*places)[offset / STRIDE] >= 0) {
      return false;
    }
    (*places)[offset / STRIDE] = static_cast<int32_t>(length);
    ++length;
    current_seen = current_seen || block == current;
  }
  return current_seen && length == At<uint32_t>(pool, COUNT);
}

Result Run(const Script& script, Engine engine, bool game) {
  Result result;
  uint8_t* pool = At8(GAME_POOL);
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
    if (!WalkChain(&places)) {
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
    frame.clear();
    last_block.fill(-1);
    ordinals.fill(0);
    boundary = true;
  };
  for (const Step& step : script) {
    if (step.op != OP_ALLOCATE) {
      end_frame();
      if (step.op == OP_RESET) {
        ResetPool(game);
      } else if (step.op == OP_FREE) {
        // The game's free (0x34f40e2..0x34f4118) on a zeroed object of its own, or this file's transcription.
        if (game) {
          static std::array<uint8_t, 0x800> lists;
          lists.fill(0);
          reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*)>(GAME_FREE)(lists.data());
        } else {
          for (uint8_t* block = At<uint8_t*>(pool, HEAD); block != nullptr;) {
            uint8_t* next = At<uint8_t*>(block, NEXT);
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
        // The teardown and rebuild of the slot table (0x34f3c57: the size 0, the words stay; 0x34f3d86..0x34f3dc8:
        // resized from 0, every slot zero). The planted one leaves slot 0 as it was (a control).
        uint8_t* slot_0 = slots[0];
        const uint32_t count = At<uint32_t>(pool, SLOT_COUNT);
        At<uint32_t>(pool, SLOT_COUNT) = 0;
        if (game) {
          static uint64_t zero = 0;
          reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*, void*, uint32_t, const uint64_t*)>(GAME_RESIZE)(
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
                                                                   : CallEntry(pool, step.size, step.align_log2));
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
    if ((offset % STRIDE) + step.size > DATA || (reinterpret_cast<uintptr_t>(pointer) & ((uintptr_t{1} << step.align_log2) - 1)) != 0) {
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
    const uint8_t* next = At<uint8_t*>(at, NEXT);
    result.used.push_back(At<uint32_t>(at, USED));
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
};

void Allocate(Script* script, uint16_t index, uint32_t count, uint32_t size = INSTANCE_BYTES,
              uint8_t align_log2 = INSTANCE_ALIGN) {
  script->insert(script->end(), count, {.align_log2 = align_log2, .index = index, .size = size});
}

constexpr uint32_t ROOM_FILLS = 1980;  // allocations of need 2 that fill a block to exactly its data bytes
constexpr const char* PLANTED_CASE = "K-4 rebuild";

void Compare(const std::string& prefix, const Case& test_case, const Result& referee, const Result& ours) {
  const std::string label = prefix + test_case.name;
  CheckAs(label.c_str(), referee.unsound == nullptr,
          (referee.unsound != nullptr) ? referee.unsound : "the referee's run holds the rules of every run");
  CheckAs(label.c_str(), ours.unsound == nullptr, (ours.unsound != nullptr) ? ours.unsound : "ours holds the rules of every run");
  CheckAs(label.c_str(), ours.units == referee.units,
          "per index, in its call order: each allocation in the referee's block ordinal at the referee's offset");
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
            ours.units.size() > ROOM_FILLS && ours.units[ROOM_FILLS - 1] == Unit{.ordinal = 0, .offset = DATA - 2}
                && ours.units[ROOM_FILLS] == Unit{.ordinal = 1, .offset = 0},
            "the allocation that needs exactly the room left bumps in place; the next one takes a block");
  }
  if (test_case.name == "K-6 align-up") {
    CheckAs(label.c_str(), ours.units.size() > 2 && ours.units[1].offset == 8 && ours.units[2].offset == 12,
            "need 5 at alignment 4: the second pointer is rounded up from 5 to 8, the third from 10 to 12");
  }
}

// K-1, K-7, K-8: `threads` threads with their own indices, `frames` frames of `allocations` instances each through
// the game's entry, the reset between frames. `referee`: the referee's chain length after its first three frames of
// the same loads (one thread, round robin).
void RunThreads(const std::string& prefix, uint32_t threads, uint32_t frames, uint32_t allocations,
                const std::array<uint32_t, 3>& referee, bool game) {
  SetUpPool(threads);
  uint8_t* pool = At8(GAME_POOL);
  std::vector<std::vector<uint8_t*>> pointers(threads, std::vector<uint8_t*>(allocations));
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
          pointers[thread][item] =
              static_cast<uint8_t*>(reinterpret_cast<PoolFn>(GAME_ENTRY)(pool, INSTANCE_BYTES, INSTANCE_ALIGN));
        }
        done.fetch_add(1);
      }
    });
  }
  bool sound = true;
  bool runs = true;
  bool bound = true;
  uint32_t count_at_3 = 0;
  std::vector<int32_t> places;
  std::vector<uintptr_t> all;
  for (uint32_t frame = 1; frame <= frames; ++frame) {
    go.store(frame);
    while (done.load() < threads * frame) {
      std::this_thread::yield();
    }
    // K-1: the chain, every pointer in a chain block at its alignment, no overlap.
    sound = sound && WalkChain(&places);
    all.clear();
    for (uint32_t thread = 0; sound && thread < threads; ++thread) {
      // K-7: this index's blocks in the order it got them, each run of TAKE consecutive in the chain, and the
      // game's slot on the first block of its last run.
      std::vector<size_t> blocks;
      for (const uint8_t* pointer : pointers[thread]) {
        const auto offset = static_cast<size_t>(pointer - arena);
        sound = sound && offset < places.size() * STRIDE && places[offset / STRIDE] >= 0
                && (offset % STRIDE) + INSTANCE_BYTES <= DATA && (offset % STRIDE) % (1u << INSTANCE_ALIGN) == 0;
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
    sound = sound && std::ranges::adjacent_find(all, [](uintptr_t low, uintptr_t high) { return low + INSTANCE_BYTES > high; })
                         == all.end();
    // K-8: the exact block bound, and no growth from the third frame on.
    const uint32_t count = At<uint32_t>(pool, COUNT);
    if (frame == 3) {
      count_at_3 = count;
    }
    bound = bound && count >= referee[std::min<uint32_t>(frame, 3) - 1]
            && count <= referee[std::min<uint32_t>(frame, 3) - 1] + ((TAKE - 1) * threads)
            && (frame <= 3 || count == count_at_3);
    ResetPool(game);
  }
  for (std::thread& thread : crew) {
    thread.join();
  }
  CheckAs((prefix + "K-1").c_str(), sound,
          "threads: the chain is whole with `count` its length, every pointer lies in a chain block at its alignment, "
          "no two allocations of a frame overlap");
  CheckAs((prefix + "K-7").c_str(), runs,
          "each index's blocks come in runs of a take's consecutive chain blocks, its slot on the last run's first");
  CheckAs((prefix + "K-8").c_str(), bound,
          "the chain is at least the referee's length and at most that + (a take - 1) blocks per index, and stops "
          "growing at frame 3");
}

// The referee's chain length after each of three frames of `allocations` instances per index, round robin.
std::array<uint32_t, 3> RefereeCounts(uint32_t threads, uint32_t allocations, Engine engine, bool game) {
  SetUpPool(threads);
  std::array<uint32_t, 3> counts = {};
  for (uint32_t& count : counts) {
    for (uint32_t item = 0; item < allocations * threads; ++item) {
      thread_index = item % threads;
      if (engine == ENGINE_MODEL) {
        Model(At8(GAME_POOL), INSTANCE_BYTES, INSTANCE_ALIGN);
      } else {
        CallEntry(At8(GAME_POOL), INSTANCE_BYTES, INSTANCE_ALIGN);
      }
    }
    count = At<uint32_t>(At8(GAME_POOL), COUNT);
    ResetPool(game);
  }
  thread_index = 0;
  return counts;
}

// A timing run: `threads` threads (this one is index 0, so no thread spins beside the ones that are timed), FRAMES
// frames of ALLOCATIONS instances each, every instance filled as the add function fills it, the reset between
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
  uint8_t* pool = At8(GAME_POOL);
  int verdict = 0;
  for (const uint32_t threads : {16u, 8u, 1u}) {
    if (only_threads != 0 && threads != only_threads) {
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
            std::memset(entry(pool, INSTANCE_BYTES, INSTANCE_ALIGN), static_cast<int>(frame), INSTANCE_BYTES);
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
          ResetPool(game);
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
    }
    const char* word = "recorded";
    if (judged && same > 0.03) {
      word = "VOID (A/A past 3 %)";
      verdict = 3;
    } else if (judged) {
      word = ((ours_ns <= limit * game_ns) ? "PASS" : "FAIL");
      verdict = ((verdict == 0 && ours_ns > limit * game_ns) ? 1 : verdict);
    }
    std::printf("bench: %2u threads: game %.2f ns, ours %.2f ns, game again %.2f ns per allocation; ours / game %.3f "
                "(bar %.3f), A/A %.1f %%: %s\n",
                threads, game_ns, ours_ns, again_ns, ours_ns / game_ns, limit, same * 100.0, word);
  }
  return verdict;
}

// The stand-ins for the list sort's two entries in the probe cases (I-2 (h)).
enum SortMode : uint8_t { SORT_STABLE, SORT_TIES_BY_ADDRESS, SORT_NOTHING, SORT_COPIES };
SortMode sort_mode = SORT_STABLE;
constexpr size_t RECORD_KEY = 0x78;
void ATTILA64_GAME_CALL TestSort(void** first, void** last, uint64_t /*depth*/) noexcept {
  if (sort_mode == SORT_NOTHING) {
    return;
  }
  if (sort_mode == SORT_TIES_BY_ADDRESS) {
    std::sort(first, last, [](void* low, void* high) {
      return (At<uint64_t>(low, RECORD_KEY) != At<uint64_t>(high, RECORD_KEY))
                 ? (At<uint64_t>(low, RECORD_KEY) < At<uint64_t>(high, RECORD_KEY))
                 : (low < high);
    });
    return;
  }
  std::stable_sort(first, last,
                   [](void* low, void* high) { return At<uint64_t>(low, RECORD_KEY) < At<uint64_t>(high, RECORD_KEY); });
  if (sort_mode == SORT_COPIES && last - first >= 2) {
    first[1] = first[0];
  }
}
void ATTILA64_GAME_CALL TestSortFinish(void** /*first*/, void** /*last*/) noexcept {}

size_t LinesWith(const char* text) {
  const std::shared_lock lock(log_mutex);
  return static_cast<size_t>(
      std::ranges::count_if(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; }));
}

constexpr const char* APPLIED_LINE = "renodx_attila64: soldier pool: site 0x353dd70: applied";
constexpr const char* INIT_CODE_LINE = "renodx_attila64: game code: soldier pool ";
constexpr const char* DIFFERS_LINE = "renodx_attila64: soldier pool: game code differs (";
constexpr const char* AFTER_START_LINE = "renodx_attila64: soldier pool: not used after game start";
constexpr const char* SORT_LINE = "renodx_attila64: soldier pool: list sort checked (24 / 300 items, order free of addresses)";
constexpr const char* SORT_ADDRESS_LINE = "renodx_attila64: soldier pool: the list sort orders by address (";
constexpr const char* KEY_LINE = "renodx_attila64: soldier pool: off (key)";
constexpr const char* ROW_KEY_LINE = "renodx_attila64: soldier pool: off (Faster Game CPU Code 0)";
constexpr const char* SITE_CHANGED_LINE = "renodx_attila64: soldier pool: site 0x353dd70 changed after we wrote it: not used";
constexpr std::array<uint8_t, 5> ENTRY_BYTES = {0x55, 0x41, 0x57, 0x41, 0x56};  // push rbp; push r15; push r14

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
  std::string only;
  for (int argument = 2; argument < argc; ++argument) {
    const std::wstring_view text = argv[argument];
    if (text == L"-bench") {
      bench = true;
    } else if (text.starts_with(L"-threads=")) {
      bench_threads = static_cast<uint32_t>(std::wcstoul(argv[argument] + 9, nullptr, 10));
      if (bench_threads != 16 && bench_threads != 8 && bench_threads != 1) {
        std::printf("FAIL: start: %ls: the timing arms run on 16, 8 or 1 threads\n", argv[argument]);
        return 1;
      }
    } else if (text.starts_with(L"-only=")) {
      std::ranges::transform(text.substr(6), std::back_inserter(only), [](wchar_t unit) { return static_cast<char>(unit); });
    } else if (!text.empty() && elf_path == nullptr) {
      elf_path = argv[argument];
    }
  }
  if (argc < 2) {
    std::printf("FAIL: start: soldier_pool_test.exe <renodx_attila64.dll> [<game ELF>] [-bench [-threads=<n>]] "
                "[-only=<script>]\n");
    return 1;
  }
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
  uint8_t* pool = At8(GAME_POOL);
  // The scripts of both parts.
  std::vector<Case> cases;
  std::mt19937 script_random(1552);
  // K-2: a growth frame from an empty chain, then two reuse frames; 400 allocations = 29 blocks = 4 takes a frame.
  {
    Script script;
    for (uint32_t frame = 0; frame < 3; ++frame) {
      if (frame != 0) {
        script.push_back({.op = OP_RESET});
      }
      Allocate(&script, 0, 400);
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
        Allocate(&script, index, burst);
        left[index] -= burst;
      }
    }
    cases.push_back({.name = "K-2m", .script = script, .same_first = true});
  }
  // K-3: resets at random frame lengths, three indices.
  {
    Script script;
    for (uint32_t frame = 0; frame < 12; ++frame) {
      if (frame != 0) {
        script.push_back({.op = OP_RESET});
      }
      for (uint32_t left = 1 + (script_random() % 600); left != 0; --left) {
        Allocate(&script, static_cast<uint16_t>(script_random() % 3), 1);
      }
    }
    cases.push_back({.name = "K-3", .script = script, .same_first = true});
  }
  // K-4: the free, then the reset, then allocations; and the teardown's rebuild of the slot table after a free.
  {
    Script script;
    for (uint32_t turn = 0; turn < 900; ++turn) {
      Allocate(&script, static_cast<uint16_t>(turn % 3), 1);
    }
    script.push_back({.op = OP_FREE});
    script.push_back({.op = OP_RESET});
    for (uint32_t turn = 0; turn < 900; ++turn) {
      Allocate(&script, static_cast<uint16_t>(turn % 3), 1);
    }
    cases.push_back({.name = "K-4 free", .script = script});
  }
  {
    Script script;
    Allocate(&script, 0, 300);
    Allocate(&script, 1, 300);
    script.push_back({.op = OP_FREE});
    script.push_back({.op = OP_REBUILD});
    Allocate(&script, 0, 300);
    Allocate(&script, 1, 300);
    script.push_back({.op = OP_RESET});
    Allocate(&script, 0, 100);
    cases.push_back({.name = PLANTED_CASE, .script = script});
  }
  // K-6: the alignments and sizes, the no-room-check bump after a take included (0xf00: every call takes).
  for (uint8_t align_log2 = 0; align_log2 <= 5; ++align_log2) {
    for (const uint32_t size : {1u, INSTANCE_BYTES, 0xf00u}) {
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
    Allocate(&script, 0, ROOM_FILLS + 20, 1, 0);
    cases.push_back({.name = "K-6 need == room", .script = script, .same_pointers = true});
  }
  // Align-up: need 5 at alignment 4, every pointer after the first is rounded up.
  {
    Script script;
    Allocate(&script, 0, 100, 1, 2);
    cases.push_back({.name = "K-6 align-up", .script = script, .same_pointers = true});
  }
  Script planted;
  Script short_script;
  Allocate(&short_script, 0, 60);
  for (const Case& test_case : cases) {
    if (test_case.name == PLANTED_CASE) {
      planted = test_case.script;
      std::ranges::find(planted, OP_REBUILD, &Step::op)->op = OP_PLANTED_REBUILD;
    }
  }

  // Part 1. The pool site's own window first, for the site check; then the hook as the pool's step leaves it, the
  // pops and the counting fake behind the copied pushes, and the heap fakes.
  Begin("I-2 (g) site check");
  const Site& site = soldier_pool::SITE;
  std::memcpy(At8(site.address - SITE_MARGIN), site.window.data(), site.length + (2 * SITE_MARGIN));
  {
    const auto window_end = static_cast<uint32_t>(site.address + site.length + SITE_MARGIN);
    const std::array<Foreign, 1> inside = {
        {{.address = window_end - 1, .length = 4, .owner = OWNER_OTHER, .kind = FOREIGN_RANGE}}};
    const std::array<Foreign, 1> behind = {{{.address = window_end, .length = 4, .owner = OWNER_OTHER, .kind = FOREIGN_RANGE}}};
    const std::array<Foreign, 1> target = {
        {{.address = site.address + 2, .length = 0, .owner = OWNER_LOADER, .kind = FOREIGN_TARGET}}};
    Check(site.address == GAME_ENTRY && site.length == ENTRY_BYTES.size() && site.kind == SITE_HOOK && site.row == ROW_GAME_CODE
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
  }
  soldier_pool::review.original = reinterpret_cast<PoolFn>(
      FakeHook(GAME_ENTRY, ENTRY_BYTES.data(), static_cast<int>(ENTRY_BYTES.size()),
               reinterpret_cast<void*>(&soldier_pool::PoolEntry)));
  Check(soldier_pool::review.original != nullptr && *At8(GAME_ENTRY) == 0xe9, "the fake loader's hook at the entry");
  constexpr std::array<uint8_t, 5> POPS = {0x41, 0x5e, 0x41, 0x5f, 0x5d};  // pop r14; pop r15; pop rbp
  std::memcpy(At8(GAME_ENTRY + ENTRY_BYTES.size()), POPS.data(), POPS.size());
  WriteJump(GAME_ENTRY + ENTRY_BYTES.size() + POPS.size(), reinterpret_cast<void*>(&CountingOriginal));
  WriteJump(GAME_HEAP, reinterpret_cast<void*>(&ArenaAllocate));
  WriteJump(GAME_HEAP_FREE, reinterpret_cast<void*>(&ArenaFree));
  FlushInstructionCache(GetCurrentProcess(), At8(GAME_LO), GAME_RESERVE_END - GAME_LO);
  soldier_pool::review.reviewed.store(true);

  if (!bench) {
    for (const Case& test_case : cases) {
      if (!only.empty() && test_case.name != only) {
        continue;
      }
      Begin(test_case.name.c_str());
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
    }
  }
  if (!bench && only.empty()) {
    // K-5: every mode but the reviewed thread mode of the game's object is the game's function, as a tail call.
    Begin("K-5");
    {
      DWORD64 image_base = 0;
      SetUpPool(SCRIPT_INDICES);
      CallEntry(pool, INSTANCE_BYTES, INSTANCE_ALIGN);
      const RUNTIME_FUNCTION* caller = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(call_mark), &image_base, nullptr);
      const auto caller_base = static_cast<uintptr_t>(image_base);
      const RUNTIME_FUNCTION* entry =
          RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(&soldier_pool::PoolEntry), &image_base, nullptr);
      Check(caller != nullptr && entry != nullptr && fake_call.calls == 0, "the caller's and the entry's code ranges");
      if (caller == nullptr || entry == nullptr) {
        return failures;
      }
      static std::array<uint8_t, 0x80> other_pool;
      const auto passes_on = [&](const char* what, void* object, uint32_t index) {
        const std::vector<uint8_t> batches_before(
            reinterpret_cast<const uint8_t*>(soldier_pool::batches.data()),
            reinterpret_cast<const uint8_t*>(soldier_pool::batches.data() + soldier_pool::batches.size()));
        const std::vector<uint8_t> pool_before(pool - 0x10, pool + 0x80);
        const uint32_t calls_before = fake_call.calls;
        thread_index = index;
        void* result = CallEntry(object, INSTANCE_BYTES + index, INSTANCE_ALIGN);
        thread_index = 0;
        const auto back = reinterpret_cast<uintptr_t>(fake_call.return_address);
        const bool lock_free = soldier_pool::chain_lock.chain.try_lock();
        if (lock_free) {
          soldier_pool::chain_lock.chain.unlock();
        }
        Check(fake_call.calls == calls_before + 1 && fake_call.pool == object && fake_call.size == INSTANCE_BYTES + index
                  && fake_call.align_log2 == INSTANCE_ALIGN && result == SCRIPTED,
              what);
        Check(back >= caller_base + caller->BeginAddress && back < caller_base + caller->EndAddress
                  && !(back >= image_base + entry->BeginAddress && back < image_base + entry->EndAddress),
              "the game's function returns into the entry's caller: the pass-through left no frame of ours");
        Check(std::memcmp(batches_before.data(), soldier_pool::batches.data(), batches_before.size()) == 0
                  && std::memcmp(pool_before.data(), pool - 0x10, pool_before.size()) == 0 && arena_next.load() == 0
                  && lock_free && slots[index] == nullptr,
              "a pass-through leaves our batches, our lock, the object, its slots and the heap untouched");
      };
      SetUpPool(SCRIPT_INDICES);
      At<uint8_t>(pool, MODE) = 0;
      passes_on("mode byte 0: the game's function, once, with the call's arguments", pool, 0);
      SetUpPool(SCRIPT_INDICES);
      At<void*>(pool, INDEX_OBJECT) = nullptr;
      passes_on("no index object: the game's function", pool, 0);
      SetUpPool(300);
      passes_on("300 slots, index 280: the game's function", pool, 280);
      SetUpPool(soldier_pool::MAX_THREADS + 1);
      passes_on("257 slots, index 0: the game's function", pool, 0);
      SetUpPool(SCRIPT_INDICES);
      std::memcpy(other_pool.data(), pool, other_pool.size());
      passes_on("another object in thread mode: the game's function", other_pool.data(), 0);
      soldier_pool::review.reviewed.store(false);
      passes_on("not reviewed: the game's function", pool, 0);
      soldier_pool::review.reviewed.store(true);
      SetUpPool(soldier_pool::MAX_THREADS);
      const uint32_t calls_before = fake_call.calls;
      thread_index = soldier_pool::MAX_THREADS - 1;
      auto* last = static_cast<uint8_t*>(CallEntry(pool, INSTANCE_BYTES, INSTANCE_ALIGN));
      thread_index = 0;
      Check(fake_call.calls == calls_before && last == arena && slots[soldier_pool::MAX_THREADS - 1] == arena
                && soldier_pool::batches[soldier_pool::MAX_THREADS - 1].token == arena,
            "256 slots, index 255: ours runs");
    }

    // K-1's lock, before the threaded runs (without the lock those may fault): the first heap call of a take waits
    // inside the heap until a second thread is inside it too (no lock holds the chain step) or 50 ms have passed.
    Begin("K-1");
    for (uint32_t round = 0; round < 4; ++round) {
      SetUpPool(2);
      hold_armed.store(true);
      std::atomic<bool> go = false;
      std::array<std::thread, 2> pair;
      for (uint32_t thread = 0; thread < pair.size(); ++thread) {
        pair[thread] = std::thread([&go, pool, thread] {
          thread_index = thread;
          while (!go.load()) {
            _mm_pause();
          }
          reinterpret_cast<PoolFn>(GAME_ENTRY)(pool, INSTANCE_BYTES, INSTANCE_ALIGN);
        });
      }
      go.store(true);
      for (std::thread& thread : pair) {
        thread.join();
      }
      Check(!heap_overlap.load() && arena_next.load() == 2 * TAKE && At<uint32_t>(pool, COUNT) == 2 * TAKE,
            "the chain lock: no second thread steps the chain while one is inside the heap for it");
    }
    // K-1 with K-7 and K-8, on 8 and on 16 threads.
    for (const uint32_t threads : {8u, 16u}) {
      Begin((threads == 8) ? "K-1 (8 threads)" : "K-1 (16 threads)");
      const std::array<uint32_t, 3> referee = RefereeCounts(threads, 3000, ENGINE_MODEL, false);
      RunThreads("", threads, 50, 3000, referee, false);
    }
  }

  Begin("game file");
  GameImage image;
  if (elf_path == nullptr || MapGameElf(elf_path, &image) != 0) {
    if (bench && failures == 0) {
      // Without the game's bytes the game's arm is this file's transcription: recorded, not judged.
      Bench(bench_threads, false, false, [](bool ours) { return ours ? reinterpret_cast<PoolFn>(GAME_ENTRY) : &Model; });
    }
    std::printf("SKIPPED: the game-file part (soldier_pool_test.exe <renodx_attila64.dll> <game ELF>)\n");
    std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
    return ((failures == 0) ? EXIT_SKIPPED : failures);
  }
  api.game_hi = image.end;

  // E-3: every range's hash and the table word in memory, by this file's own list of the ranges.
  Begin("E-3");
  {
    constexpr std::array<std::pair<uint32_t, uint32_t>, 17> RANGES = {{
        {0x353dd75, 0xe7},  {0x353de60, 0xdf},  {0x353e800, 0x192}, {0x3418500, 0xd7},  {0x353df40, 0x1e0},
        {0x34f40d0, 0xe6},  {0x34185e0, 0xc},   {0x34f3940, 0x2e0}, {0x34f3c20, 0x4a4}, {0x351eea0, 0x88},
        {0x4d5930, 0xa7},   {0x341877f, 0x14},  {0x3418970, 0x14},  {0x3418b84, 0x3e},  {0x3418ee1, 0x95},
        {0x34183a2, 0x64},  {0x341845a, 0x7f},
    }};
    bool ranges_hold = true;
    for (size_t range = 0; range < RANGES.size(); ++range) {
      const battle_step::CodeRange& row = soldier_pool::CODE_RANGES[range];
      ranges_hold = ranges_hold && row.address == RANGES[range].first && row.length == RANGES[range].second
                    && battle_step::Fnv1a<uint64_t>(At8(RANGES[range].first), RANGES[range].second) == row.hash;
    }
    Check(ranges_hold, "each of the 17 code ranges: this file's address and length, the header's hash of the game's bytes");
    Check(At<uint64_t>(At8(GAME_TABLE), 0) == GAME_THREAD_PATH && soldier_pool::CheckGameCode(api)
              && std::memcmp(At8(GAME_ENTRY), ENTRY_BYTES.data(), ENTRY_BYTES.size()) == 0
              && CheckSite(soldier_pool::SITE, FOREIGN).refusal == REFUSAL_NONE,
          "the table's first slot is the per-thread path; the header's check holds; the site's window is the game's");
  }

  // The set-up of every case below: the heap and its free at the game's addresses, the lock, unlock and copy imports
  // bound, the pool object in thread mode. The image as it is now is put back before every DLL case.
  WriteJump(GAME_HEAP, reinterpret_cast<void*>(&ArenaAllocate));
  WriteJump(GAME_HEAP_FREE, reinterpret_cast<void*>(&ArenaFree));
  At<void*>(At8(LOCK_SLOT), 0) = reinterpret_cast<void*>(bench ? &QuietLock : &CountingLock);
  At<void*>(At8(UNLOCK_SLOT), 0) = reinterpret_cast<void*>(&QuietUnlock);
  At<void*>(At8(COPY_SLOT), 0) = reinterpret_cast<void*>(&CopyImport);
  SetUpPool(SCRIPT_INDICES);
  FlushInstructionCache(GetCurrentProcess(), At8(GAME_LO), image.end - GAME_LO);
  const std::vector<uint8_t> image_bytes(At8(GAME_LO), At8(image.end));

  wchar_t exe_dir_wide[MAX_PATH];
  GetModuleFileNameW(nullptr, exe_dir_wide, MAX_PATH);
  *std::wcsrchr(exe_dir_wide, L'\\') = L'\0';
  const std::wstring cases_dir = std::wstring(exe_dir_wide) + L"\\dll_cases";
  const std::wstring ini_path = std::wstring(exe_dir_wide) + L"\\ReShade.ini";
  CreateDirectoryW(cases_dir.c_str(), nullptr);
  uint32_t copies = 0;
  // One copy of the DLL (its own module and globals) on the image as set up above: only the game code row installed
  // (`row`), the engine values off, the pool's value key written when `pool_key` is not negative; `change` runs
  // before the init. The copy and its init's result (-1: not loaded).
  const auto load = [&](bool row, int pool_key, const auto& change) {
    std::memcpy(At8(GAME_LO), image_bytes.data(), image_bytes.size());
    FlushInstructionCache(GetCurrentProcess(), At8(GAME_LO), image.end - GAME_LO);
    near_code_used = 0;
    failing_hook_calls = 0;
    sort_mode = SORT_STABLE;
    SetUpPool(SCRIPT_INDICES);
    DeleteFileW(ini_path.c_str());
    WritePrivateProfileStringW(INI_SECTION, INI_TWEAKS, L"0", ini_path.c_str());
    for (uint32_t other = 0; other < ROW_COUNT; ++other) {
      if (other != ROW_GAME_CODE || !row) {
        WritePrivateProfileStringW(INI_SECTION, ROW_INI_KEYS[other], L"0", ini_path.c_str());
      }
    }
    if (pool_key >= 0) {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_SOLDIER_POOL, std::to_wstring(pool_key).c_str(), ini_path.c_str());
    }
    change();
    const std::wstring directory = cases_dir + L"\\soldier_pool_" + std::to_wstring(copies++);
    CreateDirectoryW(directory.c_str(), nullptr);
    const std::wstring target = directory + L"\\" + MODULE_NAME;
    Check(CopyFileW(argv[1], target.c_str(), FALSE) != FALSE, "a copy of the plugin DLL");
    const Plugin plugin = LoadPlugin(target.c_str());
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    const int result = ((plugin.init != nullptr) ? plugin.init(&api) : -1);
    DeleteFileW(ini_path.c_str());
    return std::pair{plugin, result};
  };
  const auto nothing = [] {};
  const auto holds_game_bytes = [] { return std::memcmp(At8(GAME_ENTRY), ENTRY_BYTES.data(), ENTRY_BYTES.size()) == 0; };

  if (bench) {
    Begin("bench");
    if (failures != 0) {
      std::printf("FAIL: bench: %d failure(s) in the checks before the timing arms: no arm was run\n", failures);
      return 1;
    }
    const auto [plugin, result] = load(true, -1, nothing);
    if (result != 0 || !Logged(APPLIED_LINE)) {
      std::printf("FAIL: bench: the DLL's init did not put the pool's hook in\n");
      return 1;
    }
    plugin.game_started(&api);
    if (!Logged(SORT_LINE)) {
      std::printf("FAIL: bench: the DLL's game start did not turn the pool on\n");
      return 1;
    }
    std::array<uint8_t, ENTRY_BYTES.size()> hook_bytes;
    std::memcpy(hook_bytes.data(), At8(GAME_ENTRY), hook_bytes.size());
    return Bench(bench_threads, true, true, [&hook_bytes](bool ours) {
      std::memcpy(At8(GAME_ENTRY), (ours ? hook_bytes : ENTRY_BYTES).data(), ENTRY_BYTES.size());
      FlushInstructionCache(GetCurrentProcess(), At8(GAME_ENTRY), ENTRY_BYTES.size());
      return reinterpret_cast<PoolFn>(GAME_ENTRY);
    });
  }

  // E-1: the game's list sort, as the lists' callers call it, on the same records at two address layouts. Every
  // output must be its input's records in key order, and the two layouts' outputs the same records in the same
  // order. The grass sort (which orders by address) on the same cases is the control that the harness sees a layout;
  // the same cases without the two calls are the control that the sort ran.
  Begin("E-1");
  {
    constexpr size_t RECORD_STRIDE = 0x110;
    constexpr uint32_t MOST = 1000;
    static constexpr std::array<uint64_t, 3> KEYS = {0x0000000100000000, 0x2000080000000001, 0x4000000000000300};
    static std::array<std::array<uint8_t, MOST * RECORD_STRIDE>, 2> records;
    static std::array<std::array<void*, MOST>, 2> lists;
    std::vector<uint32_t> sizes(39);
    std::iota(sizes.begin(), sizes.end(), 2);
    sizes.push_back(100);
    sizes.push_back(MOST);
    std::mt19937 random(34183);
    enum Sort : uint8_t { SOLDIER, GRASS, NONE };
    std::array<uint32_t, 3> passes = {};
    uint32_t large_cases = 0;
    uint32_t grass_differs = 0;
    constexpr uint32_t SORT_CASES = 500;
    for (uint32_t sort_case = 0; sort_case < SORT_CASES; ++sort_case) {
      const uint32_t count = sizes[sort_case % sizes.size()];
      std::vector<uint64_t> keys(count);
      do {
        std::ranges::generate(keys, [&random] { return KEYS[random() % KEYS.size()]; });
      } while (std::ranges::is_sorted(keys));
      std::vector<uint32_t> order(count);
      std::iota(order.begin(), order.end(), 0);
      do {
        std::ranges::shuffle(order, random);
      } while (std::ranges::is_sorted(order));
      large_cases += ((count >= 8) ? 1 : 0);
      for (const Sort sort : {SOLDIER, GRASS, NONE}) {
        // Each layout's output as serial numbers (`count`: not a record of the layout's).
        std::array<std::vector<uint32_t>, 2> outputs;
        bool in_order = true;
        for (uint32_t layout = 0; layout < 2; ++layout) {
          for (uint32_t item = 0; item < count; ++item) {
            uint8_t* record = records[layout].data() + (((layout == 0) ? item : order[item]) * RECORD_STRIDE);
            std::memset(record, 0, INSTANCE_BYTES);
            At<uint32_t>(record, 0) = item;
            At<uint64_t>(record, RECORD_KEY) = keys[item];
            lists[layout][item] = record;
          }
          void** first = lists[layout].data();
          if (sort != NONE) {
            reinterpret_cast<soldier_pool::ListSortFn>((sort == SOLDIER) ? GAME_SORT : GRASS_SORT)(
                first, first + count, 2 * static_cast<uint64_t>(std::bit_width(count) - 1));
            reinterpret_cast<soldier_pool::ListSortFinishFn>((sort == SOLDIER) ? GAME_SORT_FINISH : GRASS_SORT_FINISH)(
                first, first + count);
          }
          std::vector<uint8_t> seen(count, 0);
          uint64_t key_before = 0;
          for (uint32_t item = 0; item < count; ++item) {
            const auto offset = static_cast<size_t>(static_cast<uint8_t*>(first[item]) - records[layout].data());
            const uint32_t serial = ((offset < MOST * RECORD_STRIDE && offset % RECORD_STRIDE == 0) ? At<uint32_t>(first[item], 0) : count);
            outputs[layout].push_back(serial);
            if (serial >= count || seen[serial] != 0 || keys[serial] < key_before) {
              in_order = false;
              continue;
            }
            seen[serial] = 1;
            key_before = keys[serial];
          }
        }
        passes[sort] += ((in_order && outputs[0] == outputs[1]) ? 1 : 0);
        grass_differs += ((sort == GRASS && count >= 8 && outputs[0] != outputs[1]) ? 1 : 0);
      }
    }
    Check(passes[SOLDIER] == SORT_CASES,
          "the list sort: every case's output is its records in key order, the same order at both address layouts");
    Check(grass_differs * 100 >= large_cases * 95 && passes[GRASS] == 0,
          "control: the grass sort's outputs differ between the layouts (in 95 % of the cases of 8 items or more)");
    Check(passes[NONE] == 0, "control: without the two calls no case passes");
  }

  // The game's own code as the referee, before any DLL is in: every script, the unlocked mode's pointers, and the
  // chain lengths K-8's bound is taken from.
  Begin("E-2 the game's runs");
  std::vector<Result> game_runs;
  for (const Case& test_case : cases) {
    SetUpPool(SCRIPT_INDICES);
    game_runs.push_back(Run(test_case.script, ENGINE_SITE, true));
    Check(lock_calls.load() != 0 && At<uint32_t>(pool, LOCK_DEPTH) == 0, "the game's path takes the pool's lock and leaves it");
  }
  SetUpPool(SCRIPT_INDICES);
  const Result game_short = Run(short_script, ENGINE_SITE, true);
  SetUpPool(SCRIPT_INDICES);
  At<uint8_t>(pool, MODE) = 0;
  const Result game_unlocked = Run(short_script, ENGINE_SITE, true);
  Check(lock_calls.load() == 0 && game_unlocked.pointers.size() == 60 && game_short.pointers.size() == 60,
        "the game's unlocked mode takes no lock");
  const std::array<uint32_t, 3> game_counts = RefereeCounts(8, 3000, ENGINE_SITE, true);
  Check(holds_game_bytes(), "no hook stood at the entry in these runs");
  // Calls of the short script reach the game's per-thread path (its lock is taken, its pointers come back), or run
  // ours (the same pointers without the lock). `table`: the object's first word for the run.
  const auto short_run_is = [&](bool ours, uintptr_t table = GAME_TABLE) {
    SetUpPool(SCRIPT_INDICES, table);
    const Result run = Run(short_script, ENGINE_SITE, true);
    return run.unsound == nullptr && run.pointers == game_short.pointers && (lock_calls.load() == 0) == ours;
  };

  // I-2 (a) with E-2: all in; the scripts entered at the game's address after the start equal the game's runs.
  Begin("I-2 (a)");
  {
    const auto [plugin, result] = load(true, -1, nothing);
    if (result != 0 || plugin.game_started == nullptr) {
      Check(false, "the DLL's init accepts the game");
      return failures;
    }
    Check(LinesWith(APPLIED_LINE) == 1 && LinesWith(INIT_CODE_LINE) == 1 && LinesWith("soldier pool") == 2
              && *At8(GAME_ENTRY) == 0xe9 && (plugin.block->rows_applied & RowBit(ROW_GAME_CODE)) != 0,
          "init: the applied line and the code line, no other line of the pool, the hook in");
    // (i): the code line's ranges are the DLL's own unwind entries of the two functions, without chained unwind
    // info, and its trampoline is the loader's block for the entry.
    Begin("I-2 (i)");
    {
      unsigned blocks = 0;
      unsigned most = 0;
      size_t entry_offset = 0;
      size_t take_offset = 0;
      size_t trampoline = 0;
      size_t trampoline_bytes = 0;
      unsigned entry_bytes = 0;
      unsigned take_bytes = 0;
      int fields = 0;
      {
        const std::shared_lock lock(log_mutex);
        for (const std::string& line : log_lines) {
          if (line.starts_with(INIT_CODE_LINE)) {
            fields = sscanf_s(line.c_str(),
                                 "renodx_attila64: game code: soldier pool %u blocks per take, threads up to %u, code "
                                 "renodx_attila64+%zx+%x, +%zx+%x, trampoline %zx+%zu",
                                 &blocks, &most, &entry_offset, &entry_bytes, &take_offset, &take_bytes, &trampoline,
                                 &trampoline_bytes);
          }
        }
      }
      int32_t way_in = 0;
      std::memcpy(&way_in, At8(GAME_ENTRY + 1), sizeof(way_in));
      const uint8_t* block = At8(GAME_ENTRY + 5 + way_in) - 16;
      uintptr_t function = 0;
      std::memcpy(&function, block + 18, sizeof(function));
      DWORD64 dll_base = 0;
      DWORD64 take_base = 0;
      const RUNTIME_FUNCTION* entry = RtlLookupFunctionEntry(function, &dll_base, nullptr);
      const RUNTIME_FUNCTION* take = RtlLookupFunctionEntry(dll_base + take_offset, &take_base, nullptr);
      Check(fields == 8 && blocks == TAKE && most == soldier_pool::MAX_THREADS && entry != nullptr && take != nullptr,
            "the code line's eight fields, and an unwind entry for each of its two ranges");
      if (fields == 8 && entry != nullptr && take != nullptr) {
        bool calls_take = false;
        for (uint32_t at = 0; at + 5 <= entry_bytes; ++at) {
          int32_t displacement = 0;
          std::memcpy(&displacement, reinterpret_cast<const uint8_t*>(function) + at + 1, sizeof(displacement));
          calls_take = calls_take
                       || (*(reinterpret_cast<const uint8_t*>(function) + at) == 0xe8
                           && function + at + 5 + displacement == dll_base + take_offset);
        }
        constexpr uint8_t CHAINED = 0x4 << 3;  // UNW_FLAG_CHAININFO in an UNWIND_INFO's first byte
        Check(function == dll_base + entry_offset && entry->BeginAddress == entry_offset
                  && entry->EndAddress - entry->BeginAddress == entry_bytes && take_base == dll_base
                  && take->BeginAddress == take_offset && take->EndAddress - take->BeginAddress == take_bytes && calls_take,
              "the first range is the hook's function as the DLL's unwind table has it; the second the function it calls");
        Check((*reinterpret_cast<const uint8_t*>(dll_base + entry->UnwindData) & CHAINED) == 0
                  && (*reinterpret_cast<const uint8_t*>(dll_base + take->UnwindData) & CHAINED) == 0,
              "neither function has chained unwind info (each is one range)");
        Check(trampoline == reinterpret_cast<uintptr_t>(block) && trampoline_bytes == LOADER_HOOK_BYTES
                  && std::memcmp(block, ENTRY_BYTES.data(), ENTRY_BYTES.size()) == 0,
              "the trampoline is the loader's block for the entry: 32 bytes that start with the entry's own");
      }
    }
    Begin("I-2 (a)");
    plugin.game_started(&api);
    Check(LinesWith(SORT_LINE) == 1 && LinesWith(DIFFERS_LINE) == 0 && LinesWith("soldier pool") == 3
              && plugin.block->rows_changed.load() == 0,
          "the start: the sort line on the game's own sort, no other line of the pool");
    uint32_t locks = 0;
    for (size_t index = 0; index < cases.size(); ++index) {
      if (!only.empty() && cases[index].name != only) {
        continue;
      }
      Begin(("E-2 " + cases[index].name).c_str());
      SetUpPool(SCRIPT_INDICES);
      const Result ours = Run(cases[index].script, ENGINE_SITE, true);
      locks += lock_calls.load();
      Compare("E-2 ", cases[index], game_runs[index], ours);
      if (cases[index].name == PLANTED_CASE) {
        SetUpPool(SCRIPT_INDICES);
        const Result stale = Run(planted, ENGINE_SITE, true);
        Check(stale.units != game_runs[index].units, "control: a planted rebuild that keeps a slot's old word is reported");
      }
    }
    Begin("I-2 (a)");
    Check(locks == 0 && short_run_is(true), "after the start no call takes the game's lock: ours runs");
    if (!only.empty()) {
      std::printf("%s: %d checks, %d failure(s) (-only=%s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures, only.c_str());
      return failures;
    }
    Begin("E-2 K-1");
    RunThreads("E-2 ", 8, 10, 3000, game_counts, true);
    Check(lock_calls.load() == 0, "eight threads through the DLL: the game's lock is never taken");
    // (b): the unlocked mode through the hook's way back.
    Begin("I-2 (b)");
    SetUpPool(SCRIPT_INDICES);
    At<uint8_t>(pool, MODE) = 0;
    Check(Run(short_script, ENGINE_SITE, true).pointers == game_unlocked.pointers && lock_calls.load() == 0,
          "mode byte 0: the game's unlocked path through the way back, the game's pointers");
  }

  // I-2 (c) and (d): one byte of each range, the table word and the object's word changed, before the init (no hook,
  // the range's line) or between the init and the start (the range's line, the start's line, the game's path from
  // then on). The call part runs where the short script does not execute the changed bytes: not for the entry, the
  // unlocked path and the per-thread path. The table word is changed with the object on a copy of the table, so the
  // game's entry still reaches its path.
  static std::array<uint64_t, 4> table_copy = {GAME_THREAD_PATH, 0, 0, 0};
  constexpr size_t TABLE_CASE = soldier_pool::CODE_RANGES.size();
  constexpr size_t OBJECT_CASE = TABLE_CASE + 1;
  for (size_t changed = 0; changed <= OBJECT_CASE; ++changed) {
    char name[32];
    std::snprintf(name, sizeof(name), "I-2 (c) init %zu", changed);
    char range_line[96];
    uintptr_t byte = GAME_TABLE;
    uintptr_t table = reinterpret_cast<uintptr_t>(table_copy.data());
    if (changed < TABLE_CASE) {
      const battle_step::CodeRange& range = soldier_pool::CODE_RANGES[changed];
      byte = range.address + range.length - 1;
      table = GAME_TABLE;
      std::snprintf(range_line, sizeof(range_line), "%s%#x+%#x)", DIFFERS_LINE, range.address, range.length);
    } else {
      std::snprintf(range_line, sizeof(range_line), "%s%#zx+0x8)", DIFFERS_LINE, (changed == TABLE_CASE) ? GAME_TABLE : GAME_POOL);
    }
    const bool calls = (changed >= 3);
    const auto change = [&] {
      if (changed == OBJECT_CASE) {
        At<uint64_t>(pool, 0) = table;
      } else {
        *At8(byte) ^= 1;
      }
    };
    if (changed != OBJECT_CASE) {
      Begin(name);
      const auto [plugin, result] = load(true, -1, change);
      Check(result == 0 && LinesWith(range_line) == 1 && LinesWith("renodx_attila64: soldier pool: not used (DIFFERS)") == 1
                && LinesWith("soldier pool") == 2 && holds_game_bytes(),
            "changed before the init: the range's line, the pool not used, the entry the game's bytes");
      if (plugin.game_started != nullptr) {
        plugin.game_started(&api);
        Check(LinesWith("soldier pool") == 2 && holds_game_bytes() && (!calls || short_run_is(false, table)),
              "the start adds no line of the pool; calls run the game's path");
      }
    }
    std::snprintf(name, sizeof(name), "I-2 (c) (d) start %zu", changed);
    Begin(name);
    const auto [plugin, result] = load(true, -1, nothing);
    Check(result == 0 && LinesWith(APPLIED_LINE) == 1 && *At8(GAME_ENTRY) == 0xe9, "the init puts the hook in");
    if (plugin.game_started == nullptr) {
      continue;
    }
    change();
    plugin.game_started(&api);
    Check(LinesWith(range_line) == 1 && LinesWith(AFTER_START_LINE) == 1 && LinesWith(SORT_LINE) == 0
              && LinesWith(SORT_ADDRESS_LINE) == 0 && plugin.block->rows_changed.load() == 0,
          "changed between the init and the start: the range's line and the start's line, no sort line");
    if (calls) {
      Check(short_run_is(false, table), "from then on every call is the game's path, through the hook");
    }
  }

  // I-2 (e), (f): the row refused by a site of its own, the pool's key 0, the row's key 0.
  Begin("I-2 (e)");
  {
    // A refused site takes out its own group alone: the row is refused once every group is, here by the loader
    // refusing every write of the row; the list sort's windows are written, and so refused, with their own key on.
    refused_patch = [](uintptr_t) { return true; };
    const auto [plugin, result] = load(true, -1, [&ini_path] {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_OBJECT_LIST_SORT, L"1", ini_path.c_str());
    });
    refused_patch = nullptr;
    Check(result == 0 && (plugin.block->rows_refused & RowBit(ROW_GAME_CODE)) != 0 && LinesWith("soldier pool") == 0
              && holds_game_bytes(),
          "the game code row refused (every group of it out): no line of the pool, the entry the game's bytes");
  }
  Begin("I-2 (f)");
  uint32_t rows_applied = 0;
  uint32_t rows_refused = 0;
  std::vector<uint8_t> code_without;
  {
    const auto [plugin, result] = load(true, 0, nothing);
    Check(result == 0 && LinesWith(KEY_LINE) == 1 && LinesWith("soldier pool") == 1 && holds_game_bytes(),
          "the pool's key 0: its one line, the entry the game's bytes");
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Check(LinesWith("soldier pool") == 1 && plugin.block->rows_changed.load() == 0 && short_run_is(false),
            "the pool's key 0: the start adds no line; calls run the game's path");
      rows_applied = plugin.block->rows_applied;
      rows_refused = plugin.block->rows_refused;
      code_without.assign(At8(GAME_LO), At8(image.writable_lo));
    }
    const auto [off, off_result] = load(false, -1, nothing);
    Check(off_result == 0 && (off.block->rows_applied & RowBit(ROW_GAME_CODE)) == 0 && LinesWith("soldier pool") == 0
              && holds_game_bytes(),
          "the row's key 0: no line of the pool, the entry the game's bytes");
  }

  // I-2 (g): the pool's own refusals. Each gives its word, and the rows and every byte of the game's code are those
  // of the run without the pool (the key 0 run above).
  const auto rows_as_without = [&](const Plugin& plugin, uintptr_t changed) {
    if (plugin.game_started == nullptr) {
      return false;
    }
    plugin.game_started(&api);
    if (changed != 0) {
      *At8(changed) ^= 1;
    }
    return plugin.block->rows_applied == rows_applied && plugin.block->rows_refused == rows_refused
           && plugin.block->rows_changed.load() == 0 && (rows_applied & RowBit(ROW_GAME_CODE)) != 0
           && code_without.size() == image.writable_lo - GAME_LO
           && std::memcmp(code_without.data(), At8(GAME_LO), code_without.size()) == 0;
  };
  Begin("I-2 (g)");
  {
    // The first byte behind the site: inside the site's window, where the site check refuses before the code check
    // (which holds the same byte in its first range) is asked.
    const auto [plugin, result] = load(true, -1, [] { *At8(GAME_ENTRY + ENTRY_BYTES.size()) ^= 1; });
    Check(result == 0 && LinesWith("renodx_attila64: soldier pool: not used (NEIGHBOUR)") == 1
              && LinesWith("soldier pool") == 1,
          "a changed window byte: not used (NEIGHBOUR), no code line");
    Check(rows_as_without(plugin, GAME_ENTRY + ENTRY_BYTES.size()), "a changed window byte: the rows and the game's code as without the pool");
  }
  {
    const battle_step::CodeRange& range = soldier_pool::CODE_RANGES[5];
    const uintptr_t byte = range.address + range.length - 1;
    const auto [plugin, result] = load(true, -1, [byte] { *At8(byte) ^= 1; });
    Check(result == 0 && LinesWith("renodx_attila64: soldier pool: not used (DIFFERS)") == 1 && LinesWith(DIFFERS_LINE) == 1,
          "a changed range: not used (DIFFERS) with the range's line");
    Check(rows_as_without(plugin, byte), "a changed range: the rows and the game's code as without the pool");
  }
  {
    // The loader has no code memory left for the pool's hook: the one of the init's hook calls that is the pool's.
    bool found = false;
    for (uint32_t call = 0; !found && call < 8; ++call) {
      const auto [plugin, result] = load(true, -1, [call] { failing_hook_calls = 1u << call; });
      found = result == 0 && LinesWith("renodx_attila64: soldier pool: not used (NO_MEMORY)") == 1;
      if (found) {
        Check(LinesWith("soldier pool") == 1 && holds_game_bytes(), "the loader's page full: not used (NO_MEMORY), one line");
        Check(rows_as_without(plugin, 0), "the loader's page full: the rows and the game's code as without the pool");
      }
    }
    Check(found, "the loader's page full for the pool's hook: not used (NO_MEMORY)");
  }

  // I-2 (h): the probe on stand-ins at the list sort's two entries (the sort bodies are in no range).
  constexpr std::array<SortMode, 4> SORT_MODES = {SORT_STABLE, SORT_TIES_BY_ADDRESS, SORT_NOTHING, SORT_COPIES};
  constexpr std::array<const char*, 4> SORT_NAMES = {"I-2 (h) stable", "I-2 (h) ties by address", "I-2 (h) sorts nothing",
                                                    "I-2 (h) copies an item"};
  for (size_t mode = 0; mode < SORT_MODES.size(); ++mode) {
    Begin(SORT_NAMES[mode]);
    const auto [plugin, result] = load(true, -1, [] {
      WriteJump(GAME_SORT, reinterpret_cast<void*>(&TestSort));
      WriteJump(GAME_SORT_FINISH, reinterpret_cast<void*>(&TestSortFinish));
    });
    Check(result == 0 && LinesWith(APPLIED_LINE) == 1, "the init puts the hook in with another sort at the two entries");
    if (plugin.game_started == nullptr) {
      continue;
    }
    sort_mode = SORT_MODES[mode];
    plugin.game_started(&api);
    const bool free_of_addresses = (SORT_MODES[mode] == SORT_STABLE);
    Check(LinesWith(SORT_LINE) == (free_of_addresses ? 1u : 0u) && LinesWith(SORT_ADDRESS_LINE) == (free_of_addresses ? 0u : 1u)
              && LinesWith(DIFFERS_LINE) == 0 && short_run_is(free_of_addresses),
          free_of_addresses ? "a stable key sort: the sort line, ours runs"
                            : "a sort whose output depends on addresses, or is not the records in key order: its line, "
                              "the game's path");
  }

  // I-2 (j): init without a start, the start, a second start that finds a range changed.
  Begin("I-2 (j)");
  {
    const auto [plugin, result] = load(true, -1, nothing);
    Check(result == 0 && LinesWith(APPLIED_LINE) == 1 && *At8(GAME_ENTRY) == 0xe9 && short_run_is(false),
          "before the game's start the hook is in and every call is the game's path");
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Check(LinesWith(SORT_LINE) == 1 && short_run_is(true), "the start turns ours on");
      plugin.game_started(&api);
      Check(LinesWith(SORT_LINE) == 2 && LinesWith("soldier pool") == 4 && short_run_is(true),
            "a second start of a pool that is on checks again and leaves ours on");
      const battle_step::CodeRange& range = soldier_pool::CODE_RANGES[5];
      *At8(range.address + range.length - 1) ^= 1;
      plugin.game_started(&api);
      Check(LinesWith(DIFFERS_LINE) == 1 && LinesWith(AFTER_START_LINE) == 1 && short_run_is(false),
            "a later start that finds a range changed: its two lines, the game's path from then on");
      *At8(range.address + range.length - 1) ^= 1;
      plugin.game_started(&api);
      Check(LinesWith(SORT_LINE) == 2 && LinesWith("soldier pool") == 6 && short_run_is(false),
            "no later start turns the pool on again, and it prints no line");
    }
  }

  // I-2 (k): another writer at the entry between the init and the start (here: the game's own bytes back).
  Begin("I-2 (k)");
  {
    const auto [plugin, result] = load(true, -1, nothing);
    Check(result == 0 && LinesWith(APPLIED_LINE) == 1 && *At8(GAME_ENTRY) == 0xe9, "the init puts the hook in");
    if (plugin.game_started != nullptr) {
      std::array<uint8_t, ENTRY_BYTES.size()> hook_bytes;
      std::memcpy(hook_bytes.data(), At8(GAME_ENTRY), hook_bytes.size());
      std::memcpy(At8(GAME_ENTRY), ENTRY_BYTES.data(), ENTRY_BYTES.size());
      FlushInstructionCache(GetCurrentProcess(), At8(GAME_ENTRY), ENTRY_BYTES.size());
      plugin.game_started(&api);
      Check(LinesWith(SITE_CHANGED_LINE) == 1 && LinesWith(SORT_LINE) == 0 && LinesWith(AFTER_START_LINE) == 0
                && LinesWith("soldier pool") == 3 && plugin.block->rows_changed.load() == 0,
            "the entry's bytes changed between the init and the start: the site's line, no sort line, no other line");
      std::memcpy(At8(GAME_ENTRY), hook_bytes.data(), hook_bytes.size());
      FlushInstructionCache(GetCurrentProcess(), At8(GAME_ENTRY), ENTRY_BYTES.size());
      Check(short_run_is(false), "with the hook's bytes back the pool is still off: every call is the game's path");
    }
  }

  // I-2 (l): the game code row in with Faster Game CPU Code 0 and no key of the pool's: off, with its own line.
  Begin("I-2 (l)");
  {
    const auto [plugin, result] = load(true, -1, [&ini_path] {
      WritePrivateProfileStringW(INI_VALUES_SECTION, INI_FASTER_GAME_CODE, L"0", ini_path.c_str());
    });
    Check(result == 0 && (plugin.block->rows_applied & RowBit(ROW_GAME_CODE)) != 0 && LinesWith(ROW_KEY_LINE) == 1
              && LinesWith("soldier pool") == 1 && holds_game_bytes(),
          "Faster Game CPU Code 0: the pool's one line, the entry the game's bytes");
    if (plugin.game_started != nullptr) {
      plugin.game_started(&api);
      Check(LinesWith("soldier pool") == 1 && short_run_is(false),
            "Faster Game CPU Code 0: the start adds no line; calls run the game's path");
    }
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
