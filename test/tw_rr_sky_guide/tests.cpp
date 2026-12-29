/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What does Ray Reconstruction make of the sky's colour guide? NVIDIA has several forms and gives no measured reason: a flat .5 (her guide
// 310.9.16 3.4.1; ours), the sky's own colour through a curve and mixed with gray (RTXPT DenoisingGuidesBaker.hlsl:350-357, :475-480), the
// curve alone (vk_denoise_dlssrr primary_rgen.slang:359-362), 1 with the fog laid over it (dx12_forest_ray_tracing fog_apply.comp.hlsl:226-254).
// The brief, with its bars from before any data: SKGR (R-3614), step A. It asks for the harness; NVIDIA's library alone (tw_rr_library.hpp)
// gets the same inputs with less round it, so that is what runs.
//
// NVIDIA room: none. Looked at: RTXPT's scenes, RTXDI's, the vk_gltf_renderer's, Khronos' glTF-Sample-Assets. None has a night sky with
// known clouds behind thin poles, and the truth of a sky picture is that picture itself.
//
// The scene (pattern.hlsl): clouds down to 2 pixels, by day 6.8 to 11.5, by night .065 to .175 with a moon of 1.7 and a made-up strip of stars that
// is only told; before it poles of .3, .7, 1.5 and 4 pixels, a crown with leaves of half a pixel, towers, one ray a pixel of noise on them,
// none on the sky. Four cells for each sky: Performance held, Performance with a pan of 4 pixels a frame, DLAA with it, Performance with it and
// 60 percent of fog. 64 frames; the last 8 are judged, on the root of x / (1 + x), against 256 samples a pixel.
// The arms: gray .5, gray again with other dice, rtxpt, denoise; in the fog also fogged (the things' and the sky's .5 with the fog laid over them) and
// forest (the same with a sky of 1). The measures: the error inside the sky, the error within 2 pixels of an edge, the light of the thin
// things, the change from frame to frame beyond the truth's.
// A form passes when its error inside the sky is lower than gray's by more than twice what the two dice differ in at least one cell, and no
// measure in any cell is higher by more than that. (forest is held against fogged.) The controls: gray twice, the same bits; a random guide
// raises the sky's error by a tenth. rtxpt with gray's bits: it is not read there, the end. The planted faults, rtxpt's guide of the place
// 8 pixels beside and with a card of smoke in it, must not pass.
//
// tests.exe judge: the judge alone, no card. tests.exe layer <folder of nvngx_dlssd.dll>: four frames with D3D12's debug layer.
// tests.exe run <folder> <folder for the pictures> [deaf]: all of it; deaf: the random guide is gray's, must be red.
// Exit: 0 the controls hold (the answers are the text), 1 one does not, 2 setup, 3 out of time.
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
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_rr_library.hpp"
#include "pattern.h"

