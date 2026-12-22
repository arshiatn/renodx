/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <type_traits>

#include "battle_step.hpp"
#include "loader_api.h"

// WaitOnAddress and WakeByAddressAll, for the DLL and the tests alike.
#pragma comment(lib, "synchronization.lib")

// ROW_NODE_CLEARS, "Parallel Node Clears": the scene-node clear with the same data and its big lists on several
// threads.
//
// Once a frame the game's main thread clears a scene node: for each of the node's 11 mesh lists it waits for the
// list's task group, merges the list's per-thread parts, calls every mesh's own clear (a virtual call) and zeroes the
// list; then it zeroes the node's own list. hooks.hpp's NodeClearsEntry is that function transcribed from the game's
// code (every wait, merge, call and store, in its order) with one difference: a list of SPLIT_MIN meshes or more,
// all of a reviewed clear, has its per-mesh clears run by this file's pool and the main thread together. Whatever the
// reasoning below does not cover runs the game's own loop for that list, or the game's function itself.
//
// Why the state after the function is the game's (the race census; each row read from the game's code, which
// CODE_RANGES holds and node_clears_test pins):
//
// | what a reviewed clear does                                                    | shared between two clears?        |
// |-------------------------------------------------------------------------------|-----------------------------------|
// | per view list of its own mesh (23, in order): the call of its type's merge;   | no: a mesh is in a node list once |
// | count +0xc = 0; the part table's used fields = 0; byte +0x28 = 0; after the   | (the game's enqueue-once; a       |
// | lists the re-arm pair (soldier: xchg +0x3a0 := 0, byte +0x3a4 := 1; rigid and | repeated pointer runs the game's  |
// | vegetation: +0x350 / +0x354)                                                  | loop)                             |
// | its type's pool, the same values every call: a copy of one qword to the next  | yes: every writer stores the same |
// | (soldier 0x52700d8 -> 0x52700e0, rigid 0x525be80 -> 0x525be88, vegetation     | bytes, and no clear reads a       |
// | 0x526ff10 -> 0x526ff18), a dword of that block = 0 when the pointer is not    | location another one writes       |
// | null (+0xf80 / +0xfa8 / +0xfc8), and `count` 8-byte zero stores through the   |                                   |
// | table pointer (count 0x5270114 / 0x525bebc / 0x526ff4c, never written by a    |                                   |
// | clear; table 0x5270118 / 0x525bec0 / 0x526ff50)                               |                                   |
// | calls: only its type's merge. A merge returns at once when its list's byte    | a working merge runs on the main  |
// | +0x28 is 0; one that works calls the game's heap and copy, then clears the    | thread only (the dirty pre-check) |
// | byte                                                                          |                                   |
// | writes to a node list: none                                                   | main's one read of the items is   |
// |                                                                               | the game's read per iteration     |
//
// - Two clears of one type write the type's pool at the same time, on purpose. Every concurrent writer stores
//   identical bytes; no clear does a read-modify-write on shared memory or reads a shared location another clear
//   writes, so the result does not depend on store atomicity or alignment. The racing code is the game's, checked
//   byte for byte; no C++ access of ours races.
// - What may run on a pool thread: a reviewed clear of a clean mesh (no byte +0x28 set in its 23 view lists), nothing
//   else. Then every merge returns at its first compare, so a pool thread runs the clear's own stores only: no heap
//   call, no loader code, no log line. A mesh with a dirty list waits for the main thread, which clears those after
//   the join in list order: the working merges and their heap calls keep the game's order, the same in every run.
// - Why a clean clear may run before a dirty one that the list has first: a working merge writes only its own list,
//   new heap memory and the copy target (the four merges hold no global operand; the heap and copy are the generic
//   allocate / free / memcpy).
// - What is left as an assumption: nothing sets a dirty byte while the node clear runs; only then does a pool thread
//   run the clear's own stores only. The game's own loop has the same assumption, but not the same failure: there a
//   byte set late is a merge that works in its turn, here it is a heap call on a pool thread (a crash).
//
// The pool (prior art, and where this differs):
// - Independent objects in chunks, with the waiting thread taking chunks itself, is oneTBB's parallel_for and its rule
//   that a waiting thread runs tasks (also Gyrling, "Parallelizing the Naughty Dog Engine Using Fibers", GDC 2015): a
//   pool thread that wakes late costs its share of the speed and nothing else.
// - Parking is WaitOnAddress / WakeByAddressAll (Microsoft Learn); the join spins with PAUSE first (Intel's
//   Optimization Reference Manual on spin-wait loops).
// - Ours: the whole claim state is one atomic word, generation | chunk count | next index, changed only by a
//   compare-exchange. A thread that still holds an old word can then take nothing of a later split, and the bound of
//   a claim comes from the same load as its index. docs/CXX_STYLE.md prefers one lock for one logical state; this is
//   lock-free because the main thread may not sleep inside the frame. `done` (the join) and `phase` (parking only)
//   are separate words with one writer role each.
// - Ours: the duplicate check stamps entries with a generation instead of clearing its table (as battle_step.hpp's
//   index; Briggs and Torczon's sparse sets, 1993, reach the same end).
// - Ours: no CPU rule for the pool's threads. The battle core row narrows the process's default CPU sets
//   (battle_core.hpp), which a thread without a rule of its own follows at once: the pool stays off the battle core
//   and the render core while they are reserved, as the game's task threads do.
// - Threads are made once, at the game's start on its main thread (never under the plugin's init: the loader's lock),
//   and never end: they stay parked, the module is pinned, and the process's exit ends them.
namespace twattila::attila64_plugin::node_clears {

using battle_step::At;

// The node clear and the bytes the hook replaces (push r15 / r14 / r12).
inline constexpr uint32_t NODE_CLEAR = 0x33f6f10;
inline constexpr uint32_t HOOK_BYTES = 6;
// A byte of the game's own: the node clear stores 1 first of all (0x33f6f1b).
inline constexpr uintptr_t CLEAR_FLAG = 0x4c03918;
// The node's 11 mesh lists in the game's order. `start`: the block's first instruction, `cmp byte [node + flag], 0`.
// `flag`: a byte, not 0 = the list's task group is waited for (0x30620f0 with the pointer at `group`) and the byte
// cleared after the wait. `list`: a pointer to the list.
struct ListBlock {
  uint32_t start = 0;
  uint32_t flag = 0;
  uint32_t group = 0;
  uint32_t list = 0;
};
inline constexpr std::array<ListBlock, 11> LIST_BLOCKS = {{
    {.start = 0x33f6f22, .flag = 0xbd8, .group = 0xbb8, .list = 0xbc8},
    {.start = 0x33f7015, .flag = 0xc00, .group = 0xbe0, .list = 0xbf0},
    {.start = 0x33f7105, .flag = 0xd68, .group = 0xd48, .list = 0xd58},
    {.start = 0x33f71f5, .flag = 0xc28, .group = 0xc08, .list = 0xc18},
    {.start = 0x33f72e5, .flag = 0xc50, .group = 0xc30, .list = 0xc40},
    {.start = 0x33f73d5, .flag = 0xc78, .group = 0xc58, .list = 0xc68},
    {.start = 0x33f74c5, .flag = 0xca0, .group = 0xc80, .list = 0xc90},
    {.start = 0x33f75b5, .flag = 0xcc8, .group = 0xca8, .list = 0xcb8},
    {.start = 0x33f76a5, .flag = 0xcf0, .group = 0xcd0, .list = 0xce0},
    {.start = 0x33f7795, .flag = 0xd18, .group = 0xcf8, .list = 0xd08},
    {.start = 0x33f7885, .flag = 0xd40, .group = 0xd20, .list = 0xd30},
}};
// The game's functions a block calls directly: the task-group wait and the merge of a list's per-thread parts.
inline constexpr uintptr_t GROUP_WAIT = 0x30620f0;
inline constexpr uintptr_t LIST_MERGE = 0x354aca0;
// A mesh's own clear, a virtual (0x33f6f6b `call [rax + 0x268]`).
inline constexpr size_t MESH_CLEAR_SLOT = 0x268 / sizeof(void*);
// A list. The loop reads the count once after the merge (0x33f6f4f) and the items again for every mesh (0x33f6f60).
inline constexpr size_t LIST_COUNT = 0xc;        // a uint32_t
inline constexpr size_t LIST_ITEMS = 0x10;       // mesh pointers
inline constexpr size_t LIST_PART_COUNT = 0x1c;  // a uint32_t (0x33f6f81)
inline constexpr size_t LIST_PARTS = 0x20;       // a table of PART_BYTES each (0x33f6f89)
inline constexpr size_t PART_BYTES = 0x10;
inline constexpr size_t PART_CAPACITY = 0;      // a uint32_t (the append's load, 0x353dc3e)
inline constexpr size_t PART_USED = 4;          // a uint32_t, zeroed per part (0x33f6fa0)
inline constexpr size_t PART_DATA = 8;          // the part's array of pointers (a merge's load, 0x353e09b)
inline constexpr size_t LIST_DIRTY = 0x28;      // a byte: parts to merge (0x33f6fae; a merge's first compare)
inline constexpr size_t LIST_MERGED = 0x34;     // a uint32_t (0x33f6fb3)
inline constexpr size_t LIST_PER_THREAD = 0x40;  // LIST_PER_THREAD_BYTES zeroed (0x33f6fbe..0x33f7005)
inline constexpr size_t LIST_PER_THREAD_BYTES = 0xb0;
inline constexpr size_t LIST_LAST = 0xf0;  // a uint64_t (0x33f700a)
// The node's own list, zeroed last: its count at 0xdac (0x33f7975), its part count at 0xdbc and table at 0xdc0, as a
// list's from this base; then its own byte (0x33f79ae).
inline constexpr size_t NODE_OWN_LIST = 0xdac - LIST_COUNT;
inline constexpr size_t NODE_OWN_DIRTY = 0xdcc;
static_assert(NODE_OWN_LIST + LIST_PART_COUNT == 0xdbc && NODE_OWN_LIST + LIST_PARTS == 0xdc0);

// The clears whose code was read (the census above), by the virtual slot's target, not by the mesh's table: each is
// shared by several mesh kinds' tables, makes no virtual call, and its own code fixes every offset it touches.
// `view_lists`: the first of the mesh's VIEW_LISTS lists, VIEW_STRIDE apart; `dirty`: the first list's dirty byte. The
// dirty bytes are the only mesh fields this plugin reads.
inline constexpr uint32_t VIEW_LISTS = 23;
inline constexpr size_t VIEW_STRIDE = 0x30;
struct ReviewedClear {
  uint32_t clear = 0;
  uint32_t view_lists = 0;
  uint32_t dirty = 0;
};
inline constexpr std::array<ReviewedClear, 3> REVIEWED_CLEARS = {{
    {.clear = 0x3418500, .view_lists = 0x3a8, .dirty = 0x3d0},  // soldier meshes
    {.clear = 0x3512200, .view_lists = 0x358, .dirty = 0x380},  // rigid meshes
    {.clear = 0x35170d0, .view_lists = 0x358, .dirty = 0x380},  // vegetation meshes
}};
static_assert(std::ranges::all_of(REVIEWED_CLEARS, [](const ReviewedClear& reviewed) {
  return reviewed.dirty == reviewed.view_lists + LIST_DIRTY;
}));

// The game code the reasoning is about, as FNV-1a (64 bits) of its bytes in memory: the node clear after the bytes
// the hook replaces up to its ret, the three clears, their merges and the node lists' merge (each merge up to where
// the next function starts). The wait 0x30620f0 is not in: the loader rewrites its first bytes at its own init, and
// it is called as the game calls it.
inline constexpr std::array<battle_step::CodeRange, 8> CODE_RANGES = {{
    {.address = NODE_CLEAR + HOOK_BYTES, .length = 0xaac, .hash = 0x85ece068e109b1d8},
    {.address = 0x3418500, .length = 0xd7, .hash = 0x7ccfb2929bd2eaa8},
    {.address = 0x3512200, .length = 0xd7, .hash = 0x9d6eb0636a5b1d0f},
    {.address = 0x35170d0, .length = 0xd7, .hash = 0xfee85593743a6a68},
    {.address = 0x353df40, .length = 0x1e0, .hash = 0xe19543c6b4e8a4ca},  // the soldier meshes' merge
    {.address = 0x338f690, .length = 0x1e0, .hash = 0xcc06d9a62ca0d378},  // the rigid meshes'
    {.address = 0x3524ce0, .length = 0x1e0, .hash = 0xf01c0fd1ae612ed0},  // the vegetation meshes'
    {.address = LIST_MERGE, .length = 0x1e0, .hash = 0xeff847d965c04b8b},
}};

// From the lab proof (a serial loop against this split, with the clears' three shared stores): a list below
// SPLIT_MIN meshes runs the game's loop; a claim is CHUNK meshes in list order; at most POOL_THREADS_CAP threads
// beside the main thread (more gave the main thread nothing and doubled the pool's CPU time).
inline constexpr uint32_t SPLIT_MIN = 64;
inline constexpr uint32_t CHUNK = 8;
inline constexpr uint32_t POOL_THREADS_CAP = 3;
// Ours: the static arrays' size; a longer list runs the game's loop.
inline constexpr uint32_t MAX_SPLIT = 16384;
// The claim word: the split's generation, its chunk count and the next chunk to claim.
inline constexpr uint32_t CLAIM_GENERATION_SHIFT = 32;
inline constexpr uint32_t CLAIM_COUNT_SHIFT = 16;
inline constexpr uint64_t CLAIM_FIELD_MASK = 0xffff;
static_assert((MAX_SPLIT + CHUNK - 1) / CHUNK <= CLAIM_FIELD_MASK, "a split's chunk count fits the claim word");
inline constexpr SIZE_T POOL_STACK_RESERVE = 256 * 1024;  // game code runs on it
// The join: PAUSE this often, then SwitchToThread, then Sleep(0); never a timed sleep.
inline constexpr uint32_t JOIN_SPINS = 2000;
inline constexpr uint32_t JOIN_YIELDS = 20000;

// The reviewed clears, the node lists' merge and the wait: one argument, nothing read back (0x33f6f38, 0x33f6f4f and
// 0x33f6f71 use no result). Typed noexcept like hooks.hpp's.
using GameCallFn = void(ATTILA64_GAME_CALL*)(void* object) noexcept;

// Why a list ran the game's own loop, or a call the game's function; each has one log line, once.
enum Line : uint32_t {
  LINE_TYPE,        // a mesh whose clear is not a reviewed one
  LINE_TWICE,       // a mesh pointer twice in one list
  LINE_SIZE,        // more than MAX_SPLIT meshes
  LINE_OFF_THREAD,  // the node clear on another thread than the game's main
  LINE_COUNT
};
static_assert(LINE_COUNT <= 32, "State::lines_logged has a bit per Line");
static_assert(MAX_SPLIT == 16384, "LINE_SIZE's words name the limit");
inline constexpr std::array<const char*, LINE_OFF_THREAD> LIST_WORDS = {"a type not reviewed", "a mesh twice",
                                                                        "over 16384 meshes"};

// A mesh pointer the duplicate check has seen in the list of generation `stamp`; any other stamp: free.
struct SeenMesh {
  const void* mesh = nullptr;
  uint64_t stamp = 0;
};
inline constexpr size_t SEEN_CAPACITY = size_t{4} * MAX_SPLIT;  // a power of two, at most a quarter full

// `claim` is the whole claim state of a split (above). The fields below `main_tid` are the main thread's, and the
// pool's only through a claimed chunk: `total`, `items` and `types` are written before the claim word of their split
// is stored (release) and read after a claim of it succeeded (acquire); a `deferred` byte is written by its chunk's
// claimer and read after the join.
struct State {
  alignas(64) std::atomic<uint64_t> claim = 0;
  // The chunks finished of the split in `claim`; the main thread returns from a split only at its chunk count.
  alignas(64) std::atomic<uint32_t> done = 0;
  // One up at every split and every job of the second user, for parking only: a pool thread sleeps on it.
  alignas(64) std::atomic<uint32_t> phase = 0;
  // Set by a claimer that found a mesh with a dirty list; read after the join.
  std::atomic<bool> any_deferred = false;
  // The game's main thread once the code checks held at the game's start and the pool is up; 0 = the hook only
  // calls the game's function.
  alignas(64) std::atomic<DWORD> main_tid = 0;
  std::atomic<bool> busy = false;         // the transcription runs; an entry inside it gets the game's function
  std::atomic<uint32_t> lines_logged = 0;  // bit per Line
  std::atomic<bool> start_pending = false;  // CheckGameCode held at init and no game start has taken it yet
  uint32_t pool_threads = 0;              // 0 = no pool: `main_tid` stays 0
  uint32_t generation = 0;
  uint32_t total = 0;      // the meshes of the split in `claim`
  uint64_t seen_stamp = 0;  // one per duplicate check
  // The pool's threads, never closed: its second user lends them its priority (pack_rows.hpp).
  std::array<HANDLE, POOL_THREADS_CAP> threads = {};
  // The pool's second user: what a pool thread, by its index, does after the chunks at every wake. Set before the pool
  // is made. Both users publish their work on the game's main thread, one after the other, and wake the pool through
  // `phase`.
  void (*help)(uint32_t thread_index) noexcept = nullptr;
  // The tests' seam, nullptr in the DLL: called with 0 by a pool thread right after its load of the claim word, and
  // with 1 by the main thread right before it publishes a split.
  void (*pause)(uint32_t point) = nullptr;
};
static State state;
static std::array<void*, MAX_SPLIT> items;
static std::array<uint8_t, MAX_SPLIT> types;  // per item: its clear's place in REVIEWED_CLEARS
static_assert(REVIEWED_CLEARS.size() <= 256, "a place in REVIEWED_CLEARS fits a byte of `types`");
static std::array<uint8_t, MAX_SPLIT> deferred;
static std::array<SeenMesh, SEEN_CAPACITY> seen;
static_assert(std::is_trivially_destructible_v<State> && std::is_trivially_destructible_v<SeenMesh>);
static_assert(std::atomic<DWORD>::is_always_lock_free && sizeof(std::atomic<uint32_t>) == sizeof(uint32_t),
              "the parking word is what WaitOnAddress compares");

[[nodiscard]] static bool CheckGameCode(const LoaderApi& loader) noexcept {
  return battle_step::CheckCodeRanges(CODE_RANGES, {}, "renodx_attila64: node clears: game code differs (%#x+%#x)",
                                      loader);
}

// Claims chunks of the split in the claim word and clears their meshes, until none is left to claim. The pool's
// threads and the main thread alike; nothing of a split is read before a claim of it succeeded.
static void RunChunks(bool pool_thread) noexcept {
  for (;;) {
    uint64_t claim = state.claim.load(std::memory_order_acquire);
    if (pool_thread && state.pause != nullptr) {
      state.pause(0);
    }
    const auto chunk = static_cast<uint32_t>(claim & CLAIM_FIELD_MASK);
    if (chunk == ((claim >> CLAIM_COUNT_SHIFT) & CLAIM_FIELD_MASK)) return;
    // Never a fetch-add: one from a thread that holds an old word would take a chunk of a later split.
    if (!state.claim.compare_exchange_strong(claim, claim + 1, std::memory_order_acq_rel, std::memory_order_relaxed)) {
      continue;
    }
    const uint32_t end = std::min((chunk + 1) * CHUNK, state.total);
    for (uint32_t index = chunk * CHUNK; index < end; ++index) {
      void* mesh = items[index];
      const ReviewedClear& reviewed = REVIEWED_CLEARS[types[index]];
      bool dirty = false;
      for (uint32_t view = 0; view < VIEW_LISTS; ++view) {
        dirty = dirty || At<uint8_t>(mesh, reviewed.dirty + (view * VIEW_STRIDE)) != 0;
      }
      if (dirty) {
        deferred[index] = 1;
        state.any_deferred.store(true, std::memory_order_relaxed);
      } else {
        // The mesh's own virtual, as the main thread's pre-pass read it.
        reinterpret_cast<GameCallFn>(uintptr_t{reviewed.clear})(mesh);
      }
    }
    state.done.fetch_add(1, std::memory_order_release);
  }
}

// A pool thread: chunks while there are any, then the second user's work, then asleep until the next is published. A
// wake that was missed costs speed only: a sleeping thread holds no chunk, and the main thread claims every chunk itself.
static DWORD WINAPI PoolThread(void* thread_index) noexcept {
  for (;;) {
    uint32_t phase = state.phase.load(std::memory_order_acquire);
    RunChunks(true);
    if (state.help != nullptr) {
      state.help(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(thread_index)));
    }
    // Returns at once when work was published since the load above.
    WaitOnAddress(&state.phase, &phase, sizeof(phase), INFINITE);
  }
}

