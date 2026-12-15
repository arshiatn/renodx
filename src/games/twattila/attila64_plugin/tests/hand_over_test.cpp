/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The hand-over row's measuring part without a game (hand_over.hpp): the 1000-tick line's counts, means and text on
// scripted ticks and step stamps with given times (a frequency of 1 000 000, so the means are exact; H13: the counter's
// real 10 000 000); then the row's hooks as shipped (hooks.hpp TickEntry, ModelUpdateEntry, StepTaskEntry) with fake
// functions for the game's.
// The row's point (hand_over.hpp OnPoint, hooks.hpp ModelUpdateEntry) on a fake frame manager, handler and battle, with
// fakes for the game's functions at their own addresses in the reserved game range and a fake handler table at the
// game's: which frames the point acts in, the unit's calls and their order, the stash, the lanes, the trace's lines;
// and the row's second point (the T-K rows): the same unit, one hand-over a frame across both points.
// hand_over_test.exe; exit code = failures.

#include <windows.h>

#include <immintrin.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <shared_mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../hooks.hpp"
#include "../patcher.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

constexpr int64_t FREQUENCY = 1'000'000;  // the times below are microseconds
constexpr int64_t TICK_TIME = 100'000;    // the game's 100 ms tick
constexpr int64_t FIRST_TICK = 10'000;
constexpr uint64_t TICK_TASK = 0x7a5c0;
constexpr DWORD THREAD_A = 0xa1;
constexpr DWORD THREAD_B = 0xb2;
constexpr DWORD THREAD_C = 0xc3;

// The game's tick function, model update and step task: what each got, and a result of its own.
constexpr uint32_t TICK_RESULT = 0x1234abcd;
struct TickCalls {
  uint32_t calls = 0;
  const uint8_t* battle = nullptr;
  const void* tick_record = nullptr;
};
TickCalls tick_calls;
ATTILA64_GAME_CALL uint32_t GameTick(uint8_t* battle, void* tick_record) noexcept {
  tick_calls = {.calls = tick_calls.calls + 1, .battle = battle, .tick_record = tick_record};
  return TICK_RESULT;
}

struct ModelUpdateCalls {
  uint32_t calls = 0;
  const void* result = nullptr;
  const void* handler = nullptr;
};
ModelUpdateCalls model_update_calls;
std::array<uint8_t, 0x28> model_update_result = {};
ATTILA64_GAME_CALL void* GameModelUpdate(void* result, void* handler) noexcept {
  model_update_calls = {.calls = model_update_calls.calls + 1, .result = result, .handler = handler};
  return model_update_result.data();
}

// The stamps as they are while the game's step runs. The step returns at a later time than its start stamp's (the
// counter's step is 100 ns). With `next_step_thread` set it signals the game first, and the next step's start on that
// thread lands before this one returns (`next_start`: its time).
struct StepCalls {
  uint32_t calls = 0;
  const void* task = nullptr;
  int64_t start = 0;
  int64_t end = 0;
  DWORD thread = 0;
  int64_t next_start = 0;
};
StepCalls step_calls;
DWORD next_step_thread = 0;
int step_result = 0;
ATTILA64_GAME_CALL void* GameStep(void* task) noexcept {
  {
    const std::shared_lock lock(hand_over::step_stamps.mutex);
    step_calls = {.calls = step_calls.calls + 1,
                  .task = task,
                  .start = hand_over::step_stamps.start,
                  .end = hand_over::step_stamps.end,
                  .thread = hand_over::step_stamps.thread};
  }
  while (hand_over::Now() == step_calls.start) {
  }
  if (next_step_thread != 0) {
    step_calls.next_start = hand_over::Now();
    hand_over::NoteStepStart(&hand_over::step_stamps, step_calls.next_start, next_step_thread);
  }
  return &step_result;
}

std::vector<std::string> HandOverLines() {
  std::vector<std::string> lines;
  const std::shared_lock lock(log_mutex);
  for (const std::string& line : log_lines) {
    if (line.find("hand-over: ") != std::string::npos) {
      lines.push_back(line);
    }
  }
  return lines;
}

void ClearLog() {
  const std::scoped_lock lock(log_mutex);
  log_lines.clear();
}

size_t LoggedCount(const char* text) {
  const std::shared_lock lock(log_mutex);
  return static_cast<size_t>(
      std::ranges::count_if(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; }));
}

// A battle as the tick function reads it: its beside-mode byte and its tick task.
void SetMode(std::vector<uint8_t>* battle, uint8_t beside, uint64_t tick_task) {
  battle->resize(hand_over::BATTLE_TICK_TASK + sizeof(tick_task));
  (*battle)[hand_over::BATTLE_BESIDE] = beside;
  std::memcpy(battle->data() + hand_over::BATTLE_TICK_TASK, &tick_task, sizeof(tick_task));
}

int64_t TickNow(int64_t tick) { return FIRST_TICK + (tick * TICK_TIME); }

// A whole step before the tick at `now`: started `h` after the tick before it, ended `wait` before this one.
void NoteStep(hand_over::StepStamps* stamps, int64_t now, DWORD thread, int64_t h, int64_t wait) {
  hand_over::NoteStepStart(stamps, now - TICK_TIME + h, thread);
  hand_over::NoteStepEnd(stamps, now - TICK_TIME + h, now - wait);
}

// One measuring run: its own state and stamps, and one battle in beside mode with a task.
struct Run {
  hand_over::State state = {.measuring = true, .frequency = FREQUENCY};
  hand_over::StepStamps stamps;
  std::vector<uint8_t> battle;
};

// The point's game. Every game function the unit calls, in the order it was called.
enum Call : uint8_t {
  CALL_SET_FP_1,
  CALL_SET_FP_0,
  CALL_CHECK,
  CALL_CHECK_FP,
  CALL_CONTROLLERS,
  CALL_VIEWS,
  CALL_UIS,
  CALL_NOTIFY,
  CALL_NOTIFY_SKIPPED,
  CALL_SYNC,
  CALL_WRONG_SLOT,  // a table word no call of the unit may use
};
std::vector<Call> calls;
const std::vector<Call> ACT = {CALL_SET_FP_1, CALL_CHECK,  CALL_CHECK_FP, CALL_CONTROLLERS, CALL_VIEWS,
                               CALL_UIS,      CALL_NOTIFY, CALL_SYNC,     CALL_SET_FP_0};
const std::vector<Call> ACT_WITHOUT_VIEWS = {CALL_SET_FP_1,       CALL_CHECK, CALL_CHECK_FP,
                                             CALL_NOTIFY_SKIPPED, CALL_SYNC,  CALL_SET_FP_0};
const std::vector<Call> STOPPED = {CALL_SET_FP_1, CALL_CHECK, CALL_CHECK_FP, CALL_SET_FP_0};
const std::vector<Call> CHECK_ONLY = {CALL_CHECK};
int bad_arguments = 0;  // a fake that got another object than the world's

// A battle (B) and its handler (H), and the frame manager (M) with its list of one handler.
struct FakeBattle {
  std::vector<uint8_t> battle;
  alignas(8) std::array<uint8_t, 0x40> handler = {};
};
struct PointWorld {
  std::array<FakeBattle, 2> battles;
  alignas(8) std::array<uint8_t, 0x140> manager = {};
  std::array<void*, 1> handlers = {};
};
PointWorld world;
// A handler table whose every word is the wrong-slot fake, for a handler that is not the battle's.
std::array<void*, 256> other_table = {};

// The model update's result, as the game writes it.
struct ResultFields {
  bool ticked = false;
  uint32_t tick_ms = 0;
  bool views = false;
  uint64_t next = 0;
  uint32_t code = 0;
  uint8_t end = 0;
};
constexpr ResultFields NOT_DUE = {};
constexpr ResultFields TICKED = {.ticked = true, .tick_ms = 100, .views = true};
std::array<uint8_t, hand_over::RESULT_BYTES> MakeResult(const ResultFields& fields) {
  std::array<uint8_t, hand_over::RESULT_BYTES> result = {};
  result[hand_over::RESULT_TICKED] = (fields.ticked ? 1 : 0);
  battle_step::At<uint32_t>(result.data(), hand_over::RESULT_TICK_MS) = fields.tick_ms;
  battle_step::At<uint64_t>(result.data(), hand_over::RESULT_NEXT) = fields.next;
  battle_step::At<uint32_t>(result.data(), hand_over::RESULT_CODE) = fields.code;
  result[hand_over::RESULT_END] = fields.end;
  result[hand_over::RESULT_VIEWS] = (fields.views ? 1 : 0);
  return result;
}

// What the game's model update does on its next call.
enum After : uint8_t { AFTER_NOTHING, AFTER_MANAGER_STOPPED, AFTER_QUIT_BIT, AFTER_QUIT_OTHER_BIT };
struct CheckScript {
  std::array<uint8_t, hand_over::RESULT_BYTES> result = {};
  After after = AFTER_NOTHING;  // what it leaves in the manager or in the quit request byte
  bool ticks = false;           // it runs the tick function, as the game's does for a tick that is due
};
CheckScript check_script;
uint32_t time_at_fp_check = 0;  // the handler's time when the check of the floating-point state ran
hand_over::ViewRecord views_record;
hand_over::ViewRecord uis_record;
uintptr_t check_return_slot = 0;

uint8_t* CurrentHandler() { return static_cast<uint8_t*>(world.handlers[0]); }

