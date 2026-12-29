/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A leaf, cloth or sail is one material for light samples and for the rays (L-1), a path takes three random numbers at every surface
// (L-2), its first segment is the ray that was traced (L-3), and it sends a path the same light in and out of sight (L-4). Functions and whole paths through leaf.hlsl on the test picture, each
// with a planted fault that must miss the same limit.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"

namespace tw_rt_pt {

class LeafTest {
 public:
  LeafTest(Gpu* gpu, const std::string& repository, const std::string& include) : picture_(gpu, repository, include), camera_(PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12)), away_(PictureCameraAt({-2., 3.1, -9.}, 3.3, -0.12)) {}

  void Run() {
    if (!picture_.Create()) return Check(false, "L: the picture's scene");
    for (const uint32_t sheet : {CLOTH, LEAVES}) {
      if (!picture_.HangSheet(sheet)) return Check(false, "L: the sheet");
      for (const Kind& kind : KINDS) {
        for (const std::string mutant : {"", "MUTANT_LEAF_WHOLE_FRONT"}) IsOneMaterial(kind, mutant);
        if (kind.sun) continue;
        for (const std::string mutant : {"MUTANT_LEAF_BACK_DARK", "MUTANT_LEAF_TORCH_START", AS_A_WALL}) IsOneMaterial(kind, mutant);
      }
      for (const std::string control : {"", "CONTROL_THIN_SEEN"}) {
        for (const bool behind : {false, true}) SeenAsUnseen(control, behind);
      }
      picture_.game_ambient_kept = true;
      for (const std::string control : {"", (sheet == CLOTH) ? CLOTH_AS_LEAVES : LEAVES_AS_CLOTH}) {
        for (const bool behind : {false, true}) SeenAsUnseen(control, behind, control == CLOTH_AS_LEAVES || (sheet == LEAVES && control.empty()));
      }
      picture_.game_ambient_kept = false;
      picture_.sun_up = picture_.lamps_lit = true;
      picture_.LightWithRealTorches(false);
      if (!Pass("", {"PICTURE_GBUFFER"}, 1)) return Check(false, "L: the picture's G-buffer");
      for (const std::string mutant : {"", "MUTANT_LEAF_NUMBERS"}) TakesThreeNumbers(mutant);
      for (const std::string control : {"", "CONTROL_SURFACE_PLACE"}) StartsWhereItsRayDid(control);
    }
  }

 private:
  struct Kind {
    const char* name;
    bool sun;
    bool real;
  };
  static constexpr std::array KINDS = {Kind{"the sun's", true, false}, Kind{"the lamps'", false, false}, Kind{"real torches'", false, true}};
  static constexpr const char* AS_A_WALL = "MUTANT_LEAF_WHOLE_FRONT and MUTANT_LEAF_BACK_DARK";  // two defines
  static constexpr const char* CLOTH_AS_LEAVES = "MUTANT_CLOTH_AS_LEAVES";
  static constexpr const char* LEAVES_AS_CLOTH = "MUTANT_LEAVES_AS_CLOTH";
  static constexpr size_t ROWS = 4;  // a pixel's
  static constexpr uint32_t FRAMES = 4;

