/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The parts `body_last_water` and `body_last_water_bent`: a kept path whose light goes through water behind its kept point, made anew in the temporal
// pass (rt_pt_point_material.hlsli PtShiftToPoint, PT_BODY_POINTS=3 with the hits' materials), path by path by last_scene.hlsl.
// NVIDIA room: none asks this (water_way.hpp has the list looked at): her paths keep no triangle behind a sheet that is walked straight.
// The scene: ground and a wall 4 m high, both in squares of 4 m so that a kept point lies within .1 mm of the hit, a river's sheet 1 m over the ground,
// a sky of one colour and no other light. Nothing moves: the light made anew is the light the path was kept with.
//   S-1 straight: what arrives anew is within 1 % of the stored for 999 paths of 1,000 that end in the sky seen from the point, past the sheet or beside
//       it, and for 199 of 200 that meet one surface or more past the point, across the sheet or on one side of it (a first hit up to .3 mm off meets
//       another square about once in a thousand). The kept path's way back in last frame's scene is within 1 % of its stored target for 199 of 200.
//       Planted: the walk takes nothing in the water (MUTANT_WATER_NOT_ANEW): 9 of 10 that meet a surface across the sheet have other light, and the sky
//       from the point stays right. Last frame's scene says it has no water: 1 of 10 ways back or more miss.
// Bent: the ground and the corner of two walls 12 m high. A sheet is no joint, so a kept point stands on the pixel's side of it: over it one wall kept
// from the other, whose way may end in the sky, under it nothing but ways that meet the sheet (beside the one low wall 2 of 13,547 had none, 12-30).
//   S-2 bent: of the paths kept on a triangle 1 in 1,000 at most lose their light, and 1,000 or more with light and surfaces behind their point are kept
//       as places in the world: those that met a sheet there. Planted: they keep their triangle (MUTANT_WATER_BODY_KEPT, the form before 12-30): 1 of 10 or
//       more then lose all their light.
// The bars were written before the first run.

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/games/twattila/rt_material_forms.h"
#include "../tw_rt_pt/check.hpp"
#include "../tw_rt_pt/water_way.hpp"
#include "./views.hpp"

namespace tw_rt_pt {

class LastSceneWater {
 public:
  static bool Has(std::string_view part) { return part.starts_with("body_last_water"); }

  // The worker's picture in place of Picture::Create's room.
  static bool Fill(Gpu* gpu, const std::string& repository, Picture* picture, std::vector<ComPtr<ID3D12Resource>>* kept, bool bent) {
    picture->lamps_lit = picture->sun_up = false;
    picture->water_heights = {1.f};
    picture->sky_cube = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    picture->more_defines = {"PICTURE_FLAT"};
    picture->bounce_range = picture->sky_range = 1.0e4f;
    const WaterTables tables = GiveWater(gpu, repository, {.f0 = 0.15f, .colour = {0.7, 0.8, 0.9}, .way = 0.9}, {0.8f, 0.8f, 0.5f}, false, true, picture, kept);
    // Last frame's of the same: its HitFrame, nothing that moved, each record's word.
    std::vector<uint8_t> last(HIT_LAST_WORDS + sizeof(tables.words));
    std::memcpy(last.data(), tables.frame.data(), sizeof(tables.frame));
    std::memcpy(last.data() + HIT_LAST_WORDS, tables.words.data(), sizeof(tables.words));
    const auto give = [&](const char* name) {
      kept->push_back(gpu->Upload(last.data(), last.size()));
      picture->added[name] = {.resource = kept->back().Get(), .elements = static_cast<UINT>(last.size() / 4)};
    };
    give("hit_last");
    std::memset(last.data() + (14 * 4), 0, 8);  // HitFrame::water_heights
    give(DRY);
    return picture->CreateUnderSky(bent ? SkyScene::HOUSE : SkyScene::BANK);
  }

  explicit LastSceneWater(Stage* stage) : stage_(stage), room_(stage->Shown()->module_defines) {}

  bool Run(bool bent) {
    if (bent) return Bent("") && Bent("MUTANT_WATER_BODY_KEPT");
    return Straight("", false) && Straight("MUTANT_WATER_NOT_ANEW", false) && Straight("", true);
  }

 private:
  static constexpr const char* DRY = "hit_last_dry";  // no shader's name: the planted buffer until its play
  static constexpr double WITHIN = 0.01;
  static constexpr uint64_t LEAST = 1'000;
  using Rows = std::array<Row4, 6>;  // last_scene.hlsl's
  struct Count {
    uint64_t count = 0;
    uint64_t off = 0;
    void Add(bool good) {
      ++count;
      off += good ? 0 : 1;
    }
    bool Whole(uint64_t one_in) const { return count >= LEAST && off * one_in <= count; }
    std::string Told() const { return std::format("{} off of {}", off, count); }
  };

