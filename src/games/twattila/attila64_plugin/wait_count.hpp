/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>

#include "loader_api.h"

// A lab build's count (build.ps1 -WaitCount, never a player's DLL): how often the main thread's two waits, the node
// clears' join (hooks.hpp NodeClearsEntry) and the particle thread's fence (particle_ahead.hpp Close), get past their
// pauses, and for how long. Both pause a fixed number of times and give the core away after it; the usual form is a short
// spin, then a real wait on the word (Microsoft's WaitOnAddress; std::atomic::wait), which only pays if they get there.
// - One line with the totals since the start, every LINE_MS: a game that is ended from outside has no end to log at, so
//   the log's last line is the session's count, at most LINE_MS old.
// - Without the build's define every call here is empty and the DLL is the player's, byte for byte (its debug record
//   aside).
namespace twattila::attila64_plugin::wait_count {

#if defined(ATTILA64_WAIT_COUNT)
inline constexpr bool ON = true;
#else
inline constexpr bool ON = false;
#endif
inline constexpr ULONGLONG LINE_MS = 30000;

struct Totals {
  std::atomic<uint64_t> frames = 0;  // calls of the hook the wait is in, on the main thread
  std::atomic<uint64_t> waits = 0;
  std::atomic<uint64_t> past_pauses = 0;  // waits that gave the core away at least once
  std::atomic<uint64_t> past_yields = 0;  // of them, those that came to Sleep(0)
  std::atomic<uint64_t> yields = 0;       // SwitchToThread calls
  std::atomic<uint64_t> sleeps = 0;       // Sleep(0) calls
  std::atomic<int64_t> ticks = 0;         // in the waits, whole
  std::atomic<int64_t> past_ticks = 0;    // from the end of the pauses to the end of the wait
  std::atomic<int64_t> past_longest = 0;
};
static Totals node_join;
static Totals particle_fence;
// The same fence on the game's other threads: a node update or an effect walk there waits too.
static Totals particle_fence_elsewhere;
static std::atomic<DWORD> main_tid = 0;
static std::atomic<ULONGLONG> next_line = 0;

[[nodiscard]] static int64_t Now() noexcept {
  LARGE_INTEGER now = {};
  QueryPerformanceCounter(&now);
  return now.QuadPart;
}

// One wait, from its first check to End.
struct Wait {
  Totals* totals = nullptr;
  int64_t started = 0;
  int64_t past_started = 0;
  uint64_t yields = 0;
  uint64_t sleeps = 0;

  // `elsewhere`: the totals of a wait on another thread than the main one.
  explicit Wait(Totals* main, Totals* elsewhere) noexcept {
    if constexpr (ON) {
      totals = ((GetCurrentThreadId() == main_tid.load(std::memory_order_relaxed)) ? main : elsewhere);
      started = Now();
    }
  }
  // Before each SwitchToThread, and before each Sleep(0).
  void Yields() noexcept {
    if constexpr (ON) {
      if (yields++ == 0) {
        past_started = Now();
      }
    }
  }
  void Sleeps() noexcept {
    if constexpr (ON) {
      ++sleeps;
    }
  }
  void End() const noexcept {
    if constexpr (ON) {
      const int64_t ended = Now();
      totals->waits.fetch_add(1, std::memory_order_relaxed);
      totals->ticks.fetch_add(ended - started, std::memory_order_relaxed);
      if (yields == 0) return;
      const int64_t past = ended - past_started;
      totals->past_pauses.fetch_add(1, std::memory_order_relaxed);
      totals->past_yields.fetch_add(((sleeps != 0) ? 1 : 0), std::memory_order_relaxed);
      totals->yields.fetch_add(yields, std::memory_order_relaxed);
      totals->sleeps.fetch_add(sleeps, std::memory_order_relaxed);
      totals->past_ticks.fetch_add(past, std::memory_order_relaxed);
      int64_t longest = totals->past_longest.load(std::memory_order_relaxed);
      while (longest < past && !totals->past_longest.compare_exchange_weak(longest, past, std::memory_order_relaxed)) {
      }
    }
  }
};

// Once a frame from each wait's hook, on the game's main thread and before its wait: a frame of these totals, and the
// line when it is due.
static void Frame(Totals* totals, const LoaderApi& loader) noexcept {
  if constexpr (ON) {
    main_tid.store(GetCurrentThreadId(), std::memory_order_relaxed);
    totals->frames.fetch_add(1, std::memory_order_relaxed);
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG due = next_line.load(std::memory_order_relaxed);
    if (now < due) return;
    next_line.store(now + LINE_MS, std::memory_order_relaxed);
    if (due == 0) {
      loader.log("renodx_attila64: wait count: on (a lab build, not for players)");
      return;
    }
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    const auto text = [&](const Totals& counted, char (*words)[256]) {
      const auto milliseconds = [&](const std::atomic<int64_t>& ticks) {
        return static_cast<double>(ticks.load(std::memory_order_relaxed)) * 1000.0
               / static_cast<double>(frequency.QuadPart);
      };
      std::snprintf(*words, sizeof(*words),
                    "frames %llu, waits %llu (%.3f ms), past the pauses %llu (%.3f ms, longest %.4f ms, yields %llu), "
                    "slept %llu (%llu)",
                    counted.frames.load(std::memory_order_relaxed), counted.waits.load(std::memory_order_relaxed),
                    milliseconds(counted.ticks), counted.past_pauses.load(std::memory_order_relaxed),
                    milliseconds(counted.past_ticks), milliseconds(counted.past_longest),
                    counted.yields.load(std::memory_order_relaxed), counted.past_yields.load(std::memory_order_relaxed),
                    counted.sleeps.load(std::memory_order_relaxed));
    };
    char join[256];
    char fence[256];
    char elsewhere[256];
    text(node_join, &join);
    text(particle_fence, &fence);
    text(particle_fence_elsewhere, &elsewhere);
    loader.log("renodx_attila64: wait count: node join: %s; particle fence: %s; the fence on other threads: %s", join,
               fence, elsewhere);
  }
}

}  // namespace twattila::attila64_plugin::wait_count
