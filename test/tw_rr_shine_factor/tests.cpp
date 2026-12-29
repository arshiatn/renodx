/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Does RTX Remix' roughness factor bring detail back behind Ray Reconstruction? She multiplies the shine guide by .15 x (1 / (r + .1)) ^ 1.5
// (dxvk-remix a437ee8 prepare_ray_reconstruction.comp.slang:87-92, :281); NVIDIA's guide (3.4.2) and her other programs do not. The brief,
// with its bars from before any data: the maintainer's X70, brief 1; its controls: Y170, part B. The bars are ours, NVIDIA gives none.
//
// NVIDIA room: none. Looked at: RTXPT's, RTXDI's and NRD-Sample's scenes, Khronos' glTF-Sample-Assets (MetalRoughSpheres: a roughness a ball,
// none that changes from pixel to pixel). The question is one input of the library alone, against a mean known exactly; a room has neither.
//
// The picture (pattern.hlsl): a flat wall with eight squares of 384 x 384 output pixels, one ray a pixel, the same numbers in every arm.
//   1 WET STONE   roughness .15 to .55 in waves of 8 pixels    5 EVEN    roughness .3, nothing to gain
//   2 COARSER     the same in waves of 24                      6 MATTE   roughness .9, a matte texture
//   3 ARMOUR      as 1, a metal                                7 RANGE   roughness .084 to .32, Attila's own
//   4 EDGE        roughness .05 beside .4                      8 WATER   roughness .03
// and two for the controls:
//   9 INLAY       cells of bright and dark metal in a light of rare hits: the pattern stands in the shine guide, hardly in the light
//   10 SLIDER     matte waves that move 3 output pixels a frame, whatever the wall does (tw_rr_forget's square 8)
// The arms, a new feature each: g0 NVIDIA's guide, g0b again, g1 times the factor, ended at 1 (RTX Remix), g2 not ended, g3 a shine guide
// of 0 (on the inlay its flat mean), g4 g1 with the roughness guide in 16 bits; planted faults: f1 the factor of alpha, j1 g0 with the
// jitter's sign turned (where the wall stands), m1 g0 with the motion's; told only, where the wall slides: h0 g0 with a hit distance of 0,
// h1 the same with the motion turned. Preset F at 3840 x 2160, 2560 x 1440 and 1920 x 1080, two seeds, the wall still and sliding half a
// render pixel a frame; Default for g0 and g1 of the first: is it F, bit by bit?
//
// tests.exe judge: the measure and the bars alone, no card: made-up pictures and numbers.
// tests.exe layer <folder of nvngx_dlssd.dll>: four frames of g1 with D3D12's debug layer.
// tests.exe run <folder> <folder for the pictures> [alpha | jitter | motion | guide]: all arms and the verdict; with a word (run.ps1 -Fault):
// must be red. `alpha`: g1 is f1. `jitter`, `motion`: the sign is turned in every arm, so that j1 or m1 is the one with the right sign.
// `guide`: g3 keeps the inlay's pattern.
// Exit: 0 the controls hold (the answers are the text), 1 one does not (with a word: the one of that word), 2 setup, 3 out of time, 4 with a
// word: another control.
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <functional>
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

constexpr uint32_t FRAMES = 96;
constexpr uint32_t JUDGED_FROM = 64;
constexpr double MOST_SECONDS = 420.;
constexpr std::array<uint32_t, 3> HEIGHTS = {2160, 1440, 1080};
constexpr std::array<uint32_t, 2> SEEDS = {11, 12};
constexpr uint32_t DEFAULT = NVSDK_NGX_RayReconstruction_Hint_Render_Preset_Default;
// What is read of a square: its middle; what is judged: the middle three quarters, with room round them for the widest local mean.
constexpr uint32_t SIDE = 320;
constexpr uint32_t INNER = 288;
constexpr uint32_t EDGE = (SIDE - INNER) / 2;
constexpr size_t PIXELS = size_t{SIDE} * SIDE;
constexpr double JUDGED = double{INNER} * INNER;
constexpr size_t SQUARES = 8;   // the question's
constexpr size_t INLAY = 8;     // control 0's
constexpr size_t MEASURED = 9;  // all of these
constexpr size_t SLIDER = 9;    // the motion's control
constexpr std::array<const char*, SLIDER + 1> NAMES = {"1 WET STONE", "2 COARSER", "3 ARMOUR", "4 EDGE", "5 EVEN", "6 MATTE", "7 RANGE", "8 WATER", "9 INLAY", "10 SLIDER"};
// A square's middle on the standing wall, output pixels.
constexpr std::array<uint32_t, 2> Middle(size_t square) {
  if (square >= SQUARES) return {(square == INLAY) ? 480u : 3360u, 1080u};
  return {480 + (960 * static_cast<uint32_t>(square % 4)), 540 + (1080 * static_cast<uint32_t>(square / 4))};
}
constexpr std::array<bool, SQUARES> CAN_GAIN = {true, true, true, true, false, false, true, false};
constexpr size_t ARMOUR = 2;
// The half width of the local mean that is taken off; the edge and the even squares have none.
constexpr std::array<int, MEASURED> LOCAL = {3, 12, 3, 0, 0, 3, 3, 0, 3};
constexpr size_t AT_EDGE = 3;

enum class Guide : uint32_t {
  PLAIN,
  FACTOR,
  OPEN,
  NONE,
  ALPHA,
};
struct Arm {
  std::string name;
  Guide guide = Guide::PLAIN;
  bool fine_roughness = false;  // R16_UNORM
  float jitter_sign = 1.f;
  float motion_sign = 1.f;
  float hit_metres = 10.f;
  bool still = true;    // played where the wall stands
  bool sliding = true;  // and where it slides
};
const std::vector<Arm> ARMS = {
    {.name = "g0"},
    {.name = "g0b"},
    {.name = "g3", .guide = Guide::NONE},
    {.name = "j1", .jitter_sign = -1.f, .sliding = false},
    {.name = "m1", .motion_sign = -1.f},
    {.name = "g1", .guide = Guide::FACTOR},
    {.name = "g2", .guide = Guide::OPEN},
    {.name = "g4", .guide = Guide::FACTOR, .fine_roughness = true},
    {.name = "f1", .guide = Guide::ALPHA},
    {.name = "h0", .hit_metres = 0.f, .still = false},
    {.name = "h1", .motion_sign = -1.f, .hit_metres = 0.f, .still = false},
};