  bool Each(bool bent, const std::string& fault, const auto& seen) {
    const View view = {.name = "last_still_water",
                       .at = [bent](uint32_t) { return Moment{.camera = (bent ? PictureCameraAt({-6., 3., 8.}, 2.5, -0.3) : PictureCameraAt({-4., 3., -8.}, 0.35, -0.3)), .lamps = {}, .sun = false}; },
                       .bounces = 3,
                       .shade = false,
                       .sky_first = true,
                       .one_material = true,
                       .water_bent = bent,
                       .room_defines = room_};
    // LAB_KEPT_WAY_TRACED: the way back is walked. MUTANT_KEEP_AGE: a path's true age, as LastSceneLight's T-1.
    Form form = {.name = "anew_water", .no_word = true, .module_defines = {"PT_BODY_POINTS=3", "LAB_KEPT_WAY_TRACED", "LAB_KEPT_ALONE", "MUTANT_KEEP_AGE"}, .temporal_pass = "..\\..\\..\\..\\test\\tw_rt_pt_reuse\\last_scene.hlsl", .last_scene = true};
    if (!fault.empty()) {
      form.module_defines.push_back(fault);
    }
    for (uint32_t start = 0; start < STARTS; ++start) {
      const bool ran = stage_->Play(view, form, start, FRAMES, [](uint32_t, Chain*) { return true; }, [&](uint32_t number, Chain*) {
        if (number < JUDGED_FROM) return true;
        const std::vector<Row4> rows = stage_->Shown()->Rows(size_t{PICTURE_PIXELS} * std::tuple_size_v<Rows>);
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          Rows of;
          std::copy_n(rows.begin() + static_cast<ptrdiff_t>(pixel * of.size()), of.size(), of.begin());
          if ((static_cast<uint32_t>(of[0][3]) & 1u) != 0 && of[2][1] > 0.f) seen(of);  // a kept path with light
        }
        return true;
      });
      if (!ran) return false;
    }
    return true;
  }

  bool Straight(const std::string& fault, bool dry) {
    std::array<Count, 2> sky;      // beside the sheet, past it
    std::array<Count, 2> surface;  // on one side of it, across it
    Count back;
    const Bound told = stage_->Shown()->added.at("hit_last");
    if (dry) {
      stage_->Shown()->added["hit_last"] = stage_->Shown()->added.at(DRY);
    }
    const bool ran = Each(false, fault, [&](const Rows& rows) {
      const auto flags = static_cast<uint32_t>(rows[0][3]);
      if ((flags & 2u) == 0 || rows[0][0] > 1.f || rows[1][1] > 1.e-3f) return;  // the light made anew once, the point on a small square
      ((rows[0][1] == 0.f) ? sky : surface)[(static_cast<uint32_t>(rows[3][2]) & 1u)].Add(rows[1][0] <= WITHIN);
      if ((flags & 8u) != 0) {
        back.Add(rows[1][2] <= WITHIN);
      }
    });
    stage_->Shown()->added["hit_last"] = told;
    if (!ran) return false;
    const std::string text = std::format("the sky from the point beside the sheet {}, past it {}; a surface on one side {}, across it {}; the way back {}", sky[0].Told(), sky[1].Told(), surface[0].Told(), surface[1].Told(), back.Told());
    const bool skies = sky[0].Whole(1'000) && sky[1].Whole(1'000);
    if (dry) {
      Check(skies && back.count >= LEAST && back.off * 10 >= back.count, "S-1 straight water, PLANTED last frame's scene without water: " + text);
    } else if (!fault.empty()) {
      Check(skies && surface[1].count >= LEAST && surface[1].off * 10 >= surface[1].count * 9, std::format("S-1 straight water, PLANTED {}: {}", fault, text));
    } else {
      Check(skies && surface[0].Whole(200) && surface[1].Whole(200) && back.Whole(200), "S-1 straight water, the light made anew against the stored: " + text);
    }
    return true;
  }

  bool Bent(const std::string& fault) {
    Count kept;  // on a triangle; off: no light left
    uint64_t places = 0;
    const bool ran = Each(true, fault, [&](const Rows& rows) {
      const auto flags = static_cast<uint32_t>(rows[0][3]);
      if ((flags & 2u) != 0) {
        kept.Add(rows[3][3] > 0.f);
      }
      places += static_cast<uint32_t>(rows[3][2]) >> 1;
    });
    if (!ran) return false;
    Check(fault.empty() ? (kept.Whole(1'000) && places >= LEAST) : (kept.count >= LEAST && kept.off * 10 >= kept.count),
          std::format("S-2 bent water{}: kept on a triangle, without light anew {}; places in the world with light and surfaces behind them: {}", fault.empty() ? "" : ", PLANTED " + fault, kept.Told(), places));
    return true;
  }

  static constexpr uint32_t STARTS = 6;
  static constexpr uint32_t FRAMES = 8;
  static constexpr uint32_t JUDGED_FROM = 3;
  Stage* stage_;
  std::vector<std::string> room_;  // GiveWater's defines
};

}  // namespace tw_rt_pt
