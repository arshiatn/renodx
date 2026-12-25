// CUT-T3 (R-700): the add-on's own histories on a camera cut. A frame runs as the add-on runs it: the frame's first
// sight of the main view's camera (anti_aliasing.hpp NoteCamera: camera_cut::Test, then camera_cut::frame_cut), the
// histories in their frame order (the AO draw's resolve ao_pass.hpp, the AO filter ao_filter.hpp, the Light Bounce
// light_bounce.hpp at the sun light draws; the reflections' resolve ssr_hiz.hpp; the particle history
// particle_history.hpp), then the present (anti_aliasing.hpp Update clears the flag). Each history is one texel blended
// at its own most-kept share; the scene before the cut is 1, after it 0, so a history's output on and after the cut
// frame is its ghost (the old view's share). Bars (set before any run): ghost 0 exactly on every frame from the cut on;
// on frames without a cut every history keeps its history (share > 0 from the second frame of a run); a path without a
// cut never resets. The control, a history that ignores the flag, must fail; so must the flag told after the histories
// ran (Apply's place before R-700) and a flag never cleared. CPU only: the flag and the test are plain C++, the passes'
// D3D work is not run (their reset paths are the gap paths every first frame takes).
// T4: a host whose anti-aliasing sees the camera only after its trace, or never (rt_core.hpp Host::cut_at_trace): which frames'
// trace requests carry the restart (camera_cut::untold_cut, RT_DI_RESET). Bar: the first frame of the new view and no other. T5: the
// same with the engine's own word for a cut that is under the camera test's limits (engine_cut.hpp).
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <numbers>
#include <string>
#include <vector>

#include "src/games/talesofarise_dlss/engine_cut.hpp"
#include "src/games/twattila/camera_cut.hpp"

