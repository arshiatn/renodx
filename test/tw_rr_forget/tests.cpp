/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Does Ray Reconstruction obey the Disocclusion Mask, the input that RTX Remix marks what changed in place with (dxvk-remix a437ee8
// rtx_ngx_wrapper.cpp:944; 10000 = forget: geometry_resolver.slangh:649-657) and no guide of NVIDIA's names? And is there a ghost to remove
// when a texture or a model changes in place? The brief, with its bars from before any data: the maintainer's X26.
//
// NVIDIA room: none. Looked at: RTXPT's Testing/RegressionTesting-* (SequenceDisocclusionLag: what comes into sight, by motion), RTXDI's and
// NRD-Sample's scenes, Khronos' glTF-Sample-Assets, RTX Remix' tests. In none does a thing change where it stands at a known frame, and a
// room asks its whole renderer: the question here is one input of the library alone. The bar that is NVIDIA's own stands in for it:
// the reset flag, her documented "forget everything" (arm a6).
//
// The picture (pattern.hlsl): a flat wall 20 m away with eight squares of 384 x 384 output pixels, light of about one ray a pixel, the same
// numbers in every arm. At frame S = 64 of 96:
//   1 TEXTURE   its texture changes, in the light and in the guides       5 PRICE   nothing, but marked
//   2 MATERIAL  the texture, the normal by 40 degrees, roughness .9 to .3 6 QUIET   nothing, never marked
//   3 UNSEEN    the light alone changes, the guides keep the old one      7 ALWAYS  its texture slides, its motion says 0; marked from S on
//   4 MODEL     depth 20 to 14 m, normal and texture                      8 KNOWN   the same slide with its motion
// The arms, a new feature each: a0 no mask, a0b again, a1 a mask of 0, a2 10000 at the marks (RTX Remix), a3 1, a4 9.2103, a5 no mask but the
// Responsivity Mask +1 there (RR guide 3.4.14), a6 no mask, the reset flag at S, r1 the new state from frame 0, r2 the old one for ever, f1
// a2's marks 480 pixels to the right, m1 a0 with the motion's sign turned (both planted faults; the jitter's sign, the same host's, is
// tw_rr_shine_factor's to prove). Preset F at 3840 x 2160 and 2560 x 1440, two seeds; Default at the first: is it F, bit by bit?
//
// tests.exe judge: the judge alone, no card: made-up pictures of a library that obeys, one that is deaf, and three that must be red.
// tests.exe layer <folder of nvngx_dlssd.dll>: four frames of a1 with D3D12's debug layer.
// tests.exe run <folder> <folder for the pictures> [shift | motion]: all arms and the verdict; with a word (run.ps1 -Fault): must be red.
// `shift`: a2 is f1. `motion`: the sign is turned in every arm, so that m1 is the one with the right motion.
// Exit: 0 the controls hold (the answers are the text), 1 one does not (with a word: the one of that word alone), 2 setup, 3 out of time,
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
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_rr_library.hpp"
#include "pattern.h"

namespace {

using tw_rr::Box;
using tw_rr::Extra;

constexpr uint32_t FRAMES = 96;
constexpr uint32_t CHANGE = 64;  // S
constexpr uint32_t NEVER = 0xFFFFFFFFu;
constexpr float FORGET = 10000.f;
constexpr double MOST_SECONDS = 180.;
// The frames whose pictures are kept, from CHANGE.
constexpr std::array<int, 8> SHOTS = {-1, 0, 1, 2, 4, 8, 16, 31};
constexpr size_t AT_CHANGE = 1;
constexpr size_t AFTER_1 = 2;
constexpr size_t AFTER_2 = 3;
// The parts kept of each: the squares 1 to 8 with 64 pixels round them, a piece of wall 92 pixels from the nearest mark, and the place
// that a mark of square 1 falls on when it stands 480 pixels too far to the right.
constexpr uint32_t SIDE = 512;
constexpr uint32_t SQUARE = 384;
constexpr uint32_t INNER = 288;  // what is judged of a square: the middle three quarters
constexpr size_t WALL = 8;
constexpr size_t BESIDE = 9;
constexpr size_t PARTS = 10;
constexpr float SHIFT = 480.f;
constexpr std::array<const char*, 8> SQUARES = {"1 TEXTURE", "2 MATERIAL", "3 UNSEEN", "4 MODEL", "5 PRICE", "6 QUIET", "7 ALWAYS", "8 KNOWN"};

using Half3 = std::array<uint16_t, 3>;
using Part = std::vector<Half3>;  // SIDE x SIDE

constexpr Box PartBox(size_t part) {
  uint32_t x = 480 + (960 * static_cast<uint32_t>(part % 4));
  uint32_t y = 540 + (1080 * static_cast<uint32_t>(part / 4));
  if (part == WALL) {
    x = 1920;
    y = 1080;
  } else if (part == BESIDE) {
    x = 960;
    y = 540;
  }
  return {.left = x - (SIDE / 2), .top = y - (SIDE / 2), .width = SIDE, .height = SIDE};
}

struct Arm {
  std::string name;
  Extra extra = Extra::NOT_TAKEN;
  float mark = 0.f;
  float shift = 0.f;
  uint32_t changed_from = CHANGE;
  bool reset = false;  // at CHANGE
  float motion_sign = 1.f;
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
      {.name = "a6", .reset = true},
      {.name = "f1", .extra = Extra::DISOCCLUSION_MASK, .mark = FORGET, .shift = SHIFT},
      {.name = "m1", .motion_sign = -1.f},
  };
  if (fault == L"motion") {
    for (Arm& arm : arms) arm.motion_sign = -arm.motion_sign;
  }
  return arms;
}

struct Pictures {
  std::array<uint64_t, SHOTS.size()> hashes = {};  // of the whole output, every bit
  std::array<std::array<Part, PARTS>, SHOTS.size()> parts;
  std::vector<double> noise;  // of square 5, from the frame before CHANGE on (none: r2's)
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
double Distance(const Part& a, const Part& b) {
  return std::sqrt(Sum(INNER, [](double x, double y) { return (x - y) * (x - y); }, a, b) / (3. * INNER * INNER));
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

// The clean slide of the squares 7 and 8 (pattern.hlsl TextureA) at an output pixel's middle, `frame` frames on, with the light's mean.
double CleanSlide(uint32_t x, uint32_t frame, size_t part) {
  constexpr std::array<double, 3> DARK = {0.10, 0.20, 0.08};
  constexpr std::array<double, 3> BRIGHT = {0.35, 0.45, 0.25};
  const double wave = 0.5 + (0.5 * std::sin((x + 0.5 - (3. * frame)) * 2. * std::numbers::pi / 12.));
  return (DARK[part] + ((BRIGHT[part] - DARK[part]) * wave)) * (1. - std::exp(-8.));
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
        const double right = CleanSlide(PartBox(square).left + x, static_cast<uint32_t>(static_cast<int>(CHANGE) + SHOTS[shot]), part);
        for (uint32_t y = EDGE; y < SIDE - EDGE; ++y) {
          error += std::abs(double{values[pictures.parts[shot][square][(size_t{y} * SIDE) + x][part]]} - right);
          light += right;
        }
      }
    }
  }
  return error / light;
}