namespace {

using tw_rr::Box;
using tw_rr::HalfTexel;

constexpr uint32_t FRAMES = 64;
constexpr uint32_t JUDGED = 8;
constexpr double MOST_SECONDS = 240.;
constexpr Box PIECE = {.left = 1152, .top = 568, .width = 1536, .height = 1024};  // pattern.hlsl LOW
constexpr int RANDOM_GUIDE = 4;

struct Cell {
  const char* name;
  bool day;
  bool pan;
  bool full;
  float fog;
};
constexpr std::array<Cell, 8> CELLS = {{
    {"night, Performance, pan", false, true, false, 0.f},
    {"night, Performance, held", false, false, false, 0.f},
    {"night, DLAA, pan", false, true, true, 0.f},
    {"night, Performance, pan, fog", false, true, false, 0.6f},
    {"day, Performance, pan", true, true, false, 0.f},
    {"day, Performance, held", true, false, false, 0.f},
    {"day, DLAA, pan", true, true, true, 0.f},
    {"day, Performance, pan, fog", true, true, false, 0.6f},
}};
struct Arm {
  const char* name;
  uint32_t guide;  // pattern.hlsl GUIDE_*
  uint32_t seed = 11;
  bool fogged = false;
};
constexpr Arm GRAY = {"gray", 0};
constexpr Arm OTHER_DICE = {"gray, other dice", 0, 12};

struct Constants {
  std::array<uint32_t, 2> size;
  std::array<float, 2> jitter;
  uint32_t frame;
  uint32_t seed;
  uint32_t truth;
  uint32_t day;
  uint32_t sky_guide;
  uint32_t fogged_guides;
  float fog;
  float yaw;
  float yaw_before;
};

constexpr std::array<const char*, 4> MEASURES = {"sky", "edges", "thin things' light", "flicker"};
struct Errors {
  std::array<double, MEASURES.size()> of = {};
  double stars = 0.;  // told
};
struct Truth {
  std::vector<std::vector<HalfTexel>> frames;  // the judged ones and the one before; one alone when nothing moves
  std::vector<std::vector<uint8_t>> kinds;     // KIND_*
};
enum Kind : uint8_t {
  KIND_REST = 0,
  KIND_SKY = 1,
  KIND_EDGE = 2,
  KIND_THIN = 4,
  KIND_STARS = 8,
};

const std::vector<double>& Curve() {
  static const std::vector<double> curve = [] {
    std::vector<double> table = {tw_rr::HalfValues().begin(), tw_rr::HalfValues().end()};
    for (double& value : table) value = (value > 0.) ? std::sqrt(value / (1. + value)) : 0.;
    return table;
  }();
  return curve;
}

std::vector<uint8_t> Kinds(std::span<const HalfTexel> truth, uint32_t width) {
  const std::vector<float>& values = tw_rr::HalfValues();
  const auto height = static_cast<uint32_t>(truth.size() / width);
  // The least and the most of the things' share within 2 pixels, rows first.
  std::vector<std::array<float, 2>> rows(truth.size());
  const auto share = [&](size_t at) { return std::fmod(values[truth[at][3]], 2.f); };
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      std::array<float, 2> range = {9.f, 0.f};
      for (uint32_t near_x = (x < 2 ? 0 : x - 2); near_x <= std::min(x + 2, width - 1); ++near_x) {
        const float one = share((size_t{y} * width) + near_x);
        range = {std::min(range[0], one), std::max(range[1], one)};
      }
      rows[(size_t{y} * width) + x] = range;
    }
  }
  std::vector<uint8_t> kinds(truth.size());
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      const size_t at = (size_t{y} * width) + x;
      std::array<float, 2> range = {9.f, 0.f};
      for (uint32_t near_y = (y < 2 ? 0 : y - 2); near_y <= std::min(y + 2, height - 1); ++near_y) {
        const std::array<float, 2>& row = rows[(size_t{near_y} * width) + x];
        range = {std::min(range[0], row[0]), std::max(range[1], row[1])};
      }
      const float mark = values[truth[at][3]];
      const bool stars = mark >= 4.f;
      if (stars) {
        kinds[at] = KIND_STARS;
      } else if (range[1] == 0.f) {
        kinds[at] = KIND_SKY;
      } else {
        // A whole thing's share is 1, stored exactly; more than 2 marks thin ground, whose share is never whole.
        kinds[at] = static_cast<uint8_t>((range[0] < 1.f ? KIND_EDGE : KIND_REST) | ((mark > 2.f) ? KIND_THIN : KIND_REST));
      }
    }
  }
  return kinds;
}

// The last pictures against the truth's; both hold one frame more, the one before.
Errors Judge(std::span<const std::vector<HalfTexel>> pictures, const Truth& truth) {
  const std::vector<double>& curve = Curve();
  const std::vector<float>& values = tw_rr::HalfValues();
  Errors errors;
  std::array<double, 3> counts = {};  // sky, edges, stars
  double change = 0.;
  double thin = 0.;
  double thin_truth = 0.;
  size_t changes = 0;
  for (size_t frame = 1; frame < pictures.size(); ++frame) {
    const size_t of_truth = truth.frames.size() == 1 ? 0 : frame;
    const size_t of_truth_before = truth.frames.size() == 1 ? 0 : frame - 1;
    for (size_t at = 0; at < pictures[frame].size(); ++at) {
      const HalfTexel& now = pictures[frame][at];
      const HalfTexel& before = pictures[frame - 1][at];
      const HalfTexel& right = truth.frames[of_truth][at];
      const HalfTexel& right_before = truth.frames[of_truth_before][at];
      double off = 0.;
      double changed = 0.;
      for (size_t colour = 0; colour < 3; ++colour) {
        off += std::abs(curve[now[colour]] - curve[right[colour]]) / 3.;
        changed += std::abs(curve[now[colour]] - curve[before[colour]] - curve[right[colour]] + curve[right_before[colour]]) / 3.;
      }
      const uint8_t kind = truth.kinds[of_truth][at];
      if ((kind & KIND_STARS) != 0) {
        errors.stars += off;
        ++counts[2];
        continue;
      }
      if ((kind & KIND_SKY) != 0) {
        errors.of[0] += off;
        ++counts[0];
      }
      if ((kind & KIND_EDGE) != 0) {
        errors.of[1] += off;
        ++counts[1];
      }
      if ((kind & KIND_THIN) != 0) {
        thin += double{values[now[0]]} + values[now[1]] + values[now[2]];
        thin_truth += double{values[right[0]]} + values[right[1]] + values[right[2]];
      }
      change += changed;
      ++changes;
    }
  }
  errors.of[0] /= std::max(counts[0], 1.);
  errors.of[1] /= std::max(counts[1], 1.);
  errors.of[2] = std::abs((thin / std::max(thin_truth, 1e-9)) - 1.);
  errors.of[3] = change / static_cast<double>(std::max<size_t>(changes, 1));
  errors.stars /= std::max(counts[2], 1.);
  return errors;
}

