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
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <type_traits>

#include "battle_step.hpp"
#include "loader_api.h"
#include "plugin_block.h"

// ROW_HAND_OVER (pkge_design.md 8.3 / 12, pkge_addendum_e3.md 5 / 8). The battle step runs as a task beside the frame
// ("beside mode"); the tick function, on the game's main thread, waits for that task and takes its result, and the
// next task is created after it. The game hands a finished step over only at the frame's top (its frame handler's
// pass, called F below).
// - The measuring part (P6): the times around that hand-over, counted per tick and written as one line every
//   LINE_TICKS ticks. The step's own stamps come from the battle core row's hook on the task (hooks.hpp
//   StepTaskEntry), so without that row the line's wait, h and other threads print "-".
// - The points (P8, P9, OnPoint): inside the frame's draw, before and after its engine draw, a finished beside tick
//   that the frame's top could not take is handed over by the game's own calls in the game's order (the unit), while
//   the row's switch (core_wanted CORE_HAND_OVER_POINT) is on. The point after the engine draw is a second chance in
//   a frame, only while CORE_HAND_OVER_POINT_2 is also on. With the switch off nothing here changes what the game does.
namespace twattila::attila64_plugin::hand_over {

// The battle object (B) and its fields (pkge_addendum_e3.md 8.2, census pkge_census_cs A2 / A9).
inline constexpr size_t BATTLE_BESIDE = 0x645e8;     // a byte: not 0 = the step runs beside the frame
inline constexpr size_t BATTLE_TICK_TASK = 0x646f0;  // a pointer: the tick task, 0 = none
inline constexpr size_t BATTLE_MULTIPLAYER = 0x64478;   // a pointer: not 0 = a multiplayer battle
inline constexpr size_t BATTLE_TASK_RUNNING = 0x640f0;  // an int the tick task's thread writes: 1 while it runs
inline constexpr size_t BATTLE_FIRST_TICK = 0x640f8;    // a byte: not 0 = the tick function's catch-up branch is due
// Four request bytes the next-handler function 0xb9a3c0 reads: with all clear and no next handler from the frame's
// top its call with null changes nothing (pkge_addendum_e3.md 2).
inline constexpr std::array<size_t, 4> BATTLE_REQUESTS = {0x6451c, 0x6451e, 0x645c8, 0x645c9};
inline constexpr size_t BATTLE_FACTOR = 0x64564;       // a dword: ms since the tick, as the frame's prepare stored it
inline constexpr size_t BATTLE_TICK_NUMBER = 0x64570;  // a dword: the published tick number
// The battle's handler (H: the model update's second argument). Its table's offsets are bytes, as F's calls have
// them (`call qword ptr [rax + 0xd0]`); battle_step::Slot takes an index.
inline constexpr size_t HANDLER_TIME = 8;       // a dword: F adds each tick's ms (F 0x571214)
inline constexpr size_t HANDLER_BATTLE = 0x30;  // B (the notify 0xce79e0 and the sync's thunk 0xce7a20 load it)
inline constexpr uintptr_t HANDLER_VPTR = 0x3860af0;      // the battle handler's table (its symbol 0x3860ae0 + 0x10)
inline constexpr size_t HANDLER_CHECK = 0x00;             // the model update 0xce75f0 (F 0x5711f2)
inline constexpr size_t HANDLER_NOTIFY = 0xd0;            // 0xce79e0, after the span (F 0x57117d)
inline constexpr size_t HANDLER_NOTIFY_SKIPPED = 0xd8;    // 0xce79f0, the span skipped (F 0x5712a2)
inline constexpr size_t HANDLER_SYNC = 0xf0;              // 0xce7a20, the sync (F 0x57118e)
// The frame manager (M: F's `this`), loaded for F's only call (0x58a742 / 0x58a754), and its fields.
inline constexpr uintptr_t MANAGER_POINTER = 0x4c1a3d0;
inline constexpr size_t MANAGER_HANDLER_COUNT = 0x54;  // a dword (F 0x570858 `mov eax, dword ptr [r13 + 0x54]`)
inline constexpr size_t MANAGER_HANDLERS = 0x58;       // the handlers' pointers; F runs the last (F 0x57085e)
inline constexpr size_t MANAGER_STOPPED = 0x137;       // a byte F tests before every check (F 0x5711c1)
inline constexpr uintptr_t QUIT_REQUEST = 0x4c14900;   // a byte: bit 0 = the game's quit request (F 0x57126f)
// The game functions the unit calls at fixed addresses: F's two floating-point state calls around every check
// (F 0x5711bc, 0x571253; the draw's own at 0x571cef), and the span's three loops (F's inline loops
// 0x5710d9..0x571170 as functions of their own).
inline constexpr uintptr_t SET_FP_STATE = 0x4e8410;
inline constexpr uintptr_t CHECK_FP_STATE = 0x4e8a70;
inline constexpr uintptr_t UPDATE_CONTROLLERS = 0x56efd0;
inline constexpr uintptr_t UPDATE_VIEWS = 0x5701b0;
inline constexpr uintptr_t UPDATE_UIS = 0x570160;
// The model update's result (pkge_addendum_e3.md 5.3: 0xce770a..0xce7761).
inline constexpr size_t RESULT_BYTES = 0x28;
inline constexpr size_t RESULT_TICKED = 0x00;   // a byte
inline constexpr size_t RESULT_TICK_MS = 0x04;  // a dword
inline constexpr size_t RESULT_NEXT = 0x10;     // a pointer: the next handler
inline constexpr size_t RESULT_CODE = 0x18;     // a dword: the next handler's code
inline constexpr size_t RESULT_END = 0x20;      // a byte: the battle ends
inline constexpr size_t RESULT_VIEWS = 0x21;    // a byte: the span runs
// The float at 0x37896bc that F multiplies the record's two times by (ms to seconds).
inline constexpr float MS_TO_SECONDS = 0.001f;
static_assert(std::bit_cast<uint32_t>(MS_TO_SECONDS) == 0x3a83126f, "the game's constant, bit for bit");

// The game's calls of the unit, typed noexcept as hooks.hpp's: the game's own unwinder ends an exception in them.
// The model update returns its result (RESULT_BYTES) through `result`, also the return value.
using ModelUpdateFn = void*(ATTILA64_GAME_CALL*)(void* result, void* handler) noexcept;
using HandlerFn = void(ATTILA64_GAME_CALL*)(void* handler) noexcept;
// `state` is a whole register: both functions are `mov al, 1; ret` in this build and read none of it.
using FpStateFn = void(ATTILA64_GAME_CALL*)(uintptr_t state) noexcept;
using ManagerFn = void(ATTILA64_GAME_CALL*)(void* manager) noexcept;
// What F hands the views and the UIs for a tick, built as F builds it (F 0x571090..0x5710d0).
struct ViewRecord {
  uint32_t time = 0;     // the handler's time, after the tick's ms were added
  uint32_t tick_ms = 0;
  float time_seconds = 0.f;
  float tick_seconds = 0.f;
};
static_assert(sizeof(ViewRecord) == 16);
using ManagerRecordFn = void(ATTILA64_GAME_CALL*)(void* manager, const ViewRecord* record) noexcept;

// The game code the points and the unit stand on, as the battle step's (battle_step.hpp CODE_RANGES): FNV-1a 64 of its
// bytes in memory, checked at init and at the game's start. Ours (deviation: pkge_addendum_e3.md has no code check;
// the engine rows' pattern). No range holds a stack check, another party's known range or an x87 instruction.
inline constexpr std::array<battle_step::CodeRange, 12> CODE_RANGES = {{
    // F's hand-over pass: the span, the notify, the sync, the check loop's body. The unit copies its order.
    {.address = 0x571090, .length = 0x21d, .hash = 0x784172ec13fd3613},
    // F's load of the handler it runs (MANAGER_HANDLER_COUNT, MANAGER_HANDLERS).
    {.address = 0x570858, .length = 0xe, .hash = 0x5ac34199ca3aef80},
    // The model update after the five bytes its hook replaces (the result's layout).
    {.address = 0xce75f5, .length = 0x183, .hash = 0x364c1a8ec9fa28df},
    // The next-handler function (its null path changes nothing under a point's tests).
    {.address = 0xb9a3c0, .length = 0xc36, .hash = 0xb434de5643220d53},
    {.address = UPDATE_CONTROLLERS, .length = 0x4c, .hash = 0x48b1b2a45ab66be4},
    {.address = UPDATE_VIEWS, .length = 0x47, .hash = 0x8953f4552c7aaa34},
    {.address = UPDATE_UIS, .length = 0x4d, .hash = 0x8edd26052962149b},
    {.address = 0xce79e0, .length = 9, .hash = 0x58db229b3771d12f},  // the notify after the span
    {.address = 0xce79f0, .length = 9, .hash = 0x03c8031e26cda19f},  // the notify, the span skipped
    // The sync's thunk, its first instruction only: the 64-bit port's frame probe patches 0xce7a24.
    {.address = 0xce7a20, .length = 4, .hash = 0xca4db9da6842ee33},
    {.address = SET_FP_STATE, .length = 3, .hash = 0xa3703b1a918cfbeb},    // mov al, 1; ret
    {.address = CHECK_FP_STATE, .length = 3, .hash = 0xa3703b1a918cfbeb},  // mov al, 1; ret
}};
// The battle handler's table words the unit calls through.
inline constexpr std::array<battle_step::TableWord, 4> TABLE_WORDS = {{
    {.address = HANDLER_VPTR + HANDLER_CHECK, .value = 0xce75f0},
    {.address = HANDLER_VPTR + HANDLER_NOTIFY, .value = 0xce79e0},
    {.address = HANDLER_VPTR + HANDLER_NOTIFY_SKIPPED, .value = 0xce79f0},
    {.address = HANDLER_VPTR + HANDLER_SYNC, .value = 0xce7a20},
}};
// Where the game fetches a task (census pkge_census_cs D2), and its first five bytes in the game's file: the
// game-start line says whether the loader's hook, the game's bytes or other bytes stand there.
inline constexpr uintptr_t FETCH_ENTRY = 0x6e88f0;
inline constexpr std::array<uint8_t, 5> FETCH_ENTRY_BYTES = {0x55, 0x41, 0x57, 0x41, 0x56};
// Ours (pkge_design.md 12.3): a line per 1000 ticks is one per 100 s of battle at the game's 10 ticks a second.
inline constexpr uint32_t LINE_TICKS = 1000;
// Ours: the step's task runs on one of the game's task threads; 64 of them hold a line's steps on every CPU the battle
// core row supports (plugin_block.h CORE_UNSUPPORTED), and a step on a thread past them counts as "other".
inline constexpr size_t STEP_THREADS = 64;
// The trace (ours, p8 brief 2.6; R-019 item 2): one line at the first point hand-over after each of 20 published tick
// numbers of a battle, 200 + 100 i (the bench's window is ticks 200..2000), or a "none" line after TRACE_FRAMES frames
// without one. Bench only: armed while measuring and the row's switch is on.
inline constexpr uint32_t TRACE_FIRST_TICK = 200;
inline constexpr uint32_t TRACE_TICK_STEP = 100;
inline constexpr uint32_t TRACE_LAST_TICK = TRACE_FIRST_TICK + 19 * TRACE_TICK_STEP;
inline constexpr uint32_t TRACE_FRAMES = 100;
// The row's points in the frame's order: the sites HANDOVER_POINT_1 and HANDOVER_POINT_2 (hooks.hpp POINT_LABELS).
inline constexpr size_t POINT_COUNT = 2;
// The trace lines' word for each point; point 1's is P8's text, which the bench's regex reads.
inline constexpr std::array<const char*, POINT_COUNT> POINT_WORDS = {"point", "late point"};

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
  uint32_t point = 0;         // beside-mode ticks with a task that one of the row's points handed over (OnPoint's unit)
  uint32_t late_point = 0;    // the ones of `point` that ran in the second point's unit
  uint32_t inline_ticks = 0;  // every other tick: the step ran inside the tick function, or no task was out
  uint32_t waits = 0;
  int64_t wait_sum = 0;  // step end -> the tick function's entry
  uint32_t hs = 0;
  int64_t h_sum = 0;  // the last hand-over's tick entry -> the next step's start
  uint32_t threaded_steps = 0;
  std::array<StepThread, STEP_THREADS> threads = {};
};