struct Verdict {
  bool controls = true;
  int red = 0;           // controls
  bool in_place = true;  // the one of the marks' place
  bool moves = true;     // the one of the motion's sign
  std::map<std::string, std::string> answers;
};

// The brief's bars on one preset, size and seed.
Verdict Judge(const std::string& title, const Run& run) {
  Verdict verdict;
  const auto control = [&](bool right, const std::string& text) {
    std::printf("%s %s, control: %s\n", right ? "ok  " : "FAIL", title.c_str(), text.c_str());
    verdict.controls = verdict.controls && right;
    verdict.red += right ? 0 : 1;
  };
  const auto say = [&](const std::string& question, const std::string& answer, const std::string& numbers) {
    std::printf("     %s, %s: %s (%s)\n", title.c_str(), question.c_str(), answer.c_str(), numbers.c_str());
    verdict.answers[question] = answer;
  };
  const Pictures& a0 = run.at("a0");
  const Pictures& a1 = run.at("a1");
  const Pictures& a2 = run.at("a2");
  const Pictures& a6 = run.at("a6");
  // How much of the old picture still stands: 1 all, 0 none.
  const auto ghost = [&](const Pictures& arm, size_t square, size_t shot) {
    const Part& now = run.at("r1").parts[shot][square];
    const Part& old = run.at("r2").parts[shot][square];
    return Sum(INNER, [](double x, double fresh, double gone) { return (x - fresh) * (gone - fresh); }, arm.parts[shot][square], now, old) / Sum(INNER, [](double fresh, double gone) { return (gone - fresh) * (gone - fresh); }, now, old);
  };
  const auto ghosts = [&](const Pictures& arm, size_t square) {
    std::string text;
    for (size_t shot = AT_CHANGE; shot < SHOTS.size(); ++shot) text += std::format("{}{:.3f}", text.empty() ? "" : " ", ghost(arm, square, shot));
    return text;
  };
  const auto gone = [&](const Pictures& arm, size_t square) {
    bool all = true;
    for (size_t shot = AFTER_1; shot < SHOTS.size(); ++shot) {
      const double left = ghost(arm, square, shot);
      all = all && (left <= 0.02 || left <= ghost(a6, square, shot) + 0.01);
    }
    return all;
  };
  // 1: as behind a reset, 0: as without a mask.
  const auto forgets = [&](const Pictures& arm, size_t square) {
    return 1. - (Distance(arm.parts[AT_CHANGE][square], a6.parts[AT_CHANGE][square]) / Distance(a0.parts[AT_CHANGE][square], a6.parts[AT_CHANGE][square]));
  };

  control(a0.hashes == run.at("a0b").hashes, "0, the same arm twice gives the same bits");
  // [OURS] A tenth, as tw_rr_shine_factor asks of its signs.
  const std::array<double, 2> signs = {SlideError(a0, 7), SlideError(run.at("m1"), 7)};
  verdict.moves = signs[1] >= 1.10 * signs[0];
  control(verdict.moves, std::format("the motion's sign turned makes {} worse: error {:.4f}, as it is {:.4f} (at least a tenth worse)", SQUARES[7], signs[1], signs[0]));
  const double seen = ghost(a0, 2, AFTER_1);
  // [OURS] The number also rises where the new picture's detail is lost, without any old picture (0.18 for all of it, 0.39 where the guides
  // keep the old texture): what stands behind the reset, which has no old picture, is that part.
  const double lost = ghost(a6, 2, AFTER_1);
  control(seen > 0.10 && seen > lost + 0.10,
          std::format("1, a ghost can be seen: {:.3f} of the old picture in {} one frame on, {:.3f} behind a reset (more than 0.10, and than the reset's by 0.10)", seen, SQUARES[2], lost));
  control(OtherPixels(a6.parts[AT_CHANGE][4], a0.parts[AT_CHANGE][4]) != 0, std::format("1, the reset flag changes {}", SQUARES[4]));

  const bool same_everywhere = a2.hashes == a1.hashes;
  size_t inside = 0;
  for (size_t square = 0; square < 5; ++square) inside += OtherPixels(a2.parts[AT_CHANGE][square], a1.parts[AT_CHANGE][square]);
  say("3 reads the mask", same_everywhere ? "no" : (inside != 0) ? "yes"
                                                                 : "only beside the marks or later",
      std::format("{} pixels of the marked squares with other bits at the change", inside));
  if (same_everywhere) {
    std::printf("     %s: a mask that is not read can stand anywhere: the marks' place (control 2) can not be asked\n", title.c_str());
  } else {
    const auto moved = [&](const Pictures& arm, size_t part) { return Apart(SQUARE, arm.parts[AT_CHANGE][part], a1.parts[AT_CHANGE][part]); };
    const Pictures& f1 = run.at("f1");
    control(!gone(f1, 2) && OtherPixels(f1.parts[AT_CHANGE][BESIDE], a1.parts[AT_CHANGE][BESIDE]) != 0,
            std::format("2, marks 480 pixels to the right leave the ghost in {} ({}) and change the wall where they fall", SQUARES[2], ghosts(f1, 2)));
    verdict.in_place = moved(a2, 2) > moved(a2, BESIDE);
    control(verdict.in_place, std::format("2, a2's marks act on their squares: {:.4f} of the light moves in {}, {:.4f} on the wall 480 pixels beside {}", moved(a2, 2), SQUARES[2], moved(a2, BESIDE), SQUARES[0]));
  }
  say("3 reads the Responsivity Mask", run.at("a5").hashes == a0.hashes ? "no" : "yes", "the guide's own input in the same plane; no here and no above: the plane is what is wrong");
  double zeros = 0.;
  for (const auto& shot : {AT_CHANGE, SHOTS.size() - 1}) {
    for (size_t part = 0; part < PARTS; ++part) zeros = std::max(zeros, Apart(SIDE, a1.parts[shot][part], a0.parts[shot][part]));
  }
  say("3 a mask of zeros is as none", a1.hashes == a0.hashes ? "yes, every bit" : (zeros <= 0.001) ? "yes, within 0.1 %"
                                                                                                   : "no",
      std::format("the farthest part {:.4f} % off", 100. * zeros));

  for (const auto& [name, words] : {std::pair{"a2", "10000"}, std::pair{"a5", "the Responsivity Mask"}}) {
    const Pictures& arm = run.at(name);
    const std::string by = std::format(" [{}]", words);
    const std::array<double, 2> forgotten = {forgets(arm, 2), forgets(arm, 4)};
    const auto [least, most] = std::ranges::minmax(forgotten);
    say("4 forgets" + by, !std::isfinite(forgotten[0] + forgotten[1]) ? "no answer, the reset changed nothing" : (least >= 0.9) ? "yes"
                                                                                                             : (most <= 0.1)    ? "no"
                                                                                                                                : "partly",
        std::format("{:.3f} in {}, {:.3f} in {}", forgotten[0], SQUARES[2], forgotten[1], SQUARES[4]));
    for (const size_t square : {0u, 1u, 3u, 2u}) {
      const double left = ghost(a0, square, AFTER_2);
      std::string there = "none two frames on, ";
      if (left > 0.10) {
        // [OURS] 0.02: what the brief calls gone.
        there = (left > ghost(a6, square, AFTER_2) + 0.02) ? "there, " : "lost detail as behind a reset, no ghost, ";
      }
      say(std::format("5 ghost in {}{}", SQUARES[square], by), there + (gone(arm, square) ? "gone" : "not gone"),
          std::format("without a mask {}; with it {}; behind a reset {}", ghosts(a0, square), ghosts(arm, square), ghosts(a6, square)));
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
    std::printf("     %s, 9 a mark of %s forgets %.3f in %s, %.3f in %s\n", title.c_str(), words, forgets(run.at(name), 2), SQUARES[2], forgets(run.at(name), 4), SQUARES[4]);
  }
  return verdict;
}

// A made-up library's pictures.
struct StandIn {
  std::string name;
  bool obeys = false;                               // the marks
  double ghost = 0.5;                               // of the old picture, in the frame of the change; a fifth of it goes in each later one
  bool blurs = false;                               // the new picture's detail is lost, behind a reset too
  bool drifts = false;                              // the same arm twice is not the same
  bool deaf_reset = false;                          // the reset flag does nothing
  bool wrong_motion = false;                        // its sign, in all arms
  bool shift = false;                               // a2's marks stand beside
  bool controls = true;                             // expected
  std::map<std::string, std::string> answers = {};  // expected
};
Run Make(const StandIn& library) {
  Run run;
  for (const Arm& arm : Arms(library.shift ? L"shift" : library.wrong_motion ? L"motion"
                                                                             : L"")) {
    Pictures& pictures = run[arm.name];
    const auto age = [](size_t shot) { return static_cast<double>(SHOTS[shot]); };
    for (size_t shot = 0; shot < SHOTS.size(); ++shot) {
      const bool behind = SHOTS[shot] >= 0;
      for (size_t part = 0; part < PARTS; ++part) {
        const bool marked = library.obeys && arm.mark >= 1.f && (arm.shift != 0.f ? part == BESIDE : (part < 5 || part == 6));
        const bool forgets = behind && ((arm.reset && !library.deaf_reset) || marked);
        const double fresh = forgets ? std::pow(0.8, (part == 6 && marked) ? 0. : age(shot)) : 0.;
        double old_share = library.ghost * std::pow(0.8, age(shot));
        if (arm.changed_from == NEVER || (!behind && arm.changed_from != 0)) {
          old_share = 1.;
        } else if (arm.changed_from == 0 || forgets) {
          old_share = 0.;
        }
        if (library.blurs && behind && !arm.name.starts_with('r')) {
          old_share = std::max(old_share, 0.15);
        }
        const double spread = 0.02 + (0.3 * fresh) + ((library.drifts && arm.name == "a0b") ? 0.001 : 0.);
        Part& texels = pictures.parts[shot][part];
        texels.resize(size_t{SIDE} * SIDE);
        for (uint32_t pixel = 0; pixel < texels.size(); ++pixel) {
          const uint32_t x = pixel % SIDE;
          const double random = (static_cast<double>(((pixel * 2654435761u) + (static_cast<uint32_t>(shot) * 40503u)) >> 16) / 32768.) - 1.;
          for (size_t colour = 0; colour < 3; ++colour) {
            double value = 0.3 + (0.02 * static_cast<double>(colour));
            if (part < 4) value += old_share * (((x / 6) % 2 == 0) ? 0.1 : -0.1);
            if (part == 6 || part == 7) value = CleanSlide(PartBox(part).left + x, static_cast<uint32_t>(static_cast<int>(CHANGE) + SHOTS[shot]), colour) * ((part == 7 && arm.motion_sign < 0.f) ? 1.2 : (part == 6 && !marked) ? 1.1
                                                                                                                                                                                                                                 : 1.);
            texels[pixel][colour] = renodx::utils::float16::Encode(static_cast<float>(value * (1. + (spread * random))));
          }
        }
        pictures.hashes[shot] = pictures.hashes[shot] * 31 + Hash({reinterpret_cast<const uint64_t*>(texels.data()), texels.size() * sizeof(Half3) / 8});
      }
    }
    for (int frame = -1; frame + CHANGE < FRAMES; ++frame) {
      const bool forgets = frame >= 0 && (arm.reset || (library.obeys && arm.mark >= 1.f && arm.shift == 0.f));
      pictures.noise.push_back(0.02 + (forgets ? 0.3 * std::pow(0.8, frame) : 0.));
    }
  }
  return run;
}
int JudgeTheJudge() {
  const std::string by = " [10000]";
  const std::vector<StandIn> libraries = {
      {.name = "a library that obeys", .obeys = true, .answers = {{"3 reads the mask", "yes"}, {"4 forgets" + by, "yes"}, {"5 ghost in 1 TEXTURE" + by, "there, gone"}, {"7 leaves the rest alone" + by, "yes"}, {"8 marking in every frame" + by, "no better"}}},
      {.name = "a deaf one", .answers = {{"3 reads the mask", "no"}, {"4 forgets" + by, "no"}, {"5 ghost in 1 TEXTURE" + by, "there, not gone"}, {"8 marking in every frame" + by, "no better"}}},
      {.name = "one without a ghost", .obeys = true, .ghost = 0.05, .controls = false},
      {.name = "one that only loses the new picture's detail", .obeys = true, .ghost = 0., .blurs = true, .controls = false, .answers = {{"5 ghost in 1 TEXTURE" + by, "lost detail as behind a reset, no ghost, gone"}}},
      {.name = "one that is never the same twice", .obeys = true, .drifts = true, .controls = false},
      {.name = "one that gets the motion with the wrong sign", .obeys = true, .wrong_motion = true, .controls = false},
      {.name = "one that is deaf to the reset flag", .obeys = true, .deaf_reset = true, .controls = false},
      {.name = "one that obeys, the marks 480 pixels beside", .obeys = true, .shift = true, .controls = false},
  };
  int wrong = 0;
  for (const StandIn& library : libraries) {
    const Verdict verdict = Judge(library.name, Make(library));
    bool right = verdict.controls == library.controls;
    for (const auto& [question, answer] : library.answers) {
      if (verdict.answers.at(question) != answer) {
        std::printf("  %s: \"%s\" for \"%s\"\n", question.c_str(), verdict.answers.at(question).c_str(), answer.c_str());
        right = false;
      }
    }
    std::printf("%s the judge on %s: controls %s\n", right ? "ok  " : "FAIL", library.name.c_str(), verdict.controls ? "hold" : "red");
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
};
Constants At(const tw_rr::Feature& feature, const Arm& arm, uint32_t seed, uint32_t frame) {
  return {.size = {feature.width, feature.height}, .jitter = tw_rr::Jitter(frame), .frame = frame, .seed = seed, .changed_from = arm.changed_from, .marked_at = CHANGE, .mark = arm.mark, .mark_shift = arm.shift, .motion_sign = arm.motion_sign};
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
    if (!library->Frame(constants, constants.jitter, arm.extra, arm.reset && frame == CHANGE, read)) return false;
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
  }
  return true;
}

// The squares 1 to 4 one frame behind the change, a row for each of a0, a2, a5 and a6.
bool Save(const std::filesystem::path& path, const Run& run) {
  const std::vector<float>& values = tw_rr::HalfValues();
  std::vector<std::vector<std::array<float, 3>>> pictures;
  for (const char* arm : {"a0", "a2", "a5", "a6"}) {
    for (size_t square = 0; square < 4; ++square) {
      std::vector<std::array<float, 3>>& picture = pictures.emplace_back();
      for (const Half3& texel : run.at(arm).parts[AFTER_1][square]) picture.push_back({values[texel[0]], values[texel[1]], values[texel[2]]});
    }
  }
  return tw_rr::SavePictures(path, SIDE, SIDE, 4, pictures);
}

int RunAll(const std::filesystem::path& folder, const std::filesystem::path& out, std::wstring_view fault) {
  tw_rr::Library library;
  if (!library.Start(folder.wstring(), std::span(RR_PATTERN), false)) return 2;
  const auto start = std::chrono::steady_clock::now();
  const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
  constexpr uint32_t DEFAULT = NVSDK_NGX_RayReconstruction_Hint_Render_Preset_Default;
  const std::vector<Arm> arms = Arms(fault);
  std::map<uint32_t, std::map<std::string, std::array<uint64_t, SHOTS.size()>>> first_size;  // F's bits at 3840 x 2160, by seed and arm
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
      std::printf("the library: %ls\none arm of %u frames: %.1f s, all 52: about %.0f s\n", tw_rr::Library::LoadedFile().c_str(), FRAMES, seconds(), 52. * seconds());
    }
    longest = std::max(longest, seconds() - before);
    return 0;
  };
  const auto judged = [&](const tw_rr::Feature& feature, uint32_t seed, Run* run) {
    const std::string title = std::format("preset {}, {} x {}, seed {}", feature.preset == DEFAULT ? "Default" : "F", feature.width, feature.height, seed);
    std::vector<double> still;
    for (const Arm& arm : arms) {
      if (const int stopped = play(feature, arm, seed, &still, run); stopped != 0) return stopped;
    }
    verdicts.push_back(Judge(title, *run));
    if (!Save(out / std::format("squares_1_to_4_{}_{}_{}{}.bmp", feature.preset == DEFAULT ? "default" : "f", feature.height, seed, fault.empty() ? "" : "_fault"), *run)) return 2;
    return 0;
  };
  for (const uint32_t seed : {1u, 2u}) {
    Run run;  // 1.4 GB
    if (const int stopped = judged({}, seed, &run); stopped != 0) return stopped;
    for (const auto& [name, pictures] : run) first_size[seed][name] = pictures.hashes;
    if (!fault.empty()) {
      if (verdicts[0].red == 1 && !(fault == L"shift" ? verdicts[0].in_place : verdicts[0].moves)) return 1;
      std::puts("The planted fault's own control is not the one that is red: it is not seen.");
      return verdicts[0].controls ? 0 : 4;
    }
  }
  for (const uint32_t seed : {1u, 2u}) {
    Run run;
    if (const int stopped = judged({.width = 2560, .height = 1440}, seed, &run); stopped != 0) return stopped;
  }
  const size_t of_f = verdicts.size();
  bool same = true;
  for (const uint32_t seed : {1u, 2u}) {
    Run run;
    std::vector<double> still(size_t{INNER} * INNER, 1.);  // its noise is not asked
    for (const Arm& arm : arms) {
      if (arm.name != "a0" && arm.name != "a2") continue;
      if (const int stopped = play({.preset = DEFAULT}, arm, seed, &still, &run); stopped != 0) return stopped;
      same = same && run[arm.name].hashes == first_size[seed][arm.name];
    }
  }
  std::printf("preset Default is F bit by bit: %s\n", same ? "yes" : "no, all its arms:");
  if (!same) {
    for (const uint32_t seed : {1u, 2u}) {
      Run run;
      if (const int stopped = judged({.preset = DEFAULT}, seed, &run); stopped != 0) return stopped;
    }
  }
  std::printf("\npreset F, both sizes and seeds together (%.0f s, %.1f GB):\n", seconds(), tw_test::PrivateGb(true));
  for (const auto& [question, answer] : verdicts[0].answers) {
    const bool agreed = std::ranges::all_of(std::span(verdicts).first(of_f), [&](const Verdict& verdict) { return verdict.answers.at(question) == answer; });
    std::printf("  %s: %s\n", question.c_str(), agreed ? answer.c_str() : "not decided");
  }
  const bool controls = std::ranges::all_of(verdicts, &Verdict::controls);
  std::puts(controls ? "PASS: the controls hold" : "FAIL: a control is red, no word about ghosts or masks");
  return controls ? 0 : 1;
}