namespace {

using twattila::camera_cut::Pose;
using twattila::camera_cut::Tracker;

// A camera at `x` metres along x, turned `yaw` degrees about up.
Pose At(double x, double yaw = 0.) {
  const double radians = yaw * std::numbers::pi / 180.;
  const auto c = static_cast<float>(std::cos(radians));
  const auto s = static_cast<float>(std::sin(radians));
  return {.position = {static_cast<float>(x), 0.f, 0.f}, .axes = {{{c, 0.f, -s}, {0.f, 1.f, 0.f}, {s, 0.f, c}}}};
}

// How a history drops its past: the add-on's rule (the flag read where the history decides), or a broken one.
enum class Rule {
  FLAG,         // the add-on: no history on the flagged frame
  IGNORE_FLAG,  // the control: the gap rule alone (before R-700)
  LATE_FLAG,    // the flag told after the histories ran (Apply, after the tone mapper)
  NEVER_CLEAR,  // the flag set and never cleared at the present
};

// A one-texel history: `most` its most-kept share (the add-on's constant, cited per history below).
struct History {
  const char* name;
  float most;
  float value = 0.f;
  float frames = 0.f;  // frames it holds (0: nothing, as after a reset)
};

struct Result {
  float worst_ghost = 0.f;      // the old view's largest share in an output from the cut frame on
  size_t starved_frames = 0;    // frames past a run's first where a history kept nothing although no cut was flagged
  size_t resets = 0;            // frames a history dropped its past (the first frame excluded)
};

// One camera path (`cut_frame`: the frame the scene changes; SIZE_MAX none) through every history under `rule`.
Result Run(const std::vector<Pose>& path, size_t cut_frame, Rule rule) {
  std::array<History, 5> histories = {{
      {"ao_pass", 0.95f},           // bitmask_ssao.hlsli:326 min(frames / (frames + 1), 0.95)
      {"ao_filter", 0.95f},         // ours: the same resolve's share for the model
      {"light_bounce", 0.95f},      // light_bounce.hpp HISTORY_SHARE
      {"ssr_hiz", 0.85f},           // ssr_hiz.hpp HISTORY_WEIGHT
      {"particle_history", 0.9f},   // particle_history.hpp HISTORY_MOST
  }};
  Result result = {};
  Tracker tracker = {};
  twattila::camera_cut::frame_cut.store(false);
  for (size_t frame = 0; frame < path.size(); ++frame) {
    // The frame's first sight of the camera (NoteCamera): frame 0 starts from rest.
    bool cut = false;
    if (frame == 0) {
      tracker = {};
    } else {
      cut = twattila::camera_cut::Test(path[frame - 1], path[frame], 1.f / 60.f, twattila::camera_cut::MOVE_LIMIT,
                                       &tracker)
                .cut;
    }
    if (rule != Rule::LATE_FLAG && (rule != Rule::NEVER_CLEAR || cut)) {
      twattila::camera_cut::frame_cut.store(cut);
    }
    const float scene = (frame >= cut_frame ? 0.f : 1.f);
    for (History& history : histories) {
      const bool flagged = (rule != Rule::IGNORE_FLAG) && twattila::camera_cut::frame_cut.load();
      if (flagged) {
        history.frames = 0.f;
        if (frame != 0) ++result.resets;
      }
      const float kept = std::fmin(history.frames / (history.frames + 1.f), history.most);
      history.value = scene + (history.value - scene) * kept;
      history.frames = std::fmin(history.frames + 1.f, 64.f);
      if (frame >= cut_frame) result.worst_ghost = std::fmax(result.worst_ghost, history.value);
      if (frame > 0 && !cut && !(kept > 0.f)) ++result.starved_frames;
    }
    // Apply (after the tone mapper): the late flag's place.
    if (rule == Rule::LATE_FLAG) twattila::camera_cut::frame_cut.store(cut);
    // The present (Update).
    if (rule != Rule::NEVER_CLEAR) twattila::camera_cut::frame_cut.store(false);
  }
  return result;
}

struct Path {
  std::string name;
  std::vector<Pose> poses;
  size_t cut_frame;  // SIZE_MAX: no cut
};

std::vector<Path> Paths() {
  std::vector<Path> paths;
  const auto pan_then = [](double jump, double turn) {
    std::vector<Pose> poses;
    double x = 0.;
    for (size_t frame = 0; frame < 120; ++frame) {
      x += (frame == 60 ? jump : 0.5);  // 30 m/s at 60 fps, then the jump
      poses.push_back(At(x, (frame >= 60 ? turn : 0.)));
    }
    return poses;
  };
  paths.push_back({"pan, 500 m teleport at frame 60", pan_then(500., 0.), 60});
  paths.push_back({"pan, 90 degree turn at frame 60", pan_then(0.5, 90.), 60});
  paths.push_back({"pan, no cut", pan_then(0.5, 0.), SIZE_MAX});
  return paths;
}

// Whether `result` meets the bars on `path`.
bool Passes(const Path& path, const Result& result) {
  if (path.cut_frame == SIZE_MAX) return result.resets == 0 && result.starved_frames == 0;
  return result.worst_ghost == 0.f && result.starved_frames == 0;
}

// Where a frame's cut is told in T4 and T5.
enum class Told {
  AT_TRACE,          // the add-ons: before the request
  AFTER_REQUEST,     // the trace's own test after it
  AT_UPSCALER,       // the upscaler's test alone (before cut_at_trace)
  UPSCALER_TOO,      // the trace's, and the upscaler's left in
  NO_ANTI_ALIASING,  // the upscaler's test alone, and no upscaler runs
  GAP_FORGETS,       // the trace's, which knows no camera after a frame without a trace
};

// The frames whose request carried the restart on `path`; `gap`: frames without a trace (first, last), or none.
std::vector<size_t> Restarts(const std::vector<Pose>& path, Told told, std::array<size_t, 2> gap = {SIZE_MAX, SIZE_MAX}) {
  std::vector<size_t> restarts;
  twattila::camera_cut::TraceCamera traced;
  Tracker upscaled;
  twattila::camera_cut::untold_cut.store(false);
  const auto at = [](size_t frame) { return std::chrono::steady_clock::time_point(std::chrono::microseconds(16667 * (frame + 1))); };
  for (size_t frame = 0; frame < path.size(); ++frame) {
    const bool tests = told != Told::AT_UPSCALER && told != Told::NO_ANTI_ALIASING;
    if (frame < gap[0] || frame > gap[1]) {
      if (told == Told::GAP_FORGETS && traced.frame + 1 != frame) traced = {};
      if (tests && told != Told::AFTER_REQUEST) {
        twattila::camera_cut::NoteTraceCamera(frame, at(frame), path[frame], &traced);
      }
      // rt_core.hpp's request, which counted.
      if (twattila::camera_cut::untold_cut.exchange(false)) restarts.push_back(frame);
      if (told == Told::AFTER_REQUEST) {
        twattila::camera_cut::NoteTraceCamera(frame, at(frame), path[frame], &traced);
      }
    }
    // The upscaler, after the trace.
    const bool cut = frame != 0
                     && twattila::camera_cut::Test(path[frame - 1], path[frame], 1.f / 60.f, twattila::camera_cut::MOVE_LIMIT, &upscaled).cut;
    if (cut && (told == Told::AT_UPSCALER || told == Told::UPSCALER_TOO)) twattila::camera_cut::untold_cut.store(true);
  }
  return restarts;
}

using View = std::array<std::array<float, 4>, 124>;

// The frames whose request carried the restart under Unreal's own word: a camera that jumps 5 m and turns nothing at frame 20 (under
// the test's limits), a paused world from 40 to 50. `at_trace`: the word read at the trace, else at the upscaler, which leaves a
// cut the trace has told (`told_twice`: does not).
std::vector<size_t> EngineRestarts(bool at_trace, bool told_twice) {
  constexpr auto rows = talesofarise::dlss::UE421_CUT_ROWS;
  std::vector<size_t> restarts;
  twattila::camera_cut::TraceCamera traced;
  talesofarise::dlss::CutWatch watch;
  talesofarise::dlss::CutWatch upscaler_watch;
  twattila::camera_cut::untold_cut.store(false);
  View last = {};
  for (size_t frame = 0; frame < 60; ++frame) {
    const size_t time = (frame < 40 ? frame : std::max<size_t>(frame, 50) - 10);
    const float x = (0.1f * static_cast<float>(time)) + (frame >= 20 ? 5.f : 0.f);
    View view = last;
    if (frame < 41 || frame > 50) {
      for (size_t row = 0; row < 4; ++row) view[row] = {static_cast<float>(row == 0), static_cast<float>(row == 1), static_cast<float>(row == 2), 0.f};
      view[2][0] = (time % 2 == 0 ? 0.0009765625f : -0.0009765625f);  // the jitter
      view[rows.pre_view_translation] = {-x, 0.f, 0.f, 0.f};
      const View previous = (frame == 20 ? view : last);
      std::copy_n(previous.begin(), 4, view.begin() + rows.previous_translated_world_to_clip);
      view[rows.previous_pre_view_translation] = previous[rows.pre_view_translation];
    }
    if (at_trace && talesofarise::dlss::EngineCut(view, rows, &watch)) twattila::camera_cut::untold_cut.store(true);
    twattila::camera_cut::NoteTraceCamera(frame, std::chrono::steady_clock::time_point(std::chrono::microseconds(16667 * (frame + 1))), At(x), &traced);
    if (twattila::camera_cut::untold_cut.exchange(false)) restarts.push_back(frame);
    if (talesofarise::dlss::EngineCut(view, rows, &upscaler_watch) && (told_twice || !twattila::camera_cut::trace_cut.load())) {
      twattila::camera_cut::untold_cut.store(true);
    }
    last = view;
  }
  return restarts;
}

}  // namespace