// A result of the unit's check that F has to take itself (a next handler, its code or the battle's end): kept for
// the next model update call of the frame's top, with the handler, battle and tick number it belongs to.
struct Stash {
  bool valid = false;
  const void* handler = nullptr;  // compared only, never loaded through: another battle may have freed them
  const void* battle = nullptr;
  uint32_t tick = 0;
  std::array<uint8_t, RESULT_BYTES> bytes = {};
};

// Main only, no lock: the tick function runs on the game's main thread, and `measuring` and `frequency` are written
// once at the plugin's init, which the loader runs before any game code (the step's hook reads `measuring` too).
// The points' fields the same: the model update's hook and both points' handlers run on the game's main thread
// (`thread` holds the points to that).
struct State {
  bool measuring = false;
  int64_t frequency = 0;  // QueryPerformanceFrequency
  const uint8_t* battle = nullptr;
  int64_t last_handover = 0;  // the last top tick's entry; 0: none, or an inline tick since
  Line line = {};
  // The points (pkge_design.md 12.2, pkge_addendum_e3.md 8.3).
  uint8_t* handler = nullptr;  // the model update's last handler at a frame's top
  DWORD thread = 0;            // that call's thread
  uint32_t top_frame = 0;      // frames whose top ran the model update (the zero-length loop's calls: one frame)
  // Per point, the top_frame it last saw: each point acts once per counted frame (pkge_design.md 12.2).
  std::array<uint32_t, POINT_COUNT> point_frames = {};
  bool point_passed = false;   // a point ran since the last counted frame
  bool handed = false;         // this frame has its hand-over (the top's or a point's), or its top was not watched
  bool in_unit = false;        // the unit's own calls run: its check and tick are not a frame top's
  size_t unit_point = 0;       // the point whose unit runs or ran last (the 1000-tick line's late_point)
  bool refusal_logged = false;  // per battle
  // The frame top's last result.
  uint64_t top_next = 0;
  uint32_t top_code = 0;
  uint8_t top_end = 0;
  Stash stash = {};
  // The trace, per battle.
  uint32_t next_arm = TRACE_FIRST_TICK;  // the published tick number that arms next
  bool armed = false;                    // the next point hand-over writes the trace's line
  uint32_t armed_frames = 0;             // counted frames point 1 saw since the arming
  uint32_t top_tick = 0;                 // the published tick number after the frame top's last check (measuring only)
};

