/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the tests of the reuse passes share (Chain, a frame's surfaces, NVIDIA's likeness tests, the light over seeds, the
// boiling rule), and the ReSTIR PT module's temporal pass (rt_pt_temporal.hlsl) over the test's picture, frame after frame as the host will run
// them, with that pass as the only reuse (Lean ReSTIR Reuse): T-1 to T-13, each against its rule worked out here from what
// the pass read, with a wrong build or a wrong setting that must miss it. T-0: how many paths end on their own pixel's face.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "../tw_drawn_normal.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"

namespace tw_rt_pt {

using twattila::dlaa_helper::MakePtConstants;
using twattila::dlaa_helper::PtArm;
using twattila::dlaa_helper::PtConstants;
using twattila::dlaa_helper::PtFrame;
using twattila::dlaa_helper::PtPasses;

// Frames in their order: each one's G-buffer and new paths (Paths), its temporal pass (Reuse) or all its reuse and map passes
// (AllPasses), its light and what the next frame keeps of it (Show).
class Chain {
 public:
  PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .reconstructed = true, .lean = true};
  std::function<void(PtConstants*)> change;  // on top of the settings
  std::function<bool(bool)> temporal_scene;  // (true) before the temporal pass, (false) behind it: a test's other scene for it
  bool even_hits = false;                    // one base colour for all the paths' hits, wherever the camera is
  bool object_normals = false;               // a moved object's normals move with it
  bool one_material = false;                 // one colour and roughness on every tile
  std::string temporal_pass = "rt_pt_temporal.hlsl";  // or a test's file around it

  explicit Chain(Picture* picture) : picture_(picture) {}

  PtConstants Constants() const {
    PtConstants constants = MakePtConstants(frame);
    if (change != nullptr) {
      change(&constants);
    }
    return constants;
  }
  const PictureCamera& Now() const { return now_; }
  const PictureCamera& Before() const { return before_; }
  uint32_t Slot() const { return Constants().restirPT.bufferIndices.temporalResamplingOutputBufferIndex; }
  uint32_t LastSlot() const { return Constants().restirPT.bufferIndices.temporalResamplingInputBufferIndex; }

  bool Pass(const std::string& file, const std::vector<std::string>& defines) { return picture_->Run(file, defines, Constants(), now_, before_); }
  bool Paths(const PictureCamera& camera) {
    ++frame.index;
    if (frame.index == first_index_ + 1) {
      now_ = camera;
      if (!picture_->SetDuplicationMap(std::vector<std::array<uint8_t, 2>>(PICTURE_PIXELS))) return false;
    }
    before_ = now_;
    now_ = camera;
    frame.second_previous_eye = frame.previous_eye;
    frame.previous_eye = before_.eye;
    frame.eye = camera.eye;
    frame.smoothed_set = frame.index & 1u;
    std::vector<std::string> defines = {"PICTURE_GBUFFER"};
    if (even_hits) {
      defines.emplace_back("PICTURE_EVEN_HITS");
    }
    if (object_normals) {
      defines.emplace_back("PICTURE_OBJECT_NORMALS");
    }
    if (one_material) {
      defines.emplace_back("PICTURE_ONE_MATERIAL");
    }
    return Pass("", defines) && Pass("rt_pt_initial.hlsl", {});
  }
  bool Reuse(const std::vector<std::string>& defines = {}) {
    if (temporal_scene == nullptr) return Pass(temporal_pass, defines);
    return temporal_scene(true) && Pass(temporal_pass, defines) && temporal_scene(false);
  }
  // PtPassesOf's passes in its order; `defines`: the spatial pass's.
  bool AllPasses(std::vector<std::string> defines = {}) {
    const PtPasses passes = twattila::dlaa_helper::PtPassesOf(Constants().restirPT);
    if (passes.select) {
      if (!Pass("rt_pt_select.hlsl", {"PT_MATCHED"})) return false;
      defines.push_back("PT_MATCHED");
    }
    return (!passes.temporal || Reuse()) && (!passes.spatial || Pass("rt_pt_spatial.hlsl", defines)) && (!passes.duplication_map || Pass("rt_pt_dupmap.hlsl", {}))
           && (!passes.smoothed_map || Pass("rt_pt_dupmap_smooth.hlsl", {}));
  }
  bool Show() {
    if (!Pass("rt_pt_final.hlsl", {}) || !picture_->KeepPositions()) return false;
    frame.history = true;
    return true;
  }
  bool Frame(const PictureCamera& camera, const std::vector<std::string>& defines = {}) { return Paths(camera) && Reuse(defines) && Show(); }
  bool WholeFrame(const PictureCamera& camera, const std::vector<std::string>& spatial_defines = {}) { return Paths(camera) && AllPasses(spatial_defines) && Show(); }

  // Starts again with no history; the frames' numbers, and with them the paths, go on from `index`.
  void Restart(uint32_t index) {
    first_index_ = index;
    frame.index = index;
    frame.history = false;
  }

 private:
  Picture* picture_;
  PictureCamera now_, before_;
  uint32_t first_index_ = 0;
};

// A frame's surfaces as the bridge reads them (picture.hlsl PICTURE_SURFACE), this frame's or the last one's.
struct Seen {
  std::vector<Row4> rows;

  bool Valid(size_t pixel) const { return rows[pixel * 6][3] > 0.f; }
  const Row4& Position(size_t pixel) const { return rows[pixel * 6]; }  // w its view depth
  const Row4& Start(size_t pixel) const { return rows[(pixel * 6) + 1]; }  // where its rays leave
  float Roughness(size_t pixel) const { return rows[(pixel * 6) + 1][3]; }
  float Transmittance(size_t pixel) const { return rows[(pixel * 6) + 2][3]; }
  const Row4& Normal(size_t pixel) const { return rows[(pixel * 6) + 3]; }
  bool HasFaceRule(size_t pixel) const { return rows[(pixel * 6) + 3][3] != 0.f; }
  bool Strand(size_t pixel) const { return rows[(pixel * 6) + 4][3] != 0.f; }
  const Row4& Albedo(size_t pixel) const { return rows[(pixel * 6) + 5]; }
};
inline Seen Surfaces(Picture* picture, const Chain& chain, bool previous, bool shines = false) {
  PtConstants constants = chain.Constants();
  constants.flags = (constants.flags & twattila::dlaa_helper::PT_SKY_FIRST) | (previous ? twattila::dlaa_helper::PT_HISTORY : 0u) | (shines ? twattila::dlaa_helper::PT_LOBES : 0u);
  if (!picture->Run("", {"PICTURE_SURFACE"}, constants, chain.Now(), chain.Before())) return {.rows = std::vector<Row4>(size_t{PICTURE_PIXELS} * 6)};
  return {.rows = picture->Rows(size_t{PICTURE_PIXELS} * 6)};
}

// NVIDIA's tests of a surface another pixel's path may be taken for: normal and depth, then material. `edge`: a value lies within
// rounding of a threshold.
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/Utils/Math.hlsli:20-31;
// spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_Material.hlsli:112-128.
inline bool AtLimit(double value, double limit) { return std::abs(value - limit) <= 1e-5 * std::max(limit, 1e-3); }
inline bool AlikePlaces(const Row4& a, double depth, const Row4& b, double other_depth, bool* edge) {
  const double cosine = (double{a[0]} * b[0]) + (double{a[1]} * b[1]) + (double{a[2]} * b[2]);
  const double farther = std::max(depth, other_depth);
  const double apart = std::abs(depth - other_depth);
  *edge = *edge || AtLimit(cosine, 0.6) || std::abs(apart - (0.1 * farther)) <= 1e-5 * farther;
  return cosine >= 0.6 && apart <= 0.1 * farther;
}
inline bool AlikeMaterials(const Seen& now, size_t pixel, const Seen& others, size_t other, bool* edge) {
  const auto luminance = [](const Row4& colour) { return (colour[0] * 0.299) + (colour[1] * 0.587) + (colour[2] * 0.114); };
  const double roughness = std::abs(double{now.Roughness(pixel)} - others.Roughness(other));
  const double roughness_limit = 0.5 * std::max(now.Roughness(pixel), others.Roughness(other));
  const double colour = std::abs(luminance(now.Albedo(pixel)) - luminance(others.Albedo(other)));
  *edge = *edge || AtLimit(colour, 0.25) || (roughness != roughness_limit && AtLimit(roughness, roughness_limit));
  return roughness <= roughness_limit && colour <= 0.25;
}

// Where the last frame's ten tries of a pixel may find its history: which of them pass, by NVIDIA's rules.
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/TemporalResampling.hlsli:55-165, Utils/Math.hlsli:20-31,
// Utils/ReservoirAddressing.hlsli:50-59: the last try, at the pixel itself, is moved by up to three pixels with the frame's
// `uniform_random` whether or not the first is.
struct Tries {
  bool edge = false;            // a value within rounding of a rule's threshold
  std::vector<uint32_t> valid;  // the pixels whose path the pass may take; the first is what it takes where `first`
  bool first = false;           // the pixel the motion names is valid
};
inline Tries TriesOf(size_t pixel, const std::array<double, 3>& motion, uint32_t uniform_random, const Seen& now, const Seen& before, const std::vector<Stored>& kept) {
  Tries tries;
  const auto x = static_cast<int>(pixel % PICTURE_WIDTH);
  const auto y = static_cast<int>(pixel / PICTURE_WIDTH);
  const std::array<double, 2> named = {x + motion[0], y + motion[1]};
  for (const double at : named) tries.edge = tries.edge || std::abs(at - std::floor(at) - 0.5) < 1e-3;
  const std::array<int, 2> centre = {static_cast<int>(std::lround(named[0])), static_cast<int>(std::lround(named[1]))};
  const double expected = now.Position(pixel)[3] + motion[2];
  const auto test = [&](int at_x, int at_y, bool fallback) {
    if (at_x < 0 || at_y < 0 || at_x >= static_cast<int>(PICTURE_WIDTH) || at_y >= static_cast<int>(PICTURE_HEIGHT)) return false;
    const size_t other = (static_cast<size_t>(at_y) * PICTURE_WIDTH) + static_cast<size_t>(at_x);
    if (!before.Valid(other)) return false;
    if (!fallback && !AlikePlaces(now.Normal(pixel), expected, before.Normal(other), before.Position(other)[3], &tries.edge)) return false;
    if (!AlikeMaterials(now, pixel, before, other, &tries.edge) || !(kept[other].M() > 0.f)) return false;
    tries.valid.push_back(static_cast<uint32_t>(other));
    return true;
  };
  tries.first = test(centre[0], centre[1], false);
  for (int step_y = -1; step_y <= 1; ++step_y) {
    for (int step_x = -1; step_x <= 1; ++step_x) {
      if (step_x != 0 || step_y != 0) test(centre[0] + step_x, centre[1] + step_y, false);
    }
  }
  const int offset_x = static_cast<int>(uniform_random & 3u);
  const int offset_y = static_cast<int>((uniform_random >> 2) & 3u);
  test(((x + offset_x) ^ 3) - offset_x, ((y + offset_y) ^ 3) - offset_y, true);
  return tries;
}

// A place on a camera's picture, in pixels (a pixel's centre is its number), and its view depth.
inline std::array<double, 3> PixelOf(const PictureCamera& camera, const std::array<double, 3>& place) {
  const auto along = [&](size_t row) {
    const Row4& at = camera.registers[row];
    return (at[0] * place[0]) + (at[1] * place[1]) + (at[2] * place[2]) + at[3];
  };
  const double w = along(3);
  return {((along(0) / w * 0.5) + 0.5) * PICTURE_WIDTH - 0.5, ((along(1) / w * -0.5) + 0.5) * PICTURE_HEIGHT - 0.5, w};
}

// Six moving frames' light against one frame's paths seen by the last camera, tile by tile over seeds. The box stands before the
// lit wall, 6 m to the left, and the ground up to 2 m round it, whose two sides do not see the same, is one more region beside
// the tiles. With a sheet that region is the ground up to 2 m beside the sheet. A good arm's light may be off by 1 % over the
// whole picture (one reference serves all arms of a scene: their common part of up to 0.4 % is its own noise, one reading).
struct LightScene {
  float box = -6.f;
  bool even_hits = true;  // Chain::even_hits
  uint32_t sheet = 0;     // Picture::HangSheet
};
struct LightCase {
  std::string name;
  PtArm arm = PtArm::UNBIASED;
  bool lean = true;                  // the temporal pass is the only one
  bool beside = false;               // the motion names a pixel 60 to the left, and the spatial pass's neighbours all lie to the left
  std::vector<std::string> defines;  // the last reuse pass's
  std::function<void(PtConstants*)> change;
  bool good = false;
  bool brighter = false;  // a control that must show too much light
  const char* open = nullptr;  // why its FAIL is printed, not counted
  uint32_t seeds = 48;
};
inline void CompareLight(Picture* picture, const std::vector<LightCase>& cases, const LightScene& scene = {}) {
  constexpr uint32_t SEEDS = 96;  // of the one frame's paths
  constexpr size_t COLUMNS = 6;
  constexpr size_t TILES = (COLUMNS * 4) + 1;  // the last: round the box, or beside the sheet
  constexpr uint32_t FRAMES = 6;
  using Tiles = std::array<double, TILES>;
  const auto tile_of = [](size_t pixel) { return (pixel / PICTURE_WIDTH * 4 / PICTURE_HEIGHT * COLUMNS) + (pixel % PICTURE_WIDTH * COLUMNS / PICTURE_WIDTH); };
  const auto camera_at = [](uint32_t number) {
    const double along = static_cast<double>(number) / (FRAMES - 1);
    return PictureCameraAt({-2. + (0.6 * along), 3.1 + (0.1 * along), -9. + (0.5 * along)}, 0.15 + (0.04 * along), -0.12 - (0.01 * along));
  };
  std::vector<uint8_t> round_the_box;
  const auto light = [&](const LightCase& at, uint32_t first_index, Tiles* tiles) {
    const bool history = at.arm != PtArm::INITIAL_ONLY && at.arm != PtArm::SPATIAL_ONLY;
    Chain chain(picture);
    chain.frame.arm = at.arm;
    chain.frame.lean = at.lean;
    chain.change = at.change;
    chain.frame.minimum_throughput = 0.f;
    chain.frame.game_motion = at.beside;
    chain.even_hits = scene.even_hits;
    chain.Restart(first_index);
    for (uint32_t number = history ? 0 : FRAMES - 1; number < FRAMES; ++number) {
      if (!(at.lean ? chain.Frame(camera_at(number), at.defines) : chain.WholeFrame(camera_at(number), at.defines))) return false;
    }
    tiles->fill(0.);
    if (round_the_box.empty()) {
      for (const Row4& at : picture->Positions()) {
        const float left = (scene.sheet != 0) ? -2.f : scene.box;
        round_the_box.push_back(at[3] > 0.f && at[1] < 0.01f && at[0] > left && at[0] < left + ((scene.sheet != 0) ? 4.f : 7.f) && at[2] > 0.f && at[2] < 7.f ? 1 : 0);
      }
    }
    const std::vector<Row4> shown = picture->Bounce();
    for (size_t pixel = 0; pixel < shown.size(); ++pixel) {
      const double luminance = (shown[pixel][0] * 0.2126) + (shown[pixel][1] * 0.7152) + (shown[pixel][2] * 0.0722);
      (*tiles)[tile_of(pixel)] += luminance;
      if (round_the_box[pixel] != 0) tiles->back() += luminance;
    }
    return true;
  };
  struct Mean {
    Tiles sum = {};
    Tiles squares = {};
    uint32_t seeds = 0;
    void Add(const Tiles& tiles) {
      ++seeds;
      for (size_t tile = 0; tile < TILES; ++tile) {
        sum[tile] += tiles[tile];
        squares[tile] += tiles[tile] * tiles[tile];
      }
    }
    double Of(size_t tile) const { return sum[tile] / seeds; }
    double ErrorSquared(size_t tile) const { return std::max((squares[tile] / seeds) - (Of(tile) * Of(tile)), 0.) / (seeds - 1); }
  };
  if (!picture->MoveBox(scene.box) || !picture->HangSheet(scene.sheet)) return Check(false, "the light: the scene");
  Mean paths;
  for (uint32_t seed = 0; seed < SEEDS; ++seed) {
    Tiles tiles;
    if (!light({.arm = PtArm::INITIAL_ONLY}, 200'000 + (seed * 8), &tiles)) return Check(false, "the light: one frame's paths");
    paths.Add(tiles);
  }
  if (!picture->SetMotion(std::vector<Row4>(PICTURE_PIXELS, {-60.f, 0.f, 0.f, 0.f}))) return Check(false, "the light: the motion");
  for (const LightCase& at : cases) {
    const std::vector<std::array<int8_t, 2>> ring = picture->Offsets();
    if (at.beside) {
      picture->SetOffsets(std::vector<std::array<int8_t, 2>>(ring.size(), {-127, 0}));
    }
    Mean reused;
    for (uint32_t seed = 0; seed < at.seeds; ++seed) {
      Tiles tiles;
      if (!light(at, 3000 + (seed * 8), &tiles)) return Check(false, at.name + ": the passes");
      reused.Add(tiles);
    }
    picture->SetOffsets(ring);
    size_t judged = 0;
    size_t over = 0;
    double worst = 0.;
    double brightest = 0.;
    double all = 0.;
    double all_paths = 0.;
    double error_share = 0.;
    for (size_t tile = 0; tile < TILES; ++tile) {
      const double error = std::sqrt(paths.ErrorSquared(tile) + reused.ErrorSquared(tile));
      if (tile + 1 < TILES) {
        all += reused.Of(tile);
        all_paths += paths.Of(tile);
      }
      if (!(paths.Of(tile) > 0.) || error > 0.05 * paths.Of(tile)) continue;
      ++judged;
      error_share = std::max(error_share, error / paths.Of(tile));
      const double off = (reused.Of(tile) - paths.Of(tile)) / error;
      worst = std::max(worst, std::abs(off));
      brightest = std::max(brightest, off);
      over += (std::abs(off) > 5.) ? 1 : 0;
    }
    const std::string text = std::format("{}: {} of {} judged tiles over 5.00 standard errors (worst {:.2f}, brightest {:.2f}; one is up to {:.2f} % of a tile's light), all together {:.4f} of the paths' light, {} {:.4f} ({:+.2f} errors)", at.name, over, judged, worst, brightest, 100. * error_share, all / all_paths, (scene.sheet != 0) ? "beside the sheet" : "round the box", reused.Of(TILES - 1) / paths.Of(TILES - 1),
                                         (reused.Of(TILES - 1) - paths.Of(TILES - 1)) / std::sqrt(paths.ErrorSquared(TILES - 1) + reused.ErrorSquared(TILES - 1)));
    const bool passed = at.good ? (over == 0 && judged >= 12 && std::abs((all / all_paths) - 1.) <= 0.01) : (at.brighter ? brightest > 5. : over >= 1);
    if (at.open != nullptr && !passed) {
      std::printf("FAIL (open, not counted) %s: %s\n", text.c_str(), at.open);
    } else {
      Check(passed, text);
    }
  }
  if (!picture->MoveBox(0.f) || !picture->HangSheet(0)) Check(false, "the light: the scene back");
}

// The rule's groups of 8 x 8, those cut by the picture's edge too.
inline constexpr uint32_t GROUP_COLUMNS = (PICTURE_WIDTH + 7) / 8;
inline constexpr uint32_t GROUP_ROWS = (PICTURE_HEIGHT + 7) / 8;

// Paths for the firefly rule, planted over `own`: every surface's pixel has light (a drop needs more than 41 lit paths in a
// group of 64), and one a group is 1 to 5,000 times as bright, so some lie over the threshold and some under it.
inline bool PlantBoiling(const std::vector<Row4>& positions, std::vector<Stored>* own) {
  const auto lit = std::ranges::find_if(*own, [](const Stored& path) { return path.Weight() > 0.f; });
  if (lit == own->end()) return tw_test::TranslatesAhead();  // no pass has run there: no light
  const Stored some = *lit;
  for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
    Stored& path = (*own)[pixel];
    if (positions[pixel][3] > 0.f && !(path.Weight() > 0.f)) {
      path = some;
    }
    const uint32_t group = (pixel / PICTURE_WIDTH / 8 * GROUP_COLUMNS) + (pixel % PICTURE_WIDTH / 8);
    if (pixel % PICTURE_WIDTH % 8 == group % 8 && pixel / PICTURE_WIDTH % 8 == (group / 8) % 8) {
      path.words[3] = std::bit_cast<uint32_t>(path.Weight() * std::pow(5000.f, static_cast<float>(group % 97) / 96.f));
    }
  }
  return true;
}
// Which of the paths NVIDIA's rule finds too bright for their group (its pixels on the picture: outside it nothing is stored).
// src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/Utils/BoilingFilter.hlsli:35, :72.
enum class Brightness : uint8_t { UNDER,
                                  OVER,
                                  AT_THRESHOLD };
inline std::vector<Brightness> TooBright(const std::vector<Stored>& paths, double strength) {
  std::vector<Brightness> verdicts(PICTURE_PIXELS, Brightness::UNDER);
  std::vector<uint32_t> pixels;
  for (uint32_t group = 0; group < GROUP_COLUMNS * GROUP_ROWS; ++group) {
    const uint32_t left = group % GROUP_COLUMNS * 8;
    const uint32_t top = group / GROUP_COLUMNS * 8;
    pixels.clear();
    for (uint32_t y = top; y < std::min(top + 8, PICTURE_HEIGHT); ++y) {
      for (uint32_t x = left; x < std::min(left + 8, PICTURE_WIDTH); ++x) pixels.push_back((y * PICTURE_WIDTH) + x);
    }
    double sum = 0.;
    size_t count = 0;
    for (const uint32_t pixel : pixels) {
      const double weight = paths[pixel].Luminance();
      sum += weight;
      count += (weight > 0.) ? 1 : 0;
    }
    const double threshold = sum / static_cast<double>(std::max<size_t>(count, 1)) * ((10. / strength) - 9.);
    for (const uint32_t pixel : pixels) {
      const double weight = paths[pixel].Luminance();
      if (std::abs(weight - threshold) <= 1e-5 * threshold && threshold > 0.) {
        verdicts[pixel] = Brightness::AT_THRESHOLD;
      } else if (weight > threshold) {
        verdicts[pixel] = Brightness::OVER;
      }
    }
  }
  return verdicts;
}

class TemporalTest {
 public:
  explicit TemporalTest(Picture* picture) : picture_(picture), first_(PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12)), second_(PictureCameraAt({-1.4, 3.2, -8.5}, 0.19, -0.13)) {}

  void Run() {
    if (!picture_->Create()) return Check(false, "T: the picture's scene");
    LeavesItsFace();
    PlantsHaveNoFaceRule();
    AddsUp();
    for (const uint32_t sheet : {CLOTH, LEAVES}) IsCarried(sheet);
    IsCarried(0, Lights::REAL_TORCHES);
    IsCarried(0, Lights::SOFT_SUN);
    FindsItsPixel();
    if constexpr (!ODD_PICTURE) {
      IsUnbiased();
    }
    WithoutHistory();
    FeedsTheDuplicationMap();
    CountsDuplicates();
    Ages();
    DropsBoiling();
    FollowsObjects();
    KnowsItsLamps();
  }

  // Frame 2 without a new path: the light it keeps of frame 1's, beside a sheet a share of the paths passes: the same
  // draw of the pass-through again, the start behind the sheet toward a vertex there. Beside a sheet with Bounces 2: a path is
  // drawn again up to the surface before its joined vertex, so only one joined past its second hit draws a bounce at a sheet.
  // With real torches the lamps are spheres, with a soft sun it is a disk of 5 degrees and alone: a path that ends at such a light keeps it
  // only at the path's own point of it.
  enum class Lights : uint8_t { AS_POINTS,
                                REAL_TORCHES,
                                SOFT_SUN };
  void IsCarried(uint32_t sheet, Lights lights = Lights::AS_POINTS) {
    picture_->LightWithRealTorches(lights == Lights::REAL_TORCHES);
    picture_->LightWithSoftSun((lights == Lights::SOFT_SUN) ? 5.f : 0.f);
    picture_->lamps_lit = lights != Lights::SOFT_SUN;
    if (!picture_->HangSheet(sheet)) return Check(false, "T-2: the sheet");
    const std::string test = (lights == Lights::REAL_TORCHES) ? "T-2 with real torches" : (lights == Lights::SOFT_SUN) ? "T-2 with a soft sun" : ("T-2 beside " + picture_->SheetName());
    // The share off is read in half percents: at the odd size 12 pairs drew so few paths again that one decided it. Leaves with
    // holes: the control needs its 300 paths joined past their second hit, and half the sheet is not there.
    const uint32_t pairs = ODD_PICTURE ? 48 : (sheet == HOLED_LEAVES) ? 24 : 12;
    struct Class {
      const char* name;
      size_t lit = 0;
      size_t off = 0;
      double light = 0.;
      double kept = 0.;
    };
    size_t deep = 0;  // paths joined past their second hit
    size_t deep_off = 0;
    // Paths that end on their own pixel's face, left out: the shift gives them no light, its Jacobian's cosine is 0 there.
    size_t own_face = 0;
    double own_light = 0.;
    const auto carry = [&](const std::vector<std::string>& defines, std::array<Class, 3>* classes) {
      deep = deep_off = own_face = 0;
      own_light = 0.;
      *classes = {{{"joined at the first hit"}, {"drawn again"}, {"at a light"}}};
      for (uint32_t pair = 0; pair < pairs; ++pair) {
        Chain chain(picture_);
        chain.frame.bounces = (sheet == 0) ? 1 : 2;
        chain.Restart(100 * pair);
        if (!chain.Frame(first_) || !chain.Paths(first_) || !picture_->SetReservoirs(chain.Slot(), std::vector<Stored>(PICTURE_PIXELS)) || !chain.Reuse(defines)) return false;
        const std::vector<Stored> before = picture_->Reservoirs(chain.LastSlot());
        const std::vector<Stored> after = picture_->Reservoirs(chain.Slot());
        const std::vector<Row4> positions = picture_->Positions();
        for (size_t pixel = 0; pixel < before.size(); ++pixel) {
          const double light = before[pixel].Luminance();
          if (!(light > 0.)) continue;
          if (OnItsFace(before[pixel], positions[pixel])) {
            ++own_face;
            own_light += light;
            continue;
          }
          Class& at = (*classes)[before[pixel].AtLight() ? 2 : (before[pixel].ReconnectionLength() > 2) ? 1
                                                                                                        : 0];
          const double kept = after[pixel].Luminance();
          ++at.lit;
          const bool off = std::abs(kept - light) > 0.01 * light;
          at.off += off ? 1 : 0;
          if (before[pixel].ReconnectionLength() > 3) {
            ++deep;
            deep_off += off ? 1 : 0;
          }
          at.light += light;
          at.kept += kept;
        }
      }
      return true;
    };
    std::array<Class, 3> classes;
    if (!carry({}, &classes)) return Check(false, test + ": the passes");
    for (const Class& at : classes) {
      Check(at.lit >= 300 && at.off * 200 <= at.lit && std::abs((at.kept / at.light) - 1.) <= 0.005,
            std::format("{}: a path {}: {} of {} keep other light ({:.3f} %), all together {:.6f} of it", test, at.name, at.off, at.lit, Share(at.off, at.lit), at.kept / at.light));
    }
    std::printf("     %s\n", std::format("{}: left out, {} paths on their own pixel's face, {:.3f} % of the light", test, own_face, 100. * own_light / (own_light + classes[0].light + classes[1].light + classes[2].light)).c_str());
    if (lights != Lights::AS_POINTS) {
      const bool ran = carry({"MUTANT_POINT_LOST"}, &classes);
      Check(ran && classes[2].lit >= 300 && classes[2].off * 2 >= classes[2].lit,
            std::format("{} control: the shift takes another point of the light, {:.1f} % of the {} paths at a light keep other light", test, Share(classes[2].off, classes[2].lit), classes[2].lit));
      picture_->LightWithRealTorches(false);
      picture_->LightWithSoftSun(0.f);
      picture_->lamps_lit = true;
      return;
    }
    if (!carry({"MUTANT_LEAF_COIN"}, &classes)) return Check(false, test + ": the passes");
    Check(deep >= 300 && deep_off * 100 >= deep, std::format("{} control: the pass-through drawn otherwise, {:.1f} % of the {} paths joined past their second hit keep other light", test, Share(deep_off, deep), deep));
    if (!carry({"MUTANT_LEAF_START"}, &classes)) return Check(false, test + ": the passes");
    Check(classes[1].off * 100 >= classes[1].lit, std::format("{} control: no start behind the sheet, {:.1f} % of the paths drawn again keep other light", test, Share(classes[1].off, classes[1].lit)));
    if (!picture_->HangSheet(0)) Check(false, "T-2: the sheet down");
  }

  // The pass's answer against TriesOf's for a frame whose motion is `motion` a pixel: pixels off the rule, of those judged.
  struct Verdict {
    size_t judged = 0;
    size_t off = 0;
    size_t edges = 0;
    size_t found = 0;
    size_t fresh = 0;      // no history
    size_t kept = 0;       // an old path kept
    size_t elsewhere = 0;  // of those, not the path of the pixel the motion names though that was valid
    size_t flags_off = 0;
  };
  Verdict Judge(const Chain& chain, const std::vector<std::array<double, 3>>& motion, const Seen& now, const Seen& before, const std::vector<Stored>& kept, const std::function<bool(size_t)>& judged) {
    Verdict verdict;
    const std::vector<Stored> own = picture_->Reservoirs(2);
    const std::vector<Stored> after = picture_->Reservoirs(chain.Slot());
    for (size_t pixel = 0; pixel < after.size(); ++pixel) {
      if (!now.Valid(pixel) || !judged(pixel)) continue;
      ++verdict.judged;
      const Tries tries = TriesOf(pixel, motion[pixel], chain.Constants().restirPT.temporalResampling.uniformRandomNumber, now, before, kept);
      if (tries.edge) {
        ++verdict.edges;
        continue;
      }
      const bool found = !tries.valid.empty();
      const Stored& path = after[pixel];
      const bool old = path.Weight() > 0.f && path.Seed() != own[pixel].Seed();
      const bool allowed = !old || std::ranges::any_of(tries.valid, [&](uint32_t other) { return kept[other].Seed() == path.Seed(); });
      const bool elsewhere = old && tries.first && kept[tries.valid.front()].Seed() != path.Seed();
      const bool added = path.M() == (found ? 2.f : 1.f);
      verdict.off += (!added || !allowed || elsewhere) ? 1 : 0;
      verdict.found += found ? 1 : 0;
      verdict.fresh += found ? 0 : 1;
      verdict.kept += old ? 1 : 0;
      verdict.elsewhere += elsewhere ? 1 : 0;
      verdict.flags_off += (path.Flag() == found) ? 1 : 0;
    }
    return verdict;
  }

 private:
  friend class FaceTest;  // its planes (faces.hpp)
  static void WithoutBoilingFilter(PtConstants* constants) { constants->restirPT.boilingFilter.enableBoilingFilter = 0; }
  static double Share(size_t part, size_t whole) { return 100. * static_cast<double>(part) / static_cast<double>(std::max<size_t>(whole, 1)); }
  static bool Failed(const std::string& what) {
    Check(false, what);
    return false;
  }

  // The picture's planes: which axis a surface point's plane is square to, or 3 where that is not clear.
  static size_t PlaneOf(const Row4& at) {
    const auto on = [](float value, float where) { return std::abs(value - where) < 1e-3f; };
    const std::array<bool, 3> flat = {on(at[0], 2.f) || on(at[0], 5.f), on(at[1], 0.f) || on(at[1], 2.5f), on(at[2], 9.f) || on(at[2], 2.f) || on(at[2], 5.f)};
    if (flat[0] + flat[1] + flat[2] != 1) return 3;
    return flat[0] ? 0 : (flat[1] ? 1 : 2);
  }

  // Whether a path joined at its first hit ends in its own pixel's plane: its direction was under the face, though not under
  // the normal map's normal.
  static bool OnItsFace(const Stored& path, const Row4& position) {
    const size_t axis = PlaneOf(position);
    return axis != 3 && path.ReconnectionLength() == 2 && std::abs(std::bit_cast<float>(path.words[axis]) - position[axis]) < 1e-3f;
  }

  // Whether such a path ends on its own pixel's triangle or behind it: from a drawn place a ray under the triangle leaves on its far side (rt_scene.hlsli RayStart),
  // so without the face rule it goes on behind it.
  static bool NotBeforeItsFace(const Stored& path, const Row4& position, const Row4& eye) {
    const size_t axis = PlaneOf(position);
    const float side = (axis != 3 && eye[axis] >= position[axis]) ? 1.f : -1.f;
    return axis != 3 && path.ReconnectionLength() == 2 && (std::bit_cast<float>(path.words[axis]) - position[axis]) * side < 1e-3f;
  }

  // The picture's own planes as the draws give them, toward the eye; none where the plane is not clear.
  static std::vector<uint32_t> DrawnPlanes(const std::vector<Row4>& positions, const Row4& eye) {
    std::vector<uint32_t> texels(positions.size());
    for (size_t pixel = 0; pixel < positions.size(); ++pixel) {
      const size_t axis = (positions[pixel][3] > 0.f) ? PlaneOf(positions[pixel]) : 3;
      if (axis == 3) continue;
      std::array<double, 3> normal = {};
      normal[axis] = (eye[axis] >= positions[pixel][axis]) ? 1. : -1.;
      texels[pixel] = tw_test::DrawnNormal(normal, false);
    }
    return texels;
  }

  // How many paths end on their own pixel's triangle. With the draws' normals none, whatever the surface: NVIDIA's face rule at every solid [NV: RTXDI FullSample
  // RAB_Surface.hlsli:316]. Without them (every other game, rt_rtxdi_pt_bridge.hlsli [OURS OP-256]) a matte surface has no rule: some of its paths do, none where it
  // shines and none where the normal map leaves the face's normal alone (PICTURE_FLAT): the tilt is the whole cause. The matte light of plants and cloth that shine
  // has no face rule there either, but their rays start on the plane's own side, as NVIDIA's: none ends on it; the control starts them by the drawn normal. A branch
  // or cloth that the draw names is a solid.
  void LeavesItsFace() {
    struct Look {
      const char* name;
      std::vector<std::string> picture;
      bool shines = false;
      bool drawn = false;
      bool own = false;  // some of the paths must end there
      std::vector<std::string> mutant;
    };
    const std::vector<Look> looks = {{.name = "a shiny surface, which has the face rule", .picture = {"PICTURE_F0=0.2314f"}, .shines = true},
                                     {.name = "no face rule, the face's own normal", .picture = {"PICTURE_FLAT"}},
                                     {.name = "as it is, no drawn normal, no face rule there", .own = true},
                                     {.name = "a shiny plant's or cloth's, whose rays start by the plane", .picture = {"PICTURE_F0=0.2314f", "PICTURE_STRAND=1"}, .shines = true},
                                     {.name = "control: a shiny plant's or cloth's, started by the drawn normal", .picture = {"PICTURE_F0=0.2314f", "PICTURE_STRAND=1"}, .shines = true, .own = true, .mutant = {"MUTANT_START_BY_NORMAL"}},
                                     {.name = "drawn, a shiny branch or cloth", .picture = {"PICTURE_F0=0.2314f", "PICTURE_STRAND=1"}, .shines = true, .drawn = true},
                                     {.name = "drawn, a shiny surface", .picture = {"PICTURE_F0=0.2314f"}, .shines = true, .drawn = true},
                                     {.name = "drawn, the face's own normal", .picture = {"PICTURE_FLAT"}, .drawn = true},
                                     {.name = "drawn, as it is", .drawn = true},
                                     {.name = "control: drawn, as it is, without the rule", .drawn = true, .own = true, .mutant = {"MUTANT_NO_FIRST_FACE_RULE"}}};
    for (const Look& look : looks) {
      picture_->more_defines = look.picture;
      picture_->module_defines = look.mutant;
      Chain chain(picture_);
      chain.frame.lobes = look.shines;
      chain.frame.sky_first = look.drawn;  // the light of a ray that goes on behind the ground
      if (!picture_->SetDrawnNormals({}) || !chain.Paths(first_)) return Check(false, "T-0: the new paths");
      if (look.drawn) {  // the same camera's picture again, with its triangles
        chain.Restart(1);
        if (!picture_->SetDrawnNormals(DrawnPlanes(picture_->Positions(), first_.eye)) || !chain.Paths(first_)) return Check(false, "T-0: the new paths, drawn");
      }
      const std::vector<Row4> positions = picture_->Positions();
      const std::vector<Stored> stored = picture_->Reservoirs(chain.Slot());
      size_t lit = 0;
      size_t own = 0;
      size_t own_inside = 0;
      double light = 0.;
      double own_light = 0.;
      for (size_t pixel = 0; pixel < stored.size(); ++pixel) {
        if (positions[pixel][3] <= 0.f || !(stored[pixel].Weight() > 0.f) || stored[pixel].ReconnectionLength() != 2) continue;
        ++lit;
        light += stored[pixel].Luminance();
        if (!(look.drawn ? NotBeforeItsFace(stored[pixel], positions[pixel], first_.eye) : OnItsFace(stored[pixel], positions[pixel]))) continue;
        const size_t axis = PlaneOf(positions[pixel]);
        ++own;
        own_light += stored[pixel].Luminance();
        bool inside = pixel % PICTURE_WIDTH > 0 && pixel % PICTURE_WIDTH < PICTURE_WIDTH - 1 && pixel >= PICTURE_WIDTH && pixel < PICTURE_PIXELS - PICTURE_WIDTH;
        for (const size_t other : {pixel - 1, pixel + 1, pixel - PICTURE_WIDTH, pixel + PICTURE_WIDTH}) {
          inside = inside && positions[other][3] > 0.f && PlaneOf(positions[other]) == axis && std::abs(positions[other][axis] - positions[pixel][axis]) < 1e-3f;
        }
        own_inside += inside ? 1 : 0;
      }
      const std::string text = std::format("T-0 {}: {} of {} paths joined at their first hit end on their own pixel's face{} ({:.3f} %, {:.3f} % of the light), {} of them inside it", look.name, own, lit, look.drawn ? " or behind it" : "", Share(own, lit), 100. * own_light / light, own_inside);
      if (look.own) {
#if defined(PICTURE_ODD)
        // The share of paths without the face rule is the scene's own and is asked at the plain size. Here the fault has to break the right play's bar, 0 paths.
        const bool seen = look.drawn ? own_inside >= 100 : own * 100 >= lit;
#else
        const bool seen = own * 100 >= lit;
#endif
        Check(seen && lit >= 1000, text);
      } else if (look.drawn) {
        Check(own == 0 && lit >= 1000, text);
      } else {
        Check(own_inside == 0 && own * 1000 <= lit && lit >= 1000, text);
      }
    }
    picture_->more_defines.clear();
    picture_->module_defines.clear();
    if (!picture_->SetDrawnNormals({})) Check(false, "T-0: the picture without its triangles again");
  }

  // Every other tile a plant's or cloth's, all of them shiny: those have no face rule, the others have it, in this frame and read back as the
  // last one's. The controls: the exception left out; the mark not read back.
  void PlantsHaveNoFaceRule() {
    for (const std::string mutant : {"", "MUTANT_STRAND_FACE", "MUTANT_LAST_STRAND_LOST"}) {
      picture_->more_defines = {"PICTURE_F0=0.2314f", "PICTURE_STRAND=0"};
      if (!mutant.empty()) picture_->more_defines.push_back(mutant);
      Chain chain(picture_);
      chain.frame.lobes = true;
      const bool ran = chain.Frame(first_) && chain.Paths(first_);
      const std::array<Seen, 2> frames = {Surfaces(picture_, chain, false, true), Surfaces(picture_, chain, true, true)};
      picture_->more_defines.clear();
      if (!ran) return Check(false, "T-0b: the passes");
      std::array<size_t, 2> pixels = {};                // the others', the plants'
      std::array<std::array<size_t, 2>, 2> ruled = {};  // this frame's and the last one's, each with those two
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        if (!frames[0].Valid(pixel) || !frames[1].Valid(pixel)) continue;
        const size_t plant = frames[0].Strand(pixel) ? 1 : 0;
        ++pixels[plant];
        for (size_t frame = 0; frame < 2; ++frame) ruled[frame][plant] += frames[frame].HasFaceRule(pixel) ? 1 : 0;
      }
      const std::string text = std::format("the face rule on {} (last frame's {}) of {} pixels of plants and cloth, on {} ({}) of {} others", ruled[0][1], ruled[1][1], pixels[1],
                                           ruled[0][0], ruled[1][0], pixels[0]);
      const bool others = pixels[0] >= 1000 && pixels[1] >= 1000 && ruled[0][0] * 10 >= pixels[0] * 9 && ruled[1][0] * 10 >= pixels[0] * 9;
      if (mutant.empty()) {
        Check(others && ruled[0][1] == 0 && ruled[1][1] == 0, "T-0b: " + text);
      } else {
        Check(others && ruled[1][1] * 10 >= pixels[1] * 9 && (ruled[0][1] == 0) == (mutant == "MUTANT_LAST_STRAND_LOST"), "T-0b control: " + mutant + ": " + text);
      }
    }
  }

  // T-4: whichever pixel the motion names, so with its own history and with one from 60 pixels (metres) beside it, where another
  // surface sees other vertices.
  // MUTANT_PREV_START_0 can not show here: any odds the pass gives the last frame's surface still share a path's light out
  // between the two frames, whose shares add up to 1 (NVIDIA's plain room shows it, one frame alone).
  void IsUnbiased() {
    CompareLight(picture_, {{.name = "T-4 its own history", .good = true},
                            {.name = "T-4 a history 60 pixels beside", .beside = true, .good = true},
                            {.name = "T-4 control: beside, no shadow rays", .beside = true, .defines = {"MUTANT_BRIDGE_VIS_1"}, .brighter = true},
                            {.name = "T-4 control: beside, a kept path's shadow unchecked", .arm = PtArm::NO_SHADOW_CHECK, .beside = true, .brighter = true},
                            {.name = "T-4 control: beside, weighed on a white surface", .beside = true, .defines = {"MUTANT_TARGET_WHITE"}, .seeds = 24}});
    // The first scene, whose edge pixels keep their own colours: a hit past the screen's edge has its edge pixel's (HitAlbedo),
    // which changes with the camera, so a kept path holds the light its hit had when it was drawn. Open until the hits read
    // their own materials, as NVIDIA's do (R-2386).
    CompareLight(picture_, {{.name = "T-4 the first scene, hits past the screen's edge with its pixels' colours", .good = true, .open = "the stand-in colour of a hit without its own material, not the pass (R-2386)"}}, {.box = 0.f, .even_hits = false});
  }

  void AddsUp() {
    for (const bool reconstructed : {true, false}) {
      Chain chain(picture_);
      chain.frame.reconstructed = reconstructed;
      if (!reconstructed) {
        chain.change = WithoutBoilingFilter;
      }
      const uint32_t most = reconstructed ? 21 : 9;
      size_t off = 0;
      size_t other_off = 0;
      size_t judged = 0;
      size_t flags = 0;
      for (uint32_t number = 1; number <= 24; ++number) {
        if (!chain.Frame(first_)) return Check(false, "T-1: the passes");
        if (number != 1 && number != 2 && number != 9 && number != 10 && number < 21) continue;
        const std::vector<Row4> positions = picture_->Positions();
        const std::vector<Stored> stored = picture_->Reservoirs(chain.Slot());
        for (size_t pixel = 0; pixel < stored.size(); ++pixel) {
          if (positions[pixel][3] <= 0.f) continue;
          ++judged;
          off += (stored[pixel].M() != static_cast<float>(std::min(number, most))) ? 1 : 0;
          other_off += (stored[pixel].M() != static_cast<float>(std::min(number, 30 - most))) ? 1 : 0;
          flags += (stored[pixel].Flag() && number > 1) ? 1 : 0;
        }
      }
      const char* const with = reconstructed ? "with Ray Reconstruction" : "without Ray Reconstruction";
      Check(off == 0 && judged > 0, std::format("T-1: M is not min(frame, {}) at {} of {} pixels {}", most, off, judged, with));
      Check(other_off * 3 >= judged, std::format("T-1 control: the other denoiser's {} is off at {:.1f} %", 30 - most, Share(other_off, judged)));
      Check(flags == 0, std::format("T-10: {} pixels that found their history ask for more neighbours {}", flags, with));
    }
  }

  void FindsItsPixel() {
    for (const std::string mutant : {"", "MUTANT_MOTION_0"}) {
      Chain chain(picture_);
      if (!chain.Frame(first_) || !chain.Paths(second_)) return Check(false, "T-3: the passes");
      const Seen now = Surfaces(picture_, chain, false);
      const Seen before = Surfaces(picture_, chain, true);
      const std::vector<Stored> kept = picture_->Reservoirs(chain.LastSlot());
      if (!chain.Reuse(mutant.empty() ? std::vector<std::string>{} : std::vector{mutant})) return Check(false, "T-3: the temporal pass");
      std::vector<std::array<double, 3>> motion(PICTURE_PIXELS);
      for (size_t pixel = 0; pixel < motion.size(); ++pixel) {
        const Row4& at = now.Position(pixel);
        const std::array<double, 3> seen = PixelOf(first_, {at[0], at[1], at[2]});
        motion[pixel] = {seen[0] - static_cast<double>(pixel % PICTURE_WIDTH), seen[1] - static_cast<double>(pixel / PICTURE_WIDTH), seen[2] - at[3]};
      }
      const Verdict verdict = Judge(chain, motion, now, before, kept, [](size_t) { return true; });
      if (mutant.empty()) {
        Check(verdict.off == 0 && verdict.judged >= 10000 && verdict.edges * 100 <= verdict.judged && verdict.fresh >= 100 && verdict.kept >= 1000,
              std::format("T-3: {} of {} pixels off the ten tries' rule ({} with history, {} without, {} keep an old path, {} at a rule's edge)", verdict.off, verdict.judged, verdict.found, verdict.fresh,
                          verdict.kept, verdict.edges));
        Check(verdict.flags_off == 0, std::format("T-10: {} pixels whose word for the spatial pass is not \"no history\"", verdict.flags_off));
      } else {
        Check(verdict.off * 100 >= verdict.judged, std::format("T-3 control: without motion {:.1f} % are off it", Share(verdict.off, verdict.judged)));
      }
    }
  }

  // No history: live old reservoirs around, every pixel keeps its own new path; and nothing stays on the sky.
  void WithoutHistory() {
    Chain chain(picture_);
    if (!chain.Frame(first_)) return Check(false, "T-5: the passes");
    Stored live;
    live.words[3] = live.words[12] = live.words[13] = live.words[14] = std::bit_cast<uint32_t>(1.f);
    live.words[5] = 0x3C00u << 16;
    for (const bool history : {false, true}) {
      chain.frame.history = history;
      if (!picture_->SetReservoirs(1 - chain.Slot(), std::vector<Stored>(PICTURE_PIXELS, live)) || !chain.Paths(first_)) return Check(false, "T-5: the new paths");
      const std::vector<Stored> planted = picture_->Reservoirs(chain.Slot());
      if (!chain.Reuse()) return Check(false, "T-5: the temporal pass");
      const std::vector<Row4> positions = picture_->Positions();
      const std::vector<Stored> own = picture_->Reservoirs(2);
      const std::vector<Stored> after = picture_->Reservoirs(chain.Slot());
      size_t surfaces = 0;
      size_t off = 0;
      size_t two = 0;
      size_t sky = 0;
      size_t live_before = 0;
      size_t live_after = 0;
      for (size_t pixel = 0; pixel < after.size(); ++pixel) {
        const Stored& a = after[pixel];
        const Stored& b = own[pixel];
        if (positions[pixel][3] <= 0.f) {
          ++sky;
          live_before += (planted[pixel].M() > 0.f) ? 1 : 0;
          live_after += (a.M() > 0.f || a.Weight() != 0.f) ? 1 : 0;
          continue;
        }
        ++surfaces;
        two += (a.M() == 2.f) ? 1 : 0;
        bool same = a.M() == 1.f && ((b.Weight() > 0.f) ? std::abs(a.Weight() - b.Weight()) <= 1e-6f * b.Weight() : a.Weight() == 0.f);
        if (b.Weight() > 0.f) {
          for (const size_t word : {0u, 1u, 2u, 6u, 7u, 8u, 9u, 10u, 12u, 13u, 14u, 15u}) same = same && a.words[word] == b.words[word];
          same = same && (a.words[11] & ~0x80u) == (b.words[11] & ~0x80u);
          // The normal is unpacked, made a unit vector and packed again: a last bit.
          for (const uint32_t shift : {0u, 16u}) same = same && std::abs(static_cast<int>((a.words[4] >> shift) & 0xFFFFu) - static_cast<int>((b.words[4] >> shift) & 0xFFFFu)) <= 1;
          same = same && std::abs(static_cast<int>(a.words[5] & 0xFFFFu) - static_cast<int>(b.words[5] & 0xFFFFu)) <= 1;
        }
        off += same ? 0 : 1;
      }
      if (history) {
        Check(two * 100 >= surfaces * 99, std::format("T-5 control: with it {:.2f} % hold two frames' paths", Share(two, surfaces)));
      } else {
        Check(off == 0 && surfaces > 0, std::format("T-5: without history {} of {} pixels hold other than their own new path", off, surfaces));
        Check(live_after == 0 && live_before == sky && sky >= 500, std::format("T-6: {} of {} live reservoirs on the sky stay ({} there before)", live_after, sky, live_before));
      }
    }
  }

  void FeedsTheDuplicationMap() {
    std::vector<uint32_t> ids(PICTURE_PIXELS);
    std::vector<std::array<uint8_t, 2>> map(PICTURE_PIXELS);
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      ids[pixel] = 0xABCD0000u + pixel;
      map[pixel] = {static_cast<uint8_t>((pixel * 7) & 255u), 251};
    }
    struct Case {
      const char* name;
      bool reconstructed;
      bool lean;
      const char* mutant;
    };
    for (const Case& at : {Case{"the only reuse pass", true, true, ""}, Case{"a spatial pass after it", true, false, ""}, Case{"no duplication map", false, true, ""}, Case{"control: always written", true, false, "MUTANT_DUP_INPUTS_ALWAYS"}}) {
      Chain chain(picture_);
      chain.frame.reconstructed = at.reconstructed;
      chain.frame.lean = at.lean;
      for (int number = 0; number < 3; ++number) {
        if (!chain.Frame(first_)) return Check(false, "T-7: the passes");
      }
      if (!chain.Paths(first_) || !picture_->SetSampleIds(ids) || !picture_->SetDuplicationMap(map) || !chain.Reuse((*at.mutant != '\0') ? std::vector<std::string>{at.mutant} : std::vector<std::string>{})) {
        return Check(false, "T-7: the temporal pass");
      }
      const std::vector<Stored> after = picture_->Reservoirs(chain.Slot());
      const std::vector<uint32_t> ids_after = picture_->SampleIds();
      const std::vector<std::array<uint8_t, 2>> map_after = picture_->DuplicationMap();
      size_t untouched = 0;
      size_t off = 0;
      for (size_t pixel = 0; pixel < after.size(); ++pixel) {
        untouched += (ids_after[pixel] == ids[pixel] && map_after[pixel] == map[pixel]) ? 1 : 0;
        const uint32_t id = (after[pixel].Weight() == 0.f) ? 0 : after[pixel].Seed();
        const float age = std::min(1.f, static_cast<float>(after[pixel].Age()) / 40.f) * 255.f;
        off += (ids_after[pixel] == id && map_after[pixel][0] == map[pixel][0] && std::abs(static_cast<float>(map_after[pixel][1]) - age) <= 0.501f) ? 0 : 1;
      }
      if (at.lean && at.reconstructed) {
        Check(off == 0, std::format("T-7: {}: {} pixels' number, age or kept count off", at.name, off));
      } else if (*at.mutant != '\0') {
        Check(untouched * 10 <= after.size(), std::format("T-7 {}: {:.1f} % left alone", at.name, Share(untouched, after.size())));
      } else {
        Check(untouched == after.size(), std::format("T-7: {}: {} pixels written", at.name, after.size() - untouched));
      }
    }
  }

  void CountsDuplicates() {
    Chain chain(picture_);
    for (int number = 0; number < 24; ++number) {
      if (!chain.Frame(first_)) return Check(false, "T-8: the passes");
    }
    std::vector<std::array<uint8_t, 2>> map(PICTURE_PIXELS);
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) map[pixel] = {static_cast<uint8_t>((pixel * 37) & 255u), 0};
    if (!chain.Paths(first_)) return Check(false, "T-8: the passes");
    const std::vector<Stored> own = picture_->Reservoirs(chain.Slot());
    const std::vector<Row4> positions = picture_->Positions();
    for (const std::string mutant : {"", "MUTANT_DUP_COUNT_0"}) {
      if (!picture_->SetReservoirs(chain.Slot(), own) || !picture_->SetDuplicationMap(map) || !chain.Reuse(mutant.empty() ? std::vector<std::string>{} : std::vector{mutant})) return Check(false, "T-8: the temporal pass");
      const std::vector<Stored> after = picture_->Reservoirs(chain.Slot());
      size_t judged = 0;
      size_t off = 0;
      for (size_t pixel = 0; pixel < after.size(); ++pixel) {
        if (positions[pixel][3] <= 0.f) continue;
        // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/TemporalResampling.hlsli:405-416 at NVIDIA's 20 and 0.5.
        const double history = 20. - (19. * std::pow(map[pixel][0] / 288., 0.1));
        if (map[pixel][0] != 0 && std::abs(history - std::round(history)) < 1e-4) continue;
        ++judged;
        off += (after[pixel].M() != 1.f + static_cast<float>(std::max(1, static_cast<int>(history)))) ? 1 : 0;
      }
      if (mutant.empty()) {
        Check(off == 0 && judged >= 10000, std::format("T-8: the history cut by duplicates is off its formula at {} of {} pixels", off, judged));
      } else {
        Check(off * 10 >= judged * 9, std::format("T-8 control: the count 0 is off it at {:.1f} %", Share(off, judged)));
      }
    }
  }

  void Ages() {
    for (const bool reconstructed : {true, false}) {
      Chain chain(picture_);
      chain.frame.reconstructed = reconstructed;
      if (!reconstructed) {
        chain.change = WithoutBoilingFilter;
      }
      if (!chain.Frame(first_) || !chain.Frame(first_) || !chain.Paths(first_)) return Check(false, "T-9: the passes");
      std::vector<Stored> kept = picture_->Reservoirs(chain.LastSlot());
      for (size_t pixel = 0; pixel < kept.size(); ++pixel) kept[pixel].words[11] = (kept[pixel].words[11] & ~31u) | (28u + static_cast<uint32_t>(pixel % 4));
      if (!picture_->SetReservoirs(chain.LastSlot(), kept) || !chain.Reuse()) return Check(false, "T-9: the temporal pass");
      const std::vector<Stored> own = picture_->Reservoirs(2);
      const std::vector<Stored> after = picture_->Reservoirs(chain.Slot());
      const std::vector<Row4> positions = picture_->Positions();
      size_t judged = 0;
      size_t off = 0;
      size_t dropped = 0;
      for (size_t pixel = 0; pixel < after.size(); ++pixel) {
        if (positions[pixel][3] <= 0.f) continue;
        ++judged;
        // Without Ray Reconstruction a path older than 30 frames goes, and with it its pixel's history.
        const uint32_t age = std::min(31u, kept[pixel].Age() + 1);
        const bool stays = reconstructed || age <= 30;
        const bool old = after[pixel].Weight() > 0.f && after[pixel].Seed() != own[pixel].Seed();
        dropped += stays ? 0 : 1;
        off += (after[pixel].M() == (stays ? 3.f : 1.f) && after[pixel].Age() == (old ? age : 0u) && (stays || !old)) ? 0 : 1;
      }
      Check(off == 0 && judged >= 10000 && (reconstructed ? dropped == 0 : dropped * 3 >= judged),
            std::format("T-9: {} of {} pixels off the paths' age {} ({:.1f} % too old to stay)", off, judged, (reconstructed ? "with Ray Reconstruction" : "without"), Share(dropped, judged)));
    }
  }

  // The boiling filter, by the reservoirs of the same frame without it.
  void DropsBoiling() {
    Chain chain(picture_);
    chain.frame.reconstructed = false;
    if (!chain.Frame(first_) || !chain.Paths(first_)) return Check(false, "T-11: the passes");
    std::vector<Stored> own = picture_->Reservoirs(chain.Slot());
    if (!PlantBoiling(picture_->Positions(), &own)) return Check(false, "T-11: no path has light");
    chain.change = WithoutBoilingFilter;
    if (!picture_->SetReservoirs(chain.Slot(), own) || !chain.Reuse()) return Check(false, "T-11: without the filter");
    const std::vector<Stored> open = picture_->Reservoirs(chain.Slot());
    chain.change = nullptr;
    if (!picture_->SetReservoirs(chain.Slot(), own) || !chain.Reuse({"CONTROL_BOIL_NARROW"})) return Check(false, "T-11: with the narrow filter");
    const std::vector<Stored> narrow = picture_->Reservoirs(chain.Slot());
    if (!picture_->SetReservoirs(chain.Slot(), own) || !chain.Reuse()) return Check(false, "T-11: with the filter");
    const std::vector<Stored> after = picture_->Reservoirs(chain.Slot());
    size_t apart = 0;
    for (size_t pixel = 0; pixel < after.size(); ++pixel) apart += (narrow[pixel].words != after[pixel].words) ? 1 : 0;
    Check(apart == 0, std::format("T-11: the filter for cards below 32 lanes writes other paths than NVIDIA's at {} pixels", apart));
    for (const double strength : {0.2, 0.4}) {
      const std::vector<Brightness> bright = TooBright(open, strength);
      size_t off = 0;
      size_t dropped = 0;
      size_t lit = 0;
      for (size_t pixel = 0; pixel < after.size(); ++pixel) {
        if (bright[pixel] == Brightness::AT_THRESHOLD) continue;
        const bool drop = bright[pixel] == Brightness::OVER;
        lit += (open[pixel].Luminance() > 0.f) ? 1 : 0;
        dropped += drop ? 1 : 0;
        off += (after[pixel].words == (drop ? Stored{} : open[pixel]).words || (drop && after[pixel].M() == 0.f && after[pixel].Weight() == 0.f)) ? 0 : 1;
      }
      if (strength == 0.2) {
        Check(off == 0 && dropped >= 100, std::format("T-11: the boiling filter is off its rule at {} pixels ({} of {} lit ones dropped)", off, dropped, lit));
      } else {
        Check(off >= 20, std::format("T-11 control: at the strength 0.4 {} pixels would be off", off));
      }
    }
    chain.frame.reconstructed = true;
    if (!picture_->SetReservoirs(chain.Slot(), own) || !chain.Reuse()) return Check(false, "T-11: with Ray Reconstruction");
    const std::vector<Stored> reconstructed = picture_->Reservoirs(chain.Slot());
    size_t dropped = 0;
    for (size_t pixel = 0; pixel < reconstructed.size(); ++pixel) dropped += (open[pixel].M() > 0.f && reconstructed[pixel].M() == 0.f) ? 1 : 0;
    Check(dropped == 0, std::format("T-11 control: with Ray Reconstruction the filter is off: {} dropped", dropped));
  }

  // The box moved along x since the last frame: its pixels' history is where its motion says.
  void FollowsObjects() {
    constexpr double STEP = 0.35;
    for (const bool told : {true, false}) {
      Chain chain(picture_);
      if (!picture_->MoveBox(0.f) || !chain.Frame(first_) || !picture_->MoveBox(static_cast<float>(STEP))) return Check(false, "T-12: the last frame");
      chain.frame.game_motion = told;
      if (!chain.Paths(first_)) return Check(false, "T-12: the new paths");
      const Seen now = Surfaces(picture_, chain, false);
      const Seen before = Surfaces(picture_, chain, true);
      const std::vector<Stored> kept = picture_->Reservoirs(chain.LastSlot());
      std::vector<std::array<double, 3>> motion(PICTURE_PIXELS);
      std::vector<Row4> texels(PICTURE_PIXELS);
      const auto on_box = [&](size_t pixel) {
        const Row4& at = now.Position(pixel);
        const double x = at[0] - STEP;
        return at[1] > 0.01f && at[1] < 2.51f && x > 1.99 && x < 5.01 && at[2] > 1.99f && at[2] < 5.01f;
      };
      for (size_t pixel = 0; pixel < motion.size(); ++pixel) {
        const Row4& at = now.Position(pixel);
        const std::array<double, 3> here = PixelOf(first_, {at[0], at[1], at[2]});
        const std::array<double, 3> last = PixelOf(first_, {at[0] - (on_box(pixel) ? STEP : 0.), at[1], at[2]});
        texels[pixel] = now.Valid(pixel) ? Row4{static_cast<float>(last[0] - here[0]), static_cast<float>(last[1] - here[1])} : Row4{};
        motion[pixel] = {texels[pixel][0], texels[pixel][1], here[2] - at[3]};
      }
      if (!picture_->SetMotion(texels) || !chain.Reuse()) return Check(false, "T-12: the temporal pass");
      const Verdict box = Judge(chain, motion, now, before, kept, on_box);
      const Verdict all = Judge(chain, motion, now, before, kept, [](size_t) { return true; });
      if (told) {
        Check(all.off == 0 && box.judged >= 500 && box.kept >= 100,
              std::format("T-12: a box moved {} m: {} of {} pixels off the rule ({} on the box: {} with history, {} without, {} keep an old path)", STEP, all.off, all.judged, box.judged, box.found, box.fresh, box.kept));
      } else {
        Check(box.elsewhere * 10 >= box.kept, std::format("T-12 control: by the camera's motion alone {:.1f} % of the box's old paths are another pixel's", Share(box.elsewhere, box.kept)));
      }
    }
    if (!picture_->MoveBox(0.f)) Check(false, "T-12: the box back");
  }

  // The lamps' list turned round between the frames: a kept path's lamp is the same lamp.
  void KnowsItsLamps() {
    struct Case {
      const char* name;
      bool turned;
      bool mapped;
      std::vector<std::string> defines;
      size_t off = 0;
    };
    std::array<Case, 4> cases = {{{"", false, true, {}}, {"the list turned round", true, true, {}}, {"control: without its map", true, false, {}}, {"control: the last frame's list read", true, true, {"MUTANT_LIGHT_PREVIOUS"}}}};
    size_t lamps = 0;
    for (uint32_t pair = 0; pair < 4; ++pair) {
      Chain chain(picture_);
      chain.Restart(100 * pair);
      if (!chain.Frame(first_) || !chain.Paths(first_)) return Check(false, "T-13: the passes");
      for (const Stored& path : picture_->Reservoirs(chain.LastSlot())) lamps += (path.AtLight() && path.Luminance() > 0.f) ? 1 : 0;
      std::vector<Stored> straight;
      for (Case& at : cases) {
        picture_->lamps_turned = at.turned;
        picture_->lamps_mapped = at.mapped;
        const bool ran = picture_->SetReservoirs(chain.Slot(), std::vector<Stored>(PICTURE_PIXELS)) && chain.Reuse(at.defines);
        picture_->lamps_turned = false;
        picture_->lamps_mapped = true;
        if (!ran) return Check(false, "T-13: the temporal pass");
        const std::vector<Stored> after = picture_->Reservoirs(chain.Slot());
        if (!at.turned) {
          straight = after;
          continue;
        }
        for (size_t pixel = 0; pixel < after.size(); ++pixel) {
          at.off += (std::bit_cast<uint32_t>(after[pixel].Luminance()) != std::bit_cast<uint32_t>(straight[pixel].Luminance())) ? 1 : 0;
        }
      }
    }
    for (const Case& at : cases) {
      if (!at.turned) continue;
      const bool good = at.mapped && at.defines.empty();
      Check(lamps >= 300 && (good ? at.off == 0 : at.off >= 100), std::format("T-13 {}: {} pixels show other light ({} paths end at a light)", at.name, at.off, lamps));
    }
  }

  Picture* picture_;
  PictureCamera first_;
  PictureCamera second_;
};

}  // namespace tw_rt_pt
