/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Two questions more to NVIDIA's Ray Reconstruction library alone, beside tests.cpp's, whose arms and bars know nothing of them (cells.hlsl).
//
// asleep: does it fall asleep in a still picture, so that RTXPT's switch against that is of use? Hers turns the camera up and down by .05 k
// radians by turns (Sample.cpp:1089-1100 CameraAntiRRSleepJitter, 0 in her sample); matrices, depth and motion follow. The light on four
// squares steps at frame 16, 64 or 240, to twice or to half, with noise and without; k 0, .001 and .01. From the register's brief (Z408, NF-204):
// asleep = 1.5 times as many frames to 90 percent of the step at 240 as at 16, or two frames of a square bit for bit the same before it.
// [OURS] And two frames more at least: 2 frames after 1 are no sleep. 64 is told alone: an average that grows longer is no sleep either,
// and there k changes nothing.
// inputs: does it read what only Streamline's header explains (sl_core_types.h:142-198; the register's NF-206)? The reflected colour, the
// directions of the shiny and of the matte ray with and without their distances, the matte ray's distance, the picture before fog and before
// particles, each alone against nothing and each beside the shiny ray's distance, which the guide asks for. The camera slides by 4 pixels a frame.
// The same bits in every frame = not read. Controls: nothing twice gives the same bits; the shiny ray's distance changes them; the planes are full.
// NVIDIA room: none, for tests.cpp's reason.
#pragma once

#include "../tw_rr_library.hpp"
#include "cells.h"