ATTILA64_GAME_CALL void FakeSetFpState(uintptr_t fp_state) noexcept {
  bad_arguments += ((fp_state > 1) ? 1 : 0);
  calls.push_back((fp_state == 1) ? CALL_SET_FP_1 : CALL_SET_FP_0);
}
ATTILA64_GAME_CALL void FakeCheckFpState(uintptr_t fp_state) noexcept {
  bad_arguments += ((fp_state != 1) ? 1 : 0);
  calls.push_back(CALL_CHECK_FP);
  time_at_fp_check = battle_step::At<uint32_t>(CurrentHandler(), hand_over::HANDLER_TIME);
}
ATTILA64_GAME_CALL void FakeControllers(void* manager) noexcept {
  bad_arguments += ((manager != world.manager.data()) ? 1 : 0);
  calls.push_back(CALL_CONTROLLERS);
}
ATTILA64_GAME_CALL void FakeViews(void* manager, const hand_over::ViewRecord* record) noexcept {
  bad_arguments += ((manager != world.manager.data()) ? 1 : 0);
  calls.push_back(CALL_VIEWS);
  views_record = *record;
}
ATTILA64_GAME_CALL void FakeUis(void* manager, const hand_over::ViewRecord* record) noexcept {
  bad_arguments += ((manager != world.manager.data()) ? 1 : 0);
  calls.push_back(CALL_UIS);
  uis_record = *record;
}
ATTILA64_GAME_CALL void FakeNotify(void* handler) noexcept {
  bad_arguments += ((handler != CurrentHandler()) ? 1 : 0);
  calls.push_back(CALL_NOTIFY);
}
ATTILA64_GAME_CALL void FakeNotifySkipped(void* handler) noexcept {
  bad_arguments += ((handler != CurrentHandler()) ? 1 : 0);
  calls.push_back(CALL_NOTIFY_SKIPPED);
}
// The sync publishes the tick: the battle's tick number goes up by one.
ATTILA64_GAME_CALL void FakeSync(void* handler) noexcept {
  bad_arguments += ((handler != CurrentHandler()) ? 1 : 0);
  calls.push_back(CALL_SYNC);
  ++battle_step::At<uint32_t>(battle_step::At<uint8_t*>(handler, hand_over::HANDLER_BATTLE),
                              hand_over::BATTLE_TICK_NUMBER);
}
ATTILA64_GAME_CALL void FakeWrongSlot() noexcept { calls.push_back(CALL_WRONG_SLOT); }
// The game's model update, behind the hook (originals[LABEL_CHECK_ENTRY]). Never inlined: T-H13 compares where its
// return address stands.
[[clang::noinline]] ATTILA64_GAME_CALL void* PointCheck(void* result, void* handler) noexcept {
  calls.push_back(CALL_CHECK);
  std::memcpy(result, check_script.result.data(), check_script.result.size());
  if (check_script.ticks) {
    int tick_record = 0;
    TickEntry(battle_step::At<uint8_t*>(handler, hand_over::HANDLER_BATTLE), &tick_record);
  }
  switch (check_script.after) {
    case AFTER_MANAGER_STOPPED: world.manager[hand_over::MANAGER_STOPPED] = 1; break;
    case AFTER_QUIT_BIT:        *reinterpret_cast<uint8_t*>(hand_over::QUIT_REQUEST) = 1; break;
    case AFTER_QUIT_OTHER_BIT:  *reinterpret_cast<uint8_t*>(hand_over::QUIT_REQUEST) = 2; break;
    case AFTER_NOTHING:         break;
  }
  check_return_slot = reinterpret_cast<uintptr_t>(_AddressOfReturnAddress());
  return result;
}

uint32_t& HandlerTime(FakeBattle* fake) {
  return battle_step::At<uint32_t>(fake->handler.data(), hand_over::HANDLER_TIME);
}
uint32_t& TickNumber(FakeBattle* fake) {
  return battle_step::At<uint32_t>(fake->battle.data(), hand_over::BATTLE_TICK_NUMBER);
}
uint32_t HandOverLane() { return (block.engine_status.load() >> ENGINE_HAND_OVER_SHIFT) & ENGINE_LANE_MASK; }

// One call of the model update's hook at a frame's top; the game's function answers `fields`.
std::array<uint8_t, hand_over::RESULT_BYTES> top_result = {};
void* Top(const ResultFields& fields, FakeBattle* fake = world.battles.data(), bool ticks = false) {
  calls.clear();
  check_script = {.result = MakeResult(fields), .ticks = ticks};
  top_result = {};
  return ModelUpdateEntry(top_result.data(), fake->handler.data());
}
// A point of that frame (the first, or LATE_POINT), through its site's handler; the unit's check answers `fields`.
void Point(const ResultFields& fields, After after = AFTER_NOTHING, bool ticks = false, size_t point_index = 0) {
  calls.clear();
  check_script = {.result = MakeResult(fields), .after = after, .ticks = ticks};
  if (point_index == LATE_POINT) {
    HandOverPointHandler<LATE_POINT>(nullptr);
  } else {
    HandOverPointHandler<0>(nullptr);
  }
}

// A new game: two single-player battles in beside mode with a finished tick task, the first one's handler the
// manager's; the row's switch on, its code read, the lane off; and the first frame, whose point never acts (no frame
// has moved yet).
void StartPointGame(bool measuring) {
  for (FakeBattle& fake : world.battles) {
    fake.battle.clear();
    SetMode(&fake.battle, 1, TICK_TASK);
    battle_step::At<uint32_t>(fake.battle.data(), hand_over::BATTLE_FACTOR) = 99;
    fake.handler = {};
    battle_step::At<uintptr_t>(fake.handler.data(), 0) = hand_over::HANDLER_VPTR;
    battle_step::At<uint8_t*>(fake.handler.data(), hand_over::HANDLER_BATTLE) = fake.battle.data();
  }
  world.manager = {};
  battle_step::At<uint32_t>(world.manager.data(), hand_over::MANAGER_HANDLER_COUNT) = 1;
  battle_step::At<void**>(world.manager.data(), hand_over::MANAGER_HANDLERS) = world.handlers.data();
  world.handlers[0] = world.battles[0].handler.data();
  *reinterpret_cast<uint8_t**>(hand_over::MANAGER_POINTER) = world.manager.data();
  *reinterpret_cast<uint8_t*>(hand_over::QUIT_REQUEST) = 0;
  hand_over::state = {.measuring = measuring, .frequency = FREQUENCY};
  hand_over::code_read = true;
  block.core_wanted.store(CORE_HAND_OVER_POINT);
  block.engine_status.store(uint32_t{ENGINE_OFF} << ENGINE_HAND_OVER_SHIFT);
  bad_arguments = 0;
  ClearLog();
  Top(NOT_DUE);
  Point(TICKED);
  Expect(calls.empty(), "the point: a game's first frame has no hand-over at the point");
}

// The record F builds for a tick: each float the game's cvtsi2ss of the zero-extended dword, then mulss by 0.001f.
hand_over::ViewRecord GameRecord(uint32_t time, uint32_t tick_ms) {
  const auto seconds = [](uint32_t ms) {
    return _mm_cvtss_f32(_mm_mul_ss(_mm_cvtsi64_ss(_mm_setzero_ps(), int64_t{ms}), _mm_set_ss(0.001f)));
  };
  return {.time = time, .tick_ms = tick_ms, .time_seconds = seconds(time), .tick_seconds = seconds(tick_ms)};
}
bool SameRecord(const hand_over::ViewRecord& record, const hand_over::ViewRecord& expected) {
  return std::memcmp(&record, &expected, sizeof(record)) == 0;
}

std::vector<std::string> TraceLines() {
  std::vector<std::string> lines;
  const std::shared_lock lock(log_mutex);
  for (const std::string& line : log_lines) {
    if (line.find("hand-over trace: ") != std::string::npos) {
      lines.push_back(line);
    }
  }
  return lines;
}

// The trace's line of a hand-over at the point of `word` ("point", "late point"): its text up to the two counter
// values, those two in order, and the rest with the milliseconds between them at FREQUENCY.
bool IsTraceOfUnit(const std::string& line, uint32_t top_tick, uint32_t tick_before, uint32_t mixed,
                   const char* word) {
  char head[160] = "";
  std::snprintf(head, sizeof(head),
                "renodx_attila64: hand-over trace: tick %u at the top, factor 99, %s %u -> %u, unit ", top_tick, word,
                tick_before, tick_before + 1);
  if (!line.starts_with(head)) return false;
  char* rest = nullptr;
  const long long unit_start = std::strtoll(line.c_str() + std::strlen(head), &rest, 10);
  if (rest[0] != '.' || rest[1] != '.') return false;
  const long long unit_end = std::strtoll(rest + 2, &rest, 10);
  char tail[64] = "";
  std::snprintf(tail, sizeof(tail), " qpc (%.3f ms), mixed %u",
                static_cast<double>(unit_end - unit_start) * 1000.0 / static_cast<double>(FREQUENCY), mixed);
  return unit_start > 0 && unit_start <= unit_end && std::string(rest) == tail;
}

