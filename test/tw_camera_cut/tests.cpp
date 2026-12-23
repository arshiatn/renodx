// CUT-T1 (d7_camera_cut_reset.md section 4): camera_cut::Test on synthetic camera paths C1-C13, the mutants M1-M9
// (each must fail a case), the unchanged copy (must pass and equal the header bit for bit), an A/A run, ns per call,
// every path again in campaign units (25 m each, the limit 25 m in them: the same cuts; CONTROL the battle's limit, 25
// units, must miss C5's jump; R-2322a N6);
// E1 (R-972, C1): the engine's own word for a cut (NoteEngineCut, TakeEngineCut) in frames run as the add-on runs them:
// this frame's word, last frame's, another thread's, a jump that moves nothing, two in one frame, one beside the limit's cut.
// CONTROL: the word a frame late must miss. Each word's serial and places are the newest told ones.
// E3 (C3): without a word 100,000 frames give the limit's decisions alone;
// and anti_aliasing.hpp's CameraView (was Apply's view_of) against the three view products it replaced (same floats, bit for bit).
// `tw_camera_cut.exe replay <camera_cut.tsv> [move_limit]`: recomputes every decision of a
// RENODX_TW_TEST_CAMERA_CUT=log: file (must equal the add-on's bit for bit at the header's limit) and prints the move /
// turn distributions per fps band. CPU only: the header has no D3D and no picture.
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <functional>
#include <numbers>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "src/games/twattila/camera_cut.hpp"
#include "test/tw_camera_cut/mutants.h"