namespace tw_rr_cells {

using tw_rr::Box;
using tw_rr::Extra;
using tw_rr::Unsaid;

struct Constants {
  std::array<uint32_t, 2> size;
  std::array<float, 2> jitter;
  uint32_t frame;
  uint32_t seed;
  uint32_t inputs_cell = 0;
  uint32_t step_at = 0;
  uint32_t step_frames = 1;
  float pitch = 0.f;
  float pitch_before = 0.f;
  float right = 0.f;
  float right_before = 0.f;
};

inline uint64_t Hash(std::span<const tw_rr::HalfTexel> texels) {
  uint64_t hash = 0x9E3779B97F4A7C15ull;
  for (const uint64_t word : std::span(reinterpret_cast<const uint64_t*>(texels.data()), texels.size())) hash = ((hash ^ word) * 0xD6E8FEB86659FD93ull) ^ (hash >> 29);
  return hash;
}
inline double Mean(std::span<const tw_rr::HalfTexel> texels) {
  const std::vector<float>& values = tw_rr::HalfValues();
  double sum = 0.;
  for (const tw_rr::HalfTexel& texel : texels) sum += double{values[texel[0]]} + values[texel[1]] + values[texel[2]];
  return sum / (3. * static_cast<double>(texels.size()));
}

inline constexpr uint32_t AFTER = 48;  // frames behind the step
inline constexpr std::array<uint32_t, 3> STEPS = {16, 64, 240};
inline constexpr std::array<const char*, 4> SQUARES = {"twice, noisy", "half, noisy", "twice, clean", "half, clean"};
struct Answer {
  std::array<double, 4> frames = {};  // to 90 percent, between the frames; AFTER: never
  uint32_t twins = 0;                 // frames before the step in which a square had the bits of the frame before
  bool operator==(const Answer&) const = default;
};

// `means`: a square's from 8 frames before the step on. The level it goes to is known: `ratio` times the one before.
inline double FramesTo90(std::span<const double> means, double ratio) {
  double before = 0.;
  for (const double mean : means.first(8)) before += mean / 8.;
  double last = 0.;
  for (size_t at = 8; at < means.size(); ++at) {
    const double share = (means[at] - before) / (before * (ratio - 1.));
    if (share >= 0.9) return static_cast<double>(at - 8) + ((0.9 - last) / (share - last));
    last = share;
  }
  return AFTER;
}

inline bool PlayStep(tw_rr::Library* library, const tw_rr::Feature& feature, float shift, uint32_t step_at, uint32_t step_frames, uint32_t seed, Answer* answer) {
  if (!library->Make(feature)) return false;
  // The squares' middle 320 pixels.
  constexpr std::array<Box, 4> BOXES = {{{.left = 320, .top = 380, .width = 320, .height = 320},
                                         {.left = 1280, .top = 380, .width = 320, .height = 320},
                                         {.left = 2240, .top = 380, .width = 320, .height = 320},
                                         {.left = 3200, .top = 380, .width = 320, .height = 320}}};
  std::array<std::vector<double>, 4> means;
  std::array<uint64_t, 4> hashes = {};
  const auto pitch = [&](uint32_t frame) { return 0.05f * ((frame % 2) != 0 ? -shift : shift); };
  for (uint32_t frame = 0; frame < step_at + AFTER; ++frame) {
    const Constants constants = {.size = {feature.width, feature.height}, .jitter = tw_rr::Jitter(frame), .frame = frame, .seed = seed, .step_at = step_at, .step_frames = step_frames, .pitch = pitch(frame), .pitch_before = pitch(frame + 1)};
    if (!library->Frame(constants, constants.jitter, Extra::NOT_TAKEN, false, BOXES, {.pitch = constants.pitch})) return false;
    const std::span<const tw_rr::HalfTexel> texels = library->Texels(BOXES);
    for (size_t square = 0; square < 4; ++square) {
      const auto part = texels.subspan(square * BOXES[0].Pixels(), BOXES[0].Pixels());
      const uint64_t hash = Hash(part);
      if (frame > 0 && frame < step_at && hash == hashes[square]) ++answer->twins;
      hashes[square] = hash;
      if (frame + 8 >= step_at) means[square].push_back(Mean(part));
    }
  }
  for (size_t square = 0; square < 4; ++square) answer->frames[square] = FramesTo90(means[square], (square % 2) == 0 ? 2. : 0.5);
  return true;
}

// By the step's frame. 0: awake, 1: asleep, 2: no answer.
inline int JudgeSleep(const std::string& title, const std::array<Answer, STEPS.size()>& answers) {
  bool answered = true;
  bool asleep = answers.back().twins != 0;
  for (size_t square = 0; square < 4; ++square) {
    const double early = answers.front().frames[square];
    const double late = answers.back().frames[square];
    const bool seen = early < AFTER;  // else nothing to hold the late one against
    const bool slow = late > 1.5 * early && late >= early + 2.;
    answered = answered && seen;
    asleep = asleep || (seen && slow);
    std::printf("     %s, %s: frames to 90 percent %.2f, %.2f, %.2f (step at 16, 64, 240)%s\n", title.c_str(), SQUARES[square], early, answers[1].frames[square], late, !seen ? " NO ANSWER" : slow ? " SLOW" : "");
  }
  std::printf("     %s: %u twins; %s\n", title.c_str(), answers.back().twins, !answered ? "NO ANSWER" : asleep ? "ASLEEP" : "awake");
  return !answered ? 2 : asleep ? 1 : 0;
}

inline int Asleep(const std::filesystem::path& folder, bool planted) {
  tw_rr::Library library;
  if (!library.Start(folder.wstring(), std::span(RR_CELLS), false)) return 2;
  const auto start = std::chrono::steady_clock::now();
  bool same = true;
  std::array<int, 3> asleep = {};  // by k: the runs that said so
  int unanswered = 0;
  constexpr std::array<float, 3> SHIFTS = {0.f, 0.001f, 0.01f};
  const auto play = [&](uint32_t preset, const char* name, uint32_t height, uint32_t seed) {
    const tw_rr::Feature feature = {.preset = preset, .width = height * 16 / 9, .height = height};
    for (size_t shift = 0; shift < SHIFTS.size(); ++shift) {
      std::array<Answer, STEPS.size()> answers;
      for (size_t step = 0; step < STEPS.size(); ++step) {
        if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > 240.) {
          std::puts("NO ANSWER: stopped after 240 s");
          return 3;
        }
        // [OURS] The planted fault: at 240 the light comes in over 24 frames.
        if (!PlayStep(&library, feature, SHIFTS[shift], STEPS[step], (planted && step == 2) ? 24 : 1, seed, &answers[step])) return 2;
      }
      if (shift == 0) {
        Answer again;
        if (!PlayStep(&library, feature, 0.f, STEPS[0], 1, seed, &again)) return 2;
        same = same && again == answers[0];
      }
      const int verdict = JudgeSleep(std::format("preset {}, {} rows, seed {}, k {}", name, height, seed, SHIFTS[shift]), answers);
      asleep[shift] += (verdict == 1) ? 1 : 0;
      unanswered += (verdict == 2) ? 1 : 0;
    }
    return 0;
  };
  constexpr uint32_t F = NVSDK_NGX_RayReconstruction_Hint_Render_Preset_F;
  if (const int stopped = play(F, "F", 2160, 11); stopped != 0) return stopped;
  if (!planted) {
    if (const int stopped = play(F, "F", 1080, 12); stopped != 0) return stopped;
    if (const int stopped = play(NVSDK_NGX_RayReconstruction_Hint_Render_Preset_Default, "Default", 1080, 12); stopped != 0) return stopped;
  }
  std::printf("the library: %ls\n%s control: the same arm twice gives the same numbers\n", tw_rr::Library::LoadedFile().c_str(), same ? "ok  " : "FAIL");
  std::printf("%.0f s; runs asleep: %d held, %d with k .001, %d with k .01; %d without an answer\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), asleep[0], asleep[1], asleep[2], unanswered);
  if (planted) return (same && asleep == std::array{1, 1, 1}) ? 1 : 0;
  std::puts(!same || unanswered != 0 ? "FAIL: no answer" : asleep[0] == 0 ? "PASS: it does not fall asleep, the shift has nothing to cure"
                                                       : asleep[1] < asleep[0] || asleep[2] < asleep[0] ? "PASS: it falls asleep and the shift helps"
                                                                                                       : "PASS: it is slower late, the shift does not help");
  return (same && unanswered == 0) ? 0 : 1;
}

inline constexpr std::array<std::pair<Unsaid, const char*>, 8> INPUTS = {{
    {Unsaid::REFLECTED_ALBEDO, "the reflected colour"},
    {Unsaid::SPECULAR_DIRECTION, "the shiny ray's direction"},
    {Unsaid::SPECULAR_DIRECTION_DISTANCE, "the shiny ray's direction and distance"},
    {Unsaid::DIFFUSE_DIRECTION, "the matte ray's direction"},
    {Unsaid::DIFFUSE_DIRECTION_DISTANCE, "the matte ray's direction and distance"},
    {Unsaid::DIFFUSE_DISTANCE, "the matte ray's distance"},
    {Unsaid::BEFORE_FOG, "the picture before fog"},
    {Unsaid::BEFORE_PARTICLES, "the picture before particles"},
}};

inline int Inputs(const std::filesystem::path& folder, bool planted) {
  tw_rr::Library library;
  if (!library.Start(folder.wstring(), std::span(RR_CELLS), false)) return 2;
  constexpr uint32_t FRAMES = 24;
  constexpr std::array<Box, 1> WHOLE = {Box{}};
  std::vector<tw_rr::HalfTexel> last;  // of the arm just played
  const auto play = [&](const tw_rr::Feature& feature, Extra extra, Unsaid unsaid, std::vector<uint64_t>* hashes) {
    if (!library.Make(feature)) return false;
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      constexpr float STEP = 4.f * 20.f * 0.57735027f / 1080.f;  // metres that move the wall by 4 output pixels
      const Constants constants = {.size = {feature.width, feature.height}, .jitter = tw_rr::Jitter(frame), .frame = frame, .seed = 11, .inputs_cell = 1, .right = STEP * static_cast<float>(frame), .right_before = STEP * (static_cast<float>(frame) - 1.f)};
      // [OURS] The planted fault: nothing reaches the library.
      const bool read = frame % 4 == 3;
      if (!library.Frame(constants, constants.jitter, planted ? Extra::NOT_TAKEN : extra, false, std::span<const Box>(WHOLE).first(read ? 1 : 0), {.right = constants.right, .unsaid = planted ? Unsaid::NONE : unsaid})) return false;
      if (!read) continue;
      const std::span<const tw_rr::HalfTexel> texels = library.Texels(WHOLE);
      hashes->push_back(Hash(texels));
      if (frame + 1 == FRAMES) last.assign(texels.begin(), texels.end());
    }
    return true;
  };
  const auto apart = [&](const std::vector<tw_rr::HalfTexel>& other) {
    const std::vector<float>& values = tw_rr::HalfValues();
    double sum = 0.;
    for (size_t at = 0; at < last.size(); ++at) {
      for (size_t part = 0; part < 3; ++part) sum += std::abs(double{values[last[at][part]]} - values[other[at][part]]);
    }
    return 100. * sum / (3. * static_cast<double>(last.size()) * Mean(other));
  };
  bool right = true;
  std::array<int, INPUTS.size()> read = {};
  int cells = 0;
  for (const auto& [preset, name] : {std::pair{NVSDK_NGX_RayReconstruction_Hint_Render_Preset_F, "F"}, std::pair{NVSDK_NGX_RayReconstruction_Hint_Render_Preset_Default, "Default"}}) {
    for (const uint32_t height : {2160u, 1080u}) {
      const tw_rr::Feature feature = {.preset = static_cast<uint32_t>(preset), .width = height * 16 / 9, .height = height, .unsaid = true};
      std::vector<uint64_t> nothing;
      for (const Extra base : {Extra::NOT_TAKEN, Extra::HIT_DISTANCE}) {
        const std::string title = std::format("preset {}, {} rows, {}", name, height, base == Extra::HIT_DISTANCE ? "with the shiny ray's distance" : "with nothing else");
        std::vector<uint64_t> alone;
        std::vector<uint64_t> again;
        if (!play(feature, base, Unsaid::NONE, &alone)) return 2;
        const std::vector<tw_rr::HalfTexel> without = last;
        if (!play(feature, base, Unsaid::NONE, &again)) return 2;
        const bool same = alone == again;
        const bool heard = base == Extra::NOT_TAKEN || alone != nothing;
        right = right && same && heard;
        std::printf("%s %s: twice gives the same bits%s\n", same && heard ? "ok  " : "FAIL", title.c_str(), base == Extra::NOT_TAKEN ? "" : heard ? ", others than without it" : "; it changes NOTHING");
        if (base == Extra::NOT_TAKEN) nothing = alone;
        ++cells;
        for (size_t input = 0; input < INPUTS.size(); ++input) {
          std::vector<uint64_t> with;
          if (!play(feature, base, INPUTS[input].first, &with)) return 2;
          const bool changed = with != alone;
          read[input] += changed ? 1 : 0;
          std::printf("     %s: %s: %s\n", title.c_str(), INPUTS[input].second, changed ? std::format("READ, the last frame {:.3f} percent apart", apart(without)).c_str() : "the same bits");
        }
      }
      // [OURS] The planes as the library got them: three texels in four at least hold something.
      if (height != 1080) continue;
      for (const tw_rr::Plane plane : {tw_rr::REFLECTED_ALBEDO, tw_rr::SHINY_RAY, tw_rr::MATTE_RAY, tw_rr::BEFORE_FOG, tw_rr::BEFORE_PARTICLES}) {
        std::vector<tw_rr::HalfTexel> texels;
        if (!library.ReadPlane(plane, {.width = feature.width, .height = feature.height}, &texels)) return 2;
        const auto full = std::ranges::count_if(texels, [](const tw_rr::HalfTexel& texel) { return texel[0] != 0 && texel[3] != 0; });
        if (full * 4 >= static_cast<ptrdiff_t>(texels.size() * 3)) continue;
        std::printf("FAIL the plane %d is empty: %td texels hold something\n", static_cast<int>(plane), full);
        right = false;
      }
    }
  }
  std::printf("the library: %ls\n", tw_rr::Library::LoadedFile().c_str());
  for (size_t input = 0; input < INPUTS.size(); ++input) std::printf("%s: read in %d of %d cells\n", INPUTS[input].second, read[input], cells);
  if (planted) return right ? 0 : 1;
  std::puts(right ? "PASS: the controls hold, the answers stand" : "FAIL: a control is red, no answer");
  return right ? 0 : 1;
}