struct Verdict {
  int better = 0;  // cells whose sky is clearly nearer to the truth
  int worse = 0;   // measures that are clearly farther
  int worse_at_night = 0;
  [[nodiscard]] bool Passes() const { return better > 0 && worse == 0; }
};
// `base` and `dice`: the arm it is held against, with its own dice and gray's difference between two.
void Hold(const Cell& cell, const std::string& name, const Errors& errors, const Errors& base, const std::array<double, MEASURES.size()>& dice, Verdict* verdict) {
  std::string text;
  for (size_t measure = 0; measure < MEASURES.size(); ++measure) {
    const double gain = base.of[measure] - errors.of[measure];
    const double sure = 2. * dice[measure];
    const bool better = gain > sure;
    const bool worse = -gain > sure;
    if (measure == 0 && better) ++verdict->better;
    if (worse) ++verdict->worse;
    if (worse && !cell.day) ++verdict->worse_at_night;
    text += std::format("{}{} {:.5f} ({:+.2f} %{})", measure == 0 ? "" : ", ", MEASURES[measure], errors.of[measure], -100. * gain / std::max(base.of[measure], 1e-9), better ? ", BETTER" : worse ? ", WORSE" : "");
  }
  std::printf("     %s, %s: %s; stars %.5f\n", cell.name, name.c_str(), text.c_str(), errors.stars);
}

class Player {
 public:
  bool Start(const std::filesystem::path& folder, bool layer) { return library_.Start(folder.wstring(), std::span(RR_PATTERN), layer); }

  // The truth of a cell; DLAA's is Performance's.
  const Truth* TruthOf(const Cell& cell) {
    Truth& truth = truths_[std::format("{}{}{}", cell.day, cell.pan, cell.fog)];
    if (!truth.frames.empty()) return &truth;
    if (!library_.Make({})) return nullptr;
    for (uint32_t frame = cell.pan ? FRAMES - JUDGED - 1 : FRAMES - 1; frame < FRAMES; ++frame) {
      if (!library_.Frame(At({}, cell, GRAY, frame, true), {0.f, 0.f}, tw_rr::Extra::NOT_TAKEN, true, {})) return nullptr;
      if (!library_.ReadPlane(tw_rr::COLOR, PIECE, &truth.frames.emplace_back())) return nullptr;
      truth.kinds.push_back(Kinds(truth.frames.back(), PIECE.width));
    }
    return &truth;
  }

  // The frame before the judged ones and those.
  bool Play(const Cell& cell, const Arm& arm, std::vector<std::vector<HalfTexel>>* pictures) {
    const tw_rr::Feature feature = {.width = cell.full ? 3840u : 1920u, .height = cell.full ? 2160u : 1080u};
    if (!library_.Make(feature)) return false;
    pictures->clear();
    const std::array<Box, 1> boxes = {PIECE};
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      const Constants constants = At(feature, cell, arm, frame, false);
      const bool read = frame + JUDGED + 1 >= FRAMES;
      if (!library_.Frame(constants, constants.jitter, tw_rr::Extra::NOT_TAKEN, false, std::span(boxes).first(read ? 1 : 0), {.yaw = constants.yaw})) return false;
      if (!read) continue;
      const std::span<const HalfTexel> texels = library_.Texels(boxes);
      pictures->emplace_back(texels.begin(), texels.end());
    }
    return true;
  }

  size_t LayerMessages() const { return library_.LayerMessages(); }

 private:
  static Constants At(const tw_rr::Feature& feature, const Cell& cell, const Arm& arm, uint32_t frame, bool truth) {
    const auto yaw = [&](float at) { return cell.pan ? at * 4.f * 0.57735027f / 1080.f : 0.f; };
    const auto at = static_cast<float>(frame);
    return {.size = {feature.width, feature.height},
            .jitter = tw_rr::Jitter(frame),
            .frame = frame,
            .seed = arm.seed,
            .truth = truth ? 1u : 0u,
            .day = cell.day ? 1u : 0u,
            .sky_guide = arm.guide,
            .fogged_guides = arm.fogged ? 1u : 0u,
            .fog = cell.fog,
            .yaw = yaw(at),
            .yaw_before = yaw(at - 1.f)};
  }

  tw_rr::Library library_;
  std::map<std::string, Truth> truths_;
};