double Factor(double roughness) { return 0.15 * std::pow(1. / (roughness + 0.1), 1.5); }

// The guide's own formula (DLSS-RR Integration Guide, "Specular Albedo Calculation"), as rr_specular.hlsli RrSpecularAlbedo.
double ShineColor(double f0, double roughness, double cosine) {
  const double alpha = roughness * roughness;
  const std::array<double, 4> view = {1., cosine, cosine * cosine, cosine * cosine * cosine};
  const std::array<double, 3> width = {1., alpha, alpha * alpha * alpha};
  constexpr std::array<std::array<double, 2>, 2> M1 = {{{0.99044, -1.28514}, {1.29678, -0.755907}}};
  constexpr std::array<std::array<double, 3>, 3> M2 = {{{1., 2.92338, 59.4188}, {20.3225, -27.0302, 222.592}, {121.563, 626.13, 316.627}}};
  constexpr std::array<std::array<double, 2>, 2> M3 = {{{0.0365463, 3.32707}, {9.0632, -9.04756}}};
  constexpr std::array<std::array<double, 3>, 3> M4 = {{{1., 3.59685, -1.36772}, {9.04401, -16.3174, 9.22949}, {5.56589, 19.7886, -20.2123}}};
  const auto sum = [&](const auto& matrix, const std::array<size_t, 3>& powers) {
    double total = 0.;
    for (size_t row = 0; row < matrix.size(); ++row) {
      for (size_t column = 0; column < matrix.size(); ++column) total += matrix[row][column] * view[powers[column]] * width[row];
    }
    return total;
  };
  const double bias = sum(M1, {0, 1}) / sum(M2, {0, 1, 3});
  const double scale = sum(M3, {0, 1}) / sum(M4, {0, 2, 3});
  return std::clamp((f0 * std::max(scale, 0.)) + std::max(bias * std::min(f0 * 50., 1.), 0.), 0., 1.);
}

// pattern.hlsl Bright: the inlay's cells, from the square's middle.
bool Bright(double inside, double down) {
  const auto cell = [](double at) { return static_cast<uint32_t>((at + 192.) / 4.); };
  uint32_t bits = (cell(inside) | (cell(down) << 8)) * 0x9E3779B1u;
  bits ^= bits >> 15;
  bits *= 0x85EBCA77u;
  return ((bits ^ (bits >> 13)) & 1u) != 0u;
}

// The exact mean of the light (pattern.hlsl) that the wall shows: `inside` from the square's middle, `x` and `y` on the screen.
double Light(size_t square, double inside, double x, double y) {
  const auto ripple = [&](double period) { return std::sin(inside * 2. * std::numbers::pi / period); };
  const std::array<double, SQUARES> roughness = {0.35 + (0.2 * ripple(8.)), 0.35 + (0.2 * ripple(24.)), 0.35 + (0.2 * ripple(8.)), inside < 0. ? 0.05 : 0.4, 0.3, 0.9, 0.202 + (0.118 * ripple(8.)), 0.03};
  constexpr std::array<double, SQUARES> F0 = {0.04, 0.04, 0.9, 0.04, 0.04, 0.04, 0.04, 0.02};
  const std::array<double, SQUARES> matte = {0.2, 0.2, 0., 0.2, 0.2, 0.25 + (0.15 * ripple(8.)), 0.2, 0.};
  const double slope = std::tan(std::numbers::pi / 6.) / 1080.;
  const double across = (x - 1920.) * slope;
  const double down = (y - 1080.) * slope;
  const double cosine = 1. / std::sqrt(1. + (across * across) + (down * down));
  if (square == INLAY) return 8. * ShineColor(Bright(inside, y - 1080.) ? 0.9 : 0.2, 0.35, cosine);
  const double width = 40. * ((0.5 * roughness[square] * roughness[square]) + 0.002);
  const double shine = ShineColor(F0[square], roughness[square], cosine);
  return (matte[square] * (1. - std::exp(-8.))) + (shine * 8. * (1. + (0.9 * std::exp(-0.5 * width * width) * std::sin(40. * std::atan(across)))));
}

// The truth of the judged frames at the output pixels' middles; the squares' pixels one square behind the other. Only frames in which the
// wall has slid by whole output pixels are judged, so that nothing has to be resampled.
struct Truth {
  std::vector<uint32_t> frames;
  std::vector<uint32_t> slid;                // output pixels, of each
  std::vector<std::vector<float>> pictures;  // of each; one for all where the wall stands still
  std::vector<float> mean;
  [[nodiscard]] const std::vector<float>& Of(size_t judged) const { return pictures[std::min(judged, pictures.size() - 1)]; }
};
Truth MakeTruth(uint32_t render_width, bool slides) {
  Truth truth;
  // Half a render pixel a frame: 1/2 output pixel at 3840, 3/4 at 2560, 1 at 1920.
  const uint32_t quarters = slides ? (2 * tw_rr::OUTPUT_WIDTH) / render_width : 0;
  for (uint32_t frame = JUDGED_FROM; frame < FRAMES; ++frame) {
    if ((frame * quarters) % 4 != 0) continue;
    truth.frames.push_back(frame);
    truth.slid.push_back(frame * quarters / 4);
  }
  truth.mean.assign(MEASURED * PIXELS, 0.f);
  for (size_t judged = 0; judged < (slides ? truth.frames.size() : 1); ++judged) {
    std::vector<float>& picture = truth.pictures.emplace_back(MEASURED * PIXELS);
    for (size_t at = 0; at < picture.size(); ++at) {
      const size_t square = at / PIXELS;
      const double inside = static_cast<double>(at % SIDE) + 0.5 - (SIDE / 2);
      const double down = static_cast<double>((at % PIXELS) / SIDE) + 0.5 - (SIDE / 2);
      const auto [x, y] = Middle(square);
      picture[at] = static_cast<float>(Light(square, inside, x + inside + truth.slid[judged], y + down));
    }
  }
  for (const std::vector<float>& picture : truth.pictures) {
    for (size_t at = 0; at < picture.size(); ++at) truth.mean[at] += picture[at] / static_cast<float>(truth.pictures.size());
  }
  return truth;
}

