/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The camera cut row without a game (hooks.hpp CameraChangeEntry, d_v16_eye_1220 5.5): its hook as shipped on a fake
// update. C1a (written before any data): every state an update can meet (first or later, instant or smooth, over or
// running, stopped or not) with the events it must raise; then whole changes driven as the game's camera manager drives
// them, where the jump is read from the view itself: the frames in which it moves farther than a flight's step. A smooth
// change that its first step ends raises none: its jump is the add-on's limit's. Controls, all three rules must fail: no
// event while the object is stopped (it misses the stopped flight), an event on every update with the instant method (it
// marks a jump more than once), an event when the first step ends a smooth change (it marks every slow frame of a replay
// with a recorded camera). Also: every call passed on with its arguments
// and its answer, wanted or not; nothing for an add-on whose Callbacks end before camera_cut; the event's fields; no
// floating-point flag changed; C3: at most a microsecond a call. camera_cut_test.exe; exit code = failures.

#include <windows.h>

#include <xmmintrin.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <functional>
#include <string>
#include <vector>

#include "../hooks.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

// The game's object, as far as the hook and the fake updates read it.
constexpr size_t DURATION = 0x1dc;
struct Change {
  alignas(16) std::array<uint8_t, 0x1e8> bytes = {};

  template <typename T>
  T Get(size_t offset) const {
    T value = {};
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
  }
  template <typename T>
  void Set(size_t offset, const T& value) {
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
  }
};

struct Calls {
  uint32_t updates = 0;
  uint8_t* change = nullptr;
  float seconds = 0.f;
  float other = 0.f;
};
Calls calls;
bool fed_answer = false;
std::vector<CameraCut> cuts_seen;

// The state table's update: the answer the case asks for, the object left alone.
ATTILA64_GAME_CALL bool FedUpdate(uint8_t* change, float seconds, float other) noexcept {
  calls = {.updates = calls.updates + 1, .change = change, .seconds = seconds, .other = other};
  return fed_answer;
}

// The game's update as it was read: a stopped object answers no and moves nothing; else the view stands where the time
// before this step puts it (the instant method: on the target), then the time goes on, and it runs until its duration.
constexpr float START = 0.f;
constexpr float TARGET = 600.f;
ATTILA64_GAME_CALL bool ModelUpdate(uint8_t* bytes, float seconds, float other) noexcept {
  calls = {.updates = calls.updates + 1, .change = bytes, .seconds = seconds, .other = other};
  Change& change = *reinterpret_cast<Change*>(bytes);
  if (change.Get<uint8_t>(CAMERA_CHANGE_STOPPED) != 0) return false;
  const float time = change.Get<float>(CAMERA_CHANGE_TIME);
  const float duration = change.Get<float>(DURATION);
  const float share = ((change.Get<uint32_t>(CAMERA_CHANGE_METHOD) == 0) ? 1.f : std::min(time / duration, 1.f));
  change.Set(CAMERA_CHANGE_PLACE, START + ((TARGET - START) * share));
  change.Set(CAMERA_CHANGE_TIME, time + seconds);
  return duration > time + seconds;
}