int RunAll(const std::filesystem::path& folder, const std::filesystem::path& out, bool deaf) {
  Player player;
  if (!player.Start(folder, false)) return 2;
  const auto start = std::chrono::steady_clock::now();
  const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
  std::map<std::string, Verdict> verdicts;
  bool read = false;  // the control of the random guide
  std::vector<std::vector<HalfTexel>> pictures;
  std::vector<std::vector<HalfTexel>> gray;
  std::vector<std::vector<std::array<float, 3>>> sheet;
  const auto keep = [&](const std::vector<HalfTexel>& picture) {
    std::vector<std::array<float, 3>>& kept = sheet.emplace_back();
    for (const HalfTexel& texel : picture) kept.push_back({tw_rr::HalfValues()[texel[0]], tw_rr::HalfValues()[texel[1]], tw_rr::HalfValues()[texel[2]]});
  };
  for (const Cell& cell : CELLS) {
    const bool first = &cell == CELLS.data();
    if (seconds() > MOST_SECONDS) {
      std::puts("NO ANSWER: out of time");
      return 3;
    }
    const Truth* truth = player.TruthOf(cell);
    if (truth == nullptr || !player.Play(cell, GRAY, &gray)) return 2;
    const Errors base = Judge(gray, *truth);
    if (!player.Play(cell, OTHER_DICE, &pictures)) return 2;
    const Errors other = Judge(pictures, *truth);
    std::array<double, MEASURES.size()> dice = {};
    for (size_t measure = 0; measure < MEASURES.size(); ++measure) dice[measure] = std::abs(base.of[measure] - other.of[measure]);
    Verdict none;
    Hold(cell, "gray", base, base, dice, &none);
    if (first) {
      if (!player.Play(cell, GRAY, &pictures)) return 2;
      if (pictures != gray) {
        std::puts("FAIL control: gray twice is not the same bits. NO ANSWER");
        return 1;
      }
      if (!player.Play(cell, {"random", deaf ? 0u : uint32_t{RANDOM_GUIDE}}, &pictures)) return 2;
      const Errors random = Judge(pictures, *truth);
      Hold(cell, "random", random, base, dice, &none);
      read = random.of[0] >= 1.1 * base.of[0];
      std::puts(read ? "ok   controls: gray twice is the same bits, a random guide harms the sky"
                     : "FAIL control: a random guide does not raise the sky's error by a tenth. NO ANSWER, the rest is told alone");
      if (deaf) return read ? 0 : 1;
      keep(truth->frames.back());
      keep(gray.back());
    }
    std::vector<Arm> arms = {{"rtxpt", 1}, {"denoise", 2}};
    if (cell.fog != 0.f) arms.insert(arms.end(), {{"fogged", 0, 11, true}, {"forest", 3, 11, true}});
    if (cell.pan && !cell.full && cell.fog == 0.f) arms.insert(arms.end(), {{"planted: beside", 5}, {"planted: smoke", 6}});
    Errors fogged;
    for (const Arm& arm : arms) {
      if (!player.Play(cell, arm, &pictures)) return 2;
      const Errors errors = Judge(pictures, *truth);
      const std::string_view name = arm.name;
      if (name == "fogged") fogged = errors;
      Hold(cell, arm.name, errors, name == "forest" ? fogged : base, dice, &verdicts[arm.name]);
      if (first && name == "rtxpt" && pictures == gray) {
        std::puts("PASS: the sky's guide is not read there, .5 stays");
        return 0;
      }
      if (first && arm.guide <= 2) keep(pictures.back());
    }
    if (first) std::printf("     one cell: %.1f s, all: about %.0f s\n", seconds(), 7. * seconds());
  }
  if (!tw_rr::SavePictures(out / "sky_night_pan.bmp", PIECE.width, PIECE.height, 2, sheet)) return 2;
  std::printf("the library: %ls\n%.0f s\n", tw_rr::Library::LoadedFile().c_str(), seconds());
  bool planted_seen = true;
  for (const auto& [name, verdict] : verdicts) {
    std::printf("%s: %s (sky better in %d cells, %d measures worse, %d of them at night)\n", name.c_str(), verdict.Passes() ? "PASSES" : "does not pass", verdict.better, verdict.worse, verdict.worse_at_night);
    if (name.starts_with("planted")) planted_seen = planted_seen && !verdict.Passes();
  }
  std::puts(!read ? "FAIL: the random guide did no harm, no answer" : planted_seen ? "PASS: the controls hold and no planted fault passes, the answers stand"
                                                                                    : "FAIL: a planted fault passes, no answer");
  return (read && planted_seen) ? 0 : 1;
}