// What an arm's judged frames are off the truth, pixel by pixel. [OURS] The noise is the spread of that and not of the value: a sliding wall
// moves under the light, so its truth changes from frame to frame. Still it is the same number.
struct Errors {
  std::vector<double> sum = std::vector<double>(MEASURED * PIXELS);
  std::vector<double> squares = std::vector<double>(MEASURED * PIXELS);
  size_t frames = 0;
  void Add(const std::vector<float>& truth, const std::function<double(size_t)>& value) {
    for (size_t at = 0; at < sum.size(); ++at) {
      const double off = value(at) - truth[at];
      sum[at] += off;
      squares[at] += off * off;
    }
    ++frames;
  }
};
struct Numbers {
  double detail = 0.;  // the detail's error, 0 none
  double level = 0.;   // how far the brightness is off
  double noise = 0.;
};
using PerSquare = std::array<Numbers, MEASURED>;

// The root mean square over the judged pixels of `picture` less its local mean, 2 x `half` + 1 pixels wide (0: nothing is taken off).
double Detail(const std::vector<double>& picture, int half) {
  constexpr size_t ROW = SIDE + 1;
  std::vector<double> corner(ROW * ROW);  // the sum of all above and to the left
  for (size_t y = 0; y < SIDE; ++y) {
    for (size_t x = 0; x < SIDE; ++x) corner[((y + 1) * ROW) + x + 1] = picture[(y * SIDE) + x] + corner[(y * ROW) + x + 1] + corner[((y + 1) * ROW) + x] - corner[(y * ROW) + x];
  }
  double sum = 0.;
  for (size_t y = EDGE; y < SIDE - EDGE; ++y) {
    for (size_t x = EDGE; x < SIDE - EDGE; ++x) {
      double off = picture[(y * SIDE) + x];
      if (half > 0) {
        const size_t top = (y - half) * ROW;
        const size_t bottom = (y + half + 1) * ROW;
        const size_t left = x - half;
        const size_t right = x + half + 1;
        off -= (corner[bottom + right] - corner[bottom + left] - corner[top + right] + corner[top + left]) / (((2. * half) + 1.) * ((2. * half) + 1.));
      }
      sum += off * off;
    }
  }
  return std::sqrt(sum / JUDGED);
}

bool Judged(size_t pixel) {
  const size_t x = pixel % SIDE;
  const size_t y = pixel / SIDE;
  return x >= EDGE && x < SIDE - EDGE && y >= EDGE && y < SIDE - EDGE;
}

PerSquare Measure(const Errors& errors, const Truth& truth) {
  PerSquare numbers;
  const auto frames = static_cast<double>(errors.frames);
  for (size_t square = 0; square < MEASURED; ++square) {
    std::vector<double> off(PIXELS);
    std::vector<double> right(PIXELS);
    double off_sum = 0.;
    double right_sum = 0.;
    double spread = 0.;
    std::array<double, 2> edge = {};  // the truth on both sides
    double edge_squares = 0.;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const size_t at = (square * PIXELS) + pixel;
      off[pixel] = errors.sum[at] / frames;
      right[pixel] = truth.mean[at];
      const size_t x = pixel % SIDE;
      if (!Judged(pixel)) continue;
      off_sum += off[pixel];
      right_sum += right[pixel];
      spread += std::max((errors.squares[at] / frames) - (off[pixel] * off[pixel]), 0.);
      if (x < (SIDE / 2) - 12 || x >= (SIDE / 2) + 12) continue;
      edge[x < SIDE / 2 ? 0 : 1] += right[pixel] / (12. * INNER);
      edge_squares += off[pixel] * off[pixel] / (24. * INNER);
    }
    const double shown = (right_sum + off_sum) / JUDGED;
    numbers[square].level = std::abs(off_sum / right_sum);
    numbers[square].noise = std::sqrt(spread / JUDGED) / shown;
    if (LOCAL[square] > 0) {
      numbers[square].detail = Detail(off, LOCAL[square]) / Detail(right, LOCAL[square]);
    } else if (square == AT_EDGE) {
      numbers[square].detail = std::sqrt(edge_squares) / std::abs(edge[0] - edge[1]);
    } else {
      numbers[square].detail = Detail(off, 0) / (right_sum / JUDGED);
    }
  }
  return numbers;
}

// One preset, size, seed and motion.
struct Set {
  std::string title;
  bool slides = false;
  std::map<std::string, PerSquare> arms;
  std::map<std::string, double> slide;  // SLIDER's mean error against its clean slide
  bool twice_the_same = false;          // g0 and g0b, every bit
};

// [OURS] What a control takes away must make it worse by a tenth at least.
bool Worse(const Set& set, const std::string& what, double without, double plain) {
  const bool worse = plain > 0. && without >= 1.10 * plain;
  std::printf("%s %s, control: %s: %.4f, as it is %.4f (at least a tenth worse)\n", worse ? "ok  " : "FAIL", set.title.c_str(), what.c_str(), without, plain);
  return worse;
}
// Bar 0b: the library takes the shine's detail from the shine guide.
bool ReadsGuide(const Set& set) {
  return Worse(set, std::format("0b, without its pattern in the shine guide the detail of {} is worse", NAMES[INLAY]), set.arms.at("g3")[INLAY].detail, set.arms.at("g0")[INLAY].detail);
}
// Bar 0 of one set.
bool Sees(const Set& set) {
  std::printf("%s %s, control: 0a, the same arm twice gives the same bits\n", set.twice_the_same ? "ok  " : "FAIL", set.title.c_str());
  return ReadsGuide(set) && set.twice_the_same;
}