int Layer(const std::filesystem::path& folder) {
  tw_rr::Library library;
  if (!library.Start(folder.wstring(), std::span(RR_PATTERN), true) || !library.Make({.width = 2560, .height = 1440})) return 2;
  const Arm arm = Arms(L"")[4];
  for (uint32_t frame = 0; frame < 4; ++frame) {
    const Constants constants = At({.width = 2560, .height = 1440}, arm, 1, frame);
    if (!library.Frame(constants, constants.jitter, arm.extra, false, std::array{Box{}})) return 2;
  }
  const size_t messages = library.LayerMessages();
  std::printf("%s: %zu warnings and errors of D3D12's debug layer in four frames\n", messages == 0 ? "PASS" : "FAIL", messages);
  return messages == 0 ? 0 : 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  const std::wstring_view what = (argc > 1) ? argv[1] : L"";
  if (what == L"judge") return JudgeTheJudge();
  if (what == L"layer" && argc == 3) return Layer(argv[2]);
  if (what == L"run" && (argc == 4 || (argc == 5 && (std::wstring_view(argv[4]) == L"shift" || std::wstring_view(argv[4]) == L"motion")))) {
    return RunAll(argv[2], argv[3], argc == 5 ? argv[4] : L"");
  }
  std::puts("tests.exe judge | layer <folder of nvngx_dlssd.dll> | run <that folder> <folder for the pictures> [shift | motion]");
  return 2;
}