int main() {
  bool ok = true;
  const std::vector<Path> paths = Paths();
  struct RuleRun {
    const char* id;
    const char* what;
    Rule rule;
    bool must_pass;
  };
  constexpr std::array<RuleRun, 4> runs = {{
      {"T3", "the add-on's rule (flag at the first sight)", Rule::FLAG, true},
      {"control", "a history that ignores the flag", Rule::IGNORE_FLAG, false},
      {"M1", "flag told after the histories (Apply)", Rule::LATE_FLAG, false},
      {"M2", "flag never cleared at the present", Rule::NEVER_CLEAR, false},
  }};
  for (const RuleRun& run : runs) {
    bool all_pass = true;
    for (const Path& path : paths) {
      const Result result = Run(path.poses, path.cut_frame, run.rule);
      const bool pass = Passes(path, result);
      all_pass = all_pass && pass;
      std::printf("  %-8s %-34s ghost %.6f, starved %zu, resets %zu: %s\n", run.id, path.name.c_str(),
                  result.worst_ghost, result.starved_frames, result.resets, (pass ? "meets the bars" : "MISSES"));
    }
    // A broken rule must miss a bar somewhere; the add-on's must meet every one.
    const bool as_expected = (all_pass == run.must_pass);
    std::printf("%s %s %s: %s\n", (as_expected ? "PASS" : "FAIL"), run.id, run.what,
                (all_pass ? "meets every bar" : "misses a bar"));
    ok = ok && as_expected;
  }
  // A/A: the add-on's rule twice, the same numbers.
  for (const Path& path : paths) {
    const Result first = Run(path.poses, path.cut_frame, Rule::FLAG);
    const Result second = Run(path.poses, path.cut_frame, Rule::FLAG);
    const bool same = first.worst_ghost == second.worst_ghost && first.starved_frames == second.starved_frames
                      && first.resets == second.resets;
    if (!same) std::printf("FAIL A/A %s differs\n", path.name.c_str());
    ok = ok && same;
  }
  // T4 and T5: the frames that restart, as they must be or (a planted fault) as that fault makes them.
  const auto expect = [&ok](const char* what, const std::vector<size_t>& restarts, const std::vector<size_t>& expected) {
    std::string frames;
    for (const size_t frame : restarts) frames += std::format(" {}", frame);
    const bool same = restarts == expected;
    std::printf("%s %s: restarts at%s\n", (same ? "PASS" : "FAIL"), what, (frames.empty() ? " none" : frames.c_str()));
    ok = ok && same;
  };
  for (const Path& path : paths) {
    const bool cut = path.cut_frame != SIZE_MAX;
    const std::vector<size_t> on_time = (cut ? std::vector<size_t>{path.cut_frame} : std::vector<size_t>{});
    const std::vector<size_t> late = (cut ? std::vector<size_t>{path.cut_frame + 1} : std::vector<size_t>{});
    const std::vector<size_t> twice = (cut ? std::vector<size_t>{path.cut_frame, path.cut_frame + 1} : std::vector<size_t>{});
    std::printf("  %s\n", path.name.c_str());
    expect("T4 told at the trace", Restarts(path.poses, Told::AT_TRACE), on_time);
    expect("T4 planted: tested after the request, a frame late", Restarts(path.poses, Told::AFTER_REQUEST), late);
    expect("T4 planted: told at the upscaler, a frame late", Restarts(path.poses, Told::AT_UPSCALER), late);
    expect("T4 planted: the upscaler's left in, twice", Restarts(path.poses, Told::UPSCALER_TOO), twice);
    expect("T4 planted: no anti-aliasing, never told", Restarts(path.poses, Told::NO_ANTI_ALIASING), {});
    // The jump inside frames without a trace: told with the first trace after them (SHaRC's cache starts again on that word alone).
    expect("T4 a gap over the jump", Restarts(path.poses, Told::AT_TRACE, {55, 65}), (cut ? std::vector<size_t>{66} : std::vector<size_t>{}));
    expect("T4 planted: the camera before a gap forgotten, never told", Restarts(path.poses, Told::GAP_FORGETS, {55, 65}), {});
  }
  expect("T5 the engine's word at the trace", EngineRestarts(true, false), {20});
  expect("T5 the engine's word at the upscaler alone, a frame late", EngineRestarts(false, false), {21});
  expect("T5 planted: the upscaler tells what the trace told", EngineRestarts(true, true), {20, 21});
  std::printf("%s\n", (ok ? "ALL PASS" : "FAILED"));
  return ok ? 0 : 1;
}