// The signs the library gets are right. A wrong sign would only blur every arm alike and still look like an answer. The jitter's on ARMOUR
// where it stands; the motion's on SLIDER: a reflection has a motion of its own (DLSS-RR Integration Guide 3.4.8), so metal can't tell it.
bool JitterHolds(const Set& set) {
  return Worse(set, std::format("the jitter turned makes the detail of {} worse", NAMES[ARMOUR]), set.arms.at("j1")[ARMOUR].detail, set.arms.at("g0")[ARMOUR].detail);
}
bool MotionHolds(const Set& set) {
  return Worse(set, std::format("the motion turned makes {} worse", NAMES[SLIDER]), set.slide.at("m1"), set.slide.at("g0"));
}
bool SignsHold(const Set& set) {
  const bool jitter = set.slides || JitterHolds(set);
  return MotionHolds(set) && jitter;
}

struct Verdict {
  bool fault_seen = false;
  std::array<bool, SQUARES> gain = {};
  std::array<bool, SQUARES> harm = {};
  std::string answer;
};
// The brief's bars 1 to 4 on all sets of preset F.
Verdict Judge(std::span<const Set> sets) {
  Verdict verdict;
  verdict.gain.fill(true);
  std::string gains;
  std::string harms;
  std::string still_gains;  // told only: where the wall stands, ARMOUR's trail is not in it
  for (size_t square = 0; square < SQUARES; ++square) {
    bool still_gain = true;
    for (const Set& set : sets) {
      const Numbers& plain = set.arms.at("g0")[square];
      const Numbers& factor = set.arms.at("g1")[square];
      const Numbers& fault = set.arms.at("f1")[square];
      verdict.gain[square] = verdict.gain[square] && factor.detail <= 0.95 * plain.detail;
      still_gain = still_gain && (set.slides || factor.detail <= 0.95 * plain.detail);
      verdict.harm[square] = verdict.harm[square] || factor.detail > 1.02 * plain.detail || factor.level > plain.level + 0.02 || factor.noise > 1.05 * plain.noise;
      // Bar 2's step is 5 %.
      verdict.fault_seen = verdict.fault_seen || std::abs(fault.detail - factor.detail) > 0.05 * factor.detail || std::abs(fault.level - factor.level) > 0.05
                           || std::abs(fault.noise - factor.noise) > 0.05 * factor.noise;
      std::printf("     %s, %s:", set.title.c_str(), NAMES[square]);
      for (const char* name : {"g0", "g1", "g2", "g4", "f1"}) {
        const Numbers& numbers = set.arms.at(name)[square];
        std::printf("  %s %.3f %.3f %.4f", name, numbers.detail, numbers.level, numbers.noise);
      }
      std::printf("%s\n", set.arms.at("g4")[square].detail < 0.98 * factor.detail ? "  (16 bits of roughness are better)" : "");
    }
    if (verdict.gain[square]) gains += std::format("{}{}", gains.empty() ? "" : ", ", NAMES[square]);
    if (still_gain) still_gains += std::format("{}{}", still_gains.empty() ? "" : ", ", NAMES[square]);
    if (verdict.harm[square]) harms += std::format("{}{}", harms.empty() ? "" : ", ", NAMES[square]);
  }
  std::printf("  (error of the detail, of the brightness, noise)\n  gain in: %s\n  gain in, the standing sets alone: %s\n  harm in: %s\n", gains.empty() ? "none" : gains.c_str(), still_gains.empty() ? "none" : still_gains.c_str(), harms.empty() ? "none" : harms.c_str());
  std::printf("%s control: 1, the factor of alpha is told from the factor of the roughness\n", verdict.fault_seen ? "ok  " : "FAIL");
  bool gained = false;
  for (size_t square = 0; square < SQUARES; ++square) gained = gained || (CAN_GAIN[square] && verdict.gain[square]);
  verdict.answer = !gained ? "no gain" : harms.empty() ? "gain, no harm"
                                                       : "gain and harm";
  return verdict;
}

// Bar 1's other half: the shine guide's factor as the library got it, for a shine colour of 1.
constexpr std::array<double, 5> PROBED = {0., 0.0842, 0.15, 0.5, 1.};
constexpr std::array<double, 5> FACTORS = {4.743, 1.897, 1.200, 0.323, 0.130};  // the brief's (nums.py)

// R11G11B10_FLOAT's red and blue: five bits of exponent, six and five of the number.
std::array<double, 2> RedAndBlue(uint32_t texel) {
  const auto value = [](uint32_t bits, uint32_t digits) {
    const uint32_t exponent = bits >> digits;
    const double part = static_cast<double>(bits & ((1u << digits) - 1u)) / static_cast<double>(1u << digits);
    return exponent == 0 ? std::ldexp(part, -14) : std::ldexp(1. + part, static_cast<int>(exponent) - 15);
  };
  return {value(texel & 0x7FFu, 6), value(texel >> 22, 5)};
}
bool Holds(const std::string& title, const std::array<uint32_t, 5>& texels, const std::array<double, 5>& right) {
  bool holds = true;
  std::string text;
  for (size_t index = 0; index < texels.size(); ++index) {
    const auto [red, blue] = RedAndBlue(texels[index]);
    const double step = std::ldexp(1., std::ilogb(right[index]));
    holds = holds && std::abs(red - right[index]) <= step / 64. && std::abs(blue - right[index]) <= step / 32.;
    text += std::format(" {:.4f} ({:.4f})", red, right[index]);
  }
  std::printf("     %s: the guide at roughness 0 .0842 .15 .5 1:%s: %s\n", title.c_str(), text.c_str(), holds ? "right" : "wrong");
  return holds;
}

bool Told(bool right, const std::string& what) {
  std::printf("%s %s\n", right ? "ok  " : "FAIL", what.c_str());
  return right;
}

