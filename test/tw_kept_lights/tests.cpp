/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The torches that left the view (kept_lights.hpp, R-2521): known answers, a made-up town turned round in, and two windows of
// a battle's light log with the camera of each frame. run.ps1 also builds copies of the header with one fault each: those
// must fail.
// tests.exe [<cameras.txt> <folder with renodx_light_records_<n>.bin>]
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <kept_lights.hpp>

namespace {

using twattila::kept_lights::KeptLights;
using twattila::kept_lights::LightHistory;
using twattila::kept_lights::LightsFill;

struct Torch {
  std::array<float, 4> light;
  int name = 0;
};
using Registers = std::array<float, 16>;
using Lights = std::vector<Torch>;

int failures = 0;
void Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s  %s\n", passed ? "ok  " : "FAIL", what.c_str());
}

// clip = (dot(position, [0]), ...). `aside`: the picture moved by that share of its width (a frame's jitter).
Registers Camera(std::array<double, 3> eye, double yaw, double pitch, double tangent, double aside = 0.) {
  const std::array<double, 3> forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const std::array<double, 3> right = {std::cos(yaw), 0., -std::sin(yaw)};
  const std::array<double, 3> up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]),
                                    (forward[0] * right[1]) - (forward[1] * right[0])};
  constexpr double NEAR_PLANE = 0.1;
  constexpr double FAR_PLANE = 5000.;
  Registers registers = {};
  const auto row = [&](size_t index, const std::array<double, 3>& axis, double scale, double add, double of_forward) {
    double constant = add;
    for (size_t part = 0; part < 3; ++part) {
      const double value = axis[part] * scale + forward[part] * of_forward;
      registers[(index * 4) + part] = static_cast<float>(value);
      constant -= value * eye[part];
    }
    registers[(index * 4) + 3] = static_cast<float>(constant);
  };
  row(0, right, 1. / (tangent * 16. / 9.), 0., aside * 2.);
  row(1, up, 1. / tangent, 0., 0.);
  row(2, forward, FAR_PLANE / (FAR_PLANE - NEAR_PLANE), -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE), 0.);
  row(3, forward, 1., 0., 0.);
  return registers;
}