static StepStamps step_stamps;
static State state;
// The game code the points stand on is the code that was read (CheckGameCode): written at init and at the game's
// start (main.cpp), read by the hooks on the game's main thread. Not in State: the tests assign that as a whole.
static std::atomic<bool> code_read = false;

// The handler the frame manager runs, as F loads it (0x570858..0x570862), or null without one (F does not test the
// count: an inert guard).
[[nodiscard]] static void* TopHandler(uint8_t* manager) noexcept {
  const uint32_t handler_count = battle_step::At<uint32_t>(manager, MANAGER_HANDLER_COUNT);
  return ((handler_count == 0) ? nullptr : battle_step::At<void**>(manager, MANAGER_HANDLERS)[handler_count - 1]);
}

[[nodiscard]] static bool CheckGameCode(const LoaderApi& loader) noexcept {
  return battle_step::CheckCodeRanges(CODE_RANGES, TABLE_WORDS,
                                      "renodx_attila64: hand-over: game code differs (%#x+%#x)", loader);
}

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

// One call of the tick function, at its entry (`now`), before the game's own code. `block`: its core_wanted says
// whether the line names the second point's share.
static void OnTick(State* measure, StepStamps* stamps, const Block& block, const uint8_t* battle, int64_t now,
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
    // The unit's own tick is a point's hand-over; its entry time serves an h sample as a top tick's does.
    uint32_t* hand_overs = (measure->in_unit ? &line->point : &line->top);
    ++*hand_overs;
    if (measure->in_unit && measure->unit_point != 0) {
      ++line->late_point;
    }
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
  // Ours, bench only (p9 brief A, S-3): the second point's share of `point`, written only while that point's bit is
  // set, so the line of every start without it keeps its text (the bench reads it).
  char late_points[32] = "";
  if ((block.core_wanted.load(std::memory_order_relaxed) & CORE_HAND_OVER_POINT_2) != 0) {
    std::snprintf(late_points, sizeof(late_points), ", late point %u", line->late_point);
  }
  api.log("renodx_attila64: hand-over: %u ticks: top %u, point %u, inline %u, other threads %s, wait mean %s, "
          "h mean %s%s",
          line->ticks, line->top, line->point, line->inline_ticks, other_threads, wait_mean, h_mean, late_points);
  measure->line = {};
}

