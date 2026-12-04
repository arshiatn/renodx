/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The hand-over row's measuring part without a game (hand_over.hpp): the 1000-tick line's counts, means and text on
// scripted ticks and step stamps with given times (a frequency of 1 000 000, so the means are exact; H13: the counter's
// real 10 000 000); then the row's hooks as shipped (hooks.hpp TickEntry, ModelUpdateEntry, StepTaskEntry) with fake
// functions for the game's.
// hand_over_test.exe; exit code = failures.

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <string>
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

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain() {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;

  // Ticks `first` .. `end` - 1 of the run's battle, 100 ms apart; `before` sets the mode and the steps ahead of each.
  const auto run_ticks = [&](Run* run, int64_t first, int64_t end, const auto& before) {
    for (int64_t tick = first; tick < end; ++tick) {
      before(tick, TickNow(tick));
      hand_over::OnTick(&run->state, &run->stamps, run->battle.data(), TickNow(tick), api);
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
      hand_over::OnTick(&run.state, &run.stamps, next_battle.data(), TickNow(tick), api);
    }
    Expect(HandOverLines().empty(),
           "H5: a battle change drops the partial line (no line 1000 ticks after the first battle's start)");
    hand_over::OnTick(&run.state, &run.stamps, next_battle.data(), TickNow(1499), api);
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
      hand_over::OnTick(&hand_over::state, &hand_over::step_stamps, battle.data(), hand_over::Now() + TICK_TIME, api);
      Expect(hand_over::state.line.top == 1 && hand_over::state.line.waits == 1 && hand_over::state.line.wait_sum == 0,
             "H12: the tick after it counts the running step's wait as 0");
      Expect(default_cpu_sets() == sets_before, "H11: the control still holds after the measured steps");
    } else {
      std::printf("  H11, H12 not run: the battle core's step start changed the CPU sets with no part wanted\n");
    }
    hand_over::state.measuring = false;
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
