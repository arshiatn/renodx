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
#include <cstring>
#include <type_traits>

#include "battle_step.hpp"
#include "game_code.hpp"
#include "loader_api.h"
#include "node_clears.hpp"
#include "sites.h"
#include "wait_count.hpp"

// WaitOnAddress and WakeByAddressSingle, for the DLL and the tests alike.
#pragma comment(lib, "synchronization.lib")

// ROW_PARTICLE_SUM's second part: the frame's visible particle sums counted ahead on a thread of the plugin's own.
//
// The game's main thread updates the effects, calls the frame's view pass and asks in the middle of it for each effects
// node's particle sum (hooks.hpp ParticleSum's note). Nothing changes an effect between the start of that pass and the
// question: the update has joined its tasks before it returns, and the pass has no update in it. (Behind the question
// the pass runs the game's interface code; the fence's note.) So the pass hook hands the nodes to this file's thread,
// which adds up the game's own per-type counts on the same memory with the same float modes, and the sum's hook answers
// from the finished job. Integers added in any order give the same sum.
//
// - Which nodes: those whose sum was asked for in the last frame, by address only, and of them only the ones the live
//   scene's own node list holds with the effects node's table as their first word. An address alone may be a dead
//   node's (an update outside the frame, then the node's end) or by now another kind of node's. The call right before
//   the pass has called a function of every node in that list, so each one is alive.
// - The thread calls the game's per-type count and key compare: no heap, lock, store or thread-local data in either.
//   The game's sum around them copies two strings per slot from its heap and stays on the main thread.
// - The fence: at the end of the pass, and before any node update or effect walk on any thread, a job not started is
//   taken back and a running one is waited for (Close), so the thread never reads the game's memory after it. A sum
//   asked for while its job still runs is the game's own: the main thread waits for the thread at the fence only. That
//   question also tells the thread to stop, without waiting: behind it the pass runs the game's interface code on the
//   main thread. None of its direct calls reaches a function that changes an effect (read from the game's code; its
//   virtual calls were not followed), and a stopped job is over before that code or soon after it began. The other
//   nodes of a stopped job get the game's own sum too.
// - Ours: one thread and not node_clears.hpp's pool, whose split holds the main thread until it is done; a stop between
//   two types, so that a fence behind a thread that lost its core waits at most for the type it is in (one type can hold
//   most of the effects).
// - The thread is made once, at the game's start on its main thread (never under the plugin's init: the loader's
//   lock), has no CPU rule (node_clears.hpp's pool threads' reason) and never ends. Its priority is above normal, or
//   the main thread's where that is higher: main waits for it at the fence, so threads that keep it from running hold
//   the frame. It works about 1 ms a frame. Below LOGICAL_CPUS_MIN it is not made: it would share its core with main.
namespace twattila::attila64_plugin::particle_ahead {

using battle_step::At;

// More slots than this are not walked, by the thread or by hooks.hpp's Automatic rule.
inline constexpr uint32_t TABLE_SLOT_LIMIT = 4096;
// A battle has few effects nodes (hooks.hpp EffectWalk's fact).
inline constexpr size_t NODE_LIMIT = 4;

// The fence: PAUSE this often, then SwitchToThread (node_clears.hpp's join).
inline constexpr uint32_t FENCE_SPINS = 2000;

// The fewest logical CPUs the game may use for the thread to be made: where node_clears.hpp's pool starts.
inline constexpr ULONG LOGICAL_CPUS_MIN = 8;

// The game functions' types, all noexcept like hooks.hpp's.
using KeyEqualFn = bool(ATTILA64_GAME_CALL*)(const void* key, const void* other) noexcept;
using TypeCountFn = uint32_t(ATTILA64_GAME_CALL*)(const uint8_t* type) noexcept;

// The visible particles of one effect type: every emitter of its instances asked through its table.
inline constexpr uint32_t TYPE_COUNT = 0x34ace20;
inline constexpr uint32_t EMITTER_COUNT = 0x3498f00;    // slot +0x40: 0 for an idle or hidden one, else slot +0x48
inline constexpr uint32_t EMITTER_NO_COUNT = 0x349e510;  // slot +0x40 of the kinds that are never counted: 0
inline constexpr uint32_t PARTICLE_COUNT = 0x349dc60;    // slot +0x48: three float products, rounded up by the x87
inline constexpr uint32_t PARTICLE_NO_COUNT = 0x351bbb0;  // slot +0x48 of the others: 0
// The effects node's table, a node's first word; no other table of the game has its update.
inline constexpr uintptr_t EFFECTS_NODE_TABLE = 0x3c3cdd0;
// From the pass's first argument to the live scene's node list.
inline constexpr size_t RENDER_SCENE = 0x10;
inline constexpr size_t SCENE_NODE_COUNT = 0x724;  // a uint32_t
inline constexpr size_t SCENE_NODES = 0x728;       // node pointers

// The game code the thread runs, and the table words that lead to it. PARTICLE_COUNT ends in one of the rounding blocks
// that PerfFix and the game code row write (sites.h PFX_BLOCKS: the same number, on the stack only), so the ranges leave
// that block out and CheckGameCode takes any of its three known forms.
inline constexpr PfxBlock ROUNDING_BLOCK = *std::ranges::find(PFX_BLOCKS, PARTICLE_COUNT + 0x36, &PfxBlock::fld);
inline constexpr std::array<battle_step::CodeRange, 7> CODE_RANGES = {{
    {.address = TYPE_COUNT, .length = 0xa4, .hash = 0x580b14183ef00dab},
    {.address = EMITTER_COUNT, .length = 0x1b, .hash = 0x3524e0e03a5575c0},
    {.address = EMITTER_NO_COUNT, .length = 3, .hash = 0x437eaa18167ba675},
    {.address = PARTICLE_COUNT, .length = 0x36, .hash = 0x5adb62b4b175a611},
    {.address = ROUNDING_BLOCK.fld + ROUNDING_BLOCK.length, .length = 5, .hash = 0x3a29fecc91644c97},  // loads it, returns
    {.address = PARTICLE_NO_COUNT, .length = 3, .hash = 0x437eaa18167ba675},
    {.address = 0x50def0, .length = 0x38, .hash = 0xa09c90aea3812424},
}};
static_assert(CODE_RANGES.back().address == EFFECT_KEY_EQUAL);
inline constexpr std::array<battle_step::TableWord, 13> TABLE_WORDS = {{
    {.address = 0x3c5f6e0 + 0x40, .value = EMITTER_COUNT},
    {.address = 0x3c5f6e0 + 0x48, .value = PARTICLE_NO_COUNT},
    {.address = 0x3c5f750 + 0x40, .value = EMITTER_COUNT},
    {.address = 0x3c5f750 + 0x48, .value = PARTICLE_COUNT},
    {.address = 0x3c5f7c0 + 0x40, .value = EMITTER_COUNT},
    {.address = 0x3c5f7c0 + 0x48, .value = PARTICLE_NO_COUNT},
    {.address = 0x3c5f830 + 0x40, .value = EMITTER_NO_COUNT},
    {.address = 0x3c5f830 + 0x48, .value = PARTICLE_NO_COUNT},
    {.address = 0x3c5f8a0 + 0x40, .value = EMITTER_NO_COUNT},
    {.address = 0x3c5f8a0 + 0x48, .value = PARTICLE_NO_COUNT},
    {.address = 0x3c5f910 + 0x40, .value = EMITTER_NO_COUNT},
    {.address = 0x3c5f910 + 0x48, .value = PARTICLE_NO_COUNT},
    {.address = EFFECTS_NODE_TABLE + 0x70, .value = 0x32fc4f0},  // the node update, ParticleEpochEntry's site
}};
[[nodiscard]] static bool CheckGameCode(const LoaderApi& loader) noexcept {
  constexpr const char* LINE = "renodx_attila64: particles ahead: game code differs (%#x+%#x)";
  if (!battle_step::CheckCodeRanges(CODE_RANGES, TABLE_WORDS, LINE, loader)) return false;
  const auto* rounding = reinterpret_cast<const uint8_t*>(uintptr_t{ROUNDING_BLOCK.fld});
  const uint64_t hash = battle_step::Fnv1a<uint64_t>(rounding, ROUNDING_BLOCK.length);
  if (hash == ROUNDING_BLOCK.game_hash || hash == ROUNDING_BLOCK.his_hash
      || std::memcmp(rounding, game_code::EncodePfxBlock(ROUNDING_BLOCK).bytes.data(), ROUNDING_BLOCK.length) == 0) {
    return true;
  }
  loader.log(LINE, ROUNDING_BLOCK.fld, uint32_t{ROUNDING_BLOCK.length});
  return false;
}

// IDLE and DONE belong to the sums' thread: it alone writes the job and makes it READY. READY is taken by whoever is
// first, the thread (RUNNING) or anyone who cancels (IDLE). RUNNING and STOPPING (a closer or a late question wants it
// over) belong to the thread, which ends them with DONE (every value is there) or IDLE (stopped).
enum JobState : uint32_t { IDLE, READY, RUNNING, STOPPING, DONE };
struct Job {
  const uint8_t* node = nullptr;
  uint32_t value = 0;
};
struct State {
  // The parking word too: the thread sleeps on it while it is not READY.
  alignas(64) std::atomic<uint32_t> job = IDLE;
  // The job, written before READY (release) and read after a claim; the values the other way round with DONE.
  alignas(64) std::array<Job, NODE_LIMIT> nodes = {};
  uint32_t count = 0;
  uint64_t generation = 0;  // hooks.hpp particle_generation's at the hand-out
  uint32_t mxcsr = 0;       // the sums' thread's float modes
  uint16_t x87 = 0;
  // The sums' thread's own.
  uint64_t answered = 0;  // sums answered from a finished job
  uint64_t late = 0;      // asked for while the job ran, or after it was stopped or taken back
  // Any closer's.
  alignas(64) std::atomic<uint64_t> cancelled = 0;
  std::atomic<uint64_t> fence_waits = 0;
  std::atomic<int64_t> fence_longest_qpc = 0;
  std::atomic<bool> start_pending = false;  // the code check held at init and no game start has taken it yet
  bool thread_up = false;                   // written before the first frame, on the main thread
};
static State state;
static_assert(std::is_trivially_destructible_v<State>);
static_assert(std::atomic<uint32_t>::is_always_lock_free && sizeof(std::atomic<uint32_t>) == sizeof(uint32_t),
              "the parking word is what WaitOnAddress compares");

// The game's own walk of a node's effect table (read from its code; elf_sites_test holds each instruction): a slot whose
// key is the table's empty or deleted key is skipped before its value is read (a deleted slot may keep a dead pointer),
// then a null value. `visit(type)` says whether to go on.
template <typename Visit>
static void ForEachEffectType(const uint8_t* node, Visit&& visit) noexcept {
  const auto key_equal = reinterpret_cast<KeyEqualFn>(EFFECT_KEY_EQUAL);
  const auto* slots = *reinterpret_cast<const uint8_t* const*>(node + EFFECT_TABLE_SLOTS);
  const uint32_t capacity = *reinterpret_cast<const uint32_t*>(node + EFFECT_TABLE_CAPACITY);
  for (uint32_t index = 0; index < capacity; ++index) {
    const uint8_t* slot = slots + (index * EFFECT_SLOT_BYTES);
    if (key_equal(slot, node + EFFECT_EMPTY_KEY) || key_equal(slot, node + EFFECT_DELETED_KEY)) continue;
    auto* type = *reinterpret_cast<uint8_t* const*>(slot + EFFECT_SLOT_VALUE);
    if (type != nullptr && !visit(type)) return;
  }
}

// Takes a job back that the thread has not started; false: there was none.
static bool Cancel() noexcept {
  uint32_t seen = READY;
  if (!state.job.compare_exchange_strong(seen, IDLE, std::memory_order_acquire)) return false;
  state.cancelled.fetch_add(1, std::memory_order_relaxed);
  return true;
}

// The fence, on any thread, and on two at once: after it the thread reads none of the game's memory until the next
// hand-out.
static void Close() noexcept {
  uint32_t seen = state.job.load(std::memory_order_acquire);
  if (seen == IDLE || seen == DONE || Cancel()) return;
  seen = RUNNING;
  if (!state.job.compare_exchange_strong(seen, STOPPING, std::memory_order_acquire) && seen != STOPPING) return;
  wait_count::Wait wait(&wait_count::particle_fence, &wait_count::particle_fence_elsewhere);
  LARGE_INTEGER start = {};
  QueryPerformanceCounter(&start);
  uint32_t spins = 0;
  do {
    if (spins < FENCE_SPINS) {
      ++spins;
      _mm_pause();
    } else {
      wait.Yields();
      SwitchToThread();
    }
    seen = state.job.load(std::memory_order_acquire);
  } while (seen == RUNNING || seen == STOPPING);
  wait.End();
  LARGE_INTEGER end = {};
  QueryPerformanceCounter(&end);
  state.fence_waits.fetch_add(1, std::memory_order_relaxed);
  int64_t longest = state.fence_longest_qpc.load(std::memory_order_relaxed);
  while (longest < end.QuadPart - start.QuadPart
         && !state.fence_longest_qpc.compare_exchange_weak(longest, end.QuadPart - start.QuadPart,
                                                           std::memory_order_relaxed)) {
  }
}

static DWORD WINAPI CountThread(void* /*unused*/) noexcept {
  for (;;) {
    uint32_t seen = state.job.load(std::memory_order_acquire);
    if (seen != READY) {
      // Returns at once when a job was handed out since the load above.
      WaitOnAddress(&state.job, &seen, sizeof(seen), INFINITE);
      continue;
    }
    if (!state.job.compare_exchange_strong(seen, RUNNING, std::memory_order_acquire)) continue;
    // The game's count rounds in MXCSR's and the x87 control word's modes: the asking thread's, for the job only.
    const uint32_t own_mxcsr = _mm_getcsr();
    uint16_t own_x87 = 0;
    __asm__ volatile("fnstcw %0" : "=m"(own_x87));
    _mm_setcsr(state.mxcsr);
    __asm__ volatile("fldcw %0" : : "m"(state.x87));
    bool stopped = false;
    for (uint32_t index = 0; index < state.count && !stopped; ++index) {
      uint32_t value = 0;
      ForEachEffectType(state.nodes[index].node, [&](const uint8_t* type) {
        stopped = (state.job.load(std::memory_order_relaxed) != RUNNING);
        if (stopped) return false;
        value += reinterpret_cast<TypeCountFn>(uintptr_t{TYPE_COUNT})(type);
        return true;
      });
      state.nodes[index].value = value;
    }
    __asm__ volatile("fldcw %0" : : "m"(own_x87));
    _mm_setcsr(own_mxcsr);
    seen = RUNNING;
    if (stopped || !state.job.compare_exchange_strong(seen, DONE, std::memory_order_release)) {
      state.job.store(IDLE, std::memory_order_release);
    }
  }
}

// The thread, once, on the game's main thread at the game's start; its line. Without it no job is ever handed out.
static void StartThread(const LoaderApi& loader) noexcept {
  if (const ULONG logical = node_clears::UsableLogicalCpus(); logical < LOGICAL_CPUS_MIN) {
    loader.log("renodx_attila64: particles ahead: no thread (%lu logical CPUs), the sums stay on the game's thread",
               logical);
    return;
  }
  HANDLE thread =
      CreateThread(nullptr, 256 * 1024, &CountThread, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
  if (thread == nullptr) {
    loader.log("renodx_attila64: particles ahead: no thread (error %lu), the sums stay on the game's thread",
               GetLastError());
    return;
  }
  SetThreadDescription(thread, L"renodx_attila64 particles ahead");
  SetThreadPriority(thread, std::max(GetThreadPriority(GetCurrentThread()), THREAD_PRIORITY_ABOVE_NORMAL));
  CloseHandle(thread);
  state.thread_up = true;
  loader.log("renodx_attila64: particles ahead: on");
}

}  // namespace twattila::attila64_plugin::particle_ahead