// One of the row's points (`point_index`: 0 and 1 = the sites HANDOVER_POINT_1 and HANDOVER_POINT_2): each once a
// frame inside the frame's draw, before and after its engine draw; called by its site's handler only while its own
// bit of core_wanted is on (hooks.hpp). The second one is a second chance: the same unit in a frame whose top and
// first point handed nothing over. Main only. Every test up to the unit is loads only: a skipped point makes no game
// call (pkge_addendum_e3.md 5.2; "skip, never wait").
static void OnPoint(State* point, Block* block, const LoaderApi& api, size_t point_index) noexcept {
  using battle_step::At;
  using battle_step::Slot;
  // Not `in_unit`: src pkge_addendum_e3.md 5.2.1. The thread: ours, an inert guard (the points and the model update
  // all run on the game's main thread: F's only caller is the main loop, 0x58a754); it keeps the unit off any other
  // thread if that ever changes.
  if (!code_read.load(std::memory_order_relaxed) || point->in_unit || GetCurrentThreadId() != point->thread) return;
  point->point_passed = true;
  // One chance a point and counted frame (src: pkge_design.md 12.2 / 8.3 R1): after a battle's end nothing moves, and
  // no point ever calls the game.
  if (point->point_frames[point_index] == point->top_frame) return;
  point->point_frames[point_index] = point->top_frame;
  // The trace gives up after TRACE_FRAMES counted frames with no hand-over or stash at a point (a frame whose top
  // handed over, a tick not due and a stop all count). Counted at point 1 only: it sees every frame point 2 sees (the
  // second site is reached only by falling through the engine draw's call behind the first), so a count at both would
  // halve the window.
  if (point->armed && point_index == 0) {
    if (point->armed_frames == TRACE_FRAMES) {
      point->armed = false;
      // The tick number that armed it, not the last top's: the bench joins the line by it.
      api.log("renodx_attila64: hand-over trace: tick %u: no point hand-over in %u frames",
              point->next_arm - TRACE_TICK_STEP, TRACE_FRAMES);
    } else {
      ++point->armed_frames;
    }
  }
  // The frame's top handed over, or was not watched (R1).
  if (point->handed) return;
  // Before any load through the handler: it was stored by a model update of an earlier moment, and a point also
  // runs in the first drawn frame after a battle's last check (F's exit 0x5712b0 sets byte [M + 0x130], that frame's
  // draw is skipped at 0x5716f7 and the next frame's head switches the handler at 0x57081e), when it can be destroyed.
  // src: the A-12 key N3 (M is loaded as for F's only call).
  auto* const manager = *reinterpret_cast<uint8_t* const*>(MANAGER_POINTER);
  if (manager == nullptr) return;
  // src: pkge_addendum_e3.md 5.2.3: the top's last result carries no next handler, code or end, so the check's call
  // of the next-handler function with null changes nothing.
  if (point->top_next != 0 || point->top_code != 0 || point->top_end != 0) return;
  // Ours as a test (the load is F's own): the stored handler is still the one F runs. Not so: the battle is over, its
  // handler was closed since the last model update.
  if (void* const top_handler = TopHandler(manager); top_handler == nullptr || top_handler != point->handler) return;
  uint8_t* const handler = point->handler;
  // Ours, an inert guard after the test above (the model update is the battle handler's own function): the unit
  // calls through this table.
  if (At<uintptr_t>(handler, 0) != HANDLER_VPTR) {
    if (!point->refusal_logged) {
      point->refusal_logged = true;
      api.log("renodx_attila64: hand-over: not the battle handler (%#llx)",
              static_cast<unsigned long long>(At<uintptr_t>(handler, 0)));
    }
    return;
  }
  auto* const battle = At<uint8_t*>(handler, HANDLER_BATTLE);
  if (battle == nullptr) return;  // ours, an inert guard
  // src: F tests it before every check (0x5711c1; the A-12 key N3).
  if (At<uint8_t>(manager, MANAGER_STOPPED) != 0) return;
  // src: pkge_design.md 8.3 R6: single player only.
  if (At<uint64_t>(battle, BATTLE_MULTIPLAYER) != 0) return;
  // src: pkge_addendum_e3.md 2 / 5.2.3.
  if (std::ranges::any_of(BATTLE_REQUESTS, [battle](size_t request) { return battle[request] != 0; })) return;
  // src: pkge_addendum_e3.md 5.2.4 (R4): only a finished beside tick, never the catch-up branch. The task's own word
  // is a filter only (relaxed): the game's ready test inside the check decides (R5).
  if (battle[BATTLE_BESIDE] == 0 || At<uint64_t>(battle, BATTLE_TICK_TASK) == 0 || battle[BATTLE_FIRST_TICK] != 0
      || std::atomic_ref<int32_t>(At<int32_t>(battle, BATTLE_TASK_RUNNING)).load(std::memory_order_relaxed) == 1) {
    return;
  }

  // The unit: F's pass for one check (F 0x5711b0..0x5712a8, read 12-04), the game's own calls in the game's order
  // with no code of ours between its writes (R0); only the record is built here, as F builds it. H's calls go through
  // its table as F makes them. `in_unit` around all of it (src: pkge_addendum_e3.md 5.3).
  // deviation (impl_plan_1201 R3; the A-12 key, deviation 8: OK): the blend factor's function 0xb99d80 is not run
  // again here. It is not factor-only (a second call a frame would run the sound manager's and the camera manager's
  // per-frame work twice), and no reader of the factor follows either point in the frame.
  // F's `more` byte (+0x08) is not read: one hand-over a frame (R1).
  const auto set_fp_state = reinterpret_cast<FpStateFn>(SET_FP_STATE);
  // The trace's reads before the unit, only when armed: the factor as the frame's prepare left it (the A-12 key N1),
  // the published tick number (not the top's: a tick was published between the frame's top and this point, "mixed"),
  // and the time before the unit's first game call. Locals for their place in the order: the unit changes all three.
  const bool traced = point->armed;
  const uint32_t traced_factor = (traced ? At<uint32_t>(battle, BATTLE_FACTOR) : 0);
  const uint32_t traced_tick = (traced ? At<uint32_t>(battle, BATTLE_TICK_NUMBER) : 0);
  const int64_t unit_start = (traced ? Now() : 0);
  point->unit_point = point_index;
  point->in_unit = true;
  set_fp_state(1);  // src: F 0x5711bc (the A-12 key N3)
  alignas(16) std::array<uint8_t, RESULT_BYTES> result = {};
  // src: F 0x5711f2. It enters the model update's hook, which passes it through (`in_unit`).
  Slot<ModelUpdateFn>(handler, HANDLER_CHECK / sizeof(void*))(result.data(), handler);
  const bool ticked = result[RESULT_TICKED] != 0;
  const uint32_t tick_ms = At<uint32_t>(result.data(), RESULT_TICK_MS);
  // Ours (pkge_addendum_e3.md 5.3.1): F's loop has ended at either point, so a next handler or the battle's end is F's
  // to take at its next top.
  const bool for_the_top = At<uint64_t>(result.data(), RESULT_NEXT) != 0
                           || At<uint32_t>(result.data(), RESULT_CODE) != 0 || result[RESULT_END] != 0;

  // src: F 0x571210..0x571214, at F's place (after the check, before the FP check): `add dword ptr [rbx + 8], eax`,
  // a dword (the A-12 key N2). Ours: none for a result F takes from the stash, where F adds it itself.
  if (ticked && !for_the_top) {
    At<uint32_t>(handler, HANDLER_TIME) += tick_ms;
    point->handed = true;
  }
  reinterpret_cast<FpStateFn>(CHECK_FP_STATE)(1);  // src: F 0x571253
  if (for_the_top) {
    point->stash = {.valid = true, .handler = handler, .battle = battle,
                    .tick = At<uint32_t>(battle, BATTLE_TICK_NUMBER), .bytes = result};
    point->handed = true;
    if (traced) {
      point->armed = false;
      api.log("renodx_attila64: hand-over trace: tick %u at the top, %s %u stashed (code %u, end %u)", point->top_tick,
              POINT_WORDS[point_index], traced_tick, At<uint32_t>(result.data(), RESULT_CODE),
              uint32_t{result[RESULT_END]});
    }
  } else if (At<uint8_t>(manager, MANAGER_STOPPED) == 0 && (*reinterpret_cast<const uint8_t*>(QUIT_REQUEST) & 1) == 0
             && ticked) {
    // Past F's three ways out with no span and no sync (F, read 12-04; not in the addendum): the manager stopped
    // (0x571260) or the game's quit request (0x57126f), both for F's exit 0x5712b0 with the add above kept; and not
    // ticked (0x57127e -> 0x571194: not due by the game's own rule, R5: pause, speed, its accumulator).
    if (result[RESULT_VIEWS] != 0) {
      // src: F 0x571090..0x5710d0: each float is cvtsi2ss of the zero-extended dword, then mulss by the constant.
      const uint32_t time = At<uint32_t>(handler, HANDLER_TIME);
      const ViewRecord record = {.time = time,
                                 .tick_ms = tick_ms,
                                 .time_seconds = static_cast<float>(int64_t{time}) * MS_TO_SECONDS,
                                 .tick_seconds = static_cast<float>(int64_t{tick_ms}) * MS_TO_SECONDS};
      // The game's own loop functions, byte for byte F's inline loops 0x5710d9..0x571170.
      reinterpret_cast<ManagerFn>(UPDATE_CONTROLLERS)(manager);
      reinterpret_cast<ManagerRecordFn>(UPDATE_VIEWS)(manager, &record);
      reinterpret_cast<ManagerRecordFn>(UPDATE_UIS)(manager, &record);
      Slot<HandlerFn>(handler, HANDLER_NOTIFY / sizeof(void*))(handler);  // src: F 0x57117d
    } else {
      Slot<HandlerFn>(handler, HANDLER_NOTIFY_SKIPPED / sizeof(void*))(handler);  // src: F 0x5712a2
    }
    Slot<HandlerFn>(handler, HANDLER_SYNC / sizeof(void*))(handler);  // src: F 0x57118e
    battle_step::SetLane(block, ENGINE_ACTIVE, ENGINE_HAND_OVER_SHIFT);
    if (traced) {
      // The raw counter values are for the join with the bench's WPR samples (their clock is this counter).
      const int64_t unit_end = Now();
      point->armed = false;
      api.log("renodx_attila64: hand-over trace: tick %u at the top, factor %u, %s %u -> %u, unit %lld..%lld qpc "
              "(%.3f ms), mixed %u",
              point->top_tick, traced_factor, POINT_WORDS[point_index], traced_tick,
              At<uint32_t>(battle, BATTLE_TICK_NUMBER),
              static_cast<long long>(unit_start), static_cast<long long>(unit_end),
              static_cast<double>(unit_end - unit_start) * 1000.0 / static_cast<double>(point->frequency),
              uint32_t{traced_tick != point->top_tick});
    }
  }
  // Ours in this place (src: the frame's draw, 0x571cef `xor edi, edi; call 0x4e8410` before its scene loop, in
  // which both points run): F never runs its pass inside the draw, so the unit puts back the value the draw set.
  set_fp_state(0);
  point->in_unit = false;
}

}  // namespace twattila::attila64_plugin::hand_over