void OnCut(const CameraCut& cut) noexcept { cuts_seen.push_back(cut); }

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain() {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  loader = &api;
  const Callbacks callbacks = {.camera_cut = &OnCut};
  block.callbacks.store(&callbacks);
  // As the game reaches it, through a pointer.
  volatile CameraChangeFn hook = reinterpret_cast<CameraChangeFn>(&CameraChangeEntry);

  Expect(ROW_CAMERA_CUT == 28 && ROW_CAMERA_CUT < ROW_COUNT && std::wstring_view(ROW_INI_KEYS[ROW_CAMERA_CUT]) == L"CameraCut"
             && (ROWS_OFF_BY_DEFAULT & RowBit(ROW_CAMERA_CUT)) != 0 && SITES[LABEL_CAMERA_CHANGE_ENTRY].row == ROW_CAMERA_CUT
             && SITES[LABEL_CAMERA_CHANGE_ENTRY].kind == SITE_HOOK && SITES[LABEL_CAMERA_CHANGE_ENTRY].length == 5,
         "the camera cut row's number, key and site; off by default");

  // C1a, the state table.
  struct State {
    bool first;
    bool instant;
    bool running;
    bool stopped;
    bool told;
    const char* what;
  };
  constexpr auto STATES = std::to_array<State>({
      {true, true, true, false, true, "the first update, instant, still running"},
      {true, true, false, false, true, "the first update, instant, over"},
      {true, false, true, false, false, "the first update of a smooth flight that goes on"},
      {true, false, false, false, false, "the first update, smooth, over at once"},
      {false, true, true, false, false, "a later update, instant, still running"},
      {false, true, false, false, false, "a later update, instant, over"},
      {false, false, true, false, false, "a later update of a smooth flight"},
      {false, false, false, false, false, "a smooth flight that ran to its end"},
      {true, true, false, true, true, "stopped before its first update, instant"},
      {true, false, false, true, true, "stopped before its first update, smooth"},
      {false, true, false, true, false, "stopped, the instant method has put the view on the target before"},
      {false, false, false, true, true, "a smooth flight stopped half way"},
  });
  using Rule = bool (*)(bool first, bool instant, bool running, bool stopped);
  constexpr Rule NONE_WHILE_STOPPED = [](bool first, bool instant, bool running, bool stopped) {
    return !stopped && first && instant;
  };
  constexpr Rule EVERY_INSTANT = [](bool first, bool instant, bool running, bool stopped) {
    return instant || stopped;
  };
  constexpr Rule SMOOTH_OVER_AT_ONCE = [](bool first, bool instant, bool running, bool stopped) {
    return stopped ? (!instant || first) : (first && (instant || !running));
  };
  constexpr std::array<Rule, 3> CONTROLS = {NONE_WHILE_STOPPED, EVERY_INSTANT, SMOOTH_OVER_AT_ONCE};
  originals[LABEL_CAMERA_CHANGE_ENTRY] = reinterpret_cast<void*>(&FedUpdate);
  std::array<bool, CONTROLS.size()> control_fails = {};
  for (const bool wanted : {false, true}) {
    block.hooks_wanted.store(wanted ? RowBit(ROW_CAMERA_CUT) : ~RowBit(ROW_CAMERA_CUT));
    for (const State& state : STATES) {
      Change change;
      change.Set<uint8_t>(CAMERA_CHANGE_STOPPED, state.stopped ? 1 : 0);
      change.Set<uint32_t>(CAMERA_CHANGE_METHOD, state.instant ? 0 : 2);
      change.Set(CAMERA_CHANGE_TIME, state.first ? 0.f : 0.25f);
      change.Set(DURATION, 1.f);
      const Change before = change;
      calls = {};
      cuts_seen.clear();
      fed_answer = state.running;
      const bool answer = hook(change.bytes.data(), 0.016f, 0.02f);
      const std::string text = std::format("{}: {} ({})", state.what, ((wanted && state.told) ? "one event" : "no event"),
                                           (wanted ? "wanted" : "not wanted"));
      Expect(cuts_seen.size() == ((wanted && state.told) ? 1u : 0u) && answer == state.running && calls.updates == 1
                 && calls.change == change.bytes.data() && calls.seconds == 0.016f && calls.other == 0.02f
                 && change.bytes == before.bytes,
             text.c_str());
      for (size_t control = 0; control < CONTROLS.size(); ++control) {
        control_fails[control] =
            control_fails[control] || CONTROLS[control](state.first, state.instant, state.running, state.stopped) != state.told;
      }
    }
  }
  Expect(std::ranges::all_of(control_fails, std::identity{}), "CONTROLS: all three wrong rules fail the table");

  // C1a, whole changes: the manager's frames. `stop_at`: the frame before whose update the object is stopped (0: never).
  struct Flight {
    const char* what;
    uint32_t method;
    float duration;
    uint32_t stop_at;
    std::vector<uint32_t> jumps;  // the frames (from 1) whose view jumps
    bool told = true;             // false: left to the add-on's limit, no event
  };
  const std::vector<Flight> flights = {
      {"instant, over at once", 0, 0.f, 0, {1}},
      {"instant, half a second", 0, 0.5f, 0, {1}},
      {"smooth, one second", 1, 1.f, 0, {}},
      {"smooth, the other curve, four seconds", 2, 4.f, 0, {}},
      {"smooth, shorter than one frame", 2, 0.001f, 0, {1}, false},
      {"smooth, stopped at frame 20", 1, 1.f, 20, {20}},
      {"smooth, stopped before its first update", 1, 1.f, 1, {1}},
      {"instant, stopped at frame 10", 0, 0.5f, 10, {1}},
      {"instant, stopped before its first update", 0, 0.5f, 1, {1}},
  };
  originals[LABEL_CAMERA_CHANGE_ENTRY] = reinterpret_cast<void*>(&ModelUpdate);
  std::array<uint32_t, CONTROLS.size()> control_wrong = {};
  bool missed_stop = false;
  bool marked_twice = false;
  bool marked_smooth = false;
  uint32_t serial = camera_jumps.load();
  for (const Flight& flight : flights) {
    constexpr float FRAME = 1.f / 60.f;
    constexpr uint32_t FRAMES = 300;
    Change change;
    change.Set(CAMERA_CHANGE_METHOD, flight.method);
    change.Set(DURATION, flight.duration);
    change.Set(CAMERA_CHANGE_TARGET, 7.f);
    std::vector<uint32_t> events;
    std::vector<uint32_t> jumps;
    std::array<std::vector<uint32_t>, CONTROLS.size()> control_events;
    bool fields_ok = true;
    float view = START;
    bool over = false;
    for (uint32_t frame = 1; frame <= FRAMES && !over; ++frame) {
      if (frame == flight.stop_at) {
        change.Set<uint8_t>(CAMERA_CHANGE_STOPPED, 1);
      }
      const bool first = change.Get<float>(CAMERA_CHANGE_TIME) == 0.f;
      const bool stopped = change.Get<uint8_t>(CAMERA_CHANGE_STOPPED) != 0;
      cuts_seen.clear();
      over = !hook(change.bytes.data(), FRAME, 0.f);
      // The caller: the target camera at once when the object is over, else the object's own view.
      const float next = (over ? TARGET : change.Get<float>(CAMERA_CHANGE_PLACE));
      // A flight of a second moves a sixtieth of the way in a frame.
      if (std::abs(next - view) > (TARGET - START) / 30.f) {
        jumps.push_back(frame);
      }
      view = next;
      for (const CameraCut& cut : cuts_seen) {
        events.push_back(frame);
        fields_ok = fields_ok && cut.serial == ++serial && cut.thread == GetCurrentThreadId() && cut.target[0] == 7.f
                    && cut.place[0] == change.Get<float>(CAMERA_CHANGE_PLACE);
      }
      for (size_t control = 0; control < CONTROLS.size(); ++control) {
        if (CONTROLS[control](first, flight.method == 0, !over, stopped)) {
          control_events[control].push_back(frame);
        }
      }
    }
    const std::vector<uint32_t> told = (flight.told ? flight.jumps : std::vector<uint32_t>());
    const std::string text = std::format("a camera change, {}: {}", flight.what,
                                         (flight.told ? "an event in each frame that jumps, in no other" : "a jump without an event"));
    Expect(over && jumps == flight.jumps && events == told && fields_ok, text.c_str());
    for (size_t control = 0; control < control_events.size(); ++control) {
      control_wrong[control] += (control_events[control] != told) ? 1 : 0;
    }
    missed_stop = missed_stop || (flight.stop_at == 20 && control_events[0].empty());
    marked_twice = marked_twice || (flight.method == 0 && control_events[1].size() > 1);
    marked_smooth = marked_smooth || (!flight.told && !control_events[2].empty());
  }
  Expect(control_wrong[0] > 0 && missed_stop, "CONTROL: no event while stopped misses the stopped flight");
  Expect(control_wrong[1] > 0 && marked_twice, "CONTROL: an event on every instant update marks a jump more than once");
  Expect(control_wrong[2] > 0 && marked_smooth, "CONTROL: an event when the first step ends a smooth change marks it");

  // An add-on built before camera_cut (its Callbacks end at soldier_moves), and none at all.
  {
    Callbacks old_callbacks = {.version = 4, .camera_cut = &OnCut};
    old_callbacks.bytes = offsetof(Callbacks, camera_cut);
    cuts_seen.clear();
    for (const Callbacks* registered : {static_cast<const Callbacks*>(&old_callbacks), static_cast<const Callbacks*>(nullptr)}) {
      block.callbacks.store(registered);
      Change change;
      change.Set(DURATION, 0.5f);
      const bool answer = hook(change.bytes.data(), 0.016f, 0.f);
      Expect(answer && cuts_seen.empty() && block.calls_in_flight.load() == 0 && change.Get<float>(CAMERA_CHANGE_PLACE) == TARGET,
             "an older add-on's Callbacks, or none: camera_cut never called, the game's update as it is");
    }
    block.callbacks.store(&callbacks);
  }

  // No floating-point flag of the thread changes: a time and a place that would raise one in a float compare or copy.
  {
    originals[LABEL_CAMERA_CHANGE_ENTRY] = reinterpret_cast<void*>(&FedUpdate);
    fed_answer = false;
    Change change;
    change.Set<uint32_t>(CAMERA_CHANGE_TIME, 1);  // denormal
    change.Set<uint32_t>(CAMERA_CHANGE_METHOD, 1);
    change.Set<uint8_t>(CAMERA_CHANGE_STOPPED, 1);
    change.Set<uint32_t>(CAMERA_CHANGE_PLACE, 0x7f800001);  // a signalling NaN
    const unsigned int state_before = _mm_getcsr();
    _mm_setcsr(state_before & ~0x3fu);
    cuts_seen.clear();
    hook(change.bytes.data(), 0.016f, 0.f);
    const unsigned int state_after = _mm_getcsr();
    _mm_setcsr(state_before);
    uint32_t place = 0;
    if (!cuts_seen.empty()) {
      std::memcpy(&place, cuts_seen[0].place.data(), sizeof(place));
    }
    Expect(cuts_seen.size() == 1 && state_after == (state_before & ~0x3fu) && place == 0x7f800001,
           "no floating-point flag changes, the place's bits as they are");
  }

  // C3: the hook's own time, without an event and with one in every call.
  {
    constexpr uint32_t CALLS = 1000000;
    for (const bool events : {false, true}) {
      static uint32_t counted = 0;
      const Callbacks counting = {.camera_cut = [](const CameraCut&) noexcept { ++counted; }};
      counted = 0;
      block.callbacks.store(&counting);
      Change change;
      change.Set<uint32_t>(CAMERA_CHANGE_METHOD, events ? 0 : 1);
      change.Set(DURATION, 1.f);
      fed_answer = true;
      const auto start = std::chrono::steady_clock::now();
      for (uint32_t call = 0; call < CALLS; ++call) {
        hook(change.bytes.data(), 0.016f, 0.f);
      }
      const double nanoseconds =
          std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / CALLS;
      std::printf("  C3: %.1f ns a call, %u events\n", nanoseconds, counted);
      Expect(nanoseconds <= 1000. && counted == (events ? CALLS : 0), "C3: at most a microsecond a call");
      block.callbacks.store(&callbacks);
    }
  }

  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