// T-H13: the game's function called straight, and the hook called with the row's switch off and on, all from this one
// frame through one pointer the optimizer cannot see through: where the game's function finds its return address.
// A function of its own although it has one caller: its frame, never inlined, is what the three calls must share.
using EntryFn = void* (ATTILA64_GAME_CALL*)(void* result, void* handler);
struct ReturnSlots {
  uintptr_t direct = 0;
  uintptr_t switch_off = 0;
  uintptr_t switch_on = 0;
};
[[clang::noinline]] ReturnSlots CallFromOneFrame(void* handler) {
  std::array<uint8_t, hand_over::RESULT_BYTES> result = {};
  ReturnSlots slots;
  EntryFn volatile call = reinterpret_cast<EntryFn>(&PointCheck);
  call(result.data(), handler);
  slots.direct = check_return_slot;
  call = &ModelUpdateEntry;
  block.core_wanted.store(0);
  call(result.data(), handler);
  slots.switch_off = check_return_slot;
  block.core_wanted.store(CORE_HAND_OVER_POINT);
  call(result.data(), handler);
  slots.switch_on = check_return_slot;
  return slots;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain() {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  // Unbuffered: the rows that guard a load through a pointer end the test at once when they fail, and the lines of the
  // rows before them must be out by then.
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  // The point's fakes stand at the game's addresses.
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("FAIL: the game range 0x400000..0x527d000 is taken\n");
    return 1;
  }
  LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;

  // Ticks `first` .. `end` - 1 of the run's battle, 100 ms apart; `before` sets the mode and the steps ahead of each.
  const auto run_ticks = [&](Run* run, int64_t first, int64_t end, const auto& before) {
    for (int64_t tick = first; tick < end; ++tick) {
      before(tick, TickNow(tick));
      hand_over::OnTick(&run->state, &run->stamps, block, run->battle.data(), TickNow(tick), api);
    }
  };
  // H1 + H2: a full line on a mix. Every top tick from the second on has a step (h 3 ms, wait 0.5 ms, thread A) but:
  // ten on thread B waited 1.5 ms, two on thread C started 13 ms after the hand-over; tick 300 is inline by its mode
  // byte, tick 700 by having no task, and the tick after each has a step with no hand-over to measure h from. Then
  // 1000 more ticks with no step: the next line counts from 0.
  {
    ClearLog();
    Run run;
    const auto mixed = [&](int64_t tick, int64_t now) {
      SetMode(&run.battle, ((tick == 300) ? 0 : 1), ((tick == 700) ? 0 : TICK_TASK));
      if (tick == 0 || tick >= 1000 || tick == 300 || tick == 700) return;
      if (tick % 100 == 50) {
        NoteStep(&run.stamps, now, THREAD_B, 3'000, 1'500);
      } else if (tick == 7 || tick == 8) {
        NoteStep(&run.stamps, now, THREAD_C, 13'000, 500);
      } else {
        NoteStep(&run.stamps, now, THREAD_A, 3'000, 500);
      }
    };
    run_ticks(&run, 0, 999, mixed);
    Expect(HandOverLines().empty(), "H2: no line before the 1000th tick");
    run_ticks(&run, 999, 1000, mixed);
    std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 998, point 0, inline 2, other threads 12, wait "
                         "mean 0.510 ms (n 997), h mean 3.020 ms (n 995)",
           "H1 + H2: the line's exact text on a scripted mix, top + point + inline = 1000");
    run_ticks(&run, 1000, 1999, mixed);
    Expect(HandOverLines().size() == 1, "H2: no second line before the 2000th tick");
    run_ticks(&run, 1999, 2000, mixed);
    lines = HandOverLines();
    Expect(lines.size() == 2
               && lines.back()
                      == "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads -, wait "
                         "mean -, h mean -",
           "H2: the line resets, the next one counts from 0");
  }

  // H3: no stamps at all (the battle core row out): every "-", the counts still right.
  {
    ClearLog();
    Run run;
    run_ticks(&run, 0, 1000, [&](int64_t tick, int64_t) {
      const bool inline_tick = tick % 100 == 0;
      SetMode(&run.battle, ((inline_tick && tick % 200 == 0) ? 0 : 1),
              ((inline_tick && tick % 200 != 0) ? 0 : TICK_TASK));
    });
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 990, point 0, inline 10, other threads -, wait "
                         "mean -, h mean -",
           "H3: no step stamps with inline ticks: every - and top + point + inline = 1000");
  }

  // H4: the thread with the most steps is not the first one seen.
  {
    ClearLog();
    Run run;
    SetMode(&run.battle, 1, TICK_TASK);
    run_ticks(&run, 0, 1000, [&](int64_t tick, int64_t now) {
      if (tick >= 1 && tick <= 4) {
        NoteStep(&run.stamps, now, ((tick == 1) ? THREAD_A : THREAD_B), 2'000, 1'000);
      }
    });
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads 1, wait "
                         "mean 1.000 ms (n 4), h mean 2.000 ms (n 4)",
           "H4: threads A, B, B, B: one step on another thread than the most used one");
  }

  // H5: another battle in the middle of a line, with a step of the old battle not taken yet: no line until the new
  // battle's own 1000th tick, and that step is in no sample.
  {
    ClearLog();
    Run run;
    SetMode(&run.battle, 1, TICK_TASK);
    run_ticks(&run, 0, 500, [&](int64_t tick, int64_t now) {
      if (tick >= 1) {
        NoteStep(&run.stamps, now, THREAD_A, 2'000, 1'000);
      }
    });
    NoteStep(&run.stamps, TickNow(500), THREAD_A, 2'000, 1'000);
    std::vector<uint8_t> next_battle;
    SetMode(&next_battle, 1, TICK_TASK);
    for (int64_t tick = 500; tick < 1499; ++tick) {
      hand_over::OnTick(&run.state, &run.stamps, block, next_battle.data(), TickNow(tick), api);
    }
    Expect(HandOverLines().empty(),
           "H5: a battle change drops the partial line (no line 1000 ticks after the first battle's start)");
    hand_over::OnTick(&run.state, &run.stamps, block, next_battle.data(), TickNow(1499), api);
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads -, wait "
                         "mean -, h mean -",
           "H5: the new battle's line after its own 1000 ticks, without the old battle's step");
  }

  // H6: one step, two ticks: the stamps are taken once.
  {
    ClearLog();
    Run run;
    SetMode(&run.battle, 1, TICK_TASK);
    run_ticks(&run, 0, 1000, [&](int64_t tick, int64_t now) {
      if (tick == 1) {
        NoteStep(&run.stamps, now, THREAD_A, 2'000, 1'000);
      }
    });
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads 0, wait "
                         "mean 1.000 ms (n 1), h mean 2.000 ms (n 1)",
           "H6: one step and two ticks: one sample, the second tick has none");
  }

  // H7: the wait is never below 0 (a step that ends after the tick's entry time), a step still running waited 0, also
  // when the step before it ended with no tick in between; one step waited 0.6 ms.
  {
    ClearLog();
    Run run;
    SetMode(&run.battle, 1, TICK_TASK);
    run_ticks(&run, 0, 1000, [&](int64_t tick, int64_t now) {
      switch (tick) {
        case 1: NoteStep(&run.stamps, now, THREAD_A, 2'000, -700); break;
        case 2: hand_over::NoteStepStart(&run.stamps, now - TICK_TIME + 2'000, THREAD_A); break;
        case 3: NoteStep(&run.stamps, now, THREAD_A, 2'000, 600); break;
        case 4:
          NoteStep(&run.stamps, now, THREAD_A, 1'000, 98'500);
          hand_over::NoteStepStart(&run.stamps, now - TICK_TIME + 2'000, THREAD_A);
          break;
        default: break;
      }
    });
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads 0, wait "
                         "mean 0.150 ms (n 4), h mean 2.000 ms (n 4)",
           "H7: a wait below 0 counts 0, a running step counts 0 (a new start forgets the last step's end)");
  }

  // H8: an inline tick between two top ticks: no h across it (the step after it still has its wait).
  {
    ClearLog();
    Run run;
    run_ticks(&run, 0, 1000, [&](int64_t tick, int64_t now) {
      SetMode(&run.battle, ((tick == 2) ? 0 : 1), TICK_TASK);
      if (tick == 1 || tick == 3 || tick == 4) {
        NoteStep(&run.stamps, now, THREAD_A, 2'000, 1'000);
      }
    });
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 999, point 0, inline 1, other threads 0, wait "
                         "mean 1.000 ms (n 3), h mean 2.000 ms (n 2)",
           "H8: no h sample across an inline tick");
  }

  // H13: the counter's real frequency (10 000 000, 100 ns a count): one step that waited 5000 counts = 0.5 ms and
  // started 30 000 counts = 3 ms after the hand-over.
  {
    ClearLog();
    Run run;
    run.state.frequency = 10'000'000;
    SetMode(&run.battle, 1, TICK_TASK);
    run_ticks(&run, 0, 1000, [&](int64_t tick, int64_t now) {
      if (tick == 1) {
        NoteStep(&run.stamps, now, THREAD_A, 30'000, 5'000);
      }
    });
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads 0, wait "
                         "mean 0.500 ms (n 1), h mean 3.000 ms (n 1)",
           "H13: the means follow the counter's frequency (10 000 000 counts a second)");
  }

  // H14: more threads than a line holds: 64 threads with one step each, then a 65th with three. Its steps count, on
  // no thread of the 64: other threads = 67 - 1.
  {
    ClearLog();
    Run run;
    SetMode(&run.battle, 1, TICK_TASK);
    run_ticks(&run, 0, 1000, [&](int64_t tick, int64_t now) {
      if (tick >= 1 && tick <= 67) {
        NoteStep(&run.stamps, now, 0x1000 + static_cast<DWORD>(std::min<int64_t>(tick, 65)), 2'000, 1'000);
      }
    });
    const std::vector<std::string> lines = HandOverLines();
    Expect(hand_over::STEP_THREADS == 64 && lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads 66, wait "
                         "mean 1.000 ms (n 67), h mean 2.000 ms (n 67)",
           "H14: a step on a 65th thread within one line counts as other");
  }

  // H15: a step whose start stamp is before the last hand-over (1 ms before it) gives no h sample; its wait counts.
  {
    ClearLog();
    Run run;
    SetMode(&run.battle, 1, TICK_TASK);
    run_ticks(&run, 0, 1000, [&](int64_t tick, int64_t now) {
      if (tick == 1 || tick == 2) {
        NoteStep(&run.stamps, now, THREAD_A, ((tick == 1) ? -1'000 : 2'000), 1'000);
      }
    });
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads 0, wait "
                         "mean 1.000 ms (n 2), h mean 2.000 ms (n 1)",
           "H15: a start before the last hand-over: no h sample, the wait counts");
  }

  // The hooks as shipped, with fake functions for the game's.
  originals[LABEL_TICK_ENTRY] = reinterpret_cast<void*>(&GameTick);
  originals[LABEL_CHECK_ENTRY] = reinterpret_cast<void*>(&GameModelUpdate);
  originals[LABEL_STEP_ENTRY] = reinterpret_cast<void*>(&GameStep);
  std::vector<uint8_t> battle;
  SetMode(&battle, 1, TICK_TASK);
  int tick_record = 0;

  // H9: not measuring: no line, however many ticks; the game's tick gets every call.
  {
    ClearLog();
    hand_over::state = {.measuring = false, .frequency = FREQUENCY};
    bool passed_on = true;
    for (int call = 0; call < 2000; ++call) {
      passed_on = TickEntry(battle.data(), &tick_record) == TICK_RESULT && passed_on;
    }
    Expect(passed_on && tick_calls.calls == 2000 && HandOverLines().empty(),
           "H9: not measuring, 2000 ticks: no line, each call reaches the game's tick");
  }

  // H10: the two entry hooks pass their arguments and the game's result on, and say their first call once; measuring,
  // the tick hook's 1000th call writes the line.
  {
    hand_over::state = {.measuring = true, .frequency = FREQUENCY};
    tick_calls = {};
    bool passed_on = true;
    for (int call = 0; call < 1000; ++call) {
      passed_on = TickEntry(battle.data(), &tick_record) == TICK_RESULT && tick_calls.battle == battle.data()
                  && tick_calls.tick_record == &tick_record && passed_on;
    }
    const std::vector<std::string> lines = HandOverLines();
    Expect(passed_on && tick_calls.calls == 1000, "H10: the tick hook passes both arguments and the game's result on");
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 1000, point 0, inline 0, other threads -, wait "
                         "mean -, h mean -",
           "H10: measuring, the tick hook's 1000th call writes the line");
    int handler = 0;
    std::array<uint8_t, 0x28> result = {};
    const bool first = ModelUpdateEntry(result.data(), &handler) == model_update_result.data();
    const bool second = ModelUpdateEntry(result.data(), &handler) == model_update_result.data();
    Expect(first && second && model_update_calls.calls == 2 && model_update_calls.result == result.data()
               && model_update_calls.handler == &handler,
           "H10: the model update hook passes both arguments and the game's result on");
    Expect(LoggedCount("renodx_attila64: TICK_ENTRY: first call (thread ") == 1
               && LoggedCount("renodx_attila64: CHECK_ENTRY: first call (thread ") == 1,
           "H10: each hook's first-call line once");
  }

  // H10b: the tick hook's store for Pack Warm's sample (hooks.hpp PackSample, the test key PackWarmSample): while the
  // sample is armed each tick stores the game's tick number, the dword at battle +0x64570 (a literal here; the words
  // around it hold other numbers), and passes the call on; not armed (no key, or after the sample's close), nothing
  // is stored.
  {
    hand_over::state = {.measuring = false, .frequency = FREQUENCY};
    std::vector<uint8_t> tick_battle(0x64570 + (2 * sizeof(uint32_t)));
    const auto set_words = [&](uint32_t tick) {
      const std::array<uint32_t, 5> words = {0x1111, 0x2222, 0x3333, tick, 0x5555};  // +0x64564 .. +0x64574
      std::memcpy(tick_battle.data() + 0x64564, words.data(), sizeof(words));
    };
    tick_battle.resize(0x64564 + (5 * sizeof(uint32_t)));
    const auto tick_once = [&] {
      tick_calls = {};
      return TickEntry(tick_battle.data(), &tick_record) == TICK_RESULT && tick_calls.calls == 1
             && tick_calls.battle == tick_battle.data() && tick_calls.tick_record == &tick_record;
    };
    pack_sample = {};
    set_words(2798);
    const bool unarmed_passed_on = tick_once();
    Expect(unarmed_passed_on && pack_sample.tick == 0, "H10b: not armed, the tick hook stores nothing");
    pack_sample = {.armed = true, .start_tick = 2798};
    const bool first_passed_on = tick_once();
    const uint32_t first_stored = pack_sample.tick;
    set_words(2799);
    Expect(first_passed_on && tick_once() && first_stored == 2798 && pack_sample.tick == 2799,
           "H10b: armed, each tick stores the game's tick number (battle +0x64570) and passes the call on");
    pack_sample.armed = false;
    set_words(2800);
    Expect(tick_once() && pack_sample.tick == 2799, "H10b: after the sample's close the tick hook stores nothing");
    pack_sample = {};
  }

  // H11: the step hook's stamps. The control first: with no part wanted the battle core's step start leaves the
  // process's CPU sets alone, so the hook can run here.
  {
    const auto default_cpu_sets = [] {
      std::array<ULONG, 256> ids = {};
      ULONG count = 0;
      GetProcessDefaultCpuSets(GetCurrentProcess(), ids.data(), static_cast<ULONG>(ids.size()), &count);
      return std::pair{ids, count};
    };
    block.core_wanted.store(0);
    hand_over::state = {.measuring = false, .frequency = FREQUENCY};
    const auto sets_before = default_cpu_sets();
    int task = 0;
    const bool plain_passed_on = StepTaskEntry(&task) == &step_result;
    if (default_cpu_sets() == sets_before) {
      Expect(plain_passed_on && step_calls.calls == 1 && step_calls.task == &task && step_calls.start == 0,
             "H11: not measuring, the step hook passes the task and the result on and stamps nothing");
      hand_over::state.measuring = true;
      const int64_t before = hand_over::Now();
      const bool passed_on = StepTaskEntry(&task) == &step_result;
      const int64_t after = hand_over::Now();
      int64_t start = 0;
      int64_t end = 0;
      {
        const std::shared_lock lock(hand_over::step_stamps.mutex);
        start = hand_over::step_stamps.start;
        end = hand_over::step_stamps.end;
      }
      Expect(passed_on && step_calls.calls == 2 && step_calls.task == &task && step_calls.start >= before
                 && step_calls.end == 0 && step_calls.thread == GetCurrentThreadId(),
             "H11: measuring, the step runs between its stamps: started, not ended, on this thread");
      Expect(start == step_calls.start && end >= start && end <= after && end != 0,
             "H11: measuring, the step's end is stamped after the game's step returns");
      // H12: the step signals the game inside its function and the next step's start (thread B) lands before this
      // step's end: the end is not written under the other step's start, and the tick counts that step as running.
      next_step_thread = THREAD_B;
      const bool next_passed_on = StepTaskEntry(&task) == &step_result;
      next_step_thread = 0;
      DWORD thread = 0;
      {
        const std::shared_lock lock(hand_over::step_stamps.mutex);
        start = hand_over::step_stamps.start;
        end = hand_over::step_stamps.end;
        thread = hand_over::step_stamps.thread;
      }
      Expect(next_passed_on && step_calls.calls == 3 && step_calls.start != step_calls.next_start
                 && start == step_calls.next_start && thread == THREAD_B && end == 0,
             "H12: a step's end after the next step's start leaves that step's stamps (its start and thread, end 0)");
      hand_over::state.battle = battle.data();
      hand_over::OnTick(&hand_over::state, &hand_over::step_stamps, block, battle.data(),
                        hand_over::Now() + TICK_TIME, api);
      Expect(hand_over::state.line.top == 1 && hand_over::state.line.waits == 1 && hand_over::state.line.wait_sum == 0,
             "H12: the tick after it counts the running step's wait as 0");
      Expect(default_cpu_sets() == sets_before, "H11: the control still holds after the measured steps");
    } else {
      std::printf("  H11, H12 not run: the battle core's step start changed the CPU sets with no part wanted\n");
    }
    hand_over::state.measuring = false;
  }

  // The row's point. The game's model update is PointCheck from here on.
  originals[LABEL_CHECK_ENTRY] = reinterpret_cast<void*>(&PointCheck);
  // The fakes at the game's addresses, and the battle handler's table at its own: every word the wrong-slot fake
  // but the four the unit calls through (the first is the model update's, which is the hook in the game too).
  WriteJump(hand_over::SET_FP_STATE, reinterpret_cast<void*>(&FakeSetFpState));
  WriteJump(hand_over::CHECK_FP_STATE, reinterpret_cast<void*>(&FakeCheckFpState));
  WriteJump(hand_over::UPDATE_CONTROLLERS, reinterpret_cast<void*>(&FakeControllers));
  WriteJump(hand_over::UPDATE_VIEWS, reinterpret_cast<void*>(&FakeViews));
  WriteJump(hand_over::UPDATE_UIS, reinterpret_cast<void*>(&FakeUis));
  FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
  auto* const table = reinterpret_cast<void**>(hand_over::HANDLER_VPTR);
  std::fill_n(table, other_table.size(), reinterpret_cast<void*>(&FakeWrongSlot));
  other_table.fill(reinterpret_cast<void*>(&FakeWrongSlot));
  table[hand_over::HANDLER_CHECK / sizeof(void*)] = reinterpret_cast<void*>(&ModelUpdateEntry);
  table[hand_over::HANDLER_NOTIFY / sizeof(void*)] = reinterpret_cast<void*>(&FakeNotify);
  table[hand_over::HANDLER_NOTIFY_SKIPPED / sizeof(void*)] = reinterpret_cast<void*>(&FakeNotifySkipped);
  table[hand_over::HANDLER_SYNC / sizeof(void*)] = reinterpret_cast<void*>(&FakeSync);
  FakeBattle* const first = &world.battles[0];
  FakeBattle* const second = &world.battles[1];
  // As large as a battle: a load of any battle field through it ends the test.
  auto* const no_access = static_cast<uint8_t*>(
      VirtualAlloc(nullptr, hand_over::BATTLE_TICK_TASK + 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS));
  Expect(no_access != nullptr, "the point: memory without access for the pointers nothing may load through");
  using battle_step::At;
  const hand_over::State& point = hand_over::state;
  // A new game with one thing changed, then a frame whose top did not tick: whether its point made no game call.
  const auto point_refuses = [&](const auto& change) {
    StartPointGame(false);
    change();
    Top(NOT_DUE);
    Point(TICKED);
    return calls.empty();
  };

  // T-H1: one hand-over at the point: every game call once, in the frame handler's order, with the handler's time
  // already added (as a dword: 0xfffffff0 + 0x20 wraps and leaves the next dword alone) when the floating-point check
  // runs; the record the views and the UIs get, bit for bit the game's.
  {
    StartPointGame(false);
    HandlerTime(first) = 0xfffffff0;
    At<uint32_t>(first->handler.data(), hand_over::HANDLER_TIME + 4) = 0x55555555;
    Top(NOT_DUE);
    Point({.ticked = true, .tick_ms = 0x20, .views = true});
    Expect(calls == ACT && bad_arguments == 0,
           "T-H1: the unit's calls in order: set FP 1, check, check FP, controllers, views, UIs, notify, sync, set FP 0");
    Expect(time_at_fp_check == 0x10 && HandlerTime(first) == 0x10
               && At<uint32_t>(first->handler.data(), hand_over::HANDLER_TIME + 4) == 0x55555555,
           "T-H1: the tick's ms are added as a dword, before the floating-point check");
    Expect(SameRecord(views_record, GameRecord(0x10, 0x20)) && SameRecord(uis_record, GameRecord(0x10, 0x20)),
           "T-H1: the views' and the UIs' record: the time after the add, the tick's ms, both in seconds");
    Expect(!point.in_unit && point.handed && point.top_next == 0 && point.top_code == 0 && point.top_end == 0
               && HandOverLane() == ENGINE_ACTIVE,
           "T-H1: after the unit: not in it, the frame has its hand-over, no top result noted, the lane active");
    bool records = true;
    for (const uint32_t value : {0u, 1u, 99u, 100u, (1u << 24) + 1, 0xffffffffu}) {
      HandlerTime(first) = 0;
      views_record = {.time = 7, .tick_ms = 7, .time_seconds = 7.f, .tick_seconds = 7.f};
      uis_record = views_record;
      Top(NOT_DUE);
      Point({.ticked = true, .tick_ms = value, .views = true});
      records = records && calls == ACT && SameRecord(views_record, GameRecord(value, value))
                && SameRecord(uis_record, GameRecord(value, value));
    }
    Expect(records, "T-H1: the record's floats are the game's conversion for 0, 1, 99, 100, 2^24 + 1 and 0xffffffff");
    Top(NOT_DUE);
    Point({.ticked = true, .tick_ms = 100});
    Expect(calls == ACT_WITHOUT_VIEWS && bad_arguments == 0,
           "T-H1: a tick without the views: set FP 1, check, check FP, the other notify, sync, set FP 0");
  }

  // T-H2: one hand-over a frame.
  {
    StartPointGame(false);
    Top(TICKED);
    Point(TICKED);
    Expect(calls.empty(), "T-H2: the frame's top ticked: the point calls nothing");
    const uint32_t frames_before = point.top_frame;
    for (int call = 0; call < 189; ++call) {
      Top(NOT_DUE);
    }
    Expect(point.top_frame == frames_before + 1, "T-H2: 189 model updates before one point are one frame");
    Point(TICKED);
    Expect(calls == ACT, "T-H2: that frame's point hands over");
    Point(TICKED);
    Expect(calls.empty(), "T-H2: no second hand-over before the next model update");
    Top(NOT_DUE);
    Point(TICKED);
    Expect(calls == ACT, "T-H2: the next frame's point is free again");
    Top(TICKED);
    Top(NOT_DUE);
    Point(TICKED);
    Expect(calls.empty(), "T-H2: a top that ticked, then was not due: the point calls nothing");
    block.core_wanted.store(0);
    Top(NOT_DUE);
    block.core_wanted.store(CORE_HAND_OVER_POINT);
    Point(TICKED);
    Expect(calls.empty(), "T-H2: the switch off at the frame's top and on at its point: no game call");
  }

  // T-H3: only a finished beside tick: each of the four tests alone, the three others passing.
  Expect(point_refuses([&] { At<int32_t>(first->battle.data(), hand_over::BATTLE_TASK_RUNNING) = 1; }),
         "T-H3: the tick task still runs: no game call");
  Expect(point_refuses([&] { first->battle[hand_over::BATTLE_FIRST_TICK] = 1; }),
         "T-H3: the catch-up branch is due: no game call");
  Expect(point_refuses([&] { first->battle[hand_over::BATTLE_BESIDE] = 0; }), "T-H3: not beside mode: no game call");
  Expect(point_refuses([&] { At<uint64_t>(first->battle.data(), hand_over::BATTLE_TICK_TASK) = 0; }),
         "T-H3: no tick task: no game call");

  // T-H4: the game says the tick is not due: nothing but the check between the floating-point calls.
  {
    StartPointGame(false);
    HandlerTime(first) = 0x100;
    Top(NOT_DUE);
    Point(NOT_DUE);
    Expect(calls == STOPPED && HandlerTime(first) == 0x100 && !point.in_unit && !point.handed
               && HandOverLane() == ENGINE_NOT_USED_YET,
           "T-H4: not due: set FP 1, check, check FP, set FP 0; no add, span or sync, and not in the unit after it");
  }

  // T-H5: the point never outlives what it stands on.
  {
    StartPointGame(false);
    bool silent = true;
    for (int call = 0; call < 1000; ++call) {
      Point(TICKED);
      silent = silent && calls.empty();
    }
    Expect(silent, "T-H5: no model update since the last point (the battle is over): 1000 points, no game call");
    Top(NOT_DUE);
    Point(NOT_DUE);
    const bool checked_once = (calls == STOPPED);
    for (int call = 0; call < 1000; ++call) {
      Point(TICKED);
      silent = silent && calls.empty();
    }
    Expect(checked_once && silent, "T-H5: one check in a frame, then 1000 points with no model update: no game call");
  }
  Expect(point_refuses([&] { world.manager[hand_over::MANAGER_STOPPED] = 1; }),
         "T-H5: the manager stopped: no game call");
  Expect(point_refuses([&] { *reinterpret_cast<uint8_t**>(hand_over::MANAGER_POINTER) = nullptr; }),
         "T-H5: no frame manager: no game call");
  {
    const auto other_handler = [&](FakeBattle* fake) {
      At<uintptr_t>(fake->handler.data(), 0) = reinterpret_cast<uintptr_t>(other_table.data());
    };
    bool refused = point_refuses([&] { other_handler(first); });
    Top(NOT_DUE);
    Point(TICKED);
    refused = refused && calls.empty();
    Expect(refused && LoggedCount("renodx_attila64: hand-over: not the battle handler (") == 1,
           "T-H5: another table than the battle handler's: no game call, its line once");
    other_handler(second);
    world.handlers[0] = second->handler.data();
    Top(NOT_DUE, second);
    Point(TICKED);
    Expect(calls.empty() && LoggedCount("renodx_attila64: hand-over: not the battle handler (") == 2,
           "T-H5: the line again for another handler");
  }
  {
    StartPointGame(false);
    Top(NOT_DUE);
    hand_over::state.in_unit = true;
    Point(TICKED);
    Expect(calls.empty(), "T-H5: the point inside the unit: no game call");
    hand_over::state.in_unit = false;
    Top(NOT_DUE);
    std::thread([] { Point(TICKED); }).join();
    Expect(calls.empty(), "T-H5: the point on another thread than the model update's: no game call");
    ClearLog();
    Top(NOT_DUE);
    world.handlers[0] = second->handler.data();
    Point(TICKED);
    Expect(calls.empty() && LoggedCount("hand-over") == 0,
           "T-H5: the manager runs another handler than the last model update's: no game call, no line");
    Top(NOT_DUE);
    world.handlers[0] = first->handler.data();
    hand_over::state.handler = no_access;
    Point(TICKED);
    Expect(calls.empty(), "T-H5: a handler the manager no longer runs is not loaded through");
    Top(NOT_DUE);
    At<uint32_t>(world.manager.data(), hand_over::MANAGER_HANDLER_COUNT) = 0;
    Point(TICKED);
    Expect(calls.empty(), "T-H5: a manager without handlers: no game call");
  }
  // After the check, as the frame handler tests them: the manager stopped or the game's quit request end the unit
  // with the add made and nothing more; another bit of the quit byte does not.
  for (const After after : {AFTER_MANAGER_STOPPED, AFTER_QUIT_BIT, AFTER_QUIT_OTHER_BIT}) {
    StartPointGame(false);
    HandlerTime(first) = 0x100;
    Top(NOT_DUE);
    Point(TICKED, after);
    Expect(calls == ((after == AFTER_QUIT_OTHER_BIT) ? ACT : STOPPED) && HandlerTime(first) == 0x100 + TICKED.tick_ms
               && !point.in_unit,
           "T-H5: the manager stopped or the quit request (bit 0 only) after the check: the add, then set FP 0 only");
  }

  {
    StartPointGame(false);
    Top(NOT_DUE);
    At<uint8_t*>(first->handler.data(), hand_over::HANDLER_BATTLE) = nullptr;
    Point(TICKED);
    Expect(calls.empty(), "T-H5: a handler without a battle: no game call");
  }
  // The switch off (a player's Off; the build's default holds the first point's bit, ATN 12-15, and not the
  // second's): the hook loads nothing through its handler (here memory without access), calls the game's function and
  // leaves the frame as handed over, the lane off.
  {
    static_assert(
        (CORE_WANTED_DEFAULT & CORE_HAND_OVER_POINT) != 0 && (CORE_WANTED_DEFAULT & CORE_HAND_OVER_POINT_2) == 0,
        "T-H12: the build's default holds the first point's bit (the row on), not the second's");
    StartPointGame(false);
    block.core_wanted.store(0);
    calls.clear();
    check_script = {};
    std::array<uint8_t, hand_over::RESULT_BYTES> result = {};
    const bool passed_on = (ModelUpdateEntry(result.data(), no_access) == result.data());
    Expect(passed_on && calls == CHECK_ONLY && point.handed && HandOverLane() == ENGINE_OFF,
           "T-H12: the switch off: the game's function is called with a handler nothing loads through, the frame "
           "counts as handed over, the lane off");
  }

  // A stream: 4000 random steps a seed of model updates (several a frame's top, and frames without a point), calls of
  // both points (several a frame, in any order), flips of the switch and results the frame handler must take, against
  // the row's rules:
  // - each point acts at most once a counted frame (a model update after a point starts one), and only when that
  //   frame's top was watched (the switch on at each of its model updates), no call of it ticked, its last result
  //   left nothing for the frame handler, and the other point has not handed over or stashed in that frame;
  // - a result for the frame handler is stashed without an add and is the next model update's result, whatever the
  //   switch says, with no call of the game's function;
  // - every hand-over adds its ms once and publishes one tick.
  for (const uint32_t seed : {0x50383031u, 0x50383032u, 0x50383033u}) {
    StartPointGame(false);
    std::mt19937 random(seed);
    const ResultFields for_the_top = {.ticked = true, .tick_ms = 30, .views = true, .code = 5};
    const ResultFields without_views = {.ticked = true, .tick_ms = 70};
    const std::array<ResultFields, 10> tops = {NOT_DUE, NOT_DUE, NOT_DUE, NOT_DUE, NOT_DUE,
                                               NOT_DUE, TICKED,  TICKED,  TICKED,  ResultFields{.code = 7}};
    const std::array<ResultFields, 10> units = {NOT_DUE, NOT_DUE, NOT_DUE,       TICKED,        TICKED,
                                                TICKED,  TICKED,  without_views, without_views, for_the_top};
    struct Rules {
      bool on = true;          // the switch
      bool passed = true;      // a point ran since the counted frame began
      // Per point: it has not run in this counted frame yet.
      std::array<bool, hand_over::POINT_COUNT> chances = {};
      bool handed = false;     // this frame has its hand-over, or its top was not watched
      bool top_clean = true;   // the last watched top result left nothing for the frame handler
      bool stash = false;      // a result waits for the next model update
      uint32_t time = 0;       // the handler's time
      uint32_t tick = 0;       // the battle's tick number
    };
    Rules rules;
    const std::vector<Call> no_calls;
    const char* broken = nullptr;
    int step = 0;
    for (; broken == nullptr && step < 4000; ++step) {
      const uint32_t kind = random() % 12;
      if (kind == 0) {
        rules.on = !rules.on;
        block.core_wanted.store(rules.on ? CORE_HAND_OVER_POINT : 0);
      } else if (kind <= 5) {
        const ResultFields& top = tops[random() % tops.size()];
        Top(top);
        if (rules.passed) {
          rules.passed = false;
          rules.handed = false;
          rules.chances.fill(true);
        }
        if (rules.stash) {
          rules.stash = false;
          rules.handed = true;
          rules.top_clean = false;
          if (!calls.empty() || top_result != MakeResult(for_the_top)) {
            broken = "a waiting result is the next model update's result, with no call of the game's function";
          }
        } else {
          if (calls != CHECK_ONLY || top_result != MakeResult(top)) {
            broken = "a model update with no result waiting is the game's call and the game's result";
          }
          if (rules.on) {
            rules.handed = rules.handed || top.ticked;
            rules.top_clean = (top.next == 0 && top.code == 0 && top.end == 0);
          } else {
            rules.handed = true;
          }
        }
      } else if (kind >= 10 || rules.on) {
        // The first point's stub calls its handler only with the switch on; the second point's has its own bit, so
        // its handler is called whatever the switch says.
        const size_t point_index = ((kind >= 10) ? LATE_POINT : 0);
        const ResultFields& unit = units[random() % units.size()];
        const bool acts = (rules.chances[point_index] && !rules.handed && rules.top_clean);
        Point(unit, AFTER_NOTHING, false, point_index);
        rules.passed = true;
        rules.chances[point_index] = false;
        const std::vector<Call>* expected = &no_calls;
        if (acts && unit.ticked && unit.code == 0) {
          expected = (unit.views ? &ACT : &ACT_WITHOUT_VIEWS);
          rules.handed = true;
          rules.time += unit.tick_ms;
          ++rules.tick;
        } else if (acts) {
          expected = &STOPPED;
          rules.stash = unit.ticked;
          rules.handed = rules.handed || unit.ticked;
        }
        if (calls != *expected) {
          broken = "each point acts once a counted frame, only after a watched top that did not tick and left nothing "
                   "for the frame handler, and only while the frame has no hand-over";
        }
      }
      if (broken == nullptr
          && (HandlerTime(first) != rules.time || TickNumber(first) != rules.tick || point.stash.valid != rules.stash
              || point.in_unit || bad_arguments != 0)) {
        broken = "the handler's time, the tick number and the waiting result follow the hand-overs";
      }
    }
    if (broken != nullptr) {
      std::printf("FAIL: stream seed %#x, step %d: %s\n", seed, step - 1, broken);
    }
    Expect(broken == nullptr,
           "stream: 4000 random model updates, calls of both points, switch flips and stashes follow the rules");
  }

  // T-H8: the 1000-tick line counts the unit's tick as `point`. 990 frames: every fourth one's top ticks, the others'
  // points hand over; ten ticks more run inline.
  {
    StartPointGame(true);
    for (int frame = 0; frame < 990; ++frame) {
      if (frame % 100 == 50) {
        int tick_record = 0;
        first->battle[hand_over::BATTLE_BESIDE] = 0;
        TickEntry(first->battle.data(), &tick_record);
        first->battle[hand_over::BATTLE_BESIDE] = 1;
      }
      if (frame % 4 == 0) {
        Top(TICKED, first, true);
        Point(TICKED);
      } else {
        Top(NOT_DUE);
        Point(TICKED, AFTER_NOTHING, true);
      }
    }
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 248, point 742, inline 10, other threads -, wait "
                         "mean -, h mean -",
           "T-H8: the unit's ticks count as point, top + point + inline = 1000");
  }
  // The trace: a line at the first point hand-over after each of the tick numbers 200, 300, ..., 2100, then none.
  // At 500 a tick is published between the frame's top and its point: mixed.
  {
    StartPointGame(true);
    for (int frame = 0; frame < 2400; ++frame) {
      Top(NOT_DUE);
      if (TickNumber(first) == 500) {
        ++TickNumber(first);
      }
      Point(TICKED);
    }
    std::vector<std::string> lines = TraceLines();
    bool in_order = (lines.size() == 20);
    for (uint32_t line = 0; in_order && line < 20; ++line) {
      const uint32_t tick = hand_over::TRACE_FIRST_TICK + (line * hand_over::TRACE_TICK_STEP);
      const uint32_t mixed = ((tick == 500) ? 1 : 0);
      in_order = IsTraceOfUnit(lines[line], tick, tick + mixed, mixed, "point");
    }
    Expect(in_order,
           "T-H8: 20 trace lines at ticks 200..2100 in order, each with its counter values and their ms; mixed only "
           "when a tick was published between the top and the point; silent after them");
    // Another handler is another battle: armed again from 200.
    world.handlers[0] = second->handler.data();
    for (int frame = 0; frame < 201; ++frame) {
      Top(NOT_DUE, second);
      Point(TICKED);
    }
    lines = TraceLines();
    Expect(lines.size() == 21 && IsTraceOfUnit(lines.back(), 200, 200, 0, "point"),
           "T-H8: a new battle arms the trace again");
    // A stash at an armed point.
    TickNumber(second) = 300;
    Top(NOT_DUE, second);
    Point({.ticked = true, .tick_ms = 100, .views = true, .code = 7, .end = 1});
    lines = TraceLines();
    Expect(lines.size() == 22
               && lines.back()
                      == "renodx_attila64: hand-over trace: tick 300 at the top, point 300 stashed (code 7, end 1)",
           "T-H8: the trace's stash line, exact");
    Top(NOT_DUE, second);
    Top(NOT_DUE, second);
    // Armed with no hand-over at the point (every top ticks): the "none" line after 100 frames, once.
    TickNumber(second) = 400;
    for (int frame = 0; frame < 100; ++frame) {
      Top(TICKED, second);
      Point(TICKED);
    }
    const size_t lines_at_100 = TraceLines().size();
    // The line names the tick number that armed it, whatever the tops have published since.
    TickNumber(second) = 416;

    for (int frame = 0; frame < 100; ++frame) {
      Top(TICKED, second);
      Point(TICKED);
    }
    lines = TraceLines();
    Expect(lines_at_100 == 22 && lines.size() == 23
               && lines.back() == "renodx_attila64: hand-over trace: tick 400: no point hand-over in 100 frames",
           "T-H8: the trace's none line after 100 frames without a point hand-over, exact, once");
  }
  // No trace when not measuring, and none with the switch off.
  {
    StartPointGame(false);
    TickNumber(first) = 250;
    bool acted = true;
    for (int frame = 0; frame < 5; ++frame) {
      Top(NOT_DUE);
      Point(TICKED);
      acted = acted && calls == ACT;
    }
    Expect(acted && TraceLines().empty(), "T-H8: not measuring: hand-overs, no trace line");
    StartPointGame(true);
    block.core_wanted.store(0);
    TickNumber(first) = 250;
    bool idle = true;
    for (int frame = 0; frame < 5; ++frame) {
      Top(NOT_DUE);
      Point(TICKED);
      idle = idle && calls.empty();
    }
    Expect(idle && !point.armed && TraceLines().empty(), "T-H8: the switch off: no trace armed, no line");
  }

  // T-H9: off in a multiplayer battle, with its lane; the row needs no other part of core_wanted.
  {
    const bool refused = point_refuses([&] { At<uint64_t>(first->battle.data(), hand_over::BATTLE_MULTIPLAYER) = 1; });
    Expect(refused && HandOverLane() == ENGINE_MULTIPLAYER, "T-H9: a multiplayer battle: no game call, its lane");
    At<uint64_t>(first->battle.data(), hand_over::BATTLE_MULTIPLAYER) = 0;
    Top(NOT_DUE);
    Expect(HandOverLane() == ENGINE_NOT_USED_YET, "T-H9: a single-player battle after it: the lane waits again");
    Point(TICKED);
    Expect(calls == ACT && block.core_wanted.load() == CORE_HAND_OVER_POINT,
           "T-H9: the point hands over with every other part of core_wanted off (it reads the game's own fields)");
  }

  // T-H10: a result the frame handler has to take itself (a next handler, its code, the battle's end) is stashed for
  // the next model update of the frame's top.
  {
    const ResultFields for_the_top = {.ticked = true, .tick_ms = 0x20, .views = true, .next = 0x1234, .code = 5,
                                      .end = 1};
    // The frame whose point stashes `for_the_top`, in a new game.
    const auto stash = [&](bool measuring) {
      StartPointGame(measuring);
      HandlerTime(first) = 0x100;
      Top(NOT_DUE);
      Point(for_the_top);
    };
    stash(true);
    Expect(calls == STOPPED && HandlerTime(first) == 0x100 && !point.in_unit && point.handed && point.stash.valid
               && point.top_next == 0 && point.top_code == 0 && point.top_end == 0,
           "T-H10: the unit stops after the check: set FP 1, check, check FP, set FP 0; no add; nothing noted as a top's");
    Expect(Top(NOT_DUE) == top_result.data() && top_result == MakeResult(for_the_top) && calls.empty()
               && !point.stash.valid,
           "T-H10: the next model update returns the stashed result and the game's function is not called");
    Expect(LoggedCount("renodx_attila64: hand-over: stash taken (code 5, end 1)") == 1 && point.top_code == 5,
           "T-H10: measuring, the delivery writes its line");
    stash(false);
    Top(NOT_DUE);
    Expect(calls.empty() && LoggedCount("stash taken") == 0, "T-H10: not measuring, no line for the delivery");
    // Each single part alone makes it a stash.
    bool stashed = true;
    for (const ResultFields& fields : {ResultFields{.ticked = true, .tick_ms = 0x20, .next = 0x1234},
                                       ResultFields{.ticked = true, .tick_ms = 0x20, .code = 5},
                                       ResultFields{.ticked = true, .tick_ms = 0x20, .end = 1}}) {
      StartPointGame(false);
      Top(NOT_DUE);
      Point(fields);
      stashed = stashed && calls == STOPPED && point.stash.valid && HandlerTime(first) == 0;
    }
    Expect(stashed, "T-H10: a next handler, a code or the end, each alone: stashed, no add, no span");
    // A stash of another battle is dropped: another handler, the same handler with another battle, the same battle
    // after its tick number moved. The stash's own pointers are compared only.
    const char* const dropped = "renodx_attila64: hand-over: stash dropped (another battle)";
    stash(false);
    world.handlers[0] = second->handler.data();
    Top(NOT_DUE, second);
    Expect(calls == CHECK_ONLY && top_result == MakeResult(NOT_DUE) && LoggedCount(dropped) == 1,
           "T-H10: a stash for another handler is dropped with its line, the game's function called");
    // Each of the next three stands on one test alone: the stash's handler (the last top's handler set to the
    // call's, so only the stash's own differs), the manager's handler, the change of the top's handler.
    stash(false);
    At<uint8_t*>(second->handler.data(), hand_over::HANDLER_BATTLE) = first->battle.data();
    world.handlers[0] = second->handler.data();
    hand_over::state.handler = second->handler.data();
    Top(NOT_DUE, second);
    Expect(calls == CHECK_ONLY && LoggedCount(dropped) == 1, "T-H10: another handler with the same battle: dropped");
    stash(false);
    world.handlers[0] = second->handler.data();
    Top(NOT_DUE);
    Expect(calls == CHECK_ONLY && LoggedCount(dropped) == 1,
           "T-H10: the same handler, battle and tick number 0, but the manager runs another handler: dropped");
    stash(false);
    hand_over::state.handler = second->handler.data();
    Top(NOT_DUE);
    Expect(calls == CHECK_ONLY && LoggedCount(dropped) == 1,
           "T-H10: the same handler, battle and tick number 0 after another handler's top: dropped");
    // The delivered result ticked: a second model update of that top that is not due leaves the frame handed over.
    stash(false);
    Top(NOT_DUE);
    const bool delivered = calls.empty();
    Top(NOT_DUE);
    Point(TICKED);
    Expect(delivered && calls.empty(), "T-H10: a delivered stash, then a call that was not due: the point calls nothing");
    stash(false);
    hand_over::state.stash.handler = no_access;
    hand_over::state.stash.battle = no_access;
    Top(NOT_DUE);
    Expect(calls == CHECK_ONLY && LoggedCount(dropped) == 1,
           "T-H10: a stash whose handler and battle are gone is dropped without a load through them");
    stash(false);
    hand_over::state.stash.battle = no_access;
    Top(NOT_DUE);
    Expect(calls == CHECK_ONLY && LoggedCount(dropped) == 1, "T-H10: the same handler with another battle: dropped");
    stash(false);
    ++TickNumber(first);
    Top(NOT_DUE);
    Expect(calls == CHECK_ONLY && LoggedCount(dropped) == 1, "T-H10: the battle's tick number moved: dropped");
    stash(false);
    block.core_wanted.store(0);
    Top(NOT_DUE);
    Expect(calls.empty() && top_result == MakeResult(for_the_top) && LoggedCount(dropped) == 0,
           "T-H10: a stash is delivered after the switch was turned off");
  }

  // T-H11: the next-handler function's null path must change nothing: no request byte set, and the top's last result
  // without a next handler, a code or the end.
  for (const size_t request : hand_over::BATTLE_REQUESTS) {
    Expect(point_refuses([&] { first->battle[request] = 1; }), "T-H11: a request byte set: no game call");
  }
  for (const ResultFields& top : {ResultFields{.code = 5}, ResultFields{.next = 0x1234}, ResultFields{.end = 1}}) {
    StartPointGame(false);
    Top(top);
    const bool top_ran = (calls == CHECK_ONLY);
    Point(TICKED);
    Expect(top_ran && calls.empty(), "T-H11: the top's last result has a code, a next handler or the end: no game call");
  }

  // T-H12: the lane follows the switch at the model update, and the first hand-over.
  {
    StartPointGame(false);
    const bool waits = (HandOverLane() == ENGINE_NOT_USED_YET);
    block.core_wanted.store(0);
    Top(NOT_DUE);
    const bool off = (HandOverLane() == ENGINE_OFF);
    block.core_wanted.store(CORE_HAND_OVER_POINT);
    Point(TICKED);
    Top(NOT_DUE);
    const bool waits_again = (HandOverLane() == ENGINE_NOT_USED_YET);
    Point(TICKED);
    const bool active = (calls == ACT && HandOverLane() == ENGINE_ACTIVE);
    Top(NOT_DUE);
    Expect(waits && off && waits_again && active && HandOverLane() == ENGINE_ACTIVE,
           "T-H12: off <-> not used yet by the switch at the model update, active from the first hand-over on");
    StartPointGame(false);
    hand_over::code_read = false;
    block.engine_status.store(uint32_t{ENGINE_CODE_DIFFERS} << ENGINE_HAND_OVER_SHIFT);
    Top(NOT_DUE);
    const bool passed_on = (calls == CHECK_ONLY);
    Point(TICKED);
    Top(NOT_DUE);
    Point(TICKED);
    Expect(passed_on && calls.empty() && HandOverLane() == ENGINE_CODE_DIFFERS,
           "T-H12: the game's code differs: no game call at the point, the lane untouched");
  }

  // T-H13: with the switch off the hook is a tail call (the game's function finds its return address where a straight
  // call puts it); with it on, a call of the hook's own (lower on the stack).
  {
    StartPointGame(false);
    const ReturnSlots slots = CallFromOneFrame(first->handler.data());
    Expect(slots.direct != 0 && slots.switch_off == slots.direct && slots.switch_on < slots.direct,
           "T-H13: the model update's hook tail-calls with the switch off and calls with it on");
  }

  // The row's second point (P9, k = 3): the same unit after the frame's engine draw, a second chance in a frame whose
  // top and first point handed nothing over. `tick_runs`: the tick task's own word, which refuses a point (R4).
  const auto set_tick_runs = [&](FakeBattle* fake, bool tick_runs) {
    At<int32_t>(fake->battle.data(), hand_over::BATTLE_TASK_RUNNING) = (tick_runs ? 1 : 0);
  };
  // T-K1: the late act. Point 1 finds the tick task still running; it has ended by point 2 of the same frame.
  {
    StartPointGame(false);
    Top(NOT_DUE);
    set_tick_runs(first, true);
    Point(TICKED);
    const bool refused = calls.empty();
    set_tick_runs(first, false);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(refused && calls == ACT && bad_arguments == 0 && HandlerTime(first) == TICKED.tick_ms && point.handed
               && !point.in_unit && HandOverLane() == ENGINE_ACTIVE,
           "T-K1: point 1 refused (the task runs), point 2 of that frame hands over: the unit's calls, one add, the "
           "lane active");
    Top(NOT_DUE);
    Point(TICKED);
    Expect(calls == ACT && HandlerTime(first) == 2 * TICKED.tick_ms, "T-K1: the next frame's point 1 is free again");
  }

  // T-K2: one hand-over a frame across both points (R1).
  {
    StartPointGame(false);
    Top(NOT_DUE);
    Point(TICKED);
    const bool acted = (calls == ACT);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(acted && calls.empty() && HandlerTime(first) == TICKED.tick_ms,
           "T-K2: point 1 handed over: point 2 of that frame calls nothing");
    Top(NOT_DUE);
    Point({.ticked = true, .tick_ms = 100, .views = true, .code = 5});
    const bool stashed = (calls == STOPPED && point.stash.valid);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(stashed && calls.empty() && point.stash.valid, "T-K2: point 1 stashed: point 2 of that frame calls nothing");
    // The next top takes the stash; the frame after it has a top that ticks.
    Top(NOT_DUE);
    Point(TICKED);
    Top(TICKED);
    Point(TICKED);
    const bool first_silent = calls.empty();
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(first_silent && calls.empty(), "T-K2: the frame's top ticked: neither point calls");
    block.core_wanted.store(CORE_HAND_OVER_POINT_2);
    Top(NOT_DUE);
    block.core_wanted.store(CORE_HAND_OVER_POINT | CORE_HAND_OVER_POINT_2);
    Point(TICKED);
    const bool unwatched_silent = calls.empty();
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(unwatched_silent && calls.empty(),
           "T-K2: the switch off at the frame's top and on at its points: neither point calls");
  }

  // T-K3: each point has one chance a counted frame.
  {
    StartPointGame(false);
    Top(NOT_DUE);
    set_tick_runs(first, true);
    Point(TICKED);
    bool silent = calls.empty();
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    silent = silent && calls.empty();
    set_tick_runs(first, false);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(silent && calls.empty() && !point.handed,
           "T-K3: point 2 twice in a frame: refused at the first (the task runs), no game call at the second");
    Top(NOT_DUE);
    set_tick_runs(first, true);
    Point(TICKED);
    set_tick_runs(first, false);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    const bool acted = (calls == ACT);
    Point(TICKED);
    Expect(acted && calls.empty(), "T-K3: point 1 again after point 2 handed over in that frame: no game call");
  }

  // T-K4: point 1's check says the tick is not due; point 2 of that frame has its own chance and runs the unit again.
  {
    StartPointGame(false);
    HandlerTime(first) = 0x100;
    Top(NOT_DUE);
    Point(NOT_DUE);
    const bool first_not_due = (calls == STOPPED && !point.in_unit && !point.handed);
    Point(NOT_DUE, AFTER_NOTHING, false, LATE_POINT);
    Expect(first_not_due && calls == STOPPED && !point.in_unit && !point.handed && HandlerTime(first) == 0x100,
           "T-K4: not due at point 1 and again at point 2: the check between the floating-point calls twice, no add");
    Top(NOT_DUE);
    Point(NOT_DUE);
    const bool not_due_again = (calls == STOPPED && !point.in_unit);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(not_due_again && calls == ACT && !point.in_unit && point.handed
               && HandlerTime(first) == 0x100 + TICKED.tick_ms,
           "T-K4: not due at point 1, due at point 2: point 2 hands over, one add");
  }

  // T-K5: point 2 alone moves the frames (its own record, and its pass starts the next counted frame).
  {
    StartPointGame(false);
    bool acted = true;
    const uint32_t frames_before = point.top_frame;
    for (int frame = 0; frame < 5; ++frame) {
      Top(NOT_DUE);
      Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
      acted = acted && calls == ACT;
    }
    Expect(acted && point.top_frame == frames_before + 5 && HandlerTime(first) == 5 * TICKED.tick_ms,
           "T-K5: five frames with point 2 only: it hands over once in each");
    for (int call = 0; call < 189; ++call) {
      Top(NOT_DUE);
    }
    Expect(point.top_frame == frames_before + 6, "T-K5: 189 model updates before one point 2 are one frame");
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(calls == ACT, "T-K5: that frame's point 2 hands over");
  }

  // T-K6: point 2's bit acts only with the row's switch at the frame's top: without it the model update's hook leaves
  // every frame handed over.
  {
    StartPointGame(false);
    block.core_wanted.store(CORE_HAND_OVER_POINT_2);
    Top(NOT_DUE);
    const bool passed_on = (calls == CHECK_ONLY);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(passed_on && calls.empty() && HandOverLane() == ENGINE_OFF,
           "T-K6: point 2's bit alone: the top is passed on, point 2 makes no game call, the lane off");
    block.core_wanted.store(CORE_HAND_OVER_POINT | CORE_HAND_OVER_POINT_2);
    Top(NOT_DUE);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(calls == ACT && HandOverLane() == ENGINE_ACTIVE,
           "T-K6: with the row's switch too, the next frame's point 2 acts");
  }

  // T-K7: the trace at point 2: its own word in the act and stash lines; the frames are counted at point 1 only.
  {
    StartPointGame(true);
    TickNumber(first) = 200;
    Top(NOT_DUE);
    set_tick_runs(first, true);
    Point(TICKED);
    set_tick_runs(first, false);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    std::vector<std::string> lines = TraceLines();
    Expect(calls == ACT && lines.size() == 1 && IsTraceOfUnit(lines.back(), 200, 200, 0, "late point"),
           "T-K7: armed, point 1 refused, point 2 hands over: one trace line with point 2's word");
    TickNumber(first) = 300;
    Top(NOT_DUE);
    set_tick_runs(first, true);
    Point(TICKED);
    set_tick_runs(first, false);
    const ResultFields for_the_top = {.ticked = true, .tick_ms = 100, .views = true, .code = 7, .end = 1};
    Point(for_the_top, AFTER_NOTHING, false, LATE_POINT);
    lines = TraceLines();
    Expect(calls == STOPPED && lines.size() == 2
               && lines.back()
                      == "renodx_attila64: hand-over trace: tick 300 at the top, late point 300 stashed (code 7, end "
                         "1)",
           "T-K7: the trace's stash line at point 2, exact");
    Expect(Top(NOT_DUE) == top_result.data() && top_result == MakeResult(for_the_top) && calls.empty()
               && !point.stash.valid,
           "T-K7: a stash made at point 2 is the next top's result, with no game call");
    // Armed with both points called and neither handing over: the frames count once each, so the "none" line comes at
    // frame 101 as with point 1 alone (a count at both points would write it at frame 51).
    TickNumber(first) = 400;
    set_tick_runs(first, true);
    for (int frame = 0; frame < 100; ++frame) {
      Top(NOT_DUE);
      Point(TICKED);
      Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    }
    const size_t lines_at_100 = TraceLines().size();
    Top(NOT_DUE);
    Point(TICKED);
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    lines = TraceLines();
    Expect(lines_at_100 == 2 && lines.size() == 3
               && lines.back() == "renodx_attila64: hand-over trace: tick 400: no point hand-over in 100 frames",
           "T-K7: both points called and refused: no line after frame 100, the none line at frame 101");
  }

  // T-K8: the 1000-tick line counts both points' ticks as `point`. Its tail, the second point's share, is printed only
  // while that point's bit is set: with it clear the line is P8's, byte for byte.
  for (const bool late_bit : {true, false}) {
    StartPointGame(true);
    block.core_wanted.store(CORE_HAND_OVER_POINT | (late_bit ? CORE_HAND_OVER_POINT_2 : 0));
    for (int frame = 0; frame < 1000; ++frame) {
      Top(NOT_DUE);
      Point(TICKED, AFTER_NOTHING, true, ((frame % 4 == 0) ? 0 : LATE_POINT));
    }
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == (late_bit ? "renodx_attila64: hand-over: 1000 ticks: top 0, point 1000, inline 0, other "
                                     "threads -, wait mean -, h mean -, late point 750"
                                   : "renodx_attila64: hand-over: 1000 ticks: top 0, point 1000, inline 0, other "
                                     "threads -, wait mean -, h mean -"),
           (late_bit ? "T-K8: point 2's bit set: both points' ticks count as point, the tail has point 2's share"
                     : "T-K8: point 2's bit clear: the same ticks, the line without the tail"));
  }
  {
    StartPointGame(true);
    block.core_wanted.store(CORE_HAND_OVER_POINT | CORE_HAND_OVER_POINT_2);
    for (int frame = 0; frame < 1000; ++frame) {
      Top(NOT_DUE);
      Point(TICKED, AFTER_NOTHING, true, LATE_POINT);
    }
    const std::vector<std::string> lines = HandOverLines();
    Expect(lines.size() == 1
               && lines.front()
                      == "renodx_attila64: hand-over: 1000 ticks: top 0, point 1000, inline 0, other threads -, wait "
                         "mean -, h mean -, late point 1000",
           "T-K8: 1000 ticks handed over at point 2 only: top + point + inline = 1000, all of them late");
  }

  // T-K9: neither point outlives what it stands on.
  {
    StartPointGame(false);
    Top(NOT_DUE);
    Point(NOT_DUE);
    const bool first_checked = (calls == STOPPED);
    Point(NOT_DUE, AFTER_NOTHING, false, LATE_POINT);
    const bool second_checked = (calls == STOPPED);
    bool silent = true;
    for (int call = 0; call < 1000; ++call) {
      Point(TICKED, AFTER_NOTHING, false, ((call % 2 == 0) ? 0 : LATE_POINT));
      silent = silent && calls.empty();
    }
    Expect(first_checked && second_checked && silent,
           "T-K9: one check at each point in a frame, then no model update (the battle is over): 1000 calls of both "
           "points in turn, no game call");
    ClearLog();
    Top(NOT_DUE);
    world.handlers[0] = second->handler.data();
    Point(TICKED, AFTER_NOTHING, false, LATE_POINT);
    Expect(calls.empty() && LoggedCount("hand-over") == 0,
           "T-K9: the manager runs another handler than the last model update's: point 2 makes no game call, no line");
  }
  hand_over::code_read = false;
  block.core_wanted.store(0);

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