// The game's own test: a torch's sphere against the four sides of the view.
bool Drawn(const Registers& camera, const std::array<float, 4>& light) {
  for (int side = 0; side < 4; ++side) {
    std::array<double, 4> plane;
    for (size_t part = 0; part < 4; ++part) plane[part] = camera[12 + part] + ((side & 1) != 0 ? -1. : 1.) * camera[(side / 2) * 4 + part];
    const double length = std::sqrt(plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
    if ((plane[0] * light[0] + plane[1] * light[1] + plane[2] * light[2] + plane[3]) / length < -light[3]) return false;
  }
  return true;
}

// As the readback leaves them: in the order of place and reach.
Lights Sorted(Lights lights) {
  std::ranges::sort(lights, {}, &Torch::light);
  return lights;
}

std::multiset<int> Names(const Lights& lights) {
  std::multiset<int> names;
  for (const Torch& torch : lights) names.insert(torch.name);
  return names;
}

const Registers AHEAD = Camera({0., 0., 0.}, 0., 0., 0.5);                       // along +z
const Registers BEHIND = Camera({0., 0., 0.}, 3.14159265358979, 0., 0.5);        // along -z

// Frames of (torches, camera) for one name each; the names the list has to hold after the last.
struct Step {
  Lights drawn;
  std::optional<Registers> camera;
  uint64_t frames = 1;
  uint64_t skipped = 0;  // frames without a readback before it
};
void Case(const std::string& what, const std::vector<Step>& steps, const std::multiset<int>& want) {
  KeptLights<Torch> kept;
  uint64_t frame = 100;
  std::multiset<int> got;
  for (const Step& step : steps) {
    frame += step.skipped;
    for (uint64_t repeat = 0; repeat < step.frames; ++repeat) got = Names(kept.Update(Sorted(step.drawn), step.camera, frame++));
  }
  std::string names;
  for (const int name : got) names += std::format(" {}", name);
  Report(got == want, std::format("{}: the list holds{}", what, names.empty() ? " nothing" : names));
}

void KnownAnswers() {
  const Torch near_one = {{3, 0, 20, 4}, 1};
  const Torch far_one = {{-5, 0, 40, 11}, 2};
  Case("a torch behind the turned camera stays", {{{near_one, far_one}, AHEAD, 12}, {{}, BEHIND, 5}}, {1, 2});
  Case("a torch put out in the view goes in that readback", {{{near_one, far_one}, AHEAD, 12}, {{far_one}, AHEAD}}, {2});
  Case("one put out while the camera looked away goes when its place is seen again",
       {{{near_one, far_one}, AHEAD, 12}, {{}, BEHIND, 5}, {{far_one}, AHEAD}}, {2});
  Case("a full turn: each torch once", {{{near_one, far_one}, AHEAD, 12}, {{}, BEHIND, 5}, {{near_one, far_one}, AHEAD, 2}}, {1, 2});
  Case("999 frames out of view: still there", {{{near_one}, AHEAD, 12}, {{}, BEHIND, 999}}, {1});
  Case("1,000 frames out of view: gone", {{{near_one}, AHEAD, 12}, {{}, BEHIND, 1000}}, {});
  Case("one that stood unchanged for 50 frames sleeps: there after 5,000 frames", {{{near_one}, AHEAD, 51}, {{}, BEHIND, 5000}}, {1});
  Case("for 49: gone after 1,000", {{{near_one}, AHEAD, 50}, {{}, BEHIND, 1000}}, {});
  Case("one that slept comes back for a moment: still there after 5,000 frames", {{{near_one}, AHEAD, 51}, {{}, BEHIND, 5}, {{near_one}, AHEAD, 1}, {{}, BEHIND, 5000}}, {1});
  Case("one that slept, put out while the camera looked away: gone when its place is seen", {{{near_one}, AHEAD, 51}, {{}, BEHIND, 5000}, {{}, AHEAD}}, {});
  std::vector<Step> fire;
  for (int step = 0; step < 80; ++step) fire.push_back({{{{3, 0, 20, 4.f + 0.05f * static_cast<float>(step % 5)}, 1}}, AHEAD});
  fire.push_back({{}, BEHIND, 999});
  Case("a fire that pulsed for 80 frames: there after 999", fire, {1});
  fire.back().frames = 5000;
  Case("it stood where it pulsed, so it sleeps: there after 5,000 frames", fire, {1});
  std::vector<Step> short_fire(fire.begin(), fire.begin() + 50);
  short_fire.push_back({{}, BEHIND, 1000});
  Case("a fire that pulsed for 49 changes: gone after 1,000", short_fire, {});
  Case("999 frames since it was drawn, 499 of them without a readback: still there", {{{near_one}, AHEAD, 12}, {{}, BEHIND, 500, 499}}, {1});
  Case("1,000 frames since it was drawn, 499 of them without a readback: gone", {{{near_one}, AHEAD, 12}, {{}, BEHIND, 501, 499}}, {});
  Case("torches above and below the view stay", {{{{{0, 30, 20, 4}, 1}, {{0, -30, 20, 4}, 2}}, AHEAD, 12}, {{}, AHEAD, 5}}, {1, 2});
  Case("a camera cut forgets the kept ones", {{{near_one}, AHEAD, 12}, {{}, BEHIND, 2}, {{}, std::nullopt}, {{}, BEHIND}}, {});
  Case("a cut at the very readback that lacks it", {{{near_one}, AHEAD, 12}, {{}, std::nullopt}, {{}, BEHIND}}, {});
  Case("a torch 1.5 m from where one stood before the cut is another one, not that one moved", {{{{{3, 0, 20, 4}, 1}}, AHEAD, 12}, {{{{4.5f, 0, 20, 4}, 2}}, std::nullopt}, {{}, BEHIND}}, {2});
  // At 20 m the right side lies at 17.8 m; the plane leans by 0.747 against the x axis.
  Case("the sphere still reaches into the view, its middle does not: put out, it goes", {{{{{19, 0, 20, 4}, 1}}, AHEAD, 12}, {{}, AHEAD}}, {});

  // Two lights at one place, reaches 0.62 apart: two torches.
  const Torch bright = {{3, 0, 20, 4.1f}, 3};
  const Torch dim = {{3, 0, 20, 10.8f}, 4};
  Case("a pair at one place: both stay", {{{bright, dim}, AHEAD, 12}, {{}, BEHIND, 5}}, {3, 4});
  // Of a pair at the view's right edge the near one leaves first. The other comes for the first time while the near one is kept.
  const Torch edge_bright = {{25, 0, 20, 4.1f}, 3};
  const Torch edge_dim = {{25, 0, 20, 10.8f}, 4};
  const Registers turned = Camera({0., 0., 0.}, 0.3, 0., 0.5);
  Case("the near one of a pair kept, the far one drawn for the first time at its place: both", {{{edge_bright}, turned, 12}, {{edge_dim}, AHEAD}}, {3, 4});
  Case("only the near one of a pair leaves the view: both", {{{edge_bright, edge_dim}, turned, 12}, {{edge_dim}, AHEAD, 3}}, {3, 4});

  // Two torches of like reach 5.4 m outside the view's right side: the smaller one leaves first.
  const Torch left = {{25, 0, 20, 5.f}, 5};
  const Torch stays = {{25, 0, 20, 6.f}, 6};
  Case("two alike at one place, one leaves the view: both", {{{left, stays}, turned, 12}, {{stays}, AHEAD, 3}}, {5, 6});
  Case("two alike kept, one comes back: both", {{{left, stays}, turned, 12}, {{}, BEHIND, 3}, {{stays}, AHEAD, 3}}, {5, 6});

  // In the view's rim a torch counts as outside and the game draws it: a kept one goes there only because it is drawn again.
  const auto rim = [](float reach, int name) {
    // 100 m deep, the side's distance 0.1 m short of the reach: inside for the game, outside by the slack (0.2 m there).
    const float side = 100.f * 0.5f * 16.f / 9.f;
    const float length = std::hypot(1.f, 0.5f * 16.f / 9.f);
    return Torch{{side + (reach - 0.1f) * length, 0, 100, reach}, name};
  };
  Case("a torch in the view's rim, drawn again: once", {{{rim(4, 1)}, AHEAD, 12}, {{}, BEHIND, 3}, {{rim(4, 1)}, AHEAD, 3}}, {1});
  // Flames: the reach changed while they were away.
  const auto flame = [&](float reach, int name) {
    Torch torch = rim(4, name);
    torch.light[3] = reach;
    return torch;
  };
  Case("a flame comes back with a reach 20 % longer: once", {{{rim(4, 1)}, AHEAD, 12}, {{}, BEHIND, 3}, {{flame(4.8f, 2)}, AHEAD, 3}}, {2});
  Case("two flames at one place, both back with other reaches: each once",
       {{{rim(4, 1), flame(4.05f, 2)}, AHEAD, 12}, {{}, BEHIND, 3}, {{flame(4.01f, 3), flame(4.02f, 4)}, AHEAD, 3}}, {3, 4});

  // Carried torches: 6 cm a frame, then out of view; the same after it has stood.
  std::vector<Step> carried;
  for (int step = 0; step < 15; ++step) carried.push_back({{{{0.06f * static_cast<float>(step), 0, 20, 4}, 1}}, AHEAD});
  carried.push_back({{}, BEHIND});
  Case("a carried torch is not kept where it was last seen", carried, {});
  carried.back() = {{{{0.84f, 0, 20, 4}, 1}}, AHEAD, 9};
  carried.push_back({{}, BEHIND});
  Case("nor 9 frames after it stopped", carried, {});
  carried[carried.size() - 2].frames = 10;
  Case("10 frames after it stopped it is a standing torch", carried, {1});
  std::vector<Step> walked;
  for (int step = 0; step < 40; ++step) walked.push_back({{{{0.015f * static_cast<float>(step), 0, 20, 4}, 1}}, AHEAD});
  walked.push_back({{}, BEHIND});
  Case("a torch carried 1.5 cm a frame (a walking man at 100 frames a second) is not kept", walked, {});
  std::vector<Step> shaken;
  for (int step = 0; step < 40; ++step) shaken.push_back({{{{0.015f * static_cast<float>(step % 2), 0, 20, 4}, 1}}, AHEAD});
  shaken.push_back({{}, BEHIND});
  Case("one that shakes by 1.5 cm is", shaken, {1});
  // The view's edge takes one torch and brings another 2 m beside it in the same readback (a camera that rolls).
  Case("one torch leaves as another comes in 2 m beside it: both", {{{{{25, 0, 20, 4}, 1}}, turned, 12}, {{{{25, 2, 20, 9}, 2}}, AHEAD}}, {1, 2});

  // The room: 32,768. 10,000 torches ahead, then 10,000 to the right, then 20,000 behind.
  Lights ahead;
  Lights newer;
  Lights behind;
  for (int index = 0; index < 20000; ++index) {
    const float x = static_cast<float>(index % 200) * 0.1f - 10.f;
    const float z = 50.f + static_cast<float>(index / 200);
    if (index < 10000) ahead.push_back({{x, 0, z, 2}, 1});
    if (index >= 10000) newer.push_back({{x, 0, z, 2}, 2});
    behind.push_back({{x, 0, -z, 2}, 3});
  }
  KeptLights<Torch> full;
  uint64_t frame = 0;
  for (int repeat = 0; repeat < 12; ++repeat) full.Update(Sorted(ahead), AHEAD, frame++);
  full.Update({}, BEHIND, frame++);
  Lights right;
  for (const Torch& torch : newer) right.push_back({{torch.light[2], torch.light[1], torch.light[0], torch.light[3]}, 2});
  const Registers to_right = Camera({0., 0., 0.}, 1.5707963, 0., 0.5);
  for (int repeat = 0; repeat < 12; ++repeat) full.Update(Sorted(right), to_right, frame++);
  const Lights& last = full.Update(Sorted(behind), BEHIND, frame++);
  std::map<int, size_t> counts;
  for (const Torch& torch : last) ++counts[torch.name];
  Report(last.size() == 32768 && counts[3] == 20000 && counts[2] == 10000 && counts[1] == 2768,
         std::format("20,000 drawn + 20,000 kept: 32,768, all drawn ones ({}), of the kept ones all of the last seen ({}), the rest older ({})", counts[3], counts[2], counts[1]));
}

// 6,000 torches (a third of them pairs) round a camera that turns round twice, half a pixel of jitter in what we know of it.
void Town() {
  std::mt19937 random(7);
  std::uniform_real_distribution<float> place(-400.f, 400.f);
  Lights town;
  for (int index = 0; index < 4500; ++index) {
    const std::array<float, 3> at = {place(random), place(random) * 0.02f, place(random)};
    town.push_back({{at[0], at[1], at[2], 4.0882435f}, static_cast<int>(town.size())});
    if (index % 3 == 0) town.push_back({{at[0], at[1], at[2], 10.801324f}, static_cast<int>(town.size())});
  }
  town = Sorted(town);
  KeptLights<Torch> kept;
  std::vector<uint8_t> met(town.size(), 0);
  size_t missing = 0;
  size_t twice = 0;
  size_t late = 0;
  double drawn_least = 1.e9;
  std::string first_missing;
  std::vector<uint8_t> burns(town.size(), 1);
  for (int frame = 0; frame < 720; ++frame) {
    const double yaw = frame * 3.14159265358979 / 180.;
    const std::array<double, 3> eye = {frame * 0.05, 6., 0.};
    if (frame == 400) {
      for (size_t index = 0; index < burns.size(); index += 7) burns[index] = 0;  // a seventh is put out, in and out of view
    }
    const Registers camera = Camera(eye, yaw, -0.2, 0.5);
    Lights drawn;
    for (const Torch& torch : town) {
      if (burns[torch.name] != 0 && Drawn(camera, torch.light)) drawn.push_back(torch);
    }
    drawn_least = std::min(drawn_least, static_cast<double>(drawn.size()));
    for (const Torch& torch : drawn) met[torch.name] = 1;
    const Registers known = Camera(eye, yaw, -0.2, 0.5, ((frame % 2) == 0 ? 0.5 : -0.5) / 1280.);
    std::vector<uint8_t> times(town.size(), 0);
    for (const Torch& torch : kept.Update(drawn, known, frame)) ++times[torch.name];
    for (const Torch& torch : town) {
      if (met[torch.name] != 0 && burns[torch.name] != 0 && times[torch.name] == 0) {
        ++missing;
        const auto clip = [&](size_t row) {
          return known[row * 4] * torch.light[0] + known[row * 4 + 1] * torch.light[1] + known[row * 4 + 2] * torch.light[2] + known[row * 4 + 3];
        };
        if (first_missing.empty()) {
          first_missing = std::format("; the first: torch {} at {} {} {}, reach {}, frame {}, clip {} {} {} {}", torch.name, torch.light[0], torch.light[1], torch.light[2],
                                      torch.light[3], frame, clip(0), clip(1), clip(2), clip(3));
        }
      }
      if (times[torch.name] > 1) ++twice;
      // Put out: gone as soon as its middle is in the view.
      if (burns[torch.name] == 0 && times[torch.name] != 0 && Drawn(camera, {torch.light[0], torch.light[1], torch.light[2], 0.f})) ++late;
    }
  }
  Report(missing == 0 && twice == 0 && late == 0 && drawn_least > 100.,
         std::format("a town of {} torches, two full turns with a jittered camera, a seventh put out: missing {}, twice {}, still burning in view {} (least drawn {}){}", town.size(), missing,
                     twice, late, drawn_least, first_missing));
}

// The add-on's readback (rt_scene.hpp PointLightReadback): 3 buffers, turned once in every frame that draws the scene, each
// read when its turn comes again.
class Ring {
 public:
  // `camera` null: the frame is not traced. `wanted`: the list is asked for.
  void Frame(uint64_t frame, const std::optional<Registers>& camera, bool cut, const Lights& drawn, bool wanted = true) {
    Buffer& buffer = buffers_[next_];
    next_ = (next_ + 1) % buffers_.size();
    if (wanted) {
      history_.TakeIn(buffer.drawn, buffer.fill);
    } else {
      history_.Clear();
    }
    buffer = {.drawn = Sorted(drawn), .fill = history_.BeginFrame(frame, cut)};
    if (camera) history_.NoteView(*camera, frame);
  }
  void Forget() { history_.Forget(); }
  const Lights& Now() const { return history_.Lights(); }

 private:
  struct Buffer {
    Lights drawn;
    LightsFill fill;
  };
  std::array<Buffer, 3> buffers_;
  size_t next_ = 0;
  LightHistory<Torch> history_;
};

enum class Kind : uint8_t {
  PLAIN,
  CUT,       // in its first frame
  NO_SCENE,  // no scene drawn: no turn
  LOADING,   // no scene drawn, the loading screen told at its end
  OFF,       // the list not asked for; a cut in its first frame
};
struct RingStep {
  Lights drawn;
  std::optional<Registers> camera;
  uint64_t frames = 1;
  Kind kind = Kind::PLAIN;
};
void RingCase(const std::string& what, const std::vector<RingStep>& steps, const std::multiset<int>& want) {
  Ring ring;
  uint64_t frame = 100;
  for (const RingStep& step : steps) {
    for (uint64_t repeat = 0; repeat < step.frames; ++repeat, ++frame) {
      if (step.kind == Kind::LOADING && repeat + 1 == step.frames) {
        ring.Forget();
      }
      if (step.kind == Kind::NO_SCENE || step.kind == Kind::LOADING) continue;
      ring.Frame(frame, step.camera, repeat == 0 && step.kind != Kind::PLAIN, step.drawn, step.kind != Kind::OFF);
    }
  }
  std::string names;
  const std::multiset<int> got = Names(ring.Now());
  for (const int name : got) names += std::format(" {}", name);
  Report(got == want, std::format("readback: {}: the list holds{}", what, names.empty() ? " nothing" : names));
}

void Readbacks() {
  const Torch one = {{3, 0, 20, 4}, 1};
  const Torch two = {{-5, 0, 40, 11}, 2};
  const Torch behind = {{3, 0, -20, 4}, 3};
  RingCase("the only torch in the view put out: 3 frames later still there", {{{one}, AHEAD, 12}, {{}, AHEAD, 3}}, {1});
  RingCase("then gone", {{{one}, AHEAD, 12}, {{}, AHEAD, 4}}, {});
  RingCase("no torch in the view for 50 frames: those behind stay", {{{one, two}, AHEAD, 12}, {{}, BEHIND, 50}}, {1, 2});
  RingCase("put out while the camera looked away, seen again with no other torch there: gone", {{{one}, AHEAD, 12}, {{}, BEHIND, 20}, {{}, AHEAD, 4}}, {});
  RingCase("a cut to a view without torches", {{{one}, AHEAD, 12}, {{}, BEHIND, 5, Kind::CUT}}, {});
  RingCase("a cut to other torches: only they", {{{one, two}, AHEAD, 12}, {{behind}, BEHIND, 8, Kind::CUT}}, {3});
  RingCase("a cut in a frame that is not traced", {{{one}, AHEAD, 12}, {{}, std::nullopt, 1, Kind::CUT}, {{}, BEHIND, 5}}, {});
  RingCase("a night battle, 10 frames without a scene, a day battle: empty", {{{one, two}, AHEAD, 12}, {{}, std::nullopt, 10, Kind::NO_SCENE}, {{}, BEHIND, 4}}, {});
  RingCase("a night battle, a loading screen, a day battle's first frame: empty", {{{one, two}, AHEAD, 12}, {{}, std::nullopt, 40, Kind::LOADING}, {{}, BEHIND, 1}}, {});
  RingCase("its third frame: empty", {{{one, two}, AHEAD, 12}, {{}, std::nullopt, 40, Kind::LOADING}, {{}, BEHIND, 3}}, {});
  RingCase("another night battle: its own torches from the fourth frame on", {{{one, two}, AHEAD, 12}, {{}, std::nullopt, 40, Kind::LOADING}, {{behind}, BEHIND, 4}}, {3});
  RingCase("20 frames that are not traced: nothing lost", {{{one, two}, AHEAD, 12}, {{}, BEHIND, 10}, {{}, std::nullopt, 20}, {{}, BEHIND, 5}}, {1, 2});
  RingCase("the camera turns away in frames that are not traced: nothing judged by an older one", {{{one}, AHEAD, 12}, {{}, std::nullopt, 3}, {{}, BEHIND, 5}}, {1});
  RingCase("the list off: nothing is given out", {{{one}, AHEAD, 12}, {{}, BEHIND, 1, Kind::OFF}}, {});
  RingCase("the list off, a cut meanwhile, on again: empty", {{{one}, AHEAD, 12}, {{}, BEHIND, 10, Kind::OFF}, {{}, BEHIND, 8}}, {});
}

// A sparse town: the camera turns to and fro, often sees no torch at all, jumps at times; one frame in 20 is not traced;
// torches are put out all the while.
void SparseTown() {
  constexpr int LATE = 3;
  constexpr int NEVER = 1 << 30;
  std::mt19937 random(11);
  std::uniform_real_distribution<float> place(-150.f, 150.f);
  Lights town;
  while (town.size() < 20) {
    const Torch torch = {{place(random), place(random) * 0.05f, place(random), 6.f}, static_cast<int>(town.size())};
    if (std::ranges::none_of(town, [&](const Torch& other) { return std::hypot(other.light[0] - torch.light[0], other.light[2] - torch.light[2]) < 8.f; })) town.push_back(torch);
  }
  Ring ring;
  std::vector<uint8_t> burns(town.size(), 1);
  std::vector<int> drawn_at(town.size(), NEVER);      // since the last cut, first
  std::vector<int> seen_out_at(town.size(), NEVER);  // put out and its middle in a traced view, first; or a cut since
  size_t missing = 0;
  size_t burning_on = 0;
  size_t twice = 0;
  size_t without_lights = 0;
  size_t not_traced = 0;
  size_t cuts = 0;
  double yaw = 0.;
  std::array<double, 3> eye = {0., 3., 0.};
  for (int frame = 1; frame <= 6000; ++frame) {
    const bool cut = frame % 700 == 0;
    if (cut) {
      ++cuts;
      eye = {place(random) * 0.5, 3., place(random) * 0.5};
      yaw += 2.;
      std::ranges::fill(drawn_at, NEVER);
      for (size_t name = 0; name < town.size(); ++name) {
        if (burns[name] == 0) seen_out_at[name] = std::min(seen_out_at[name], frame);
      }
    }
    yaw += ((frame / 90) % 4 == 3) ? -0.05 : 0.05;
    if (frame % 400 == 0) burns[random() % burns.size()] = 0;
    // Half of the time a narrow view.
    const double tangent = ((frame / 200) % 2 == 0) ? 0.5 : 0.08;
    const Registers camera = Camera(eye, yaw, -0.05, tangent);
    const bool traced = random() % 20 != 0;
    not_traced += traced ? 0 : 1;
    Lights drawn;
    for (const Torch& torch : town) {
      const size_t name = torch.name;
      if (burns[name] != 0 && Drawn(camera, torch.light)) {
        drawn.push_back(torch);
        if (traced) drawn_at[name] = std::min(drawn_at[name], frame);
      }
      if (burns[name] == 0 && traced && Drawn(camera, {torch.light[0], torch.light[1], torch.light[2], 0.f})) seen_out_at[name] = std::min(seen_out_at[name], frame);
    }
    without_lights += drawn.empty() ? 1 : 0;
    ring.Frame(frame, traced ? std::optional(Camera(eye, yaw, -0.05, tangent, ((frame % 2) == 0 ? 0.5 : -0.5) / 1280.)) : std::nullopt, cut, drawn);
    std::vector<uint8_t> times(town.size(), 0);
    for (const Torch& torch : ring.Now()) ++times[torch.name];
    for (size_t name = 0; name < town.size(); ++name) {
      if (times[name] > 1) ++twice;
      if (burns[name] != 0 && drawn_at[name] + LATE <= frame && times[name] == 0) ++missing;
      if (seen_out_at[name] + LATE <= frame && times[name] != 0) ++burning_on;
    }
  }
  Report(missing == 0 && burning_on == 0 && twice == 0 && without_lights > 500 && not_traced > 200 && cuts == 8,
         std::format("readback: a sparse town, 6,000 frames, {} of them without a light, {} not traced, {} cuts, {} torches put out: missing {}, seen put out and still there {}, twice {}",
                     without_lights, not_traced, cuts, std::ranges::count(burns, uint8_t{0}), missing, burning_on, twice));
}

// The battle's windows: what the game drew in each frame, and the camera of that frame.
void Battle(const std::string& cameras_path, const std::string& folder) {
  std::map<std::pair<int, uint64_t>, Registers> cameras;
  std::ifstream list(cameras_path);
  for (std::string line; std::getline(list, line);) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream words(line);
    int window;
    uint64_t frame;
    std::array<double, 6> value;
    words >> window >> frame;
    for (double& number : value) words >> number;
    cameras[{window, frame}] = Camera({value[0], value[1], value[2]}, value[3], value[4], std::exp(value[5]));
  }
  struct Frame {
    uint64_t frame = 0;
    Lights drawn = {};
    Registers camera = {};
  };
  std::map<std::array<float, 4>, int> names;
  std::vector<Frame> window_frames;
  size_t wrong_camera = 0;
  // Window 3: 25 frames of a camera that turns away.
  std::ifstream file(std::format("{}\\renodx_light_records_3.bin", folder), std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), {});
  size_t at = 24;
  const auto take = [&](auto* value) {
    std::memcpy(value, bytes.data() + at, sizeof(*value));
    at += sizeof(*value);
  };
  while (at < bytes.size()) {
    std::array<uint64_t, 2> read_and_fill;
    std::array<uint32_t, 4> counts;
    take(&read_and_fill);
    take(&counts);
    Frame frame = {.frame = read_and_fill[1]};
    for (uint32_t copy = 0; copy < counts[2]; ++copy) {
      std::array<uint32_t, 4> header;
      take(&header);
      for (uint32_t index = 0; index < header[0]; ++index) {
        Torch torch;
        take(&torch.light);
        torch.name = names.try_emplace(torch.light, static_cast<int>(names.size())).first->second;
        frame.drawn.push_back(torch);
      }
    }
    frame.drawn = Sorted(frame.drawn);
    const auto repeated = std::ranges::unique(frame.drawn, {}, &Torch::light);
    frame.drawn.erase(repeated.begin(), repeated.end());
    const auto camera = cameras.find({3, frame.frame});
    if (camera == cameras.end()) {
      ++wrong_camera;
    } else {
      frame.camera = camera->second;
    }
    window_frames.push_back(std::move(frame));
  }
  Report(window_frames.size() == 60 && wrong_camera == 0, std::format("the battle's window: {} frames, {} without a camera, {} torches", window_frames.size(), wrong_camera, names.size()));
  if (window_frames.size() != 60 || wrong_camera != 0) return;

  // The cameras explain what the game drew (they were found from it).
  size_t unexplained = 0;
  for (const Frame& frame : window_frames) {
    std::vector<uint8_t> drawn(names.size(), 0);
    for (const Torch& torch : frame.drawn) drawn[torch.name] = 1;
    for (const auto& [light, name] : names) unexplained += (Drawn(frame.camera, light) != (drawn[name] != 0)) ? 1 : 0;
  }
  Report(unexplained <= 3, std::format("torches the cameras do not explain, of {} x 60: {}", names.size(), unexplained));

  // Forth and back: a camera `newer` frames newer (0: the readback's own), torch `out` put out at frame 30.
  struct Result {
    size_t missing = 0;
    size_t twice = 0;
    size_t today = 0;
    size_t out_late = 0;
    double most_ms = 0.;
  };
  const auto play = [&](size_t newer, int out) {
    KeptLights<Torch> kept;
    Result result;
    std::vector<uint8_t> met(names.size(), 0);
    for (size_t step = 0; step < 120; ++step) {
      const auto frame_at = [&](size_t number) -> const Frame& { return window_frames[number < 60 ? number : 119 - std::min<size_t>(number, 119)]; };
      const Frame& frame = frame_at(step);
      Lights drawn = frame.drawn;
      if (step >= 30) std::erase_if(drawn, [&](const Torch& torch) { return torch.name == out; });
      for (const Torch& torch : drawn) met[torch.name] = 1;
      const auto start = std::chrono::steady_clock::now();
      const Lights& lights = kept.Update(drawn, frame_at(step + newer).camera, 1000 + step);
      result.most_ms = std::max(result.most_ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
      std::vector<uint8_t> times(names.size(), 0);
      for (const Torch& torch : lights) ++times[torch.name];
      size_t missing = 0;
      for (size_t name = 0; name < times.size(); ++name) {
        if (times[name] > 1) ++result.twice;
        if (met[name] != 0 && times[name] == 0 && static_cast<int>(name) != out) ++missing;
      }
      if (out >= 0 && step >= 30 && times[out] != 0) ++result.out_late;
      result.missing = std::max(result.missing, missing);
      result.today = std::max(result.today, static_cast<size_t>(std::ranges::count(met, uint8_t{1})) - drawn.size());
    }
    return result;
  };
  // Put out: a torch in the middle of the last view.
  int out = -1;
  for (const Torch& torch : window_frames.back().drawn) {
    if (std::ranges::all_of(window_frames, [&](const Frame& frame) { return Drawn(frame.camera, {torch.light[0], torch.light[1], torch.light[2], -20.f}); })) out = torch.name;
  }
  const Result own = play(0, out);
  Report(own.missing == 0 && own.twice == 0 && own.today >= 640 && out >= 0 && own.out_late == 0,
         std::format("the camera turns away and back, 120 readbacks: the most missing in one {} (the game's own list: {}), twice {}, a torch put out in view seen again in {} readbacks; "
                     "the slowest update {:.2f} ms",
                     own.missing, own.today, own.twice, own.out_late, own.most_ms));
  const Result todays = play(3, -1);
  Report(todays.missing > 0, std::format("control, today's camera in place of the readback's (3 frames newer): {} missing", todays.missing));
}

}  // namespace

int main(int argc, char** argv) {
  KnownAnswers();
  Town();
  Readbacks();
  SparseTown();
  if (argc > 2) Battle(argv[1], argv[2]);
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return (failures == 0) ? 0 : 1;
}