// The logical CPUs the game may use: the process's default CPU sets when it has any, else its affinity mask. Not the
// machine's CPU count: it counts CPUs the process may not use.
[[nodiscard]] static ULONG UsableLogicalCpus() noexcept {
  // Without a buffer the call fails and still gives the count.
  ULONG logical = 0;
  GetProcessDefaultCpuSets(GetCurrentProcess(), nullptr, 0, &logical);
  if (logical == 0) {
    DWORD_PTR process_affinity = 0;
    DWORD_PTR system_affinity = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &process_affinity, &system_affinity) != FALSE) {
      logical = static_cast<ULONG>(std::popcount(process_affinity));
    }
  }
  return logical;
}

// The pool, once, on the game's main thread at the game's start; its line. The thread count is the whole cores the
// game may use minus the battle core and the render core, up to the cap; fewer than two threads are no pool. Without a
// pool `pool_threads` stays 0 and the row's hook stays the game's function: the transcription could never split.
static void StartPool(const LoaderApi& loader) noexcept {
  const ULONG logical = UsableLogicalCpus();
  const uint32_t threads = ((logical / 2 > 2) ? std::min<uint32_t>(POOL_THREADS_CAP, (logical / 2) - 2) : 0);
  if (threads < 2) {
    loader.log("renodx_attila64: node clears: no pool (%lu logical CPUs), the game's own clears run", logical);
    return;
  }
  for (uint32_t made = 0; made < threads; ++made) {
    HANDLE thread = CreateThread(nullptr, POOL_STACK_RESERVE, &PoolThread, reinterpret_cast<void*>(uintptr_t{made}),
                                 STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (thread == nullptr) {
      // The threads made so far stay parked: without `pool_threads` nothing is ever published.
      loader.log("renodx_attila64: node clears: no pool (error %lu), the game's own clears run", GetLastError());
      return;
    }
    SetThreadDescription(thread, L"renodx_attila64 node clears");
    state.threads[made] = thread;
  }
  state.pool_threads = threads;
  loader.log("renodx_attila64: node clears: pool of %u threads", threads);
}

// The list trace, a test key of [Attila64Plugin] (absent or 0: off, and the hook's cost is one compare per node list):
// N = at the N-th node clear that has a list of SPLIT_MIN meshes or more, one log line per view list of a reviewed
// mesh that was appended to in that frame, with the appends of each thread, then one line of totals. For the question
// whether the threads' part headers share cache lines (a table of PART_BYTES each, thread k's at k): a reader of the
// lines counts the appends whose header's line another thread wrote in the same frame.
// - Ours: a part's used field no longer tells its thread's appends at the node clear, since a merge that works zeroes
//   it (0x353e0fc, and the same store in the other three merges) and the draw's own merges run first. So the node
//   clears while TRACE_MARK_FRAMES or fewer big ones are left before the traced one fill every part's array past its
//   used field with TRACE_FREE, which no append stores (not a canonical address), and the traced one counts each
//   array's leading entries that are not TRACE_FREE (and fills after its count, for a next try). The game never reads an array past its used field (an append
//   stores before it grows the field, a growth copies the used entries, a merge reads them), and nothing appends while
//   the node clear runs (the row's assumption above: the game's own zeroing of the used fields needs it too), so the
//   fill changes nothing the game sees. Assumed with it: a part's capacity counts 8-byte entries (the merges copy
//   8 bytes an entry), and a part's array is not the list's merged one (the merge copies from one into the other).
// - What the count cannot tell is logged, not guessed: a view list whose counts do not add up to its merged count
//   plus its open parts (merged twice in the frame, an array grown since the fill, a mesh the fills never saw) has
//   `appends` != `attributed`, and one that was merged and then appended to again has `attributed` 0 (the merged
//   share of an open part is overwritten); the reader leaves both out as unresolved.
// - A node clear is known to be a big one only at its first big list: the traced one's lines before that are held and
//   logged then, and a clear that stays small is not the traced one (its lines are dropped, the next clear is tried).
//   Up to TRACE_MAX_LINES lines of about 200 bytes go through the loader's log in that one frame.
inline constexpr wchar_t INI_LIST_TRACE[] = L"NodeClearsListTrace";
inline constexpr uint64_t TRACE_FREE = 0x9155191551915519;
inline constexpr uint32_t TRACE_MARK_FRAMES = 8;
inline constexpr uint32_t TRACE_MAX_LINES = 20000;
inline constexpr size_t TRACE_SIZES_BYTES = 400;  // a line's `sizes`
inline constexpr size_t TRACE_SIZE_ROOM = 24;     // the longest ",<part>:<appends>" and its end
inline constexpr size_t TRACE_LINE_BYTES = 640;
inline constexpr size_t TRACE_HELD_BYTES = size_t{1} << 18;
// A line's fixed text and numbers are under 200 bytes, its sizes under TRACE_SIZES_BYTES.
static_assert(TRACE_LINE_BYTES >= 200 + TRACE_SIZES_BYTES && TRACE_HELD_BYTES >= TRACE_LINE_BYTES);
inline constexpr char TRACE_TYPES[] = "srv";  // REVIEWED_CLEARS' order: soldier, rigid, vegetation
static_assert(std::size(TRACE_TYPES) == REVIEWED_CLEARS.size() + 1);
// The main thread's, inside the transcription.
struct ListTrace {
  uint32_t frames_left = 0;  // 0 = off; 1 = the next big node clear is the traced one
  bool big_list = false;     // this node clear had a list of SPLIT_MIN meshes or more
  uint32_t meshes = 0;
  uint32_t other_meshes = 0;  // of a clear not reviewed: their lists' layout is not known
  uint32_t records = 0;       // view lists appended to
  uint32_t lines = 0;         // logged or held
  uint64_t appends = 0;
  uint64_t unresolved = 0;
  size_t held_bytes = 0;
};
static ListTrace list_trace;
static std::array<char, TRACE_HELD_BYTES> trace_held;  // the traced clear's lines before its first big list, each ended by 0

// One node list of the node clear that runs, after its merge and before its meshes' clears; called while
// `list_trace.frames_left` is not 0. Not inlined: with the key off the hook keeps its own code and stack.
__declspec(noinline) static void TraceMeshLists(const ListBlock& list_block, void* list, uint32_t count,
                                                const LoaderApi& loader) noexcept {
  ListTrace* trace = &list_trace;
  assert(trace->frames_left != 0);
  const bool traced_frame = trace->frames_left == 1;
  if (count >= SPLIT_MIN && !trace->big_list) {
    trace->big_list = true;
    for (size_t held = 0; held < trace->held_bytes; held += std::strlen(&trace_held[held]) + 1) {
      loader.log("%s", &trace_held[held]);
    }
    trace->held_bytes = 0;
  }
  if (trace->frames_left <= TRACE_MARK_FRAMES + 1) {
    void* const* list_items = At<void**>(list, LIST_ITEMS);
    for (uint32_t index = 0; index < count; ++index) {
      void* mesh = list_items[index];
      const auto reviewed =
          std::ranges::find(REVIEWED_CLEARS, battle_step::Slot<uintptr_t>(mesh, MESH_CLEAR_SLOT), &ReviewedClear::clear);
      if (reviewed == REVIEWED_CLEARS.end()) {
        ++trace->other_meshes;
        continue;
      }
      ++trace->meshes;
      for (uint32_t view = 0; view < VIEW_LISTS; ++view) {
        void* record = &At<uint8_t>(mesh, reviewed->view_lists + (view * VIEW_STRIDE));
        const uint32_t parts = At<uint32_t>(record, LIST_PART_COUNT);
        uint8_t* table = At<uint8_t*>(record, LIST_PARTS);
        const uint32_t merged = At<uint32_t>(record, LIST_COUNT);
        uint32_t appends = merged;
        uint32_t attributed = 0;
        bool appended_after_merge = false;
        char sizes[TRACE_SIZES_BYTES];
        sizes[0] = '\0';
        size_t sizes_length = 0;
        for (uint32_t part = 0; part < parts; ++part) {
          uint8_t* header = table + (size_t{part} * PART_BYTES);
          const uint32_t open = At<uint32_t>(header, PART_USED);
          const uint32_t capacity = At<uint32_t>(header, PART_CAPACITY);
          uint64_t* data = At<uint64_t*>(header, PART_DATA);
          appends += open;
          if (data == nullptr) continue;
          if (traced_frame) {
            appended_after_merge = appended_after_merge || (open != 0 && merged != 0);
            uint32_t used = open;
            while (open == 0 && used < capacity && data[used] != TRACE_FREE) {
              ++used;
            }
            attributed += used;
            // A line that has no room for a part leaves it out: its sizes then do not add up, which the reader finds.
            if (used != 0 && sizes_length < TRACE_SIZES_BYTES - TRACE_SIZE_ROOM) {
              sizes_length += static_cast<size_t>(std::snprintf(sizes + sizes_length, TRACE_SIZES_BYTES - sizes_length,
                                                                 "%s%u:%u", ((sizes_length == 0) ? "" : ","), part, used));
            }
          }
          // After the count too: a clear in the traced one's place that stays small is followed by another try,
          // which must see its own frame's appends only.
          if (open < capacity) {
            std::fill(data + open, data + capacity, TRACE_FREE);
          }
        }
        if (traced_frame && appends != 0) {
          if (appended_after_merge) {
            attributed = 0;
          }
          ++trace->records;
          trace->appends += appends;
          if (appends != attributed) {
            trace->unresolved += appends;
          }
          char line[TRACE_LINE_BYTES];
          const size_t line_length = std::min(TRACE_LINE_BYTES - 1, static_cast<size_t>(std::snprintf(
              line, TRACE_LINE_BYTES,
              "renodx_attila64: list trace: rec type=%c mesh=%llx view=%u table=%llx stride=%u parts=%u appends=%u "
              "attributed=%u sizes=%s",
              TRACE_TYPES[reviewed - REVIEWED_CLEARS.begin()],
              static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(mesh)), view,
              static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(table)), static_cast<unsigned>(PART_BYTES),
              parts, appends, attributed, sizes)));
          // A line over either limit is left out and not counted: the reader then finds fewer lines than records.
          if (trace->lines < TRACE_MAX_LINES) {
            if (trace->big_list) {
              ++trace->lines;
              loader.log("%s", line);
            } else if (trace->held_bytes + line_length + 1 <= TRACE_HELD_BYTES) {
              ++trace->lines;
              std::memcpy(&trace_held[trace->held_bytes], line, line_length + 1);
              trace->held_bytes += line_length + 1;
            }
          }
        }
      }
    }
  }
  if (&list_block == &LIST_BLOCKS.back()) {
    if (traced_frame && trace->big_list) {
      loader.log("renodx_attila64: list trace: done meshes=%u other=%u records=%u lines=%u appends=%llu "
                 "unresolved=%llu big=%u",
                 trace->meshes, trace->other_meshes, trace->records, trace->lines,
                 static_cast<unsigned long long>(trace->appends), static_cast<unsigned long long>(trace->unresolved),
                 static_cast<unsigned>(trace->big_list));
    }
    // A small clear counts for nothing: it is never the traced one, and what the trace read of it is dropped.
    *trace = {.frames_left = trace->frames_left - (trace->big_list ? 1u : 0u)};
  }
}

}  // namespace twattila::attila64_plugin::node_clears