// JudgeSleep and FramesTo90 without the card.
inline int JudgeCells() {
  const auto steps = [](double rate, double delay) {
    std::vector<double> means(8 + AFTER, 1.);
    for (size_t at = 8; at < means.size(); ++at) means[at] = 2. - std::pow(rate, std::max(0., static_cast<double>(at) - 7. - delay));
    return FramesTo90(means, 2.);
  };
  const auto four = [](double frames, uint32_t twins) { return Answer{.frames = {frames, frames, frames, frames}, .twins = twins}; };
  const std::array<std::pair<bool, const char*>, 7> cases = {{
      {JudgeSleep("a quick one", {four(steps(0.3, 0.), 0), four(steps(0.3, 0.), 0), four(steps(0.3, 0.), 0)}) == 0, "a quick library is awake"},
      {JudgeSleep("a late one", {four(steps(0.7, 0.), 0), four(steps(0.7, 0.), 0), four(steps(0.7, 6.), 0)}) == 1, "one that wakes 6 frames late is asleep"},
      {JudgeSleep("a frozen one", {four(steps(0.7, 0.), 0), four(steps(0.7, 0.), 0), four(steps(1., 0.), 0)}) == 1, "one that never wakes is asleep"},
      {JudgeSleep("twins", {four(3., 0), four(3., 0), four(3., 1)}) == 1, "two frames of the same bits are sleep"},
      {JudgeSleep("a hair", {four(0.5, 0), four(0.5, 0), four(1.5, 0)}) == 0, "one frame more is no sleep"},
      {JudgeSleep("blind", {four(steps(1., 0.), 0), four(3., 0), four(3., 0)}) == 2, "one that shows no early step gives no answer"},
      {std::abs(steps(0.5, 0.) - 3.4) < 0.01, "half of the rest a frame: 90 percent after 3.4 frames"},
  }};
  int wrong = 0;
  for (const auto& [right, what] : cases) {
    std::printf("%s the cells' judge: %s\n", right ? "ok  " : "FAIL", what);
    wrong += right ? 0 : 1;
  }
  return wrong == 0 ? 0 : 1;
}

}  // namespace tw_rr_cells
