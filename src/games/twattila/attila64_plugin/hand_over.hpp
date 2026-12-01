/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <type_traits>

#include "loader_api.h"

// ROW_HAND_OVER, its measuring part (pkge_design.md 12, pkge_addendum_e3.md 8; P6): the times around the game's
// hand-over of a finished battle step to the frame, counted per tick and written as one line every LINE_TICKS ticks.
// Nothing here changes what the game does: the row's point (P8) is not built. The battle step runs as a task beside
// the frame ("beside mode"); the tick function, on the game's main thread, waits for that task and takes its result,
// and the next task is created after it. The step's own stamps come from the battle core row's hook on the task
// (hooks.hpp StepTaskEntry), so without that row the line's wait, h and other threads print "-".
namespace twattila::attila64_plugin::hand_over {

// The battle object's fields the tick function branches on (pkge_addendum_e3.md 8.2, census pkge_census_cs A2).
inline constexpr size_t BATTLE_BESIDE = 0x645e8;     // a byte: not 0 = the step runs beside the frame
inline constexpr size_t BATTLE_TICK_TASK = 0x646f0;  // a pointer: the tick task, 0 = none
// Where the game fetches a task (census pkge_census_cs D2), and its first five bytes in the game's file: the
// game-start line says whether the loader's hook, the game's bytes or other bytes stand there.
inline constexpr uintptr_t FETCH_ENTRY = 0x6e88f0;
inline constexpr std::array<uint8_t, 5> FETCH_ENTRY_BYTES = {0x55, 0x41, 0x57, 0x41, 0x56};
// Ours (pkge_design.md 12.3): a line per 1000 ticks is one per 100 s of battle at the game's 10 ticks a second.
inline constexpr uint32_t LINE_TICKS = 1000;
// Ours: the step's task runs on one of the game's task threads; 64 of them hold a line's steps on every CPU the battle
// core row supports (plugin_block.h CORE_UNSUPPORTED), and a step on a thread past them counts as "other".
inline constexpr size_t STEP_THREADS = 64;

// The last battle step's times (QueryPerformanceCounter): written on the step's thread, taken by the tick on main.
struct StepStamps {
  std::shared_mutex mutex;
  int64_t start = 0;  // 0: no step since the last take
  int64_t end = 0;    // 0: still running
  DWORD thread = 0;
};
static_assert(std::is_trivially_destructible_v<StepStamps>,
              "no exit-time destructor: a task thread may still stamp while the process ends");

struct StepThread {
  DWORD thread = 0;  // 0: free
  uint32_t steps = 0;
};

// One line's counts: ticks = top + point + inline_ticks.
struct Line {
  uint32_t ticks = 0;
  uint32_t top = 0;           // beside-mode ticks with a task: the hand-over at the frame's top
  uint32_t point = 0;         // the row's point (P8); 0 until then
  uint32_t inline_ticks = 0;  // every other tick: the step ran inside the tick function, or no task was out
  uint32_t waits = 0;
  int64_t wait_sum = 0;  // step end -> the tick function's entry
  uint32_t hs = 0;
  int64_t h_sum = 0;  // the last hand-over's tick entry -> the next step's start
  uint32_t threaded_steps = 0;
  std::array<StepThread, STEP_THREADS> threads = {};
};

// Main only, no lock: the tick function runs on the game's main thread, and `measuring` and `frequency` are written
// once at the plugin's init, which the loader runs before any game code (the step's hook reads `measuring` too).
struct State {
  bool measuring = false;
  int64_t frequency = 0;  // QueryPerformanceFrequency
  const uint8_t* battle = nullptr;
  int64_t last_handover = 0;  // the last top tick's entry; 0: none, or an inline tick since
  Line line = {};
};

static StepStamps step_stamps;
static State state;

static int64_t Now() noexcept {
  LARGE_INTEGER now = {};
  QueryPerformanceCounter(&now);
  return now.QuadPart;
}

// A step starts: its end is not known yet, whatever the last step left.
static void NoteStepStart(StepStamps* stamps, int64_t now, DWORD thread) noexcept {
  const std::scoped_lock lock(stamps->mutex);
  stamps->start = now;
  stamps->end = 0;
  stamps->thread = thread;
}

// The step that stamped `start` ends. Only under its own start: a step that signals the game inside its function and
// gets here after the next step's start would write its end under that step's start (a wait of about one tick, not 0).
static void NoteStepEnd(StepStamps* stamps, int64_t start, int64_t now) noexcept {
  const std::scoped_lock lock(stamps->mutex);
  if (stamps->start != start) return;
  stamps->end = now;
}

// One call of the tick function, at its entry (`now`), before the game's own code.
static void OnTick(State* measure, StepStamps* stamps, const uint8_t* battle, int64_t now,
                   const LoaderApi& api) noexcept {
  int64_t step_start = 0;
  int64_t step_end = 0;
  DWORD step_thread = 0;
  // Limits of the take (kp6_ S2; no cheap fix without a tick-exit or sync stamp): a task not started at tick N's entry
  // gives no sample (top - wait n counts them); if a join loop or main runs it inside tick N and step N+1 has not
  // started by tick N+1's entry, tick N+1 takes step N's stamps (wait about one tick, h a few us). And the start's time
  // is read before NoteStepStart's lock, so a stamp landing just after this take is read one tick late (the
  // `start >= last_handover` guard below drops its h; its wait counts).
  {
    const std::scoped_lock lock(stamps->mutex);
    step_start = stamps->start;
    step_end = stamps->end;
    step_thread = stamps->thread;
    stamps->start = 0;
    stamps->end = 0;
    stamps->thread = 0;
  }
  // Another battle: no partial line, and no sample across battles (the stamps taken may be the old battle's).
  if (battle != measure->battle) {
    measure->battle = battle;
    measure->line = {};
    measure->last_handover = 0;
    step_start = 0;
  }
  Line* line = &measure->line;
  uint64_t tick_task = 0;
  std::memcpy(&tick_task, battle + BATTLE_TICK_TASK, sizeof(tick_task));
  if (battle[BATTLE_BESIDE] != 0 && tick_task != 0) {
    ++line->top;
    if (step_start != 0) {
      ++line->threaded_steps;
      const auto slot = std::ranges::find_if(line->threads, [step_thread](const StepThread& entry) {
        return entry.thread == step_thread || entry.thread == 0;
      });
      if (slot != line->threads.end()) {
        slot->thread = step_thread;
        ++slot->steps;
      }
      // Ours (p6 brief 2.4): a step still running at the tick's entry waited 0 (main reached the tick first, so
      // nothing was idle); dropping those samples would bias the mean up in the big battles the row is for.
      ++line->waits;
      line->wait_sum += ((step_end == 0) ? 0 : std::max<int64_t>(0, now - step_end));
      // deviation (ours, p6 brief 2.4): the design's h ends at the sync's return; that function is the loader's row, so
      // h ends at the next step's start: the design's h plus the task's create -> start latency.
      if (measure->last_handover != 0 && step_start >= measure->last_handover) {
        ++line->hs;
        line->h_sum += step_start - measure->last_handover;
      }
    }
    measure->last_handover = now;
  } else {
    ++line->inline_ticks;
    measure->last_handover = 0;
  }
  ++line->ticks;
  if (line->ticks != LINE_TICKS) return;

  char other_threads[16] = "-";
  if (line->threaded_steps != 0) {
    const uint32_t most_steps = std::ranges::max_element(line->threads, {}, &StepThread::steps)->steps;
    std::snprintf(other_threads, sizeof(other_threads), "%u", line->threaded_steps - most_steps);
  }
  const auto mean = [measure](int64_t sum, uint32_t count, char* text, size_t capacity) {
    if (count != 0) {
      std::snprintf(text, capacity, "%.3f ms (n %u)",
                    static_cast<double>(sum) * 1000.0 / static_cast<double>(measure->frequency) / count, count);
    }
  };
  char wait_mean[48] = "-";
  char h_mean[48] = "-";
  mean(line->wait_sum, line->waits, wait_mean, sizeof(wait_mean));
  mean(line->h_sum, line->hs, h_mean, sizeof(h_mean));
  api.log("renodx_attila64: hand-over: %u ticks: top %u, point %u, inline %u, other threads %s, wait mean %s, "
          "h mean %s",
          line->ticks, line->top, line->point, line->inline_ticks, other_threads, wait_mean, h_mean);
  measure->line = {};
}

}  // namespace twattila::attila64_plugin::hand_over