  bool Pass(const std::string& file, std::vector<std::string> defines, uint32_t frame_index) {
    std::erase(defines, "");
    const twattila::dlaa_helper::PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = frame_index, .bounces = 2, .reconstructed = true, .eye = camera_.eye, .previous_eye = camera_.eye, .second_previous_eye = camera_.eye};
    const PictureCamera& camera = look_away_ ? away_ : camera_;
    return picture_.Run(file, defines, twattila::dlaa_helper::MakePtConstants(frame), camera, camera);
  }
  static std::string Named(const std::string& fault) { return fault.empty() ? "" : fault + ": "; }

  // A sheet gives back a solid surface's light times the share of its draws that leave in front, and that of one turned to the back times
  // the share that leaves there, within 1 %: the same light from one direction or from a white sky leaves it alike. The sun is on one side,
  // the lamps on both, a sheet's sides in turn alike. With the whole front it gives 1.54 times that under the sun (cloth; leaves 1.33) and
  // 1.35 (1.25) under the lamps; with nothing from behind, or with that ray started in front of the sheet, 0.65 (0.75). Under the lamps each
  // side is judged alone too: with the front whole AND nothing from behind, a wall's light, the two sides' sum stays within 0.2 % of right,
  // the right side alone gives 0.91 (0.93), the left 1.08 (1.06); of real torches 0.88 (0.91) and 1.11 (1.07).
  void IsOneMaterial(const Kind& kind, const std::string& mutant) {
    const bool by_sun = kind.sun;
    const bool as_a_wall = mutant == AS_A_WALL;
    picture_.sun_up = by_sun;
    picture_.lamps_lit = !by_sun;
    picture_.LightWithRealTorches(kind.real);
    const std::string test = std::format("{}L-1 {} in {} light", Named(mutant), picture_.SheetName(), kind.name);
    // For the exact picture's route form: no bounce, and a camera that does not show the sheet, or the screen answers for it.
    look_away_ = true;
    picture_.path_bounces = 0;
    std::vector<std::string> defines = {"LEAF_SAMPLES", mutant};
    if (as_a_wall) defines = {"LEAF_SAMPLES", "MUTANT_LEAF_WHOLE_FRONT", "MUTANT_LEAF_BACK_DARK"};
    const bool ran = Pass(LEAF, defines, 1);
    look_away_ = false;
    picture_.path_bounces = 1;
    if (!ran) return Check(false, test + ": the pass");
    const std::vector<Row4> rows = picture_.Rows(PICTURE_PIXELS * ROWS);
    struct Part {
      bool behind;
      float side;  // of the sheet that is seen: 0 both
    };
    for (const auto& [behind, side] : {Part{false, 0.f}, Part{true, 0.f}, Part{false, -1.f}, Part{false, 1.f}}) {
      if (behind && (!by_sun || !mutant.empty())) continue;
      if (side == 0.f ? as_a_wall : (by_sun || !(mutant.empty() || as_a_wall))) continue;
      size_t points = 0;
      double passed = 0.;
      std::array<double, 4> sheet = {};
      std::array<double, 4> solid = {};
      std::array<double, 4> turned = {};
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const Row4* const row = &rows[pixel * ROWS];
        if (row[0][0] == 0.f || (row[0][1] != 0.f) != behind || (side != 0.f && row[1][3] != side)) continue;
        ++points;
        passed += row[0][2] / 64.;
        for (size_t who = 0; who < 3; ++who) {
          sheet[who] += row[1 + who][0];
          solid[who] += row[1 + who][1];
          turned[who] += row[1 + who][2];
        }
        sheet[3] += row[3][3];
      }
      const double through = passed / static_cast<double>(std::max<size_t>(points, 1));
      // The route form's surface is the ray's own, so it has no solid one beside it: the exact picture's, whose light it must give too.
      solid[3] = solid[2];
      turned[3] = turned[2];
      constexpr std::array NAMES = {"the module's bridge", "the helper's paths", "the exact picture", "the exact picture's route form"};
      for (size_t who = 0; who < NAMES.size(); ++who) {
        // A real torch's one sample a point is too noisy for the paths' row, and a very bright one is cut there (TORCH_SAMPLE_MOST); the
        // route form draws a point of its own. The exact picture has none of the faults; under the sun its fault is the ground's record
        // (leaf.hlsl), its route form's the paths' (SunLit).
        if ((who % 2 == 1 && kind.real) || (who >= 2 && !by_sun && !mutant.empty())) continue;
        const double expected = (solid[who] * (1. - through)) + (turned[who] * through);
        const double ratio = sheet[who] / expected;
        const char* seen = behind ? "from behind" : "in front";
        if (!by_sun) seen = (side == 0.f) ? "on both sides" : ((side < 0.f) ? "on the left side" : "on the right side");
        const std::string text = std::format("{}, {}, {}: {:.4f} of what its draws give ({:.4f} of them pass through, {} points)", test, seen, NAMES[who], ratio, through, points);
        const bool enough = points >= 10'000 && expected > 0. && (by_sun || side != 0.f || std::min(solid[who], turned[who]) >= 0.8 * std::max(solid[who], turned[who]));
        bool caught = ratio < 0.8;
        if (mutant == "MUTANT_LEAF_WHOLE_FRONT") caught = ratio > (by_sun ? 1.3 : 1.2);
        if (as_a_wall) caught = std::abs(ratio - 1.) > 0.04;
        Check(enough && (mutant.empty() ? std::abs(ratio - 1.) <= 0.01 : caught), text);
      }
    }
  }

  // A sheet the camera sees gives a path the light it gives one out of sight: its own, of both sides, within 1 %, by the helper's path and by
  // the exact picture's route form. The screen's answer instead (CONTROL_THIN_SEEN) is a whole front's sun and the shade, nothing from
  // behind: calculated 1.77 (cloth) and 1.53 (leaves) times that in front, 0.43 and 0.60 from behind. In the player's frame alone, with the
  // game's sun given: without it no path here asks the screen. One material: a tile without a base colour has none to take out.
  // Both also beside another ambient occlusion method, where the screen's light is the game's own (nothing here, as a game's cloth from
  // behind). Cloth is lit by itself there too: by the rule of leaves (CLOTH_AS_LEAVES, the helper's path alone) none of the sun arrives.
  // Leaves take the screen's light there (`by_screen`), which holds what comes through them: none arrives here, and by the rule of cloth
  // (LEAVES_AS_CLOTH, the helper's path alone) all of it, in a game a second time.
  void SeenAsUnseen(const std::string& control, bool behind, bool by_screen = false) {
    picture_.sun_up = picture_.game_sun_given = true;
    picture_.lamps_lit = false;
    picture_.LightWithRealTorches(false);
    const std::string test = std::format("{}L-4 {} in sight{}, the sun {}", Named(control), picture_.SheetName(), picture_.game_ambient_kept ? " beside the game's ambient" : "",
                                         behind ? "from behind" : "in front");
    if (!behind) std::swap(camera_, sunny_);
    bool ran = Pass("", {"PICTURE_GBUFFER", "PICTURE_ONE_MATERIAL"}, 1);
    picture_.path_bounces = 0;
    ran = ran && Pass(LEAF, {"LEAF_SAMPLES", control}, 1);
    picture_.path_bounces = 1;
    if (!behind) std::swap(camera_, sunny_);
    picture_.game_sun_given = false;
    if (!ran) return Check(false, test + ": the pass");
    const std::vector<Row4> rows = picture_.Rows(PICTURE_PIXELS * ROWS);
    size_t points = 0;
    double passed = 0.;
    std::array<double, 2> sheet = {};
    std::array<double, 2> solid = {};
    std::array<double, 2> turned = {};
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const Row4* const row = &rows[pixel * ROWS];
      if (row[0][0] == 0.f || (row[0][1] != 0.f) != behind || row[0][3] == 0.f) continue;
      ++points;
      passed += row[0][2] / 64.;
      for (size_t who = 0; who < 2; ++who) {
        sheet[who] += row[2 + who][3];
        solid[who] += row[2 + who][1];
        turned[who] += row[2 + who][2];
      }
    }
    const double through = passed / static_cast<double>(std::max<size_t>(points, 1));
    constexpr std::array NAMES = {"the helper's path", "the exact picture's route form"};
    for (size_t who = 0; who < NAMES.size(); ++who) {
      if (who == 1 && (control == CLOTH_AS_LEAVES || control == LEAVES_AS_CLOTH)) continue;  // the exact picture has no such fault
      const double expected = (solid[who] * (1. - through)) + (turned[who] * through);
      const double ratio = sheet[who] / expected;
      // LEAVES_AS_CLOTH is caught where the light out of sight arrives although the screen's should.
      const bool lit_there = control.empty() ? !by_screen : (control == LEAVES_AS_CLOTH);
      const bool in_the_dark = (by_screen || behind) ? ratio < 0.8 : ratio > 1.3;
      Check(points >= 8'000 && expected > 0. && (lit_there ? std::abs(ratio - 1.) <= 0.01 : in_the_dark),
            std::format("{}, {}: {:.4f} of the light out of sight ({} points)", test, NAMES[who], ratio, points));
    }
  }

  // Every surface of every path takes three numbers, whatever it is, and nothing else in the walk takes one.
  void TakesThreeNumbers(const std::string& mutant) {
    size_t paths = 0;
    size_t longer = 0;
    size_t off = 0;
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      if (!Pass(LEAF, {"LEAF_NUMBERS", mutant}, 100 + frame)) return Check(false, "L-2: the pass");
      const std::vector<Row4> rows = picture_.Rows(PICTURE_PIXELS * ROWS);
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const Row4& row = rows[pixel * ROWS];
        if (row[0] == 0.f) continue;
        ++paths;
        longer += (row[1] >= 2.f) ? 1 : 0;
        off += (row[2] != 4.f + (3.f * row[1])) ? 1 : 0;
      }
    }
    Check(paths >= 50'000 && longer >= 10'000 && (mutant.empty() ? off == 0 : off * 2 >= paths),
          std::format("{}L-2 beside {}: {} of {} paths did not take 4 and three numbers a surface ({} left two surfaces or more)", Named(mutant), picture_.SheetName(), off, paths, longer));
  }

  // The segment the library is told of is the ray as it was traced: its length within a thousandth, its direction within 1.4 mrad. Hits
  // nearer than 0.02 view distances are left out: those are never joined, and a place's last bits show there.
  void StartsWhereItsRayDid(const std::string& control) {
    size_t judged = 0;
    size_t off = 0;
    size_t near_hits = 0;  // about 0.05 view distances away
    size_t near_off = 0;
    double worst_length = 0.;
    double worst_turn = 0.;
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      if (!Pass(LEAF, {"LEAF_FIRST", control}, 200 + frame)) return Check(false, "L-3: the pass");
      const std::vector<Row4> rows = picture_.Rows(PICTURE_PIXELS * ROWS);
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const Row4& row = rows[pixel * ROWS];
        if (row[0] == 0.f || row[1] < 0.02f) continue;
        const bool wrong = !(row[2] <= 1e-3f) || !(row[3] <= 1e-6f);
        ++judged;
        off += wrong ? 1 : 0;
        if (row[1] >= 0.04f && row[1] <= 0.06f) {
          ++near_hits;
          near_off += wrong ? 1 : 0;
        }
        worst_length = std::max(worst_length, double{row[2]});
        worst_turn = std::max(worst_turn, double{row[3]});
      }
    }
    Check(judged >= 10'000 && near_hits >= 300 && (control.empty() ? off == 0 : near_off * 10 >= near_hits * 9),
          std::format("{}L-3 beside {}: {} of {} first segments are not the traced ray (length off by at most {:.1e}, 1 - cosine {:.1e}); {} of the {} about 0.05 view distances long", Named(control), picture_.SheetName(), off, judged, worst_length,
                      worst_turn, near_off, near_hits));
  }

  static constexpr const char* LEAF = "..\\..\\..\\..\\test\\tw_rt_pt\\leaf.hlsl";  // from the helper's folder
  Picture picture_;
  PictureCamera camera_;
  PictureCamera away_;  // the sheet behind its back
  PictureCamera sunny_ = PictureCameraAt({2., 3.1, -9.}, -0.15, -0.12);  // from the sheet's other side, the sun's
  bool look_away_ = false;
};

}  // namespace tw_rt_pt