int JudgeTheJudge() {
  bool right = true;
  for (size_t index = 0; index < PROBED.size(); ++index) right = Told(std::abs(Factor(PROBED[index]) - FACTORS[index]) < 0.0006, std::format("the factor at {}: {:.4f}", PROBED[index], Factor(PROBED[index]))) && right;
  // N\x70\nums.py's guide().
  for (const std::array<double, 4>& known : {std::array{0.04, 0.15, 1., 0.0411092}, std::array{0.04, 0.5, 0.7, 0.0403681}, std::array{0.9, 0.25, 0.7, 0.8969180}, std::array{0.02, 0.03, 0.8, 0.0207305}}) {
    right = Told(std::abs(ShineColor(known[0], known[1], known[2]) - known[3]) < 1e-6, std::format("the shine's colour {:.7f}", ShineColor(known[0], known[1], known[2]))) && right;
  }
  // 0x3C0: 1 in red (15 << 6); 0x1E0: 1 in blue (15 << 5).
  right = Told(RedAndBlue(0x3C0u | (0x1E0u << 22)) == std::array{1., 1.} && RedAndBlue(0x3A0u | (0x1F0u << 22)) == std::array{0.75, 1.5}, "R11G11B10_FLOAT read") && right;

  for (const auto& [row, known] : {std::pair{0, "0001001111101111"}, std::pair{1, "1101001010001110"}}) {
    std::string cells;
    for (int column = 0; column < 16; ++column) cells += Bright((4. * column) - 190., (4. * row) - 190.) ? '1' : '0';
    right = Told(cells == known, std::format("the inlay's row {}: {}", row, cells)) && right;
  }

  // The measure: a picture that is off by a known part of its detail, of its brightness, or that flickers by a known part of it.
  for (const auto& [width, slides, judged, last] : {std::tuple{3840u, false, size_t{32}, 0u}, std::tuple{3840u, true, size_t{16}, 47u}, std::tuple{2560u, true, size_t{8}, 69u}, std::tuple{1920u, true, size_t{32}, 95u}}) {
    const Truth truth = MakeTruth(width, slides);
    const std::string title = std::format("{} pixels wide, {}", width, slides ? "sliding" : "still");
    right = Told(truth.frames.size() == judged && truth.slid.back() == last, std::format("{}: {} judged frames, slid by {} at the last", title, truth.frames.size(), truth.slid.back())) && right;
    std::array<double, MEASURED> mean = {};
    for (size_t at = 0; at < truth.mean.size(); ++at) {
      if (Judged(at % PIXELS)) mean[at / PIXELS] += truth.mean[at] / JUDGED;
    }
    Errors faded;
    Errors lifted;
    Errors flickering;
    for (size_t frame = 0; frame < truth.frames.size(); ++frame) {
      const std::vector<float>& shown = truth.Of(frame);
      faded.Add(shown, [&](size_t at) { return shown[at] - (0.3 * truth.mean[at]); });
      lifted.Add(shown, [&](size_t at) { return shown[at] + (0.1 * mean[at / PIXELS]); });
      flickering.Add(shown, [&](size_t at) { return shown[at] + ((frame % 2 == 0 ? 0.05 : -0.05) * mean[at / PIXELS]); });
    }
    const std::array<PerSquare, 3> measured = {Measure(faded, truth), Measure(lifted, truth), Measure(flickering, truth)};
    for (size_t square = 0; square < MEASURED; ++square) {
      const Numbers& fade = measured[0][square];
      const Numbers& lift = measured[1][square];
      const Numbers& flicker = measured[2][square];
      // At the edge the lost brightness counts too, over the step; the even squares know no detail, only how far they are off.
      const bool details = LOCAL[square] > 0 ? (std::abs(fade.detail - 0.3) < 1e-4 && lift.detail < 1e-4) : (fade.detail > 0.29 && lift.detail > 0.09);
      right = Told(details && std::abs(fade.level - 0.3) < 1e-4 && fade.noise < 1e-4 && std::abs(lift.level - 0.1) < 1e-4 && flicker.detail < 1e-4 && flicker.level < 1e-4 && std::abs(flicker.noise - 0.05) < 1e-4,
                   std::format("{}, {}: 30 % faded {:.3f} {:.3f} {:.3f}, 10 % brighter {:.3f} {:.3f} {:.3f}, 5 % flicker {:.3f} {:.3f} {:.3f}", title, NAMES[square], fade.detail, fade.level, fade.noise, lift.detail,
                               lift.level, lift.noise, flicker.detail, flicker.level, flicker.noise))
              && right;
    }
  }

  // The bars, on made-up numbers.
  const auto made = [](const std::function<void(Set*, size_t)>& change) {
    std::vector<Set> sets(12);
    for (size_t index = 0; index < sets.size(); ++index) {
      sets[index].title = std::format("set {}", index);
      sets[index].slides = index % 2 == 1;
      sets[index].twice_the_same = true;
      sets[index].slide = {{"g0", 0.03}, {"m1", 0.06}};
      for (const auto& [name, detail] : {std::pair{"g0", 0.5}, std::pair{"g0b", 0.5}, std::pair{"g3", 0.7}, std::pair{"j1", 0.6}, std::pair{"m1", 0.6}, std::pair{"g1", 0.495}, std::pair{"g2", 0.495}, std::pair{"g4", 0.495}, std::pair{"f1", 0.6}}) {
        sets[index].arms[name].fill({.detail = detail, .level = 0.01, .noise = 0.02});
      }
      if (sets[index].slides) sets[index].arms.erase("j1");
      change(&sets[index], index);
    }
    return sets;
  };
  struct Case {
    std::string name;
    std::function<void(Set*, size_t)> change;
    bool sees = true;
    bool signs = true;
    bool fault_seen = true;
    std::string answer;
  };
  const std::vector<Case> cases = {
      {.name = "one hundredth better is no gain", .change = [](Set*, size_t) {}, .answer = "no gain"},
      {.name = "a tenth better in ARMOUR", .change = [](Set* set, size_t) { set->arms["g1"][ARMOUR].detail = 0.45; }, .answer = "gain, no harm"},
      {.name = "a tenth better in ARMOUR, but in one set not", .change = [](Set* set, size_t index) { set->arms["g1"][ARMOUR].detail = (index == 7) ? 0.48 : 0.45; }, .answer = "no gain"},
      {.name = "better in MATTE alone, where there is nothing to gain", .change = [](Set* set, size_t) { set->arms["g1"][5].detail = 0.4; }, .answer = "no gain"},
      {.name = "better in ARMOUR, 3 hundredths brighter in MATTE in one set", .change = [](Set* set, size_t index) { set->arms["g1"][ARMOUR].detail = 0.45; set->arms["g1"][5].level = (index == 3) ? 0.04 : 0.01; }, .answer = "gain and harm"},
      {.name = "better in ARMOUR, noisier in WATER in one set", .change = [](Set* set, size_t index) { set->arms["g1"][ARMOUR].detail = 0.45; set->arms["g1"][7].noise = (index == 5) ? 0.0212 : 0.02; }, .answer = "gain and harm"},
      {.name = "better in ARMOUR, less detail in EVEN in one set", .change = [](Set* set, size_t index) { set->arms["g1"][ARMOUR].detail = 0.45; set->arms["g1"][4].detail = (index == 0) ? 0.511 : 0.5; }, .answer = "gain and harm"},
      {.name = "a library that does not read the guide", .change = [](Set* set, size_t) { set->arms["g3"] = set->arms["g1"] = set->arms["f1"] = set->arms["g0"]; }, .sees = false, .fault_seen = false, .answer = "no gain"},
      {.name = "one that is never the same twice", .change = [](Set* set, size_t index) { set->twice_the_same = index != 6; }, .sees = false, .answer = "no gain"},
      {.name = "the inlay as good without its pattern, the rest worse", .change = [](Set* set, size_t index) { set->arms["g3"][INLAY].detail = (index == 9) ? 0.54 : 0.7; }, .sees = false, .answer = "no gain"},
      {.name = "the inlay alone worse without its pattern", .change = [](Set* set, size_t) { set->arms["g3"] = set->arms["g0"]; set->arms["g3"][INLAY].detail = 0.56; }, .answer = "no gain"},
      {.name = "arms that were never measured", .change = [](Set* set, size_t) { set->arms["g3"][INLAY] = set->arms["g0"][INLAY] = {}; set->slide = {{"g0", 0.}, {"m1", 0.}}; }, .sees = false, .signs = false, .answer = "no gain"},
      {.name = "the jitter's sign wrong in one set", .change = [](Set* set, size_t index) { set->arms["j1"][ARMOUR].detail = (index == 2) ? 0.4 : 0.6; }, .signs = false, .answer = "no gain"},
      {.name = "a turned jitter unseen on the sliding wall alone", .change = [](Set* set, size_t) { if (set->slides) set->arms["j1"] = set->arms["g0"]; }, .answer = "no gain"},
      {.name = "a motion that nobody reads", .change = [](Set* set, size_t) { set->slide["m1"] = set->slide["g0"]; }, .signs = false, .answer = "no gain"},
      {.name = "a turned motion unseen on ARMOUR alone", .change = [](Set* set, size_t) { set->arms["m1"] = set->arms["g0"]; }, .answer = "no gain"},
      {.name = "a factor of alpha that nobody sees", .change = [](Set* set, size_t) { set->arms["f1"] = set->arms["g1"]; }, .fault_seen = false, .answer = "no gain"},
  };
  for (const Case& made_up : cases) {
    const std::vector<Set> sets = made(made_up.change);
    bool sees = true;
    bool signs = true;
    for (const Set& set : sets) {
      sees = Sees(set) && sees;
      signs = SignsHold(set) && signs;
    }
    const Verdict verdict = Judge(sets);
    right = Told(sees == made_up.sees && signs == made_up.signs && verdict.fault_seen == made_up.fault_seen && verdict.answer == made_up.answer, std::format("the judge on \"{}\": {}{}{}{}", made_up.name, verdict.answer, sees ? "" : ", blind", signs ? "" : ", a sign is wrong", verdict.fault_seen ? "" : ", the planted fault unseen")) && right;
  }
  std::puts(right ? "PASS: the judge, no card" : "FAIL: the judge");
  return right ? 0 : 1;
}