// The measures on made-up pictures.
int JudgeTheJudge() {
  const auto half = [](float value) { return renodx::utils::float16::Encode(value); };
  constexpr uint32_t WIDTH = 64;
  constexpr uint32_t PIXELS = WIDTH * 64;
  const auto scene = [&](float sky, float thing, float marks) {
    std::vector<HalfTexel> texels(PIXELS);
    for (uint32_t at = 0; at < PIXELS; ++at) {
      const uint32_t x = at % WIDTH;
      const float light = x < 32 ? sky : thing;
      texels[at] = {half(light), half(light), half(light), half(x < 32 ? 0.f : x < 48 ? 1.f : marks)};
    }
    return texels;
  };
  Truth truth;
  truth.frames.push_back(scene(0.1f, 0.05f, 2.5f));
  truth.kinds.push_back(Kinds(truth.frames[0], WIDTH));
  const auto errors = [&](float sky, float thing, float sky_before) {
    return Judge(std::vector<std::vector<HalfTexel>>{scene(sky_before, thing, 0.f), scene(sky, thing, 0.f)}, truth);
  };
  const Errors right = errors(0.1f, 0.05f, 0.1f);
  const Errors sky = errors(0.12f, 0.05f, 0.12f);
  const Errors thin = errors(0.1f, 0.06f, 0.1f);
  const Errors jumps = errors(0.1f, 0.05f, 0.12f);
  constexpr std::array<double, MEASURES.size()> DICE = {0.001, 0.001, 0.001, 0.001};
  Verdict better;
  Hold(CELLS[0], "made-up, better", right, sky, DICE, &better);
  Verdict worse;
  Hold(CELLS[0], "made-up, worse", sky, right, DICE, &worse);
  Verdict same;
  Hold(CELLS[0], "made-up, the same", right, right, DICE, &same);
  const auto pixels = [&](uint8_t kind) { return std::ranges::count_if(truth.kinds[0], [&](uint8_t one) { return (one & kind) != 0; }); };
  const std::array<std::pair<bool, const char*>, 9> cases = {{
      {right.of == std::array<double, 4>{}, "the truth has no error"},
      {sky.of[0] > 0.01 && sky.of[1] > 0. && sky.of[2] == 0. && sky.of[3] == 0., "a brighter sky counts in the sky and at its edges alone"},
      {thin.of[0] == 0. && std::abs(thin.of[2] - 0.2) < 0.01, "thin things a fifth brighter read as .2"},
      {jumps.of[0] == 0. && jumps.of[3] > 0.005, "a jump of the frame before counts as flicker alone"},
      {better.Passes(), "a clearly better sky passes"},
      {!worse.Passes() && worse.worse_at_night >= 2, "a worse one does not"},
      {!same.Passes(), "the same does not"},
      {pixels(KIND_SKY) == 30 * 64 && pixels(KIND_THIN) == 16 * 64, "the sky ends 2 pixels before the thing"},
      {pixels(KIND_EDGE) == (4 + 18) * 64, "an edge is 2 pixels on each side, all of the thin things and 2 pixels beside them"},
  }};
  int wrong = 0;
  for (const auto& [good, what] : cases) {
    std::printf("%s the judge: %s\n", good ? "ok  " : "FAIL", what);
    wrong += good ? 0 : 1;
  }
  return wrong == 0 ? 0 : 1;
}

int Layer(const std::filesystem::path& folder) {
  Player player;
  if (!player.Start(folder, true) || player.TruthOf(CELLS[1]) == nullptr) return 2;
  const size_t messages = player.LayerMessages();
  std::printf("%s: %zu warnings and errors of D3D12's debug layer\n", messages == 0 ? "PASS" : "FAIL", messages);
  return messages == 0 ? 0 : 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  const std::wstring_view what = (argc > 1) ? argv[1] : L"";
  if (what == L"judge") return JudgeTheJudge();
  if (what == L"layer" && argc == 3) return Layer(argv[2]);
  if (what == L"run" && (argc == 4 || (argc == 5 && std::wstring_view(argv[4]) == L"deaf"))) return RunAll(argv[2], argv[3], argc == 5);
  std::puts("tests.exe judge | layer <folder of nvngx_dlssd.dll> | run <that folder> <folder for the pictures> [deaf]");
  return 2;
}
