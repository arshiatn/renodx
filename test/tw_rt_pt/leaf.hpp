/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A leaf, cloth or sail is one material for light samples and for the rays (L-1), a path takes three random numbers at every surface
// (L-2), and its first segment is the ray that was traced (L-3). Functions and whole paths through leaf.hlsl on the test picture, each
// with a planted fault that must miss the same limit.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"

namespace tw_rt_pt {

class LeafTest {
 public:
  LeafTest(Gpu* gpu, const std::string& repository, const std::string& include) : picture_(gpu, repository, include), camera_(PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12)) {}

  void Run() {
    if (!picture_.Create()) return Check(false, "L: the picture's scene");
    for (const uint32_t sheet : {CLOTH, LEAVES}) {
      if (!picture_.HangSheet(sheet)) return Check(false, "L: the sheet");
      for (const bool sun : {true, false}) {
        for (const std::string mutant : {"", "MUTANT_LEAF_WHOLE_FRONT"}) IsOneMaterial(sun, mutant);
      }
      picture_.sun_up = picture_.lamps_lit = true;
      if (!Pass("", {"PICTURE_GBUFFER"}, 1)) return Check(false, "L: the picture's G-buffer");
      for (const std::string mutant : {"", "MUTANT_LEAF_NUMBERS"}) TakesThreeNumbers(mutant);
      for (const std::string control : {"", "CONTROL_SURFACE_PLACE"}) StartsWhereItsRayDid(control);
    }
  }

 private:
  static constexpr size_t ROWS = 3;  // a pixel's
  static constexpr uint32_t FRAMES = 4;

  bool Pass(const std::string& file, std::vector<std::string> defines, uint32_t frame_index) {
    std::erase(defines, "");
    const twattila::dlaa_helper::PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = frame_index, .bounces = 2, .reconstructed = true, .eye = camera_.eye, .previous_eye = camera_.eye, .second_previous_eye = camera_.eye};
    return picture_.Run(file, defines, twattila::dlaa_helper::MakePtConstants(frame), camera_, camera_);
  }
  static std::string Named(const std::string& fault) { return fault.empty() ? "" : fault + ": "; }

  // The share of a light sample a sheet gives back on either side, against a solid surface's whole light, is the share of its draws that
  // leave on that side, within 1 %: the same light from one direction or from a white sky leaves it alike. The lamps' only in front: from
  // behind the sheet gives none of theirs yet. With the whole front it gives 1.54 times that (cloth), 1.33 (leaves).
  void IsOneMaterial(bool by_sun, const std::string& mutant) {
    picture_.sun_up = by_sun;
    picture_.lamps_lit = !by_sun;
    const std::string test = std::format("{}L-1 {} in {} light", Named(mutant), picture_.SheetName(), by_sun ? "the sun's" : "the lamps'");
    if (!Pass(LEAF, {"LEAF_SAMPLES", mutant}, 1)) return Check(false, test + ": the pass");
    const std::vector<Row4> rows = picture_.Rows(PICTURE_PIXELS * ROWS);
    for (const bool behind : {false, true}) {
      if (behind && (!by_sun || !mutant.empty())) continue;
      size_t points = 0;
      double passed = 0.;
      std::array<double, 3> sheet = {};
      std::array<double, 3> solid = {};
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const Row4* const row = &rows[pixel * ROWS];
        if (row[0][0] == 0.f || (row[0][1] != 0.f) != behind) continue;
        ++points;
        passed += row[0][2] / 64.;
        for (size_t who = 0; who < 3; ++who) {
          sheet[who] += row[1 + (who / 2)][(who % 2) * 2];
          solid[who] += row[1 + (who / 2)][((who % 2) * 2) + 1];
        }
      }
      const double share = (behind ? passed : (static_cast<double>(points) - passed)) / static_cast<double>(std::max<size_t>(points, 1));
      constexpr std::array NAMES = {"the module's bridge", "the helper's paths", "the exact picture"};
      for (size_t who = 0; who < 3; ++who) {
        const double ratio = sheet[who] / solid[who] / share;
        const std::string text = std::format("{}, {}, {}: {:.4f} of what its draws give ({:.4f} of them leave there, {} points)", test, behind ? "from behind" : "in front", NAMES[who], ratio, share, points);
        const bool enough = points >= 10'000 && solid[who] > 0.;
        Check(enough && (mutant.empty() ? std::abs(ratio - 1.) <= 0.01 : ratio > 1.3), text);
      }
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
};

}  // namespace tw_rt_pt