struct Constants {
  std::array<uint32_t, 2> size;
  std::array<float, 2> jitter;
  uint32_t frame;
  uint32_t seed;
  float slide;
  Guide guide;
  float roughness_steps;
  uint32_t probe;
  float motion_sign;
  float hit_metres;
};
tw_rr::Feature FeatureOf(uint32_t preset, uint32_t height, const Arm& arm) {
  return {.preset = preset, .width = height * 16 / 9, .height = height, .roughness = arm.fine_roughness ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM};
}
bool Show(tw_rr::Library* library, const tw_rr::Feature& feature, const Arm& arm, uint32_t seed, bool slides, bool probe, uint32_t frame, std::span<const Box> boxes) {
  const Constants constants = {.size = {feature.width, feature.height},
                               .jitter = tw_rr::Jitter(frame),
                               .frame = frame,
                               .seed = seed,
                               .slide = slides ? 0.5f : 0.f,
                               .guide = arm.guide,
                               .roughness_steps = arm.fine_roughness ? 65535.f : 255.f,
                               .probe = probe ? 1u : 0u,
                               .motion_sign = arm.motion_sign,
                               .hit_metres = arm.hit_metres};
  return library->Frame(constants, {arm.jitter_sign * constants.jitter[0], arm.jitter_sign * constants.jitter[1]}, tw_rr::Extra::HIT_DISTANCE, false, boxes);
}

// The shine guide in the middles of the squares 1 to 5, read back from the library's own input.
bool Probe(tw_rr::Library* library, const Arm& arm, std::array<uint32_t, 5>* texels) {
  const tw_rr::Feature feature = FeatureOf(NVSDK_NGX_RayReconstruction_Hint_Render_Preset_F, tw_rr::OUTPUT_HEIGHT, arm);
  if (!library->Make(feature) || !Show(library, feature, arm, 1, false, true, 0, {})) return false;
  for (uint32_t square = 0; square < texels->size(); ++square) {
    std::vector<uint32_t> read;
    if (!library->ReadPlane(tw_rr::SPECULAR_ALBEDO, {.left = 480 + (960 * (square % 4)), .top = 540 + (1080 * (square / 4)), .width = 64, .height = 1}, &read)) return false;
    (*texels)[square] = read[0];
  }
  return true;
}

