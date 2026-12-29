/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Does Ray Reconstruction obey the Disocclusion Mask, the input that RTX Remix marks what changed in place with (dxvk-remix a437ee8
// rtx_ngx_wrapper.cpp:944; 10000 = forget: geometry_resolver.slangh:649-657) and no guide of NVIDIA's names? And is there a ghost to remove
// when a texture or a model changes in place? "None" there speaks of changes that the guides show; what stays where the light alone changes
// is told of 3, 9 and 10. The briefs, with their bars from before any data: the maintainer's X26, its controls Y170's.
//
// NVIDIA room: none. Looked at: RTXPT's Testing/RegressionTesting-* (SequenceDisocclusionLag: what comes into sight, by motion), RTXDI's and
// NRD-Sample's scenes, the vk_gltf_renderer's, Khronos' glTF-Sample-Assets, RTX Remix' tests. In none does a thing change where it stands
// at a known frame, and a room asks its whole renderer: the question here is one input of the library alone. The bar that is NVIDIA's own
// stands in for it: the reset flag (arm a6), what her glTF renderer does when a texture changes on a standing surface (vk_gltf_renderer
// ec55fd4 docs/denoising.md:258-267, src/renderer_pathtracer.cpp:302-308).
//
// The picture (pattern.hlsl): a flat wall 20 m away with ten squares of 384 x 384 output pixels, light of about one ray a pixel, the same
// numbers in every arm. At frame S = 64 of 96:
//   1 TEXTURE   its texture changes, in the light and in the guides       6 QUIET   nothing, never marked
//   2 MATERIAL  the texture, the normal by 40 degrees, roughness .9 to .3 7 ALWAYS  its texture slides, its motion says 0; marked from S on
//   3 UNSEEN    the light alone changes, the guides keep the old one      8 KNOWN   the same slide with its motion
//   4 MODEL     depth 20 to 14 m, normal and texture                      9 FAINT   faint waves in the light alone turn by 90 degrees
//   5 PRICE     nothing, but marked                                       10 SPARSE the same, strong waves, but 1 ray in 16 finds the lamp
// In 9 and 10 one frame alone can not show the change: what still shows the old waves behind it remembers.
// The arms, a new feature each: a0 no mask, a0b again, a1 a mask of 0, a2 10000 at the marks (RTX Remix), a3 1, a4 9.2103, a5 no mask but the
// Responsivity Mask +1 there (RR guide 3.4.14), a6 no mask, the reset flag at S, r1 the new state from frame 0, r2 the old one for ever, f1
// a2's marks 480 pixels to the right, m1 a0 with the motion's sign turned (both planted faults; the jitter's sign, the same host's, is
// tw_rr_shine_factor's to prove), p1 a0 whose squares 1, 2 and 4 truly keep a fifth of the old picture. Preset F at 3840 x 2160,
// 2560 x 1440 and 1920 x 1080, three seeds; Default at the first: is it F, bit by bit?
//
// tests.exe judge: the judge alone, no card: made-up libraries, each must turn exactly its own controls red.
// tests.exe layer <folder of nvngx_dlssd.dll>: four frames of a1 with D3D12's debug layer.
// tests.exe run <folder> <folder for the pictures> [shift | motion | planted | forgetful]: all arms and the verdict; with a word (run.ps1
// -Fault): one seed at 3840 x 2160, must be red. `shift`: a2 is f1. `motion`: the sign is turned in every arm, so that m1 is the one with the
// right motion. `planted`: p1 shows no old picture. `forgetful`: the reset flag at S + 1 in every arm but r1, r2 and a6.
// tests.exe asleep | inputs <folder> <folder> [slow | unwired]: two questions of their own (cells.hpp), each with its planted fault.
// Exit: 0 all controls hold (the answers are the text), 1 one does not (with a word: the one of that word alone), 2 setup, 3 out of time,
// 4 with a word: another control.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <map>
#include <numbers>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_rr_library.hpp"
#include "cells.hpp"
#include "pattern.h"

namespace {

using tw_rr::Box;
using tw_rr::Extra;

constexpr uint32_t FRAMES = 96;
constexpr uint32_t CHANGE = 64;  // S
constexpr uint32_t NEVER = 0xFFFFFFFFu;
constexpr float FORGET = 10000.f;
constexpr double MOST_SECONDS = 300.;
constexpr std::array<uint32_t, 3> SEEDS = {11, 12, 13};
// The frames whose pictures are kept, from CHANGE.
constexpr std::array<int, 8> SHOTS = {-1, 0, 1, 2, 4, 8, 16, 31};
constexpr size_t AT_CHANGE = 1;
constexpr size_t AFTER_1 = 2;
constexpr size_t AFTER_2 = 3;
// The parts kept of each: the squares 1 to 10 with 64 pixels round them, a piece of wall 92 pixels from the nearest mark, and the place
// that square 5's mark falls on when it stands 480 pixels too far to the right: the same bare wall as square 5.
constexpr uint32_t SIDE = 512;
constexpr uint32_t SQUARE = 384;
constexpr uint32_t INNER = 288;  // what is judged of a square: the middle three quarters, whole waves
constexpr size_t FAINT = 8;
constexpr size_t SPARSE = 9;
constexpr size_t WALL = 10;
constexpr size_t BESIDE = 11;
constexpr size_t PARTS = 12;
constexpr float SHIFT = 480.f;
constexpr float PLANTED = 0.2f;  // of the old picture, in p1
constexpr std::array<const char*, 10> SQUARES = {"1 TEXTURE", "2 MATERIAL", "3 UNSEEN", "4 MODEL", "5 PRICE", "6 QUIET", "7 ALWAYS", "8 KNOWN", "9 FAINT", "10 SPARSE"};

using Half3 = std::array<uint16_t, 3>;
using Part = std::vector<Half3>;  // SIDE x SIDE

constexpr Box PartBox(size_t part) {
  uint32_t x = 480 + (960 * static_cast<uint32_t>(part % 4));
  uint32_t y = 540 + (1080 * static_cast<uint32_t>(part / 4));
  if (part == FAINT || part == SPARSE || part == WALL) {
    x = (part == FAINT) ? 480 : (part == SPARSE) ? 3360
                                                 : 1920;
    y = 1080;
  } else if (part == BESIDE) {
    x = 960;
    y = 1620;
  }
  return {.left = x - (SIDE / 2), .top = y - (SIDE / 2), .width = SIDE, .height = SIDE};
}

struct Arm {
  std::string name;
  Extra extra = Extra::NOT_TAKEN;
  float mark = 0.f;
  float shift = 0.f;
  uint32_t changed_from = CHANGE;
  uint32_t reset_at = NEVER;
  float motion_sign = 1.f;
  float old_left = 0.f;
};
// r2 first: its last frames are the measure of the noise.
std::vector<Arm> Arms(std::wstring_view fault) {
  const bool shift = fault == L"shift";
  std::vector<Arm> arms = {
      {.name = "r2", .changed_from = NEVER},
      {.name = "r1", .changed_from = 0},
      {.name = "a0"},
      {.name = "a0b"},
      {.name = "a1", .extra = Extra::DISOCCLUSION_MASK},
      {.name = "a2", .extra = Extra::DISOCCLUSION_MASK, .mark = FORGET, .shift = shift ? SHIFT : 0.f},
      {.name = "a3", .extra = Extra::DISOCCLUSION_MASK, .mark = 1.f},
      {.name = "a4", .extra = Extra::DISOCCLUSION_MASK, .mark = 9.2103f},
      {.name = "a5", .extra = Extra::RESPONSIVITY_MASK, .mark = 1.f},
      {.name = "a6", .reset_at = CHANGE},
      {.name = "f1", .extra = Extra::DISOCCLUSION_MASK, .mark = FORGET, .shift = SHIFT},
      {.name = "m1", .motion_sign = -1.f},
      {.name = "p1", .old_left = (fault == L"planted") ? 0.f : PLANTED},
  };
  for (Arm& arm : arms) {
    if (fault == L"motion") arm.motion_sign = -arm.motion_sign;
    if (fault == L"forgetful" && !arm.name.starts_with('r') && arm.name != "a6") arm.reset_at = CHANGE + 1;
  }
  return arms;
}

constexpr size_t NOT_READ = SIZE_MAX;
struct Pictures {
  std::array<uint64_t, SHOTS.size()> hashes = {};  // of the whole output, every bit
  std::array<std::array<Part, PARTS>, SHOTS.size()> parts;
  std::vector<double> noise;    // of square 5, from the frame before CHANGE on (none: r2's)
  size_t misplaced = NOT_READ;  // texels of the mask at CHANGE that are not the marked squares' (a2 alone)
};
using Run = std::map<std::string, Pictures>;

uint64_t Hash(std::span<const uint64_t> words) {
  uint64_t hash = 0x9E3779B97F4A7C15ull;
  for (const uint64_t word : words) hash = ((hash ^ word) * 0xD6E8FEB86659FD93ull) ^ (hash >> 29);
  return hash;
}

// The sum of `each(a, b, ...)` over the colours of the middle `side` pixels of equal parts.
template <typename Each, typename... More>
double Sum(uint32_t side, const Each& each, const Part& first, const More&... more) {
  const std::vector<float>& values = tw_rr::HalfValues();
  const uint32_t edge = (SIDE - side) / 2;
  double sum = 0.;
  for (uint32_t y = edge; y < SIDE - edge; ++y) {
    for (uint32_t x = edge; x < SIDE - edge; ++x) {
      const size_t pixel = (size_t{y} * SIDE) + x;
      for (size_t part = 0; part < 3; ++part) sum += each(double{values[first[pixel][part]]}, double{values[more[pixel][part]]}...);
    }
  }
  return sum;
}
// The mean difference, as a share of `right`'s mean.
double Apart(uint32_t side, const Part& a, const Part& right) {
  return Sum(side, [](double x, double y) { return std::abs(x - y); }, a, right) / Sum(side, [](double x) { return x; }, right);
}
size_t OtherPixels(const Part& a, const Part& b) {
  size_t count = 0;
  constexpr uint32_t EDGE = (SIDE - SQUARE) / 2;
  for (uint32_t y = EDGE; y < SIDE - EDGE; ++y) {
    for (uint32_t x = EDGE; x < SIDE - EDGE; ++x) count += (a[(size_t{y} * SIDE) + x] != b[(size_t{y} * SIDE) + x]) ? 1 : 0;
  }
  return count;
}

// The waves of a square's old state (to the right) or of its new one (down), of height 1, at a part's columns or rows from `first` on.
std::array<double, SIDE> Wave(size_t part, uint32_t first) {
  std::array<double, SIDE> wave = {};
  for (uint32_t at = 0; at < SIDE; ++at) wave[at] = std::sin((first + at + 0.5) * 2. * std::numbers::pi / ((part == FAINT || part == SPARSE) ? 24. : 12.));
  return wave;
}
// Half of their height in each colour (pattern.hlsl; TextureA's bright waves lie where TextureB's are dark).
std::array<double, 3> HalfWave(size_t part, bool old, uint32_t width) {
  if (part == FAINT || part == SPARSE) {
    const double half = 0.3 * (part == SPARSE ? 0.55 : 0.075 * tw_rr::OUTPUT_WIDTH / width);
    return {half, half, half};
  }
  return old ? std::array{0.125, 0.125, 0.085} : std::array{-0.15, -0.06, -0.05};
}
// How much of those waves a square shows: 1 as in the truth, 0 none. Lost detail, a wrong brightness and the other state's waves count nothing.
double Waves(const Part& picture, size_t part, bool old, uint32_t width) {
  const std::vector<float>& values = tw_rr::HalfValues();
  constexpr uint32_t EDGE = (SIDE - INNER) / 2;
  const std::array<double, 3> half = HalfWave(part, old, width);
  const std::array<double, SIDE> wave = Wave(part, old ? PartBox(part).left : PartBox(part).top);
  double shown = 0.;
  for (uint32_t y = EDGE; y < SIDE - EDGE; ++y) {
    for (uint32_t x = EDGE; x < SIDE - EDGE; ++x) {
      const Half3& texel = picture[(size_t{y} * SIDE) + x];
      for (size_t colour = 0; colour < 3; ++colour) shown += double{values[texel[colour]]} * half[colour] * wave[old ? x : y];
    }
  }
  return shown / (((half[0] * half[0]) + (half[1] * half[1]) + (half[2] * half[2])) * INNER * INNER / 2.);
}
// The mean colours of the squares 1 to 4, and how much of the old one a picture of them shows: 0 the new colour, 1 the old one.
constexpr std::array<double, 3> MEAN_OLD = {0.225, 0.325, 0.165};
constexpr std::array<double, 3> MEAN_NEW = {0.30, 0.14, 0.10};
double OldColour(const Part& picture) {
  const std::vector<float>& values = tw_rr::HalfValues();
  constexpr uint32_t EDGE = (SIDE - INNER) / 2;
  std::array<double, 3> mean = {};
  for (uint32_t y = EDGE; y < SIDE - EDGE; ++y) {
    for (uint32_t x = EDGE; x < SIDE - EDGE; ++x) {
      for (size_t colour = 0; colour < 3; ++colour) mean[colour] += double{values[picture[(size_t{y} * SIDE) + x][colour]]} / (double{INNER} * INNER);
    }
  }
  double shown = 0.;
  double whole = 0.;
  for (size_t colour = 0; colour < 3; ++colour) {
    const double apart = MEAN_OLD[colour] - MEAN_NEW[colour];
    shown += (mean[colour] - MEAN_NEW[colour]) * apart;
    whole += apart * apart;
  }
  return shown / whole;
}

// The mean error of a part that slides against it, over the frames behind CHANGE.
double SlideError(const Pictures& pictures, size_t square) {
  const std::vector<float>& values = tw_rr::HalfValues();
  constexpr uint32_t EDGE = (SIDE - INNER) / 2;
  double error = 0.;
  double light = 0.;
  for (size_t shot = AFTER_1; shot < SHOTS.size(); ++shot) {
    for (uint32_t x = EDGE; x < SIDE - EDGE; ++x) {
      for (size_t part = 0; part < 3; ++part) {
        const double right = tw_rr::CleanSlide(PartBox(square).left + x, static_cast<uint32_t>(static_cast<int>(CHANGE) + SHOTS[shot]), part);
        for (uint32_t y = EDGE; y < SIDE - EDGE; ++y) {
          error += std::abs(double{values[pictures.parts[shot][square][(size_t{y} * SIDE) + x][part]]} - right);
          light += right;
        }
      }
    }
  }
  return error / light;
}

// One frame behind the change, in FAINT or SPARSE: the old waves of three arms and r1's new ones.
struct Memory {
  double r2 = 0.;
  double a0 = 0.;
  double a6 = 0.;
  double r1 = 0.;
};
struct Verdict {
  std::set<int> red;  // the controls' numbers
  std::map<std::string, std::string> answers;
  std::array<Memory, 2> memory = {};
};

std::string Named(const std::set<int>& red) {
  std::string text;
  for (const int number : red) text += std::format(" {}", number);
  return text.empty() ? " none" : text;
}

// Controls 0 to 3 and 5 and the answers, on one preset, size and seed.
Verdict Judge(const std::string& title, const Run& run, uint32_t width) {
  Verdict verdict;
  const auto control = [&](int number, bool right, const std::string& text) {
    std::printf("%s %s, control %d: %s\n", right ? "ok  " : "FAIL", title.c_str(), number, text.c_str());
    if (!right) verdict.red.insert(number);
  };
  const auto say = [&](const std::string& question, const std::string& answer, const std::string& numbers) {
    std::printf("     %s, %s: %s (%s)\n", title.c_str(), question.c_str(), answer.c_str(), numbers.c_str());
    verdict.answers[question] = answer;
  };
  const Pictures& a0 = run.at("a0");
  const Pictures& a1 = run.at("a1");
  const Pictures& a2 = run.at("a2");
  const Pictures& a6 = run.at("a6");
  const auto waves = [&](const Pictures& arm, size_t part, size_t shot, bool old) { return Waves(arm.parts[shot][part], part, old, width); };

  control(0, a0.hashes == run.at("a0b").hashes, "the same arm twice gives the same bits");
  // [OURS] A tenth, as tw_rr_shine_factor asks of its signs.
  const std::array<double, 2> signs = {SlideError(a0, 7), SlideError(run.at("m1"), 7)};
  control(1, signs[1] >= 1.10 * signs[0], std::format("the motion's sign turned makes {} worse: error {:.4f}, as it is {:.4f} (at least a tenth worse)", SQUARES[7], signs[1], signs[0]));
  // [OURS] A ghost g of a0's makes p1 read a fifth + 4 / 5 g; .05: half of the .10 from which on answer 5 calls a ghost there.
  bool measured = true;
  std::string planted;
  for (const size_t square : {0u, 1u, 3u}) {
    const Pictures& p1 = run.at("p1");
    const std::array<double, 2> read = {waves(p1, square, AFTER_2, true) - ((1. - PLANTED) * waves(a0, square, AFTER_2, true)),
                                        OldColour(p1.parts[AFTER_2][square]) - ((1. - PLANTED) * OldColour(a0.parts[AFTER_2][square]))};
    for (const double share : read) measured = measured && share >= 0.15 && share <= 0.25;
    planted += std::format("{}{:.3f} of the waves and {:.3f} of the colour in {}", planted.empty() ? "" : ", ", read[0], read[1], SQUARES[square]);
  }
  control(2, measured, "a fifth of the old picture, planted, is read as .15 to .25: " + planted);
  control(3, OtherPixels(a6.parts[AT_CHANGE][4], a0.parts[AT_CHANGE][4]) != 0, std::format("the reset flag changes {}", SQUARES[4]));
  for (const size_t part : {FAINT, SPARSE}) {
    verdict.memory[part - FAINT] = {.r2 = waves(run.at("r2"), part, AFTER_1, true), .a0 = waves(a0, part, AFTER_1, true), .a6 = waves(a6, part, AFTER_1, true), .r1 = waves(run.at("r1"), part, AFTER_1, false)};
  }

  control(5, a2.misplaced == 0, a2.misplaced == NOT_READ ? "the mask was not read back" : std::format("the mask as the library got it: {} texels are not the marked squares'", a2.misplaced));
  const bool same_everywhere = a2.hashes == a1.hashes;
  size_t inside = 0;
  for (size_t square = 0; square < 5; ++square) inside += OtherPixels(a2.parts[AT_CHANGE][square], a1.parts[AT_CHANGE][square]);
  say("3 reads the mask", same_everywhere ? "no" : (inside != 0) ? "yes"
                                                                 : "only beside the marks or later",
      std::format("{} pixels of the marked squares with other bits at the change", inside));
  if (same_everywhere) {
    std::printf("     %s: a mask that is not read acts nowhere: the other half of control 5 can not be asked\n", title.c_str());
  } else {
    // [OURS] 3: the two pieces of bare wall differ by the mark alone, so without an effect of the place each quotient is 1.
    const auto moved = [&](const char* arm, size_t part) { return Apart(SQUARE, run.at(arm).parts[AT_CHANGE][part], a1.parts[AT_CHANGE][part]); };
    const std::array<double, 2> in_place = {moved("a2", 4), moved("a2", BESIDE)};
    const std::array<double, 2> shifted = {moved("f1", BESIDE), moved("f1", 4)};
    control(5, in_place[0] > 0. && in_place[0] >= 3. * in_place[1] && shifted[0] > 0. && shifted[0] >= 3. * shifted[1],
            std::format("the marks act where they stand: a2 moves {:.5f} of the light in {}, {:.5f} on the same wall beside it; 480 pixels to the right {:.5f} and {:.5f} (at least 3 times as much under the mark)", in_place[0],
                        SQUARES[4], in_place[1], shifted[1], shifted[0]));
  }
  say("3 reads the Responsivity Mask", run.at("a5").hashes == a0.hashes ? "no" : "yes", "the guide's own input in the same plane; no here and no above: the plane is what is wrong");
  double zeros = 0.;
  for (const auto& shot : {AT_CHANGE, SHOTS.size() - 1}) {
    for (size_t part = 0; part < PARTS; ++part) zeros = std::max(zeros, Apart(SIDE, a1.parts[shot][part], a0.parts[shot][part]));
  }
  say("3 a mask of zeros is as none", a1.hashes == a0.hashes ? "yes, every bit" : (zeros <= 0.001) ? "yes, within 0.1 %"
                                                                                                   : "no",
      std::format("the farthest part {:.4f} % off", 100. * zeros));

  // At the change, in FAINT and SPARSE, 1: as behind a reset, 0: as without a mask. Only where the waves show and are remembered.
  const auto forgets = [&](const Pictures& arm) {
    std::vector<double> shares;
    for (const size_t part : {FAINT, SPARSE}) {
      const double reset = waves(a6, part, AT_CHANGE, true);
      const double kept = waves(a0, part, AT_CHANGE, true) - reset;
      if (waves(run.at("r2"), part, AT_CHANGE, true) >= 0.50 && waves(run.at("r1"), part, AT_CHANGE, false) >= 0.50 && kept >= 0.20) shares.push_back(1. - ((waves(arm, part, AT_CHANGE, true) - reset) / kept));
    }
    return shares;
  };
  const auto texts = [](std::span<const double> numbers) {
    std::string text;
    for (const double number : numbers) text += std::format("{}{:.3f}", text.empty() ? "" : " ", number);
    return text;
  };
  const auto left = [&](const Pictures& arm, size_t square, size_t shot) { return std::max(waves(arm, square, shot, true), OldColour(arm.parts[shot][square])); };
  for (const auto& [name, words] : {std::pair{"a2", "10000"}, std::pair{"a5", "the Responsivity Mask"}}) {
    const Pictures& arm = run.at(name);
    const std::string by = std::format(" [{}]", words);
    const std::vector<double> forgotten = forgets(arm);
    say("4 forgets" + by, forgotten.empty() ? "no answer, nothing is remembered there" : (std::ranges::min(forgotten) >= 0.9) ? "yes"
                                                                                     : (std::ranges::max(forgotten) <= 0.1)   ? "no"
                                                                                                                              : "partly",
        std::format("{} in those of {} and {} that remember", texts(forgotten), SQUARES[FAINT], SQUARES[SPARSE]));
    for (const size_t square : {size_t{0}, size_t{1}, size_t{3}, size_t{2}, FAINT, SPARSE}) {
      std::string numbers;
      for (const auto& [which, pictures] : {std::pair{"without a mask", &a0}, std::pair{"; with it", &arm}, std::pair{"; behind a reset", &a6}}) {
        std::array<std::vector<double>, 3> shown;
        for (size_t shot = AT_CHANGE; shot < SHOTS.size(); ++shot) {
          shown[0].push_back(waves(*pictures, square, shot, true));
          if (square < FAINT) {  // the other two keep their colour
            shown[1].push_back(OldColour(pictures->parts[shot][square]));
          }
          shown[2].push_back(waves(*pictures, square, shot, false));
        }
        numbers += std::format("{}: old waves {}, old colour {}, new waves {}", which, texts(shown[0]), shown[1].empty() ? "the same" : texts(shown[1]), texts(shown[2]));
      }
      if (square == 2 || square >= FAINT) {
        std::printf("     %s, told of %s%s: %s\n", title.c_str(), SQUARES[square], by.c_str(), numbers.c_str());
        continue;
      }
      bool gone = true;
      for (size_t shot = AFTER_1; shot < SHOTS.size(); ++shot) {
        const double still = left(arm, square, shot);
        gone = gone && (still <= 0.02 || still <= left(a6, square, shot) + 0.01);
      }
      say(std::format("5 ghost in {}{}", SQUARES[square], by), !(left(a0, square, AFTER_2) > 0.10) ? "none" : gone ? "there, gone"
                                                                                                                   : "there, not gone",
          numbers);
    }
    size_t dear = 1;
    while (dear < arm.noise.size() && arm.noise[dear] > 1.1 * a0.noise[dear]) ++dear;
    std::string price;
    for (const int shot : SHOTS) price += std::format(" {:.2f}", arm.noise[static_cast<size_t>(shot + 1)] / a0.noise[static_cast<size_t>(shot + 1)]);
    std::printf("     %s, 6 price%s: noise x%s; back within 1.1 %s\n", title.c_str(), by.c_str(), price.c_str(),
                dear < arm.noise.size() ? std::format("{} frames behind the change", dear - 1).c_str() : "never in this run");
    double reach = 0.;
    double rim = 0.;
    for (size_t shot = AT_CHANGE; shot < SHOTS.size(); ++shot) {
      const Pictures& without = (name == std::string_view("a2") ? a1 : a0);
      for (const size_t part : {size_t{5}, WALL}) reach = std::max(reach, Apart(part == WALL ? SIDE : INNER, arm.parts[shot][part], without.parts[shot][part]));
      const Part& whole = arm.parts[shot][4];
      const Part& other = without.parts[shot][4];
      const auto off = [](double x, double y) { return std::abs(x - y); };
      const auto light = [](double x) { return x; };
      rim = std::max(rim, (Sum(SIDE, off, whole, other) - Sum(SQUARE, off, whole, other)) / (Sum(SIDE, light, other) - Sum(SQUARE, light, other)));
    }
    say("7 leaves the rest alone" + by, reach <= 0.005 ? "yes" : "no", std::format("{:.3f} % at most far from the marks, {:.3f} % in the 64 pixels round {}", 100. * reach, 100. * rim, SQUARES[4]));
    const std::array<double, 3> slides = {SlideError(arm, 6), SlideError(a0, 6), SlideError(a0, 7)};
    // [OURS] "Clearly the better" (the brief has no number for it): under nine tenths of the error.
    say("8 marking in every frame" + by, slides[0] < 0.9 * slides[1] ? "better" : "no better", std::format("mean error {:.3f} marked, {:.3f} not, {:.3f} with its motion", slides[0], slides[1], slides[2]));
  }
  for (const auto& [name, words] : {std::pair{"a3", "1"}, std::pair{"a4", "9.2103"}}) {
    std::printf("     %s, 9 a mark of %s forgets %s\n", title.c_str(), words, texts(forgets(run.at(name))).c_str());
  }
  return verdict;
}

// Control 4 on one preset and size, the mean of its seeds: the library remembers. A library that gives a new frame at most half of the weight
// still shows (1 - .5)^2 = .25 of the old waves one frame behind the change, one that was reset none.
void Remembers(const std::string& title, std::span<Verdict> verdicts) {
  bool remembers = false;
  std::string text;
  for (const size_t part : {FAINT, SPARSE}) {
    Memory mean;
    for (const Verdict& verdict : verdicts) {
      const Memory& one = verdict.memory[part - FAINT];
      const auto share = 1. / static_cast<double>(verdicts.size());
      mean = {.r2 = mean.r2 + (one.r2 * share), .a0 = mean.a0 + (one.a0 * share), .a6 = mean.a6 + (one.a6 * share), .r1 = mean.r1 + (one.r1 * share)};
    }
    const bool shown = mean.r2 >= 0.50 && mean.r1 >= 0.50;
    remembers = remembers || (shown && mean.a0 / mean.r2 > (mean.a6 / mean.r2) + 0.20);
    text += std::format("{}{}{}: {:.3f} of the old waves, behind a reset {:.3f} (the steady arms show {:.3f} and {:.3f} of theirs)", text.empty() ? "" : "; ", SQUARES[part], shown ? "" : " not shown", mean.a0 / mean.r2,
                        mean.a6 / mean.r2, mean.r2, mean.r1);
  }
  std::printf("%s %s, control 4: the library remembers, .20 more than behind a reset in one of the two: %s\n", remembers ? "ok  " : "FAIL", title.c_str(), text.c_str());
  if (remembers) return;
  for (Verdict& verdict : verdicts) verdict.red.insert(4);
}

// A made-up library's pictures.
struct StandIn {
  std::string name;
  bool obeys = false;                               // the marks
  double ghost = 0.5;                               // of the old picture in the squares 1 to 4, in the frame of the change; a fifth of it goes in each later one
  double memory = 0.5;                              // the same in FAINT and SPARSE
  double detail = 1.;                               // of all waves of those squares, in every arm
  bool shows_memory = true;                         // FAINT's and SPARSE's waves
  bool drifts = false;                              // the same arm twice is not the same
  bool deaf_reset = false;                          // the reset flag does nothing
  float acts_beside = 0.f;                          // the marks act this far to the right of where they stand
  std::wstring fault;                               // the run's word
  std::set<int> red = {};                           // expected, the whole set
  std::map<std::string, std::string> answers = {};  // expected
};
Run Make(const StandIn& library) {
  Run run;
  for (const Arm& arm : Arms(library.fault)) {
    Pictures& pictures = run[arm.name];
    const bool obeyed = library.obeys && arm.mark >= 1.f;
    const float acts_at = arm.shift + library.acts_beside;
    for (size_t shot = 0; shot < SHOTS.size(); ++shot) {
      const int age = SHOTS[shot];
      const int reset_age = age + static_cast<int>(CHANGE) - static_cast<int>(arm.reset_at);
      const bool was_reset = arm.reset_at != NEVER && !library.deaf_reset && reset_age >= 0;
      for (size_t part = 0; part < PARTS; ++part) {
        const bool marked = obeyed && age >= 0 && ((acts_at == 0.f && (part < 5 || part == 6 || part == FAINT || part == SPARSE)) || (acts_at == SHIFT && part == BESIDE));
        const bool in_every_frame = part == 6 && marked;
        double fresh = 0.;
        if (marked || was_reset) fresh = std::pow(0.8, in_every_frame ? 0 : marked ? age
                                                                                   : reset_age);
        const bool light_alone = part == FAINT || part == SPARSE;
        double old_share = (light_alone ? library.memory : library.ghost) * std::pow(0.8, age);
        if (arm.changed_from == NEVER || (age < 0 && arm.changed_from != 0)) {
          old_share = 1.;
        } else if (arm.changed_from == 0 || marked || was_reset) {
          old_share = 0.;
        }
        if (age >= 0 && (part < 2 || part == 3)) old_share = arm.old_left + ((1. - arm.old_left) * old_share);
        const double spread = 0.02 + (0.3 * fresh) + ((library.drifts && arm.name == "a0b") ? 0.001 : 0.);
        const double detail = (light_alone && !library.shows_memory) ? 0. : library.detail;
        const Box box = PartBox(part);
        const std::array<double, SIDE> across = Wave(part, box.left);
        const std::array<double, SIDE> down = Wave(part, box.top);
        const std::array<double, 3> half_old = HalfWave(part, true, tw_rr::OUTPUT_WIDTH);
        const std::array<double, 3> half_new = HalfWave(part, false, tw_rr::OUTPUT_WIDTH);
        Part& texels = pictures.parts[shot][part];
        texels.resize(size_t{SIDE} * SIDE);
        for (uint32_t pixel = 0; pixel < texels.size(); ++pixel) {
          const uint32_t x = pixel % SIDE;
          const double random = (static_cast<double>(((pixel * 2654435761u) + (static_cast<uint32_t>(shot) * 40503u)) >> 16) / 32768.) - 1.;
          for (size_t colour = 0; colour < 3; ++colour) {
            double value = 0.3 + (0.02 * static_cast<double>(colour));
            if (part < 4 || light_alone) {
              value = light_alone ? 0.3 : (old_share * MEAN_OLD[colour]) + ((1. - old_share) * MEAN_NEW[colour]);
              value += detail * ((old_share * half_old[colour] * across[x]) + ((1. - old_share) * half_new[colour] * down[pixel / SIDE]));
            } else if (part == 6 || part == 7) {
              value = tw_rr::CleanSlide(box.left + x, static_cast<uint32_t>(static_cast<int>(CHANGE) + age), colour);
              if (part == 7 && arm.motion_sign < 0.f) value *= 1.2;
              if (part == 6 && !marked) value *= 1.1;
            }
            texels[pixel][colour] = renodx::utils::float16::Encode(static_cast<float>(value * (1. + (spread * random))));
          }
        }
        pictures.hashes[shot] = pictures.hashes[shot] * 31 + Hash({reinterpret_cast<const uint64_t*>(texels.data()), texels.size() * sizeof(Half3) / 8});
      }
    }
    for (int frame = -1; frame + CHANGE < FRAMES; ++frame) {
      const bool forgets = frame >= 0 && (arm.reset_at != NEVER || (obeyed && acts_at == 0.f));
      pictures.noise.push_back(0.02 + (forgets ? 0.3 * std::pow(0.8, frame) : 0.));
    }
    if (arm.name == "a2") pictures.misplaced = (arm.shift != 0.f) ? 1 : 0;
  }
  return run;
}
int JudgeTheJudge() {
  const std::string by = " [10000]";
  const std::string forgets = "4 forgets" + by;
  const std::string ghost = "5 ghost in 1 TEXTURE" + by;
  const std::vector<StandIn> libraries = {
      {.name = "a library that obeys", .obeys = true, .answers = {{"3 reads the mask", "yes"}, {forgets, "yes"}, {ghost, "there, gone"}, {"7 leaves the rest alone" + by, "yes"}, {"8 marking in every frame" + by, "no better"}}},
      {.name = "one deaf to the mask", .answers = {{"3 reads the mask", "no"}, {forgets, "no"}, {ghost, "there, not gone"}, {"8 marking in every frame" + by, "no better"}}},
      {.name = "one without a ghost that remembers", .obeys = true, .ghost = 0., .answers = {{forgets, "yes"}, {ghost, "none"}}},
      {.name = "one without a ghost or a memory", .obeys = true, .ghost = 0., .memory = 0., .red = {4}, .answers = {{forgets, "no answer, nothing is remembered there"}, {ghost, "none"}}},
      {.name = "one that keeps .15 of all detail", .obeys = true, .ghost = 0., .detail = 0.15, .red = {2, 4}, .answers = {{ghost, "none"}, {"5 ghost in 2 MATERIAL" + by, "none"}, {"5 ghost in 4 MODEL" + by, "none"}}},
      {.name = "one that shows nothing in FAINT and SPARSE", .obeys = true, .shows_memory = false, .red = {4}, .answers = {{forgets, "no answer, nothing is remembered there"}}},
      {.name = "one that is never the same twice", .obeys = true, .drifts = true, .red = {0}},
      {.name = "one that is deaf to the reset flag", .obeys = true, .deaf_reset = true, .red = {3, 4}},
      {.name = "one that acts 480 pixels beside right marks", .obeys = true, .acts_beside = SHIFT, .red = {5}},
      {.name = "one that obeys, the motion's sign turned", .obeys = true, .fault = L"motion", .red = {1}},
      {.name = "one that obeys, the marks 480 pixels beside", .obeys = true, .fault = L"shift", .red = {5}},
      {.name = "one deaf to the mask, the marks 480 pixels beside", .fault = L"shift", .red = {5}},
      {.name = "one that obeys, no old picture planted", .obeys = true, .fault = L"planted", .red = {2}},
      {.name = "one that obeys, made forgetful", .obeys = true, .fault = L"forgetful", .red = {4}},
  };
  int wrong = 0;
  for (const StandIn& library : libraries) {
    std::array<Verdict, 1> verdicts = {Judge(library.name, Make(library), tw_rr::OUTPUT_WIDTH)};
    Remembers(library.name, verdicts);
    bool right = verdicts[0].red == library.red;
    for (const auto& [question, answer] : library.answers) {
      if (verdicts[0].answers.at(question) != answer) {
        std::printf("  %s: \"%s\" for \"%s\"\n", question.c_str(), verdicts[0].answers.at(question).c_str(), answer.c_str());
        right = false;
      }
    }
    std::printf("%s the judge on %s: red controls:%s\n", right ? "ok  " : "FAIL", library.name.c_str(), Named(verdicts[0].red).c_str());
    wrong += right ? 0 : 1;
  }
  std::printf(wrong == 0 ? "PASS: the judge, no card\n" : "FAIL: the judge, %d of its cases\n", wrong);
  return wrong == 0 ? 0 : 1;
}

struct Constants {
  std::array<uint32_t, 2> size;
  std::array<float, 2> jitter;
  uint32_t frame;
  uint32_t seed;
  uint32_t changed_from;
  uint32_t marked_at;
  float mark;
  float mark_shift;
  float motion_sign;
  float old_left;
};
Constants At(const tw_rr::Feature& feature, const Arm& arm, uint32_t seed, uint32_t frame) {
  return {.size = {feature.width, feature.height}, .jitter = tw_rr::Jitter(frame), .frame = frame, .seed = seed, .changed_from = arm.changed_from, .marked_at = CHANGE, .mark = arm.mark, .mark_shift = arm.shift, .motion_sign = arm.motion_sign, .old_left = arm.old_left};
}

// The mask of the last Frame, `frame`, against a2's marks as they should stand there, worked out without the shader. Texels within one render
// pixel of an edge are not counted. Overwrites Texels.
bool Misplaced(tw_rr::Library* library, const tw_rr::Feature& feature, uint32_t frame, size_t* wrong) {
  std::vector<uint16_t> mask;
  if (!library->ReadPlane(tw_rr::EXTRA, {.width = feature.width, .height = feature.height}, &mask)) return false;
  const double scale = double{tw_rr::OUTPUT_WIDTH} / feature.width;
  const std::array<float, 2> jitter = tw_rr::Jitter(frame);
  const uint16_t forget = renodx::utils::float16::Encode(FORGET);
  *wrong = 0;
  for (size_t at = 0; at < mask.size(); ++at) {
    const double x = (static_cast<double>(at % feature.width) + 0.5 - jitter[0]) * scale;
    const double y = (static_cast<double>(at / feature.width) + 0.5 - jitter[1]) * scale;
    double inside = -double{tw_rr::OUTPUT_WIDTH};
    for (const size_t square : {size_t{0}, size_t{1}, size_t{2}, size_t{3}, size_t{4}, size_t{6}, FAINT, SPARSE}) {
      const Box box = PartBox(square);
      inside = std::max(inside, (SQUARE / 2.) - std::max(std::abs(x - box.left - (SIDE / 2.)), std::abs(y - box.top - (SIDE / 2.))));
    }
    if (std::abs(inside) > scale && mask[at] != (inside > 0. ? forget : 0)) ++*wrong;
  }
  return true;
}

// One arm on a new feature. `still`: what square 5 shows without noise, a mean of r2's last 16 frames (r2 fills it).
bool Play(tw_rr::Library* library, const tw_rr::Feature& feature, const Arm& arm, uint32_t seed, std::vector<double>* still, Pictures* pictures) {
  if (!library->Make(feature)) return false;
  const std::vector<float>& values = tw_rr::HalfValues();
  constexpr Box PRICE = {.left = PartBox(4).left + ((SIDE - SQUARE) / 2), .top = PartBox(4).top + ((SIDE - SQUARE) / 2), .width = SQUARE, .height = SQUARE};
  constexpr uint32_t EDGE = (SQUARE - INNER) / 2;
  const bool measure = arm.name == "r2";
  if (measure) still->assign(size_t{INNER} * INNER, 0.);
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    const int since = static_cast<int>(frame) - static_cast<int>(CHANGE);
    const auto shot = static_cast<size_t>(std::ranges::find(SHOTS, since) - SHOTS.begin());
    const bool whole = shot < SHOTS.size();
    const std::array<Box, 1> boxes = {whole ? Box{} : PRICE};
    const std::span<const Box> read = std::span(boxes).first((since >= -1) ? 1 : 0);
    const Constants constants = At(feature, arm, seed, frame);
    if (!library->Frame(constants, constants.jitter, arm.extra, frame == arm.reset_at, read)) return false;
    if (read.empty()) continue;
    const std::span<const tw_rr::HalfTexel> texels = library->Texels(read);
    if (whole) {
      pictures->hashes[shot] = Hash({reinterpret_cast<const uint64_t*>(texels.data()), texels.size()});
      for (size_t part = 0; part < PARTS; ++part) {
        const Box box = PartBox(part);
        Part& kept = pictures->parts[shot][part];
        kept.resize(box.Pixels());
        for (uint32_t pixel = 0; pixel < kept.size(); ++pixel) {
          const tw_rr::HalfTexel& texel = texels[(size_t{box.top + (pixel / SIDE)} * tw_rr::OUTPUT_WIDTH) + box.left + (pixel % SIDE)];
          kept[pixel] = {texel[0], texel[1], texel[2]};
        }
      }
    }
    const size_t row = whole ? tw_rr::OUTPUT_WIDTH : SQUARE;
    const size_t first = whole ? (size_t{PRICE.top} * row) + PRICE.left : 0;
    double squares = 0.;
    double light = 0.;
    for (uint32_t pixel = 0; pixel < INNER * INNER; ++pixel) {
      const tw_rr::HalfTexel& texel = texels[first + ((EDGE + (pixel / INNER)) * row) + EDGE + (pixel % INNER)];
      const double value = (double{values[texel[0]]} + values[texel[1]] + values[texel[2]]) / 3.;
      if (measure) {
        (*still)[pixel] += (frame + 16 >= FRAMES) ? value / 16. : 0.;
      } else {
        squares += (value - (*still)[pixel]) * (value - (*still)[pixel]);
        light += (*still)[pixel];
      }
    }
    if (!measure) pictures->noise.push_back(std::sqrt(squares * INNER * INNER) / light);
    if (arm.name == "a2" && frame == CHANGE && !Misplaced(library, feature, frame, &pictures->misplaced)) return false;
  }
  return true;
}

// The squares 1 to 4, FAINT and SPARSE one frame behind the change, a row for each of a0, a2, a5, a6, p1 and r2.
bool Save(const std::filesystem::path& path, const Run& run) {
  const std::vector<float>& values = tw_rr::HalfValues();
  std::vector<std::vector<std::array<float, 3>>> pictures;
  for (const char* arm : {"a0", "a2", "a5", "a6", "p1", "r2"}) {
    for (const size_t square : {size_t{0}, size_t{1}, size_t{2}, size_t{3}, FAINT, SPARSE}) {
      std::vector<std::array<float, 3>>& picture = pictures.emplace_back();
      for (const Half3& texel : run.at(arm).parts[AFTER_1][square]) picture.push_back({values[texel[0]], values[texel[1]], values[texel[2]]});
    }
  }
  return tw_rr::SavePictures(path, SIDE, SIDE, 6, pictures);
}

std::string Title(const tw_rr::Feature& feature) {
  return std::format("preset {}, {} x {}", feature.preset == NVSDK_NGX_RayReconstruction_Hint_Render_Preset_Default ? "Default" : "F", feature.width, feature.height);
}

int RunAll(const std::filesystem::path& folder, const std::filesystem::path& out, std::wstring_view fault) {
  tw_rr::Library library;
  if (!library.Start(folder.wstring(), std::span(RR_PATTERN), false)) return 2;
  const auto start = std::chrono::steady_clock::now();
  const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
  constexpr uint32_t DEFAULT = NVSDK_NGX_RayReconstruction_Hint_Render_Preset_Default;
  const std::vector<Arm> arms = Arms(fault);
  std::map<std::string, std::array<uint64_t, SHOTS.size()>> first;  // F's bits at 3840 x 2160, the first seed, by arm
  std::vector<Verdict> verdicts;
  double longest = 0.;
  const auto play = [&](const tw_rr::Feature& feature, const Arm& arm, uint32_t seed, std::vector<double>* still, Run* run) {
    const double before = seconds();
    if (before + longest > MOST_SECONDS) {
      std::printf("NO ANSWER: stopped after %.0f s, the bound is %.0f s\n", before, MOST_SECONDS);
      return 3;
    }
    if (!Play(&library, feature, arm, seed, still, &(*run)[arm.name])) return 2;
    if (longest == 0.) {
      std::printf("the library: %ls\none arm of %u frames: %.1f s, all 119: about %.0f s\n", tw_rr::Library::LoadedFile().c_str(), FRAMES, seconds(), 119. * seconds());
    }
    longest = std::max(longest, seconds() - before);
    return 0;
  };
  const auto judged = [&](const tw_rr::Feature& feature, uint32_t seed, Run* run) {
    std::vector<double> still;
    for (const Arm& arm : arms) {
      if (const int stopped = play(feature, arm, seed, &still, run); stopped != 0) return stopped;
    }
    verdicts.push_back(Judge(std::format("{}, seed {}", Title(feature), seed), *run, feature.width));
    if (seed == SEEDS[0] && !Save(out / std::format("squares_{}_{}{}.bmp", feature.preset == DEFAULT ? "default" : "f", feature.height, fault.empty() ? "" : "_fault"), *run)) return 2;
    return 0;
  };
  const auto all_seeds = [&](const tw_rr::Feature& feature) {
    for (const uint32_t seed : SEEDS) {
      Run run;  // 2 GB
      if (const int stopped = judged(feature, seed, &run); stopped != 0) return stopped;
      if (first.empty()) {
        for (const auto& [name, pictures] : run) first[name] = pictures.hashes;
      }
    }
    Remembers(Title(feature), std::span(verdicts).last(SEEDS.size()));
    return 0;
  };
  if (!fault.empty()) {
    Run run;
    if (const int stopped = judged({}, SEEDS[0], &run); stopped != 0) return stopped;
    Remembers(Title({}), verdicts);
    const int own = (fault == L"motion") ? 1 : (fault == L"planted") ? 2
                                           : (fault == L"forgetful") ? 4
                                                                     : 5;
    std::printf("red controls:%s; the planted fault's own: %d\n", Named(verdicts[0].red).c_str(), own);
    if (verdicts[0].red == std::set{own}) return 1;
    return verdicts[0].red.empty() ? 0 : 4;
  }
  for (const uint32_t height : {2160u, 1440u, 1080u}) {
    if (const int stopped = all_seeds({.width = height * 16 / 9, .height = height}); stopped != 0) return stopped;
  }
  const size_t of_f = verdicts.size();
  bool same = true;
  {
    Run run;
    std::vector<double> still(size_t{INNER} * INNER, 1.);  // its noise is not asked
    for (const Arm& arm : arms) {
      if (arm.name != "a0" && arm.name != "a2") continue;
      if (const int stopped = play({.preset = DEFAULT}, arm, SEEDS[0], &still, &run); stopped != 0) return stopped;
      same = same && run[arm.name].hashes == first[arm.name];
    }
  }
  std::printf("preset Default is F bit by bit: %s\n", same ? "yes" : "no, all its arms:");
  if (!same) {
    if (const int stopped = all_seeds({.preset = DEFAULT}); stopped != 0) return stopped;
  }
  std::printf("\npreset F, all sizes and seeds together (%.0f s, %.1f GB):\n", seconds(), tw_test::PrivateGb(true));
  for (const auto& [question, answer] : verdicts[0].answers) {
    const bool agreed = std::ranges::all_of(std::span(verdicts).first(of_f), [&](const Verdict& verdict) { return verdict.answers.at(question) == answer; });
    std::printf("  %s: %s\n", question.c_str(), agreed ? answer.c_str() : "not decided");
  }
  std::set<int> red;
  for (const Verdict& verdict : verdicts) red.insert(verdict.red.begin(), verdict.red.end());
  std::printf("red controls:%s\n", Named(red).c_str());
  // The controls 0 to 3 carry the answer about the ghost alone, all of them the mask's too.
  std::puts(red.empty()        ? "PASS: all controls hold, the answers about the ghost and about the mask stand"
            : *red.begin() > 3 ? "FAIL: 0 to 3 hold, so \"is there a ghost\" (5, there or none) stands; no word about the mask"
                               : "FAIL: one of the controls 0 to 3 is red, no answer at all");
  return red.empty() ? 0 : 1;
}

int Layer(const std::filesystem::path& folder) {
  tw_rr::Library library;
  if (!library.Start(folder.wstring(), std::span(RR_PATTERN), true) || !library.Make({.width = 2560, .height = 1440})) return 2;
  const Arm arm = Arms(L"")[4];
  for (uint32_t frame = 0; frame < 4; ++frame) {
    const Constants constants = At({.width = 2560, .height = 1440}, arm, 1, frame);
    if (!library.Frame(constants, constants.jitter, arm.extra, false, std::array{Box{}})) return 2;
  }
  std::vector<uint16_t> mask;
  if (!library.ReadPlane(tw_rr::EXTRA, {.width = 2560, .height = 1440}, &mask)) return 2;
  const size_t messages = library.LayerMessages();
  std::printf("%s: %zu warnings and errors of D3D12's debug layer in four frames\n", messages == 0 ? "PASS" : "FAIL", messages);
  return messages == 0 ? 0 : 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  const std::wstring_view what = (argc > 1) ? argv[1] : L"";
  if (what == L"judge") return std::max(tw_rr_cells::JudgeCells(), JudgeTheJudge());
  if (what == L"asleep" && (argc == 4 || (argc == 5 && std::wstring_view(argv[4]) == L"slow"))) return tw_rr_cells::Asleep(argv[2], argc == 5);
  if (what == L"inputs" && (argc == 4 || (argc == 5 && std::wstring_view(argv[4]) == L"unwired"))) return tw_rr_cells::Inputs(argv[2], argc == 5);
  if (what == L"layer" && argc == 3) return Layer(argv[2]);
  constexpr std::array<std::wstring_view, 4> FAULTS = {L"shift", L"motion", L"planted", L"forgetful"};
  if (what == L"run" && (argc == 4 || (argc == 5 && std::ranges::find(FAULTS, argv[4]) != FAULTS.end()))) {
    return RunAll(argv[2], argv[3], argc == 5 ? argv[4] : L"");
  }
  std::puts("tests.exe judge | layer <folder of nvngx_dlssd.dll> | run <that folder> <folder for the pictures> [shift | motion | planted | forgetful] | asleep <the same two> [slow] | inputs <the same two> [unwired]");
  return 2;
}