namespace {

using twattila::camera_cut::EngineCut;
using twattila::camera_cut::Measure;
using twattila::camera_cut::MOVE_LIMIT;
using twattila::camera_cut::Pose;
using twattila::camera_cut::Tracker;

struct Frame {
  Pose pose;
  float seconds = 0.f;  // since the frame before (the clock is read on every temporal frame)
  bool joined = true;   // false: a gap (the tracker starts from rest)
};

// A camera at `position` turned by yaw (about up), pitch (about right) and roll (about forward), degrees; its axes
// scaled.
Pose At(std::array<double, 3> position, double yaw = 0., double pitch = 0., double roll = 0., double scale = 1.) {
  const double radians = std::numbers::pi / 180.;
  const double cy = std::cos(yaw * radians), sy = std::sin(yaw * radians);
  const double cp = std::cos(pitch * radians), sp = std::sin(pitch * radians);
  const double cr = std::cos(roll * radians), sr = std::sin(roll * radians);
  // R = Ry(yaw) Rx(pitch) Rz(roll); the axes are R's columns (right, up, forward).
  const std::array<std::array<double, 3>, 3> rotation = {{
      {cy * cr + sy * sp * sr, -cy * sr + sy * sp * cr, sy * cp},
      {cp * sr, cp * cr, -sp},
      {-sy * cr + cy * sp * sr, sy * sr + cy * sp * cr, cy * cp},
  }};
  Pose pose = {
      .position = {static_cast<float>(position[0]), static_cast<float>(position[1]), static_cast<float>(position[2])}};
  for (size_t axis = 0; axis < 3; ++axis) {
    for (size_t component = 0; component < 3; ++component) {
      pose.axes[axis][component] = static_cast<float>(rotation[component][axis] * scale);
    }
  }
  return pose;
}

using TestFunction = std::function<Measure(const Pose&, const Pose&, float, float, Tracker*)>;

// The add-on's NoteCamera (was Apply) on a path: frame 0 and gaps start from rest; `stamp_every_frame` false = M9 (the clock read on
// tested frames only, so a gap's seconds add to the next tested frame's).
std::vector<Measure> RunPath(const std::vector<Frame>& path, float move_limit, const TestFunction& test,
                             bool stamp_every_frame = true) {
  std::vector<Measure> measures(path.size());
  Tracker tracker = {};
  float carried = 0.f;
  for (size_t index = 1; index < path.size(); ++index) {
    if (!path[index].joined) {
      tracker = {};
      carried += path[index].seconds;
      continue;
    }
    const float seconds = (stamp_every_frame ? path[index].seconds : carried + path[index].seconds);
    carried = 0.f;
    measures[index] = test(path[index - 1].pose, path[index].pose, seconds, move_limit, &tracker);
  }
  return measures;
}

std::vector<size_t> Cuts(const std::vector<Measure>& measures) {
  std::vector<size_t> cuts;
  for (size_t index = 0; index < measures.size(); ++index) {
    if (measures[index].cut) cuts.push_back(index);
  }
  return cuts;
}

// A pan along x: `moves` metres in each frame after the first, `seconds` each.
std::vector<Frame> Pan(const std::vector<double>& moves, const std::vector<double>& seconds) {
  std::vector<Frame> path = {{.pose = At({0., 0., 0.}), .seconds = static_cast<float>(seconds.front())}};
  double x = 0.;
  for (size_t index = 0; index < moves.size(); ++index) {
    x += moves[index];
    path.push_back({.pose = At({x, 0., 0.}), .seconds = static_cast<float>(seconds[index])});
  }
  return path;
}

struct Case {
  std::string id;    // C1 .. C13
  std::string name;
  std::vector<Frame> path;
  std::optional<std::vector<size_t>> expected;  // the frames that must cut (none: report only)
};

std::vector<Case> Cases() {
  std::vector<Case> cases;
  const auto steady = [](double move, double fps, size_t frames) {
    return Pan(std::vector<double>(frames, move), std::vector<double>(frames, 1. / fps));
  };
  const auto every = [](const std::vector<double>& moves, double seconds) {
    return Pan(moves, std::vector<double>(moves.size(), seconds));
  };
  // C1: still.
  cases.push_back({"C1", "still 600 frames", steady(0., 60., 600), std::vector<size_t>{}});
  // C2: constant pans; only the first tested frame (from rest) may cut, where it moves more than the limit.
  for (const double speed : {10., 100., 500., 1000., 3000.}) {
    for (const double fps : {10., 20., 60., 144., 240.}) {
      std::vector<size_t> expected;
      if (speed / fps > MOVE_LIMIT) expected.push_back(1);
      cases.push_back({"C2", std::format("pan {} m/s at {} fps", speed, fps),
                       steady(speed / fps, fps, static_cast<size_t>(5. * fps)), expected});
    }
  }
  // C3: 200 m/s at 20 fps, one hitch frame; the game's move from the frame before's time (lag) or the same frame's.
  for (const double hitch : {4., 10., 30.}) {
    for (const bool lag : {true, false}) {
      std::vector<double> seconds(60, 0.05);
      seconds[30] = 0.05 * hitch;
      std::vector<double> moves(seconds.size());
      for (size_t index = 0; index < seconds.size(); ++index) {
        moves[index] = 200. * (lag ? (index == 0 ? 0.05 : seconds[index - 1]) : seconds[index]);
      }
      cases.push_back({"C3",
                       std::format("hitch x{} ({})", hitch,
                                   (lag ? "move by the frame before's time" : "same frame's time")),
                       Pan(moves, seconds), std::vector<size_t>{}});
    }
  }
  // C4: fly-to 600 m in 0.5 s, smoothstep, from rest (10 fps: report).
  for (const double fps : {20., 60., 10.}) {
    const auto frames = static_cast<size_t>(std::lround(0.5 * fps));
    std::vector<double> moves;
    double last = 0.;
    for (size_t frame = 1; frame <= frames; ++frame) {
      const double t = static_cast<double>(frame) / static_cast<double>(frames);
      const double at = 600. * t * t * (3. - 2. * t);
      moves.push_back(at - last);
      last = at;
    }
    moves.resize(moves.size() + static_cast<size_t>(fps), 0.);
    std::optional<std::vector<size_t>> expected;
    if (fps != 10.) expected = std::vector<size_t>{};
    cases.push_back({"C4", std::format("fly-to at {} fps", fps), every(moves, 1. / fps), expected});
  }
  // C5: teleports from rest.
  for (const double jump : {20., 30., 100., 1000.}) {
    std::vector<double> moves(60, 0.);
    moves[30] = jump;
    std::vector<size_t> expected;
    if (jump > MOVE_LIMIT) expected.push_back(31);
    cases.push_back({"C5", std::format("teleport {} m from rest", jump), every(moves, 1. / 60.), expected});
  }
  // C6: during a 200 m/s pan at 20 fps, a 300 m teleport (cut) and a 20 m hop (30 m that frame: the guard's miss).
  for (const double hop : {300., 20.}) {
    std::vector<double> moves(60, 10.);
    moves[30] += hop;
    std::vector<size_t> expected;
    if (hop == 300.) expected.push_back(31);
    cases.push_back({"C6", std::format("{} m during a 200 m/s pan", hop), every(moves, 0.05), expected});
  }
  // C7 (and C11 scaled by 2): turns.
  const auto turn = [](double yaw, double pitch, double roll, double scale) {
    std::vector<Frame> path;
    for (size_t frame = 0; frame < 60; ++frame) {
      const bool turned = frame > 30;
      path.push_back({.pose = At({0., 0., 0.}, (turned ? yaw : 0.), (turned ? pitch : 0.), (turned ? roll : 0.), scale),
                      .seconds = 1.f / 60.f});
    }
    return path;
  };
  for (const double scale : {1., 2.}) {
    const std::string id = (scale == 1. ? "C7" : "C11");
    if (scale == 1.) {
      std::vector<Frame> flick;
      for (size_t frame = 0; frame < 31; ++frame) {
        flick.push_back({.pose = At({0., 0., 0.}, 20. * static_cast<double>(frame)), .seconds = 1.f / 60.f});
      }
      cases.push_back({id, "yaw flick 20 degrees a frame", flick, std::vector<size_t>{}});
    }
    cases.push_back(
        {id, std::format("yaw 50 from rest (scale {})", scale), turn(50., 0., 0., scale), std::vector<size_t>{31}});
    cases.push_back(
        {id, std::format("yaw 40 from rest (scale {})", scale), turn(40., 0., 0., scale), std::vector<size_t>{}});
    cases.push_back(
        {id, std::format("roll 50 from rest (scale {})", scale), turn(0., 0., 50., scale), std::vector<size_t>{31}});
    if (scale == 1.) {
      cases.push_back({id, "pitch 50 from rest", turn(0., 50., 0., scale), std::vector<size_t>{31}});
    }
  }
  // C8: two 500 m jumps in consecutive frames: the first cuts, the second is the documented miss.
  {
    std::vector<double> moves(60, 0.);
    moves[30] = 500.;
    moves[31] = 500.;
    cases.push_back({"C8", "A -> B -> C, 500 m each", every(moves, 1. / 60.), std::vector<size_t>{31}});
  }
  // C9: a gap, then a 30 m jump (from rest: cut).
  {
    std::vector<Frame> path = steady(10., 20., 20);
    path[15].joined = false;
    path[16].pose = At({path[15].pose.position[0] + 30., 0., 0.});
    for (size_t index = 17; index < path.size(); ++index) path[index].pose = path[16].pose;
    cases.push_back({"C9", "gap, then 30 m", path, std::vector<size_t>{16}});
  }
  // C10: 5 units from rest (under the limit), 30 units from rest.
  for (const double jump : {5., 30.}) {
    std::vector<double> moves(60, 0.);
    moves[30] = jump;
    std::vector<size_t> expected;
    if (jump > MOVE_LIMIT) expected.push_back(31);
    cases.push_back({"C10", std::format("{} units from rest", jump), every(moves, 1. / 60.), expected});
  }
  // C12: 5 m a frame for 1 s, then 30 m a frame held 2 s, 20 fps: one cut (the step's first frame).
  {
    std::vector<double> moves(20, 5.);
    moves.resize(60, 30.);
    cases.push_back({"C12", "5 -> 30 m a frame held 2 s", every(moves, 0.05), std::vector<size_t>{21}});
  }
  // C13: still at 20 fps, the method off 3 s (a gap frame 3 s after the last), then 600 m/s at 20 fps for 2 s.
  {
    std::vector<double> moves(20, 0.);
    std::vector<double> seconds(20, 0.05);
    moves.push_back(0.);
    seconds.push_back(3.);
    moves.resize(moves.size() + 40, 30.);
    seconds.resize(moves.size(), 0.05);
    std::vector<Frame> path = Pan(moves, seconds);
    path[21].joined = false;
    cases.push_back({"C13", "gap 3 s, then 600 m/s", path, std::vector<size_t>{22}});
  }
  return cases;
}

bool Same(const Measure& a, const Measure& b) {
  return std::bit_cast<uint32_t>(a.move) == std::bit_cast<uint32_t>(b.move)
         && std::bit_cast<uint32_t>(a.turn_degrees) == std::bit_cast<uint32_t>(b.turn_degrees) && a.cut == b.cut;
}

// Every case with `test`: the ids that failed (each case's line printed when `verbose`), and every measure in order.
std::vector<std::string> RunCases(const std::vector<Case>& cases, const TestFunction& test, float move_limit,
                                  bool stamp_every_frame, bool verbose, std::vector<Measure>* all = nullptr) {
  std::vector<std::string> failed;
  for (const Case& entry : cases) {
    const std::vector<Measure> measures = RunPath(entry.path, move_limit, test, stamp_every_frame);
    if (all != nullptr) all->insert(all->end(), measures.begin(), measures.end());
    const std::vector<size_t> cuts = Cuts(measures);
    const bool pass = !entry.expected || cuts == *entry.expected;
    if (!pass && std::ranges::find(failed, entry.id) == failed.end()) failed.push_back(entry.id);
    if (verbose) {
      std::string list;
      for (const size_t cut : cuts) list += std::format(" {}", cut);
      std::printf("%s %-5s %-48s cuts:%s\n", (entry.expected ? (pass ? "PASS" : "FAIL") : "INFO"), entry.id.c_str(),
                  entry.name.c_str(), (list.empty() ? " none" : list.c_str()));
    }
  }
  return failed;
}

int Replay(const char* file, float move_limit) {
  std::ifstream input(file);
  if (!input) {
    std::printf("replay: cannot open %s\n", file);
    return 1;
  }
  const bool compare = (move_limit == MOVE_LIMIT);
  Tracker tracker = {};
  size_t lines = 0;
  size_t tested = 0;
  size_t cuts = 0;
  size_t mismatches = 0;
  std::array<size_t, 5> engine_words = {};  // by EngineCut
  struct Band {
    const char* name = nullptr;
    std::vector<float> move = {};
    std::vector<float> speed = {};
    std::vector<float> turn = {};
  };
  std::array<Band, 4> bands = {
      {{.name = "< 30 fps"}, {.name = "30-60 fps"}, {.name = "60-120 fps"}, {.name = ">= 120 fps"}}};
  std::string line;
  while (std::getline(input, line)) {
    std::vector<float> values;
    for (size_t at = 0; at <= line.size();) {
      const size_t end = std::min(line.find('\t', at), line.size());
      float value = 0.f;
      std::from_chars(line.data() + at, line.data() + end, value);
      values.push_back(value);
      at = end + 1;
    }
    // 31: with the engine's word (R-972); 38: and what came with it.
    if (values.size() != 30 && values.size() != 31 && values.size() != 38) continue;
    ++lines;
    if (values.size() >= 31) {
      const auto word = static_cast<size_t>(values[30]);
      if (word < engine_words.size()) ++engine_words[word];
      if (word != 0) {
        std::printf("  frame %.0f: the engine's word %zu (1 cut, 2 still, 3 another frame's, 4 another thread's), moved %g, turned %g"
                    " degrees, the limit's cut %g\n", values[0], word, values[27], values[28], values[29]);
        if (values.size() == 38) {
          std::printf("    jump %.0f: place %g %g %g, target %g %g %g\n", values[31], values[32], values[33], values[34], values[35],
                      values[36], values[37]);
        }
      }
    }
    if (values[1] == 0.f) {
      tracker = {};
      continue;
    }
    const auto pose = [&](size_t first) {
      Pose result = {.position = {values[first], values[first + 1], values[first + 2]}};
      for (size_t axis = 0; axis < 3; ++axis) {
        result.axes[axis] = {values[first + 3 + axis * 3], values[first + 4 + axis * 3], values[first + 5 + axis * 3]};
      }
      return result;
    };
    const float seconds = values[2];
    const Measure measure = twattila::camera_cut::Test(pose(3), pose(15), seconds, move_limit, &tracker);
    ++tested;
    cuts += measure.cut ? 1 : 0;
    if (compare && !Same(measure, {.move = values[27], .turn_degrees = values[28], .cut = values[29] != 0.f})) {
      ++mismatches;
    }
    const float fps = 1.f / seconds;
    Band& band = bands[(fps < 30.f) ? 0 : (fps < 60.f) ? 1 : (fps < 120.f) ? 2 : 3];
    band.move.push_back(measure.move);
    band.speed.push_back(measure.move / seconds);
    band.turn.push_back(measure.turn_degrees);
  }
  std::printf("replay %s at move limit %g: %zu lines, %zu tested, %zu cuts", file, move_limit, lines, tested, cuts);
  if (compare) std::printf(", %zu decisions differ from the add-on's", mismatches);
  std::printf("; the engine's words: %zu cuts, %zu still, %zu another frame's, %zu another thread's\n", engine_words[1],
              engine_words[2], engine_words[3], engine_words[4]);
  const auto stats = [](std::vector<float> values) {
    if (values.empty()) return std::string("-");
    std::ranges::sort(values);
    const size_t p999 =
        std::min(values.size() - 1, static_cast<size_t>(std::ceil(0.999 * static_cast<double>(values.size()))) - 1);
    return std::format("max {:.3f} p99.9 {:.3f}", values.back(), values[p999]);
  };
  for (const Band& band : bands) {
    if (band.move.empty()) continue;
    std::printf("  %-10s %6zu frames: move / frame %s; move / s %s; turn degrees / frame %s\n", band.name,
                band.move.size(), stats(band.move).c_str(), stats(band.speed).c_str(), stats(band.turn).c_str());
  }
  return (compare && mismatches != 0) ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc >= 3 && std::string_view(argv[1]) == "replay") {
    return Replay(argv[2], (argc >= 4 ? std::stof(argv[3]) : MOVE_LIMIT));
  }
  const std::vector<Case> cases = Cases();
  const TestFunction header = [](const Pose& previous, const Pose& current, float seconds, float move_limit,
                                 Tracker* tracker) {
    return twattila::camera_cut::Test(previous, current, seconds, move_limit, tracker);
  };
  bool ok = true;
  std::printf("camera_cut::Test, %zu cases:\n", cases.size());
  std::vector<Measure> first;
  if (!RunCases(cases, header, MOVE_LIMIT, true, true, &first).empty()) ok = false;
  // A/A: the whole table again, every measure the same.
  std::vector<Measure> second;
  RunCases(cases, header, MOVE_LIMIT, true, false, &second);
  const bool same_twice = std::ranges::equal(first, second, Same);
  std::printf("%s A/A: two runs of the table %s\n", (same_twice ? "PASS" : "FAIL"),
              (same_twice ? "identical" : "DIFFER"));
  ok = ok && same_twice;
  // Control: the unchanged copy passes every case and equals the header bit for bit.
  std::vector<Measure> control;
  const auto copy_of = [](mutants::Mutant mutant) -> TestFunction {
    return [mutant](const Pose& previous, const Pose& current, float seconds, float move_limit, Tracker* tracker) {
      return mutants::Test(mutant, previous, current, seconds, move_limit, tracker);
    };
  };
  const bool control_passes =
      RunCases(cases, copy_of(mutants::Mutant::NONE), MOVE_LIMIT, true, false, &control).empty();
  const bool control_equal = std::ranges::equal(first, control, Same);
  std::printf("%s control: the unchanged copy %s every case, %s the header\n",
              (control_passes && control_equal ? "PASS" : "FAIL"), (control_passes ? "passes" : "FAILS"),
              (control_equal ? "bit-equal to" : "DIFFERS from"));
  ok = ok && control_passes && control_equal;
  // The campaign: every path with its positions / 25 (its unit 25 m) at the limit / 25.
  std::vector<Case> campaign = cases;
  for (Case& entry : campaign) {
    for (Frame& frame : entry.path) {
      for (float& position : frame.pose.position) position /= 25.f;
    }
  }
  const bool campaign_passes = RunCases(campaign, header, MOVE_LIMIT / 25.f, true, false).empty();
  const std::vector<std::string> battle_limit = RunCases(campaign, header, MOVE_LIMIT, true, false);
  const bool battle_limit_fails = std::ranges::find(battle_limit, "C5") != battle_limit.end();
  std::printf("%s campaign units: 25 m in them gives %s cuts; CONTROL 25 units %s C5's jump\n",
              (campaign_passes && battle_limit_fails ? "PASS" : "FAIL"), (campaign_passes ? "the same" : "OTHER"),
              (battle_limit_fails ? "misses" : "FINDS"));
  ok = ok && campaign_passes && battle_limit_fails;
  // Mutants: each must fail, at least its design case (section 4 M1-M9).
  struct MutantRun {
    const char* id;
    const char* what;
    mutants::Mutant mutant;
    float move_limit;
    bool stamp_every_frame;
    const char* must_fail;
  };
  const std::array<MutantRun, 9> runs = {{
      {"M1", "guard off (RATE_RATIO 0)", mutants::Mutant::GUARD_OFF, MOVE_LIMIT, true, "C2"},
      {"M2", "span = this frame's seconds", mutants::Mutant::SPAN_THIS_FRAME, MOVE_LIMIT, true, "C3"},
      {"M3", "translation off", mutants::Mutant::NO_TRANSLATION, MOVE_LIMIT, true, "C5"},
      {"M4", "forward axis only", mutants::Mutant::FORWARD_ONLY, MOVE_LIMIT, true, "C7"},
      {"M5", "cut frames' rates never stored", mutants::Mutant::CUT_RATES_LOST, MOVE_LIMIT, true, "C12"},
      {"M6", "move limit 100", mutants::Mutant::NONE, 100.f, true, "C5"},
      {"M7", "axes not normalised", mutants::Mutant::NOT_NORMALISED, MOVE_LIMIT, true, "C11"},
      {"M8", "one remembered rate", mutants::Mutant::ONE_RATE, MOVE_LIMIT, true, "C3"},
      {"M9", "clock read on tested frames only", mutants::Mutant::NONE, MOVE_LIMIT, false, "C13"},
  }};
  for (const MutantRun& run : runs) {
    const std::vector<std::string> failed =
        RunCases(cases, copy_of(run.mutant), run.move_limit, run.stamp_every_frame, false);
    std::string list;
    for (const std::string& id : failed) list += " " + id;
    const bool caught = std::ranges::find(failed, run.must_fail) != failed.end();
    std::printf("%s %s %-36s fails:%s (must fail %s)\n", (caught ? "PASS" : "FAIL"), run.id, run.what,
                (list.empty() ? " none" : list.c_str()), run.must_fail);
    ok = ok && caught;
  }
  // E1: the engine's word. Each frame: the present (the number goes up), the words of the game's code, the first sight of
  // the camera (Test, then the word), one mark or none; a word can also come after that sight.
  {
    constexpr uint32_t THREAD = 77;
    struct EngineFrame {
      double x = 0.;
      double yaw = 0.;
      double scale = 1.;
      int words = 0;               // told before the camera is seen
      int late_words = 0;          // told after it
      uint32_t thread = THREAD;
      bool joined = true;
      bool cut = false;            // expected
      EngineCut word = EngineCut::NONE;
    };
    struct EngineCase {
      const char* name;
      std::vector<EngineFrame> frames;
      bool must_fail = false;
      float metres_per_unit = 1.f;
    };
    // A 5 m jump: under the limit, so the word alone can tell it.
    const std::vector<EngineCase> engine_cases = {
        {"this frame's word, a 5 m jump", {{}, {}, {.x = 5., .words = 1, .cut = true, .word = EngineCut::CUT}, {.x = 5.}, {.x = 5.}}},
        {"the same jump without a word", {{}, {}, {.x = 5.}, {.x = 5.}}},
        {"last frame's word: refused", {{}, {.late_words = 1}, {.x = 5., .word = EngineCut::OTHER_FRAME}, {.x = 5.}}},
        {"another thread's word: refused", {{}, {}, {.x = 5., .words = 1, .thread = 78, .word = EngineCut::OTHER_THREAD}, {.x = 5.}}},
        {"a jump that moves nothing", {{.yaw = 37.3}, {.yaw = 37.3}, {.yaw = 37.3, .scale = 3.7, .words = 1, .word = EngineCut::STILL}, {.yaw = 37.3}}},
        {"half a centimetre and 0.05 degrees: still", {{}, {}, {.x = 0.005, .yaw = 0.05, .words = 1, .word = EngineCut::STILL}}},
        {"two centimetres: a cut", {{}, {}, {.x = 0.02, .words = 1, .cut = true, .word = EngineCut::CUT}}},
        {"0.2 degrees: a cut", {{}, {}, {.yaw = 0.2, .words = 1, .cut = true, .word = EngineCut::CUT}}},
        {"0.001 units of 25 m: a cut", {{}, {}, {.x = 0.001, .words = 1, .cut = true, .word = EngineCut::CUT}}, false, 25.f},
        {"two words in one frame: one mark", {{}, {}, {.x = 5., .words = 2, .cut = true, .word = EngineCut::CUT}, {.x = 5.}, {.x = 5.}}},
        {"the word and the limit together: one mark", {{}, {}, {.x = 500., .words = 1, .cut = true, .word = EngineCut::CUT}, {.x = 500.}}},
        {"the limit alone", {{}, {}, {.x = 500., .cut = true}, {.x = 500.}}},
        {"a word in the first frame after a gap", {{}, {}, {.words = 1, .joined = false, .cut = true, .word = EngineCut::CUT}, {}}},
        {"CONTROL: the word a frame late", {{}, {}, {.x = 5., .late_words = 1, .cut = true, .word = EngineCut::CUT}, {.x = 5.}}, true},
    };
    for (const EngineCase& entry : engine_cases) {
      twattila::camera_cut::engine_cut.store(0);
      uint32_t frame = 0xfffffffe;  // the number wraps at 2^32
      uint32_t serial = 0;
      const auto tell = [&serial](uint32_t thread) {
        ++serial;
        const auto value = static_cast<float>(serial);
        twattila::camera_cut::NoteEngineCut(
            thread, {.serial = serial, .place = {value, value + 0.25f, value + 0.5f}, .target = {-value, 0.f, value}});
      };
      Tracker path = {};
      bool pass = true;
      std::string marks;
      for (size_t index = 0; index < entry.frames.size(); ++index) {
        const EngineFrame& now = entry.frames[index];
        const EngineFrame& last = entry.frames[index == 0 ? 0 : index - 1];
        twattila::camera_cut::frame_number.store(++frame);
        for (int word = 0; word < now.words; ++word) tell(now.thread);
        const bool joined = now.joined && index != 0;
        Measure measure = {};
        if (joined) {
          measure = twattila::camera_cut::Test(At({last.x, 0., 0.}, last.yaw, 0., 0., last.scale),
                                               At({now.x, 0., 0.}, now.yaw, 0., 0., now.scale), 1.f / 60.f,
                                               MOVE_LIMIT / entry.metres_per_unit, &path);
        } else {
          path = {};
        }
        const EngineCut word =
            twattila::camera_cut::TakeEngineCut(frame, THREAD, (joined ? &measure : nullptr), entry.metres_per_unit);
        const bool cut = measure.cut || word == EngineCut::CUT;
        const twattila::camera_cut::EngineJump& jump = twattila::camera_cut::engine_jump;
        const auto newest = static_cast<float>(serial);
        pass = pass && (word == EngineCut::NONE
                        || (jump.serial == serial && jump.place == std::array{newest, newest + 0.25f, newest + 0.5f}
                            && jump.target == std::array{-newest, 0.f, newest}));
        for (int late = 0; late < now.late_words; ++late) tell(now.thread);
        pass = pass && cut == now.cut && word == now.word;
        if (cut) marks += std::format(" {}", index);
      }
      const bool right = pass != entry.must_fail;
      std::printf("%s E1 %-45s marks:%s%s\n", (right ? "PASS" : "FAIL"), entry.name, (marks.empty() ? " none" : marks.c_str()),
                  (entry.must_fail ? (pass ? " (NOT CAUGHT)" : " (caught)") : ""));
      ok = ok && right;
    }
    // E3: no word, a camera that wanders and jumps: every frame's decision is the limit's.
    twattila::camera_cut::engine_cut.store(0);
    std::mt19937 random(972);
    std::uniform_real_distribution<double> step(-1., 1.);
    Tracker path = {};
    size_t words = 0;
    size_t limit_cuts = 0;
    double x = 0.;
    Pose last = At({x, 0., 0.});
    for (uint32_t frame = 1; frame <= 100000; ++frame) {
      twattila::camera_cut::frame_number.store(frame);
      x += (frame % 500 == 0 ? 400. : step(random));
      const Pose now = At({x, 0., 0.}, step(random));
      const Measure measure = twattila::camera_cut::Test(last, now, 1.f / 60.f, MOVE_LIMIT, &path);
      words += (twattila::camera_cut::TakeEngineCut(frame, THREAD, &measure, 1.f) != EngineCut::NONE) ? 1 : 0;
      limit_cuts += measure.cut ? 1 : 0;
      last = now;
    }
    std::printf("%s E3 no word: 100000 frames, %zu of the engine's, %zu cuts by the limit\n",
                (words == 0 && limit_cuts > 0 ? "PASS" : "FAIL"), words, limit_cuts);
    ok = ok && words == 0 && limit_cuts > 0;
  }
  // Cost per call (report).
  const Pose a = At({0., 0., 0.});
  const Pose b = At({1., 0., 0.}, 1.);
  Tracker tracker = {};
  constexpr int CALLS = 1000000;
  int cut_count = 0;
  const auto start = std::chrono::steady_clock::now();
  for (int call = 0; call < CALLS; ++call) {
    const bool odd = (call & 1) != 0;
    if (twattila::camera_cut::Test(odd ? a : b, odd ? b : a, 1.f / 60.f, MOVE_LIMIT, &tracker).cut) ++cut_count;
  }
  const double nanoseconds =
      std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / CALLS;
  std::printf("INFO %.1f ns per call (%d cuts)\n", nanoseconds, cut_count);
  // anti_aliasing.hpp's CameraView (Apply's view_of until R-700) against the three products it replaced (the camera cut's pose_of:
  // a `sum` per row 0-2 / column 0-2; Ray Reconstruction's: a `sum` per element, transposed into world_to_view; frame
  // generation's: `+=` into a zeroed array): copied verbatim, every element bit-equal over random cameras whose values
  // span 2^-20..2^20 with both signs.
  {
    struct Camera {
      std::array<float, 16> inverse_projection;
      std::array<float, 16> view_projection;
    };
    const auto view_of = [](const Camera& camera) {
      std::array<float, 16> view = {};
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) {
          for (size_t k = 0; k < 4; ++k) {
            view[row * 4 + column] += camera.inverse_projection[row * 4 + k] * camera.view_projection[k * 4 + column];
          }
        }
      }
      return view;
    };
    std::mt19937 random(1204);
    std::uniform_real_distribution<float> mantissa(-1.f, 1.f);
    std::uniform_int_distribution<int> exponent(-20, 20);
    constexpr size_t CAMERAS = 200000;
    size_t differ = 0;
    size_t reversed_differ = 0;
    for (size_t index = 0; index < CAMERAS; ++index) {
      Camera camera = {};
      for (float& value : camera.inverse_projection) value = std::ldexp(mantissa(random), exponent(random));
      for (float& value : camera.view_projection) value = std::ldexp(mantissa(random), exponent(random));
      const std::array<float, 16> view = view_of(camera);
      std::array<float, 16> world_to_view = {};
      std::array<float, 16> frame_view = {};
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) {
          float sum = 0.f;
          for (size_t k = 0; k < 4; ++k) {
            sum += camera.inverse_projection[row * 4 + k] * camera.view_projection[k * 4 + column];
          }
          world_to_view[column * 4 + row] = sum;
          // The check's own sensitivity: the same sum in the other order (k = 3..0) must differ somewhere.
          float reversed = 0.f;
          for (size_t k = 4; k-- > 0;) {
            reversed += camera.inverse_projection[row * 4 + k] * camera.view_projection[k * 4 + column];
          }
          if (std::bit_cast<uint32_t>(reversed) != std::bit_cast<uint32_t>(sum)) ++reversed_differ;
          for (size_t k = 0; k < 4; ++k) {
            frame_view[row * 4 + column] +=
                camera.inverse_projection[row * 4 + k] * camera.view_projection[k * 4 + column];
          }
        }
      }
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) {
          const uint32_t bits = std::bit_cast<uint32_t>(view[row * 4 + column]);
          if (std::bit_cast<uint32_t>(world_to_view[column * 4 + row]) != bits
              || std::bit_cast<uint32_t>(frame_view[row * 4 + column]) != bits) {
            ++differ;
          }
        }
      }
      for (size_t row = 0; row < 3; ++row) {
        for (size_t column = 0; column < 3; ++column) {
          float sum = 0.f;
          for (size_t k = 0; k < 4; ++k) {
            sum += camera.inverse_projection[row * 4 + k] * camera.view_projection[k * 4 + column];
          }
          if (std::bit_cast<uint32_t>(sum) != std::bit_cast<uint32_t>(view[row * 4 + column])) ++differ;
        }
      }
    }
    std::printf("%s view_of: %zu cameras, %zu elements differ from the three replaced products (the sum in reverse"
                " order: %zu differ, must be > 0)\n",
                (differ == 0 && reversed_differ > 0 ? "PASS" : "FAIL"), CAMERAS, differ, reversed_differ);
    ok = ok && differ == 0 && reversed_differ > 0;
  }
  std::printf("%s\n", (ok ? "ALL PASS" : "FAILED"));
  return ok ? 0 : 1;
}