// One arm on a new feature. `slide`: SLIDER's mean error (Set). `hash`: of the squares read in every judged frame and of the whole last one.
bool Play(tw_rr::Library* library, const tw_rr::Feature& feature, const Arm& arm, uint32_t seed, bool slides, const Truth& truth, Errors* errors, double* slide, uint64_t* hash) {
  if (!library->Make(feature)) return false;
  const std::vector<float>& values = tw_rr::HalfValues();
  *hash = 0x9E3779B97F4A7C15ull;
  double slide_error = 0.;
  double slide_light = 0.;
  size_t judged = 0;
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    if (judged == truth.frames.size() || truth.frames[judged] != frame) {
      if (!Show(library, feature, arm, seed, slides, false, frame, {})) return false;
      continue;
    }
    const bool whole = judged + 1 == truth.frames.size();
    std::array<Box, SLIDER + 1> boxes = {};
    for (size_t square = 0; square < boxes.size(); ++square) {
      const auto [x, y] = Middle(square);
      boxes[square] = {.left = x - (SIDE / 2) + truth.slid[judged], .top = y - (SIDE / 2), .width = SIDE, .height = SIDE};
    }
    const std::array<Box, 1> all = {};
    const std::span<const Box> read = whole ? std::span<const Box>(all) : std::span<const Box>(boxes);
    if (!Show(library, feature, arm, seed, slides, false, frame, read)) return false;
    const std::span<const tw_rr::HalfTexel> texels = library->Texels(read);
    for (const tw_rr::HalfTexel& texel : texels) *hash = ((*hash ^ std::bit_cast<uint64_t>(texel)) * 0xD6E8FEB86659FD93ull) ^ (*hash >> 29);
    // `at`: the boxes' pixels one behind the other.
    const auto texel_at = [&](size_t at) -> const tw_rr::HalfTexel& {
      const Box& box = boxes[at / PIXELS];
      return texels[whole ? ((box.top + ((at % PIXELS) / SIDE)) * size_t{tw_rr::OUTPUT_WIDTH}) + box.left + (at % SIDE) : at];
    };
    errors->Add(truth.Of(judged), [&](size_t at) {
      const tw_rr::HalfTexel& texel = texel_at(at);
      return (double{values[texel[0]]} + values[texel[1]] + values[texel[2]]) / 3.;
    });
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (!Judged(pixel)) continue;
      const tw_rr::HalfTexel& texel = texel_at((SLIDER * PIXELS) + pixel);
      for (size_t part = 0; part < 3; ++part) {
        const double right = tw_rr::CleanSlide(boxes[SLIDER].left + static_cast<uint32_t>(pixel % SIDE), frame, part);
        slide_error += std::abs(double{values[texel[part]]} - right);
        slide_light += right;
      }
    }
    ++judged;
  }
  *slide = slide_error / slide_light;
  return true;
}

// The squares 1, 3, 4, 7 and 9, a row each: g0, g1 and the truth, means of the judged frames.
bool Save(const std::filesystem::path& path, const Truth& truth, const Errors& plain, const Errors& factor) {
  std::vector<std::vector<std::array<float, 3>>> pictures;
  for (const size_t square : {size_t{0}, ARMOUR, AT_EDGE, size_t{6}, INLAY}) {
    for (const Errors* errors : {&plain, &factor, static_cast<const Errors*>(nullptr)}) {
      std::vector<std::array<float, 3>>& picture = pictures.emplace_back(PIXELS);
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const size_t at = (square * PIXELS) + pixel;
        picture[pixel].fill(truth.mean[at] + (errors == nullptr ? 0.f : static_cast<float>(errors->sum[at] / static_cast<double>(errors->frames))));
      }
    }
  }
  return tw_rr::SavePictures(path, SIDE, SIDE, 3, pictures);
}

