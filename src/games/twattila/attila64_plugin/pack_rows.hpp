/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>

#include "../prefetch.hpp"
#include "battle_step.hpp"
#include "loader_api.h"
#include "node_clears.hpp"
#include "sites.h"
#include "soldier_runs.hpp"
#include "trampoline.hpp"

// "Soldier Pack on Several Cores" (value key PackRows): the game's loop that gives every listed soldier part its place
// in the animation texture, with the memory work on the pool's threads (node_clears.hpp) and the same bytes.
//
// The game's function takes a list of parts, a texture and a cursor. For each part from the cursor on it looks at the
// part's animation: placed already in this generation and this texture, it takes that place; else the animation gets the
// next free bones of the texture's current row, or of the next row, one record is pushed, and the animation's three
// words are written. Then the part's two words are written. It stops when the rows are used up (that part is not
// consumed), and uploads the records' bones. The loop waits for memory nearly all of its time. Here:
//   gather      pool, or main when it would wait   the part, its animation and its record word into a ring; the
//                                                  animation's memory by prefetch only
//   place       main only, in list order           the game's loop word for word, on live memory; the place's float bits
//                                                  into the ring
//   write back  pool, or main                      the part's two words from the ring
//   upload      the game's own function, called with its end at the cursor: its loop is then skipped
//
// The method is the 32-bit add-on's (../animation_rows.hpp: blocks of 512, a ring of 64, claims, check mode). Prefetching
// through two pointers from a compact array: Ainsworth and Jones, "Software Prefetching for Indirect Memory Accesses",
// CGO 2017. A waiting thread does work itself: oneTBB's rule (node_clears.hpp).
//
// Rules (each has a wrong build in the tests):
// - R1 a block is written back only after main has published it; `stopped` is read before `placed`.
// - R2 a slot takes a new block only when its old block is written back to its end.
// - R3 a part that found no row is not consumed: no write, no cursor step.
// - R4 every gather and write-back has ended when the hook returns; nobody writes a part's two words after that. The next
//   call can hold the same part with another place, and the views and the soldier runs row read the words at once.
// - R5 what was gathered for later blocks serves the next call only when that call goes on with the same list right where
//   this one stopped, in the same generation, from the frame's own loop. Else the ring is emptied: both flags of every
//   slot, since block numbers start at 0 again and an old `written` would free a slot that is not written back yet.
// - R6 a block that is gathered already is passed over before the slot is tested: the other way round locks up.
// - R7 when main needs a block it takes every open gather up to it, not only its own.
// - R8 a gather looks at `closing` every 64 parts; a block left half done counts as not gathered.
// - R9 main never waits for a wake or for a piece nobody has claimed, only for one a helper is in.
// - R10 a claim is one compare-exchange, all its conditions read before it (never a fetch-add), and nothing stands between
//   the claim and the work.
// - R11 a call inside the upload (the game can run any of its tasks on main there) first ends the outer job; the inner
//   call is the game's own function.
//
// Why the pool may read ahead: a part's animation and record word are written by the function that builds the list alone,
// and main has waited for it before the loop. An animation's words are main's: a helper never reads them and never
// follows a pointer the game might not reach. The same part twice in one call gets the same words from both writers (the
// second time its animation is placed already), so the write-backs need no order.
//
// Waiting: a helper that loses its core inside a piece makes main wait until it runs again. Main cannot do that piece
// itself (a late helper would write over a later call's place), so the thread needs a core: PackRowsWaitArm.
//
// Check mode (PackRows 2): each call runs ours without the upload, keeps what it wrote, puts the memory back in reverse
// order, runs the game's whole function and compares every byte. The game goes on with its own result, so the check
// cannot change the picture; the first difference is logged and ends the row. The record list keeps the buffer it grew
// into (the game's push has freed the old one): only its count goes back to 0.
namespace twattila::attila64_plugin::pack_rows {

using battle_step::At;

using PackFn = bool(ATTILA64_GAME_CALL*)(void* self, void* context, bool flag, void* list, uint32_t first,
                                         uint32_t* cursor, uint32_t count, uint32_t* written) noexcept;
using PushFn = void(ATTILA64_GAME_CALL*)(void* records, const void* record) noexcept;
using RowsFn = uint32_t(ATTILA64_GAME_CALL*)(void* texture) noexcept;

inline constexpr uint32_t PACK = 0x3416d50;
inline constexpr uint32_t RECORD_PUSH = 0x34f37c0;
// The frame's own loop over the whole list; its other callers pack single views' ranges.
inline constexpr uintptr_t PREPARE_RETURN = 0x33f560c;
// The game's bone cache (the function's first argument).
inline constexpr size_t CACHE_TEXTURE_COUNT = 4;
inline constexpr size_t CACHE_TEXTURES = 8;
inline constexpr size_t CACHE_ROW_BONES = 0x10;
inline constexpr size_t CACHE_ROW_PLACES = 0x14;
inline constexpr size_t CACHE_RECORDS = 0x20;  // {capacity, count, records}
inline constexpr size_t CACHE_GENERATION = 0x30;
inline constexpr size_t TEXTURE_ROWS_SLOT = 0xd8 / sizeof(void*);
inline constexpr size_t LIST_COUNT = 4;
inline constexpr size_t LIST_PARTS = 8;
// A soldier part.
inline constexpr size_t PART_TEXTURE = 0x6c;
inline constexpr size_t PART_ANIMATION = 0x70;
inline constexpr size_t PART_RECORD_WORD = 0x80;
inline constexpr size_t PART_PLACE = 0xb8;  // a float
// Its animation.
inline constexpr size_t ANIMATION_BONES = 4;
inline constexpr size_t ANIMATION_SECOND = 0x10;  // not 0: need / 12 + 1 bones more
inline constexpr size_t ANIMATION_GENERATION = 0x18;
inline constexpr size_t ANIMATION_TEXTURE = 0x1c;
inline constexpr size_t ANIMATION_PLACE = 0x20;
inline constexpr uint32_t NO_PLACE = 0xffffffff;

// The 32-bit form's sizes.
inline constexpr uint32_t BLOCK_PARTS = 512;
inline constexpr uint32_t RING_SLOTS = 64;
inline constexpr uint32_t GATHER_AHEAD = 48;  // blocks in front of main's
inline constexpr uint32_t MIN_PARTS = 2048;
inline constexpr uint32_t STOP_TEST_PARTS = 64;  // R8
// The gather's prefetches: a part this far ahead, its animation half as far.
inline constexpr uint32_t GATHER_PART_AHEAD = 16;
inline constexpr uint32_t GATHER_ANIMATION_AHEAD = 8;
inline constexpr uint32_t WRITE_AHEAD = 16;
// Ours: main's waits. A piece takes 3 to 12 us, so a longer wait means its thread has no core; SwitchToThread helps only
// a thread that waits for main's own core.
inline constexpr int64_t LEND_AFTER_US = 20;
inline constexpr int64_t YIELD_AFTER_US = 2000;
inline constexpr int64_t LONG_JOIN_US = 500;

// Test keys of [Attila64Plugin].
inline constexpr wchar_t INI_WAIT_ARM[] = L"PackRowsWaitArm";
inline constexpr wchar_t INI_KEEP[] = L"PackRowsKeep";
inline constexpr wchar_t INI_TIMES[] = L"PackRowsTimes";
// What main does about a helper without a core. Each holds the one before.
enum WaitArm : uint32_t {
  WAIT_ONLY = 1,  // nothing
  // Main lends its priority: Windows' own rule for the owner of a critical section (Microsoft Learn, "Priority
  // Inversion"; Sha, Rajkumar and Lehoczky, "Priority Inheritance Protocols", IEEE Trans. Computers 39(9), 1990), here for
  // a wait Windows cannot see. As there it goes to the thread that holds the piece and ends with the piece: a helper that
  // only looks for work never has it. Ours: two steps above main's own priority, since the threads in the way have main's.
  WAIT_LEND = 2,
  WAIT_RAISED = 3,  // the pool's threads one step higher for good
};
inline constexpr WaitArm WAIT_ARM_DEFAULT = WAIT_LEND;

// The game code this rests on: the function behind the hook's bytes and its record push, both without the places where
// others write (CheckGameCode tests those), its three callers' loops and the upload's multiply.
inline constexpr std::array<battle_step::CodeRange, 8> CODE_RANGES = {{
    {.address = PACK + 5, .length = 0x8b, .hash = 0x88b395456510524d},
    {.address = 0x3416de7, .length = 0x761, .hash = 0x0f2c2fc1058704dc},
    {.address = RECORD_PUSH, .length = 0x36, .hash = 0x73e73254a2b7db29},
    {.address = 0x34f37fd, .length = 0x136, .hash = 0xd157a0cb530c8eaa},
    {.address = 0x33f5500, .length = 0x163, .hash = 0x036232757071db21},
    {.address = 0x33f5670, .length = 0xe5, .hash = 0x0ae71c386cd96768},
    {.address = 0x33f69b0, .length = 0x442, .hash = 0x35522dd38192309d},
    {.address = 0x3051870, .length = 0x289, .hash = 0xdadda0f3c00cc227},
}};
// PerfFix's prefetch block: a jump over the loop's first two instructions, or behind the first.
inline constexpr uint32_t LOOP_TOP = 0x3416de0;
inline constexpr std::array<uint8_t, 7> LOOP_TOP_BYTES = {0x89, 0xc0, 0x48, 0x8b, 0x4c, 0x24, 0x58};
inline constexpr uint32_t LOOP_TOP_SECOND = 2;

// Why a call was the game's own; the check mode's line names them.
enum Reason : uint32_t {
  REASON_NONE,
  REASON_THREAD,
  REASON_NESTED,
  REASON_FORCED,
  REASON_AT_END,
  REASON_FEW,
  REASON_PAST_LIST,
  REASON_TEXTURE,
  REASON_RECORDS,
  REASON_NO_ROWS,
  REASON_CHECK_SIZE,
  REASON_BAD_PART,
  REASON_COUNT
};

inline constexpr std::array<const char*, REASON_COUNT> REASON_WORDS = {
    "", "another thread", "inside a call", "forced", "at the end", "few parts", "end past the list", "texture", "records",
    "no rows", "too big to check", "no animation"};

struct Record {
  uint32_t row = 0;
  uint32_t used = 0;
  void* animation = nullptr;
  void* word = nullptr;
};
static_assert(sizeof(Record) == 24);

// A slot's block number + 1 (0: none).
struct alignas(64) SlotFlag {
  std::atomic<uint32_t> block = 0;
};
struct PartEntry {
  uint8_t* part = nullptr;
  void* word = nullptr;
};
struct Ring {
  std::array<SlotFlag, RING_SLOTS> gathered = {};
  std::array<SlotFlag, RING_SLOTS> written = {};
  alignas(64) std::array<std::array<uint8_t*, BLOCK_PARTS>, RING_SLOTS> animations = {};
  alignas(64) std::array<std::array<uint32_t, BLOCK_PARTS>, RING_SLOTS> places = {};
  alignas(64) std::array<std::array<PartEntry, BLOCK_PARTS>, RING_SLOTS> parts = {};
};
static Ring ring;

// The fields up to `stop` are written while no helper is inside and read after `open` (acquire); `stop` before
// `stopped`. The claim counters and flags each have a value and an order of their own, hence no lock (node_clears.hpp).
struct Job {
  uint8_t* const* list = nullptr;
  uint32_t base = 0;  // block 0's first part
  uint32_t count = 0;  // the list's end for this call
  uint32_t blocks = 0;
  uint32_t start = 0;  // the cursor at this call's entry
  uint32_t texture = 0;
  uint32_t stop = 0;  // the first part main did not place
  alignas(64) std::atomic<uint32_t> next_gather = 0;
  alignas(64) std::atomic<uint32_t> next_write = 0;
  alignas(64) std::atomic<uint32_t> placed = 0;  // parts in front of it are placed
  std::atomic<uint32_t> main_block = 0;
  std::atomic<bool> stopped = false;  // main's loop is over
  std::atomic<bool> closing = false;  // no gather any more
  // Enter and leave: a helper sets its flag and then reads `open`; main clears `open` and then reads the flags. All four
  // are seq_cst (worker_pool.hpp JoinRule::ENTERED), so either the helper finds the job shut or main waits for it.
  alignas(64) std::atomic<bool> open = false;
};
static Job job;
struct alignas(64) Helper {
  std::atomic<bool> inside = false;
  // Set in front of a claim, so that main sees it once it sees the claim; cleared behind the piece.
  std::atomic<bool> has_piece = false;
  // Main's loan. Main raises the thread and then sets it, the helper goes back to normal and then clears it: whichever
  // comes last, a raised helper finds it set at its next look, or main does at the job's end.
  std::atomic<bool> lent = false;
};
static std::array<Helper, node_clears::POOL_THREADS_CAP> helpers;

// Which call the ring's later blocks were gathered for (R5).
struct KeepKey {
  const void* cache = nullptr;
  const void* list = nullptr;
  const void* parts = nullptr;
  uint32_t count = 0;
  uint32_t generation = 0;
  uint32_t next = 0;
  [[nodiscard]] bool operator==(const KeepKey&) const = default;
};

// The test seam's places (State::pause), each with the block it is at; WAKE and ENTER with the helper's index.
enum PausePoint : uint32_t { PAUSE_GATHER, PAUSE_PLACE, PAUSE_WRITE, PAUSE_ENTER, PAUSE_WAKE };

// Main's, but for what a helper reads: `helper_count`, written while no job is open and read behind `open`, and `pause`.
struct State {
  std::atomic<DWORD> main_tid = 0;  // the game's main thread, once the row runs; 0: every call is the game's
  std::atomic<bool> start_pending = false;  // the code check held at init and no game start has taken it yet
  PackFn game = nullptr;
  uint32_t helper_count = 0;
  bool in_call = false;
  bool check = false;  // PackRows 2
  bool keep = false;
  bool times_on = false;
  WaitArm wait_arm = WAIT_ARM_DEFAULT;
  uint32_t min_parts = MIN_PARTS;
  uint32_t list_ahead = 64;  // main's prefetches in the ring and of the animations: the 32-bit form's
  uint32_t animation_ahead = 32;
  const LoaderApi* loader = nullptr;
  int64_t frequency = 0;   // QPC ticks a second
  int64_t lend_after = 0;  // QPC ticks
  int64_t yield_after = 0;
  int64_t long_join = 0;
  bool nested = false;  // a call came inside this one
  KeepKey key;
  // The tests' seam, nullptr in the DLL.
  void (*pause)(PausePoint point, uint32_t block) = nullptr;
};
static State state;

// The test key PackRowsTimes, one line per TIMES_CALLS calls of ours; also the bench's.
inline constexpr uint32_t TIMES_CALLS = 4096;
struct Times {
  uint64_t calls = 0;
  uint64_t parts = 0;
  int64_t loop = 0;  // QPC ticks: the hook's entry to the upload, the waits in it included
  int64_t wait = 0;  // for a block a helper is gathering
  int64_t join = 0;  // from the upload's end to the last helper's leaving
  int64_t longest_join = 0;
  uint64_t long_joins = 0;
  uint64_t lends = 0;
};
static Times times;

// The check mode's memory, made at the row's start; a longer call runs unchecked as the game's own.
inline constexpr uint32_t CHECK_PARTS = 1u << 20;
struct PartWords {
  uint32_t texture = 0;
  uint32_t place = 0;
  [[nodiscard]] bool operator==(const PartWords&) const = default;
};
using AnimationWords = std::array<uint32_t, 3>;  // generation, texture, place
static_assert(ANIMATION_TEXTURE == ANIMATION_GENERATION + 4 && ANIMATION_PLACE == ANIMATION_GENERATION + 8);
struct Placement {
  uint8_t* animation = nullptr;
  AnimationWords before = {};
  AnimationWords ours = {};
};
struct CheckMemory {
  std::array<PartWords, CHECK_PARTS> parts_before;
  std::array<PartWords, CHECK_PARTS> parts_ours;
  std::array<Placement, CHECK_PARTS> placements;
  std::array<Record, CHECK_PARTS> records;
};
// The check mode's totals, one line per TIMES_CALLS calls and at a difference.
struct Check {
  CheckMemory* memory = nullptr;
  uint64_t calls = 0;
  uint64_t parts = 0;
  std::array<std::atomic<uint64_t>, REASON_COUNT> game_calls = {};
};
static Check check;

// The test key PackRowsViews, in the check mode only: which views' lists are drawn and which are packed, one line per
// VIEWS_MS. The scene node keeps the list ordered by view type and each type's range in it; the pack's cache is a part
// of the node. A type with rows and packed parts that nobody drew is work for nothing.
inline constexpr wchar_t INI_VIEWS[] = L"PackRowsViews";
inline constexpr uint64_t VIEWS_MS = 10000;
inline constexpr uintptr_t VIEW_PACK_RETURN = 0x33f6d11;  // the scene node's pack of one view's range
inline constexpr size_t NODE_CACHE = 0xe18;
inline constexpr size_t NODE_RANGE_FIRST = 0x150;  // per view type
inline constexpr size_t NODE_RANGE_END = 0x1ac;
inline constexpr uint32_t VIEW_TYPES = 23;
// The view type of a view's pass kind, as the scene node's code picks it (0x33f6a1a .. 0x33f6abd and its two tables at
// 0x3c52870 and 0x3c52778). Kind 0's comes from two more virtuals of the view.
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
struct ViewRows {
  uint32_t drawn = 0;  // views of the type the scene node was drawn for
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

static_assert(std::is_trivially_destructible_v<Ring> && std::is_trivially_destructible_v<Job>
              && std::is_trivially_destructible_v<State> && std::is_trivially_destructible_v<Check>);

// Into this core's cache with the right to write it. An instruction of its own: without the CPU flag the compiler's
// builtin makes it a read prefetch, and every 64-bit CPU Windows 10 runs on has it.
static void PrefetchForWrite(const void* address) noexcept {
#if defined(PACK_ROWS_READ_PREFETCH)  // a bench arm
  PrefetchRead(address);
#else
  __asm__ volatile("prefetchw %0" : : "m"(*static_cast<const char*>(address)));
#endif
}

[[nodiscard]] static int64_t Now() noexcept {
  LARGE_INTEGER now = {};
  QueryPerformanceCounter(&now);
  return now.QuadPart;
}

// Gathers the next block that is open, if there is one and its slot is free. The pool's threads and main alike; `helper`:
// nullptr for main.
[[nodiscard]] static bool TryGather(Helper* helper) noexcept {
  uint32_t block = job.next_gather.load(std::memory_order_acquire);
  for (;;) {
    if (job.closing.load(std::memory_order_acquire) || block >= job.blocks
        || block >= job.main_block.load(std::memory_order_relaxed) + GATHER_AHEAD) {
      return false;
    }
    const uint32_t slot = block % RING_SLOTS;
    const bool gathered = ring.gathered[slot].block.load(std::memory_order_acquire) == block + 1;
    if (!gathered && block >= RING_SLOTS
        && ring.written[slot].block.load(std::memory_order_acquire) != block - RING_SLOTS + 1) {
      return false;
    }
    if (helper != nullptr) {
      helper->has_piece.store(true, std::memory_order_relaxed);
    }
    if (!job.next_gather.compare_exchange_strong(block, block + 1, std::memory_order_acq_rel, std::memory_order_acquire)) {
      continue;
    }
    if (!gathered) break;
    ++block;
  }
  if (state.pause != nullptr) {
    state.pause(PAUSE_GATHER, block);
  }
  const uint32_t slot = block % RING_SLOTS;
  uint8_t** const animations = ring.animations[slot].data();
  PartEntry* const parts = ring.parts[slot].data();
  const uint32_t first = job.base + (block * BLOCK_PARTS);
  const uint32_t parts_here = std::min(BLOCK_PARTS, job.count - first);
  for (uint32_t index = 0; index < parts_here; ++index) {
    if (index % STOP_TEST_PARTS == 0 && job.closing.load(std::memory_order_relaxed)) return true;
    const uint32_t left = job.count - first - index;
    if (left > GATHER_PART_AHEAD) {
      const auto* ahead = reinterpret_cast<const char*>(job.list[first + index + GATHER_PART_AHEAD]);
      PrefetchRead(ahead + PART_ANIMATION);
      PrefetchRead(ahead + PART_RECORD_WORD);
    }
    if (left > GATHER_ANIMATION_AHEAD) {
      if (uint8_t* ahead = job.list[first + index + GATHER_ANIMATION_AHEAD]; ahead != nullptr) {
        const char* animation = At<const char*>(ahead, PART_ANIMATION);
        PrefetchRead(animation + ANIMATION_BONES);
        PrefetchRead(animation + ANIMATION_PLACE + sizeof(uint32_t) - 1);
      }
    }
    // Main stops at a part or an animation that is not there, if it gets that far.
    uint8_t* part = job.list[first + index];
    animations[index] = ((part != nullptr) ? At<uint8_t*>(part, PART_ANIMATION) : nullptr);
    parts[index] = {.part = part, .word = ((part != nullptr) ? At<void*>(part, PART_RECORD_WORD) : nullptr)};
  }
  ring.gathered[slot].block.store(block + 1, std::memory_order_release);
  return true;
}

// Writes the next placed block back, if there is one. The pool's threads and main alike; `helper`: nullptr for main.
[[nodiscard]] static bool TryWriteBack(Helper* helper) noexcept {
  uint32_t block = job.next_write.load(std::memory_order_acquire);
  uint32_t first = 0;
  uint32_t end = 0;
  uint32_t block_first = 0;
  uint32_t block_end = 0;
  do {
    const bool stopped = job.stopped.load(std::memory_order_acquire);
    const uint32_t placed = (stopped ? job.stop : job.placed.load(std::memory_order_acquire));
    block_first = job.base + (block * BLOCK_PARTS);
    if (block >= job.blocks || block_first >= placed) return false;
    block_end = block_first + std::min(BLOCK_PARTS, job.count - block_first);
    first = std::max(job.start, block_first);
    end = std::min(block_end, placed);
    if (first >= end || (!stopped && end != block_end)) return false;
    if (helper != nullptr) {
      helper->has_piece.store(true, std::memory_order_relaxed);
    }
  } while (!job.next_write.compare_exchange_strong(block, block + 1, std::memory_order_acq_rel, std::memory_order_acquire));
  if (state.pause != nullptr) {
    state.pause(PAUSE_WRITE, block);
  }
  const uint32_t slot = block % RING_SLOTS;
  const PartEntry* const parts = ring.parts[slot].data();
  const uint32_t* const places = ring.places[slot].data();
  const uint32_t last_index = end - block_first;
  for (uint32_t index = first - block_first; index < last_index; ++index) {
    if (index + WRITE_AHEAD < last_index) {
      PrefetchForWrite(parts[index + WRITE_AHEAD].part + PART_TEXTURE);
      PrefetchForWrite(parts[index + WRITE_AHEAD].part + PART_PLACE);
    }
    // Relaxed atomics: another writer may store the same two values (the same part twice in the call).
    uint8_t* part = parts[index].part;
    std::atomic_ref(At<uint32_t>(part, PART_TEXTURE)).store(job.texture, std::memory_order_relaxed);
    std::atomic_ref(At<uint32_t>(part, PART_PLACE)).store(places[index], std::memory_order_relaxed);
  }
  if (end == block_end) {
    ring.written[slot].block.store(block + 1, std::memory_order_release);
  }
  return true;
}

// A pool thread after a wake (node_clears.hpp State::help). It leaves as soon as main's loop is over and nothing is open,
// so that no helper spins beside the upload.
static void Help(uint32_t thread_index) noexcept {
  if (state.pause != nullptr) {
    state.pause(PAUSE_WAKE, thread_index);
  }
  Helper& helper = helpers[thread_index];
  helper.inside.store(true, std::memory_order_seq_cst);
  if (state.pause != nullptr) {
    state.pause(PAUSE_ENTER, thread_index);
  }
  // The count is a test's and the bench's way to fewer helpers; main waits for every thread that may have seen `open`.
  if (job.open.load(std::memory_order_seq_cst) && thread_index < state.helper_count) {
    for (;;) {
      // Read first: what main placed before it is then seen by the two tries.
      const bool stopped = job.stopped.load(std::memory_order_acquire);
      const bool worked = TryWriteBack(&helper) || TryGather(&helper);
      if (helper.has_piece.load(std::memory_order_relaxed)) {
        helper.has_piece.store(false, std::memory_order_relaxed);
      }
      // With main's loop over it stays until Close takes it back: main waits for this thread there.
      if (!stopped && helper.lent.load(std::memory_order_acquire)) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
        helper.lent.store(false, std::memory_order_release);
      }
      if (worked) continue;
      if (stopped) break;
      _mm_pause();
    }
  }
  helper.inside.store(false, std::memory_order_seq_cst);
}

// One turn of main's wait for a piece a helper is in (`awaited`: Helper::has_piece), or for a helper to leave
// (Helper::inside: it then has to run, piece or not); `since`: 0 at the wait's start.
static void WaitForHelper(std::atomic<bool> Helper::* awaited, int64_t* since) noexcept {
  _mm_pause();
  const int64_t now = Now();
  if (*since == 0) {
    *since = now;
    return;
  }
  if (state.wait_arm == WAIT_LEND && now - *since >= state.lend_after) {
    for (uint32_t index = 0; index < node_clears::state.pool_threads; ++index) {
      Helper& helper = helpers[index];
      if (helper.lent.load(std::memory_order_acquire) || !(helper.*awaited).load(std::memory_order_relaxed)) continue;
      SetThreadPriority(node_clears::state.threads[index], THREAD_PRIORITY_HIGHEST);
      helper.lent.store(true, std::memory_order_release);
      ++times.lends;
    }
  }
  if (now - *since >= state.yield_after) {
    SwitchToThread();
  }
}

// Ends the open job, if there is one: main takes what nobody has claimed and waits for the helpers inside. After it no
// helper touches the game's memory.
static void Close() noexcept {
  if (!job.open.load(std::memory_order_relaxed)) return;
  job.closing.store(true, std::memory_order_release);
  while (TryWriteBack(nullptr)) {
  }
  job.open.store(false, std::memory_order_seq_cst);
  // Every pool thread, also one the count leaves out: it may have seen the open job and not looked at the count yet.
  for (uint32_t index = 0; index < node_clears::state.pool_threads; ++index) {
    int64_t since = 0;
    while (helpers[index].inside.load(std::memory_order_seq_cst)) {
      WaitForHelper(&Helper::inside, &since);
    }
  }
  for (uint32_t index = 0; index < node_clears::state.pool_threads; ++index) {
    if (!helpers[index].lent.exchange(false, std::memory_order_acq_rel)) continue;
    SetThreadPriority(node_clears::state.threads[index], THREAD_PRIORITY_NORMAL);
  }
}

// A scene node is about to be drawn for `view` (hooks.hpp ViewDrawEntry, while `views.on`).
static void NoteView(void* view, uint32_t kind) noexcept {
  if (GetCurrentThreadId() != state.main_tid.load(std::memory_order_relaxed)) return;
  uint32_t type = ((kind < VIEW_TYPE_OF_KIND.size()) ? VIEW_TYPE_OF_KIND[kind] : VIEW_TYPE_OTHER);
  if (kind == 0) {
    using IndexFn = uint32_t(ATTILA64_GAME_CALL*)(void* view) noexcept;
    type = battle_step::Slot<IndexFn>(view, VIEW_INDEX_SLOT)(view) + 1
           - battle_step::Slot<IndexFn>(view, VIEW_FIRST_INDEX_SLOT)(view);
  }
  if (type < VIEW_TYPES) {
    ++views.types[type].drawn;
  }
}

// A pack call of a scene node over the list's parts [first, end), main's thread; the line when it is due.
static void NotePack(const void* cache, uint32_t first, uint32_t end, uintptr_t return_address) noexcept {
  if (return_address != PREPARE_RETURN && return_address != VIEW_PACK_RETURN) return;
  const auto* node = static_cast<const uint8_t*>(cache) - NODE_CACHE;
  const auto range_word = [node](size_t offset, uint32_t type) {
    return *reinterpret_cast<const uint32_t*>(node + offset + (type * sizeof(uint32_t)));
  };
  views.frames += ((first == 0 && return_address == PREPARE_RETURN) ? 1 : 0);
  for (uint32_t type = 0; type < VIEW_TYPES; ++type) {
    const uint32_t type_first = std::max(first, range_word(NODE_RANGE_FIRST, type));
    const uint32_t type_end = std::min(end, range_word(NODE_RANGE_END, type));
    if (type_first >= type_end) continue;
    ++views.types[type].calls;
    views.types[type].parts += type_end - type_first;
  }
  const uint64_t now = GetTickCount64();
  if (views.since == 0) {
    views.since = now;
  }
  if (now - views.since < VIEWS_MS) return;
  std::array<char, 1200> words = {};
  size_t length = 0;
  for (uint32_t type = 0; type < VIEW_TYPES; ++type) {
    const ViewRows& rows = views.types[type];
    const uint32_t range_first = range_word(NODE_RANGE_FIRST, type);
    const uint32_t range_end = range_word(NODE_RANGE_END, type);
    if (rows.drawn == 0 && rows.calls == 0 && range_first == range_end) continue;
    length += static_cast<size_t>(std::snprintf(words.data() + length, words.size() - length, " | %u: %u, %u-%u, %u, %llu", type,
                                                rows.drawn, range_first, range_end, rows.calls,
                                                static_cast<unsigned long long>(rows.parts)));
    if (length >= words.size()) break;
  }
  state.loader->log("renodx_attila64: pack rows: views in %llu ms, %u frames (type: drawn, rows now, pack calls, parts)%s",
                    static_cast<unsigned long long>(now - views.since), views.frames, words.data());
  views = {.on = true, .since = now};
}

// The hook's body, reached by a tail call (hooks.hpp PackEntry): its return address is the game's. A call the row does
// not take leaves by a tail call too; else this frame stays while the game's upload runs.
static ATTILA64_GAME_CALL bool Run(void* self, void* context, bool flag, void* list, uint32_t texture, uint32_t* cursor,
                                   uint32_t end, uint32_t* written) {
  const auto return_address = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
  const uint32_t first = *cursor;
  uint32_t* const records = &At<uint32_t>(self, CACHE_RECORDS);
  uint32_t row_limit = 0;
  Reason reason = REASON_NONE;
  if (GetCurrentThreadId() != state.main_tid.load(std::memory_order_relaxed)) {
    reason = REASON_THREAD;
  } else if (state.in_call) {
    reason = REASON_NESTED;
    state.nested = true;
    Close();
  } else if (flag) {
    reason = REASON_FORCED;
  } else if (first >= end) {
    reason = REASON_AT_END;
  } else if (end - first < state.min_parts) {
    reason = REASON_FEW;
  } else if (end > At<uint32_t>(list, LIST_COUNT)) {
    reason = REASON_PAST_LIST;
  } else if (texture >= At<uint32_t>(self, CACHE_TEXTURE_COUNT)) {
    reason = REASON_TEXTURE;
  } else if (records[1] != 0) {
    reason = REASON_RECORDS;
  } else if (state.check && end - first > CHECK_PARTS) {
    reason = REASON_CHECK_SIZE;
  } else {
    void* const texture_object = At<void**>(self, CACHE_TEXTURES)[texture];
    row_limit = std::min(battle_step::Slot<RowsFn>(texture_object, TEXTURE_ROWS_SLOT)(texture_object), end - first);
    if (row_limit == 0) {
      reason = REASON_NO_ROWS;
    }
  }
  if (reason != REASON_NONE) {
    if (state.check) {
      check.game_calls[reason].fetch_add(1, std::memory_order_relaxed);
      if (views.on && reason != REASON_THREAD) {
        NotePack(self, first, end, return_address);
      }
    } else if (reason == REASON_FEW && return_address == PREPARE_RETURN) {
      // The list's last parts: a refused map leaves an empty window here too (below).
      const bool result = state.game(self, context, flag, list, texture, cursor, end, written);
      if (!result) {
        *cursor = 0;
      }
      return result;
    }
    [[clang::musttail]] return state.game(self, context, flag, list, texture, cursor, end, written);
  }
  state.in_call = true;
  state.nested = false;
  const int64_t entered = (state.times_on ? Now() : 0);

  const uint32_t generation = At<uint32_t>(self, CACHE_GENERATION);
  const KeepKey key = {.cache = self,
                       .list = list,
                       .parts = At<const void*>(list, LIST_PARTS),
                       .count = end,
                       .generation = generation,
                       .next = first};
  const bool go_on = state.keep && return_address == PREPARE_RETURN && key == state.key;
  if (!go_on) {
    for (uint32_t slot = 0; slot < RING_SLOTS; ++slot) {
      ring.gathered[slot].block.store(0, std::memory_order_relaxed);
      ring.written[slot].block.store(0, std::memory_order_relaxed);
    }
    job.list = At<uint8_t* const*>(list, LIST_PARTS);
    job.base = first;
    job.count = end;
    job.blocks = (end - first + BLOCK_PARTS - 1) / BLOCK_PARTS;
  }
  uint8_t* const* const list_parts = job.list;
  const auto part_words = [](uint8_t* part) {
    return PartWords{.texture = At<uint32_t>(part, PART_TEXTURE), .place = At<uint32_t>(part, PART_PLACE)};
  };
  uint32_t placements = 0;
  for (uint32_t index = first; state.check && index < end; ++index) {
    if (uint8_t* part = list_parts[index]; part != nullptr) {
      check.memory->parts_before[index - first] = part_words(part);
    }
  }
  uint32_t block = (first - job.base) / BLOCK_PARTS;
  uint32_t next_gather = block;
  while (go_on && next_gather < job.next_gather.load(std::memory_order_relaxed)
         && ring.gathered[next_gather % RING_SLOTS].block.load(std::memory_order_relaxed) == next_gather + 1) {
    ++next_gather;
  }
  job.start = first;
  job.texture = texture;
  job.next_gather.store(next_gather, std::memory_order_relaxed);
  job.next_write.store(block, std::memory_order_relaxed);
  job.placed.store(first, std::memory_order_relaxed);
  job.main_block.store(block, std::memory_order_relaxed);
  job.stopped.store(false, std::memory_order_relaxed);
  job.closing.store(false, std::memory_order_relaxed);
  job.open.store(true, std::memory_order_seq_cst);
  node_clears::state.phase.fetch_add(1, std::memory_order_release);
  WakeByAddressAll(&node_clears::state.phase);

  const uint32_t row_bones = At<uint32_t>(self, CACHE_ROW_BONES);
  const uint32_t row_places = At<uint32_t>(self, CACHE_ROW_PLACES);
  uint32_t row = 0;
  uint32_t used = 0;
  uint32_t part = first;
  bool stopped = false;
  bool bad_part = false;
  int64_t waited = 0;
  for (; part < end && !stopped; ++block) {
    job.main_block.store(block, std::memory_order_relaxed);
    const uint32_t slot = block % RING_SLOTS;
    int64_t since = 0;
    while (ring.gathered[slot].block.load(std::memory_order_acquire) != block + 1) {
      if ((job.next_gather.load(std::memory_order_acquire) <= block && TryGather(nullptr))
          || TryWriteBack(nullptr)) {
        since = 0;
        continue;
      }
      const int64_t wait_start = (state.times_on ? Now() : 0);
      WaitForHelper(&Helper::has_piece, &since);
      waited += (state.times_on ? Now() - wait_start : 0);
    }
    if (state.pause != nullptr) {
      state.pause(PAUSE_PLACE, block);
    }
    uint8_t* const* const animations = ring.animations[slot].data();
    const PartEntry* const parts = ring.parts[slot].data();
    uint32_t* const places = ring.places[slot].data();
    const uint32_t block_first = job.base + (block * BLOCK_PARTS);
    const uint32_t parts_here = std::min(BLOCK_PARTS, end - block_first);
    uint32_t index = part - block_first;
    for (; index < parts_here; ++index) {
      // Every line is in a helper's cache or on its way: the ring's, then the animation's (its words may straddle two).
      if (index + state.list_ahead < BLOCK_PARTS) {
        PrefetchRead(&animations[index + state.list_ahead]);
      }
      if (index + state.animation_ahead < parts_here) {
        const uint8_t* ahead = animations[index + state.animation_ahead];
        PrefetchForWrite(ahead + ANIMATION_BONES);
        PrefetchForWrite(ahead + ANIMATION_PLACE + sizeof(uint32_t) - 1);
      }
      uint8_t* const animation = animations[index];
      if (animation == nullptr) {
        bad_part = true;
        stopped = true;
        break;
      }
      uint32_t place = At<uint32_t>(animation, ANIMATION_PLACE);
      const uint32_t placed_texture = At<uint32_t>(animation, ANIMATION_TEXTURE);
      if (At<uint32_t>(animation, ANIMATION_GENERATION) != generation || placed_texture == NO_PLACE
          || placed_texture != texture || place == NO_PLACE) {
        uint32_t need = At<uint32_t>(animation, ANIMATION_BONES);
        if (At<uint64_t>(animation, ANIMATION_SECOND) != 0) {
          need += (need / 12) + 1;
        }
        // Unsigned, as the game compares: behind an animation wider than a row the room wraps and the next one fits.
        if (need > row_bones - used) {
          ++row;
          if (row == row_limit) {
            stopped = true;
            break;
          }
          used = 0;
        }
        place = (row_places * row) + (3 * used);
        const Record record = {.row = row, .used = used, .animation = animation, .word = parts[index].word};
        if (records[1] < records[0]) {
          At<Record*>(records, 8)[records[1]] = record;
          ++records[1];
        } else {
          // A full list grows in the game's own push: the heap calls stay the game's.
          reinterpret_cast<PushFn>(uintptr_t{RECORD_PUSH})(records, &record);
        }
        if (state.check) {
          check.memory->placements[placements] = {.animation = animation,
                                                  .before = At<AnimationWords>(animation, ANIMATION_GENERATION)};
          ++placements;
        }
        At<uint32_t>(animation, ANIMATION_GENERATION) = generation;
        At<uint32_t>(animation, ANIMATION_TEXTURE) = texture;
        At<uint32_t>(animation, ANIMATION_PLACE) = place;
        used += need;
      }
      // The game's own conversion (cvtsi2ss of the 64-bit register) in this thread's rounding mode.
      places[index] = static_cast<uint32_t>(
          _mm_cvtsi128_si32(_mm_castps_si128(_mm_cvtsi64_ss(_mm_setzero_ps(), static_cast<int64_t>(uint64_t{place})))));
    }
    part = block_first + index;
    job.placed.store(part, std::memory_order_release);
  }
  job.stop = part;
  job.stopped.store(true, std::memory_order_release);
  // The simple form keeps nothing for the next call: no gather beside the upload.
  if (!state.keep) {
    job.closing.store(true, std::memory_order_release);
  }
  *cursor = part;
  const int64_t looped = (state.times_on ? Now() : 0);
  if (state.check) {
    Close();
    CheckMemory& memory = *check.memory;
    const std::array<uint32_t, 2> list_ours = {records[0], records[1]};
    Record* const buffer_ours = At<Record*>(records, 8);
    std::memcpy(memory.records.data(), buffer_ours, size_t{list_ours[1]} * sizeof(Record));
    // All of ours is read before the first word is put back: an animation or a part can be in the call twice.
    for (uint32_t index = 0; index < placements; ++index) {
      memory.placements[index].ours = At<AnimationWords>(memory.placements[index].animation, ANIMATION_GENERATION);
    }
    for (uint32_t index = placements; index-- > 0;) {
      At<AnimationWords>(memory.placements[index].animation, ANIMATION_GENERATION) = memory.placements[index].before;
    }
    for (uint32_t index = first; index < end; ++index) {
      if (uint8_t* words_of = list_parts[index]; words_of != nullptr) {
        memory.parts_ours[index - first] = part_words(words_of);
      }
    }
    for (uint32_t index = first; index < end; ++index) {
      if (uint8_t* words_of = list_parts[index]; words_of != nullptr) {
        At<uint32_t>(words_of, PART_TEXTURE) = memory.parts_before[index - first].texture;
        At<uint32_t>(words_of, PART_PLACE) = memory.parts_before[index - first].place;
      }
    }
    records[1] = 0;
    // The record behind the last one shows whether the game made more.
    constexpr int UNWRITTEN = 0xff;
    std::memset(static_cast<void*>(buffer_ours), UNWRITTEN, size_t{records[0]} * sizeof(Record));
    *cursor = first;
    const bool game_result = state.game(self, context, flag, list, texture, cursor, end, written);
    if (views.on) {
      NotePack(self, first, *cursor, return_address);
    }
    if (!state.nested) {
      const char* field = nullptr;
      uint32_t at = 0;
      uint64_t ours = 0;
      uint64_t games = 0;
      const auto differs = [&](const char* what, uint32_t index, const void* our_bytes, const void* game_bytes, size_t bytes) {
        if (field != nullptr || std::memcmp(our_bytes, game_bytes, bytes) == 0) return;
        field = what;
        at = index;
        std::memcpy(&ours, our_bytes, std::min(bytes, sizeof(ours)));
        std::memcpy(&games, game_bytes, std::min(bytes, sizeof(games)));
      };
      differs("the cursor", 0, &part, cursor, sizeof(part));
      differs("the record list's size", 0, list_ours.data(), records, sizeof(uint32_t));
      Record* const buffer_games = At<Record*>(records, 8);
      differs("the record list's place", 0, &buffer_ours, &buffer_games, sizeof(buffer_ours));
      for (uint32_t index = 0; index < list_ours[1] && field == nullptr; ++index) {
        differs("a record", index, &memory.records[index], &buffer_games[index], sizeof(Record));
      }
      if (list_ours[1] < list_ours[0] && field == nullptr) {
        std::array<uint8_t, sizeof(Record)> unwritten = {};
        unwritten.fill(UNWRITTEN);
        differs("the record count", list_ours[1], unwritten.data(), &buffer_games[list_ours[1]], sizeof(Record));
      }
      for (uint32_t index = 0; index < placements && field == nullptr; ++index) {
        const Placement& placement = memory.placements[index];
        differs("an animation", index, placement.ours.data(), placement.animation + ANIMATION_GENERATION,
                sizeof(placement.ours));
      }
      for (uint32_t index = first; index < end && field == nullptr; ++index) {
        if (uint8_t* words_of = list_parts[index]; words_of != nullptr) {
          const PartWords words = part_words(words_of);
          differs("a part", index, &memory.parts_ours[index - first], &words, sizeof(words));
        }
      }
      ++check.calls;
      check.parts += end - first;
      if (field != nullptr) {
        state.loader->log("renodx_attila64: pack rows: check: %s differs at %u (ours %#llx, the game's %#llx), the row is off",
                          field, at, static_cast<unsigned long long>(ours), static_cast<unsigned long long>(games));
        state.main_tid.store(0, std::memory_order_relaxed);
      }
      if (field != nullptr || check.calls % TIMES_CALLS == 0) {
        std::array<char, 400> reasons = {};
        size_t length = 0;
        for (uint32_t index = REASON_NONE + 1; index < REASON_COUNT; ++index) {
          const uint64_t calls = check.game_calls[index].load(std::memory_order_relaxed);
          if (calls == 0) continue;
          length += static_cast<size_t>(std::snprintf(reasons.data() + length, reasons.size() - length, ", %s %llu",
                                                      REASON_WORDS[index], static_cast<unsigned long long>(calls)));
        }
        state.loader->log("renodx_attila64: pack rows: check: %llu calls and %llu parts compared; the game's own calls%s",
                          static_cast<unsigned long long>(check.calls), static_cast<unsigned long long>(check.parts),
                          reasons.data());
      }
    }
    state.key = ((!state.nested && return_address == PREPARE_RETURN) ? key : KeepKey{});
    state.key.next = part;
    state.in_call = false;
    return game_result;
  }
  if (bad_part) {
    // The game reads through the empty pointer: it does so here as well, from this part on.
    Close();
    state.key = {};
    state.in_call = false;
    [[clang::musttail]] return state.game(self, context, flag, list, texture, cursor, end, written);
  }
  const bool result = state.game(self, context, flag, list, texture, cursor, part, written);
  // A refused map: the frame's own loop would leave the refused page's parts in the window its views draw from, with
  // whatever the page held. Empty, as a view's own loop leaves the window then, each view packs its own range.
  if (!result && return_address == PREPARE_RETURN) {
    *cursor = 0;
  }
  const int64_t uploaded = (state.times_on ? Now() : 0);
  Close();
  state.key = ((!state.nested && return_address == PREPARE_RETURN) ? key : KeepKey{});
  state.key.next = part;
  state.in_call = false;
  if (state.times_on) {
    const int64_t joined = Now() - uploaded;
    ++times.calls;
    times.parts += part - first;
    times.loop += looped - entered;
    times.wait += waited;
    times.join += joined;
    times.longest_join = std::max(times.longest_join, joined);
    times.long_joins += ((joined > state.long_join) ? 1 : 0);
    if (times.calls == TIMES_CALLS && state.loader != nullptr) {
      const auto microseconds = [](int64_t ticks) { return static_cast<double>(ticks) * 1e6 / static_cast<double>(state.frequency); };
      state.loader->log("renodx_attila64: pack rows: %llu calls, %llu parts, us a call: loop %.1f (waits %.1f), join %.2f; longest "
                        "join %.1f us, %llu joins over 500 us, priority lent %llu times",
                        static_cast<unsigned long long>(times.calls), static_cast<unsigned long long>(times.parts),
                        microseconds(times.loop) / TIMES_CALLS, microseconds(times.wait) / TIMES_CALLS,
                        microseconds(times.join) / TIMES_CALLS, microseconds(times.longest_join),
                        static_cast<unsigned long long>(times.long_joins), static_cast<unsigned long long>(times.lends));
      times = {};
    }
  }
  return result;
}

// Whether the game's code in memory is the code the row was written for; the first difference is logged. `push_site`:
// what the game code row wrote over the push's record copy (sites.h LABEL_STLF_34F37F6), nullptr while that site is out.
// At the loop's top the game's bytes, or, with PerfFix in, his jump out of the game into his module or memory of no
// module: his block prefetches for the game's loop, which runs only for the calls the row does not take.
[[nodiscard]] static bool CheckGameCode(bool perffix_loaded, const uint8_t* push_site, const LoaderApi& loader) noexcept {
  constexpr const char* DIFFERS = "renodx_attila64: pack rows: game code differs (%#x+%#x)";
  if (!battle_step::CheckCodeRanges(CODE_RANGES, {}, DIFFERS, loader)) return false;
  const Site& push = SITES[LABEL_STLF_34F37F6];
  const uint8_t* const push_bytes = ((push_site != nullptr) ? push_site : push.window.data() + SITE_MARGIN);
  if (std::memcmp(reinterpret_cast<const void*>(uintptr_t{push.address}), push_bytes, push.length) != 0) {
    loader.log(DIFFERS, push.address, uint32_t{push.length});
    return false;
  }
  const auto* const top = reinterpret_cast<const uint8_t*>(uintptr_t{LOOP_TOP});
  if (std::memcmp(top, LOOP_TOP_BYTES.data(), LOOP_TOP_BYTES.size()) == 0) return true;
  const uint8_t* jump = nullptr;
  if (top[0] == soldier_runs::JUMP_OPCODE) {
    jump = top;
  } else if (std::memcmp(top, LOOP_TOP_BYTES.data(), LOOP_TOP_SECOND) == 0
             && top[LOOP_TOP_SECOND] == soldier_runs::JUMP_OPCODE) {
    jump = top + LOOP_TOP_SECOND;
  }
  bool his = perffix_loaded && jump != nullptr;
  if (his) {
    int32_t distance = 0;
    std::memcpy(&distance, jump + 1, sizeof(distance));
    const uintptr_t target = reinterpret_cast<uintptr_t>(jump) + trampoline::JUMP_BYTES + static_cast<intptr_t>(distance);
    void* image = nullptr;
    RtlPcToFileHeader(reinterpret_cast<void*>(target), &image);
    his = (target < GAME_LO || target >= GAME_HI_MIN) && (image == nullptr || image == GetModuleHandleW(L"perffix64.dll"));
  }
  if (!his) {
    loader.log(DIFFERS, LOOP_TOP, static_cast<uint32_t>(LOOP_TOP_BYTES.size()));
  }
  return his;
}

// The row goes on: on the game's main thread at the game's start, once the pool is made with Help in it.
static void Start(PackFn game, const LoaderApi& loader) noexcept {
  state.game = game;
  state.loader = &loader;
  state.helper_count = node_clears::state.pool_threads;
  if (state.helper_count == 0) {
    loader.log("renodx_attila64: pack rows: off (no pool)");
    return;
  }
  if (state.check) {
    check.memory = static_cast<CheckMemory*>(
        VirtualAlloc(nullptr, sizeof(CheckMemory), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (check.memory == nullptr) {
      loader.log("renodx_attila64: pack rows: off (no memory for the check, error %lu)", GetLastError());
      return;
    }
  }
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  state.frequency = frequency.QuadPart;
  constexpr int64_t SECOND_US = 1000000;
  state.lend_after = LEND_AFTER_US * frequency.QuadPart / SECOND_US;
  state.yield_after = YIELD_AFTER_US * frequency.QuadPart / SECOND_US;
  state.long_join = LONG_JOIN_US * frequency.QuadPart / SECOND_US;
  for (uint32_t index = 0; state.wait_arm == WAIT_RAISED && index < state.helper_count; ++index) {
    SetThreadPriority(node_clears::state.threads[index], THREAD_PRIORITY_ABOVE_NORMAL);
  }
  loader.log("renodx_attila64: pack rows: on, %u pool threads, wait arm %u%s%s", state.helper_count,
             static_cast<uint32_t>(state.wait_arm), (state.keep ? ", keep" : ""), (state.check ? ", check" : ""));
  state.main_tid.store(GetCurrentThreadId(), std::memory_order_release);
}

}  // namespace twattila::attila64_plugin::pack_rows