int RunAll(const std::filesystem::path& folder, const std::filesystem::path& out, std::wstring_view fault) {
  constexpr uint32_t F = NVSDK_NGX_RayReconstruction_Hint_Render_Preset_F;
  const bool alpha = fault == L"alpha";
  std::vector<Arm> arms = ARMS;
  for (Arm& arm : arms) {
    if (fault == L"jitter") arm.jitter_sign = -arm.jitter_sign;
    if (fault == L"motion") arm.motion_sign = -arm.motion_sign;
    if (fault == L"guide" && arm.name == "g3") arm.guide = Guide::PLAIN;
  }
  std::map<std::pair<uint32_t, bool>, Truth> truths;  // before the card's time starts
  if (!alpha) {
    for (const uint32_t height : (fault.empty() ? std::span(HEIGHTS) : std::span(HEIGHTS).first(1))) {
      for (const bool slides : {false, true}) truths[{height, slides}] = MakeTruth(height * 16 / 9, slides);
    }
  }
  tw_rr::Library library;
  if (!library.Start(folder.wstring(), std::span(RR_PATTERN), false)) return 2;
  const auto start = std::chrono::steady_clock::now();
  const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };

  // The read-back. In 16 bits the roughnesses are the brief's own; in 8 the factor is that of the step the guide holds.
  std::array<double, 5> in_8_bits = {};
  for (size_t index = 0; index < PROBED.size(); ++index) in_8_bits[index] = std::min(Factor(std::round(PROBED[index] * 255.) / 255.), 1.);
  std::array<uint32_t, 5> remix = {};
  std::array<uint32_t, 5> open = {};
  std::array<uint32_t, 5> of_alpha = {};
  if (!Probe(&library, {.guide = alpha ? Guide::ALPHA : Guide::FACTOR}, &remix) || !Probe(&library, {.guide = Guide::OPEN, .fine_roughness = true}, &open)
      || !Probe(&library, {.guide = Guide::ALPHA}, &of_alpha)) {
    return 2;
  }
  std::printf("the library: %ls\n", tw_rr::Library::LoadedFile().c_str());
  bool controls = Told(Holds("g1", remix, in_8_bits), "control: 1, g1's guide holds the factor, ended at 1");
  controls = Told(Holds("g2, 16 bits of roughness", open, FACTORS), "control: 1, not ended it holds the brief's five numbers") && controls;
  controls = Told(!Holds("f1", of_alpha, in_8_bits), "control: 1, the factor of alpha is wrong there") && controls;
  if (!controls) {
    std::puts("FAIL: a control is red, no word about the factor");
    return (fault.empty() || alpha) ? 1 : 4;
  }
  if (alpha) {
    std::puts("The planted fault is not seen.");
    return 0;
  }

  double longest = 0.;
  size_t all = 2;  // Default's
  for (const Arm& arm : arms) all += HEIGHTS.size() * SEEDS.size() * ((arm.still ? 1 : 0) + (arm.sliding ? 1 : 0));
  const auto play = [&](uint32_t preset, uint32_t height, const Arm& arm, uint32_t seed, bool slides, Errors* errors, double* slide, uint64_t* hash) {
    const double before = seconds();
    if (before + longest > MOST_SECONDS) {
      std::printf("NO ANSWER: stopped after %.0f s, the bound is %.0f s\n", before, MOST_SECONDS);
      return 3;
    }
    if (!Play(&library, FeatureOf(preset, height, arm), arm, seed, slides, truths.at({height, slides}), errors, slide, hash)) return 2;
    if (longest == 0.) std::printf("one arm of %u frames: %.1f s, all %zu: about %.0f s\n", FRAMES, seconds() - before, all, static_cast<double>(all) * (seconds() - before));
    longest = std::max(longest, seconds() - before);
    return 0;
  };
  if (!fault.empty()) {
    const bool slides = fault == L"motion";
    Set set = {.title = std::format("preset F, 2160 lines, seed {}, {}, the fault planted", SEEDS[0], slides ? "sliding" : "still"), .slides = slides};
    for (const Arm& arm : arms) {
      if (arm.name != "g0" && arm.name != (slides ? "m1" : fault == L"jitter" ? "j1"
                                                                              : "g3")) continue;
      Errors errors;
      uint64_t hash = 0;
      if (const int stopped = play(F, 2160, arm, SEEDS[0], slides, &errors, &set.slide[arm.name], &hash); stopped != 0) return stopped;
      set.arms[arm.name] = Measure(errors, truths.at({2160, slides}));
    }
    const bool holds = slides ? MotionHolds(set) : fault == L"jitter" ? JitterHolds(set)
                                                                      : ReadsGuide(set);
    return holds ? 0 : 1;
  }
  std::vector<Set> sets;
  bool sees = true;
  bool signs = true;
  std::map<std::string, uint64_t> first;  // the hashes of the first set
  for (const uint32_t height : HEIGHTS) {
    for (const uint32_t seed : SEEDS) {
      for (const bool slides : {false, true}) {
        Set& set = sets.emplace_back();
        set.title = std::format("preset F, {} lines, seed {}, {}", height, seed, slides ? "sliding" : "still");
        set.slides = slides;
        std::map<std::string, uint64_t> hashes;
        std::map<std::string, Errors> kept;
        const Truth& truth = truths.at({height, slides});
        for (const Arm& arm : arms) {
          if (!(slides ? arm.sliding : arm.still)) continue;
          Errors errors;
          if (const int stopped = play(F, height, arm, seed, slides, &errors, &set.slide[arm.name], &hashes[arm.name]); stopped != 0) return stopped;
          set.arms[arm.name] = Measure(errors, truth);
          if (arm.name == "g0" || arm.name == "g1") kept[arm.name] = std::move(errors);
        }
        set.twice_the_same = hashes["g0"] == hashes["g0b"];
        // A blind set does not end the run: the other ones tell where it is blind.
        sees = Sees(set) && sees;
        signs = SignsHold(set) && signs;
        if (slides) {
          std::printf("     %s, told of %s: detail's error %.4f, the motion turned %.4f; a hit distance of 0 %.4f, the motion turned too %.4f\n", set.title.c_str(), NAMES[ARMOUR], set.arms.at("g0")[ARMOUR].detail,
                      set.arms.at("m1")[ARMOUR].detail, set.arms.at("h0")[ARMOUR].detail, set.arms.at("h1")[ARMOUR].detail);
        }
        if (first.empty()) first = hashes;
        if (!Save(out / std::format("squares_1_3_4_7_9_{}_{}_{}.bmp", height, seed, slides ? "sliding" : "still"), truth, kept["g0"], kept["g1"])) return 2;
      }
    }
  }
  bool same = true;
  for (const Arm& arm : arms) {
    if (arm.name != "g0" && arm.name != "g1") continue;
    Errors errors;
    double slide = 0.;
    uint64_t hash = 0;
    if (const int stopped = play(DEFAULT, 2160, arm, SEEDS[0], false, &errors, &slide, &hash); stopped != 0) return stopped;
    same = same && hash == first[arm.name];
  }
  const Verdict verdict = Judge(sets);
  std::printf("preset Default is F bit by bit (3840 x 2160, still, seed %u): %s\n", SEEDS[0], same ? "yes" : "no");
  const bool holds = verdict.fault_seen && signs && sees;
  std::printf("%s (%.0f s, %.1f GB): with preset F the factor brings: %s\n", holds ? "PASS: the controls hold" : "FAIL: a control is red, no word about the factor; the numbers", seconds(), tw_test::PrivateGb(true), verdict.answer.c_str());
  return holds ? 0 : 1;
}

int Layer(const std::filesystem::path& folder) {
  tw_rr::Library library;
  const Arm arm = {.guide = Guide::FACTOR};
  const tw_rr::Feature feature = FeatureOf(NVSDK_NGX_RayReconstruction_Hint_Render_Preset_F, 1440, arm);
  if (!library.Start(folder.wstring(), std::span(RR_PATTERN), true) || !library.Make(feature)) return 2;
  for (uint32_t frame = 0; frame < 4; ++frame) {
    if (!Show(&library, feature, arm, 1, true, false, frame, std::array{Box{}})) return 2;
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
  constexpr std::array<std::wstring_view, 4> FAULTS = {L"alpha", L"jitter", L"motion", L"guide"};
  if (what == L"run" && (argc == 4 || (argc == 5 && std::ranges::find(FAULTS, argv[4]) != FAULTS.end()))) {
    return RunAll(argv[2], argv[3], argc == 5 ? argv[4] : L"");
  }
  std::puts("tests.exe judge | layer <folder of nvngx_dlssd.dll> | run <that folder> <folder for the pictures> [alpha | jitter | motion | guide]");
  return 2;
}
