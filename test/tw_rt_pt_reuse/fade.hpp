/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR PT past a thing that the game fades out (rt_scene.hlsli FadeNumber, rt_pt_fade_number.hlsli), on the card. A path has one number, and
// a thing whose share is s stops the paths whose number is under s: so the exact light is (1 - s) x the light without the thing + s x the
// light with it, made here of two truths in which nothing fades. The camera looks through a box onto the ground: under it a path
// arrives only past the box (1 - s of the open ground's light), beside it (the ground within 1 m) the box takes a part. The sky alone
// shines, so the box is dark; part fade_lamps has the sun and the lamps in its place, whose light comes over the wall and the ground. Each form of
// reuse (NVIDIA's, neighbours in pairs, last frame's scene) is judged by itself, on a share that stands and on one that moves, and has to
// turn red by itself under each planted fault (Faulted: by its light or by its scatter). planes\fade.txt: the picture in tiles, for
// reuse_judge.py.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../tw_rt_pt/check.hpp"
#include "./pairs.hpp"
#include "./views.hpp"

namespace tw_rt_pt {

class FadePlays {
 public:
  FadePlays(const Crew* crew, Stage* stage, std::string part) : crew_(crew), stage_(stage), part_(std::move(part)) {}

  static bool Has(const std::string& part) { return part.starts_with("fade"); }

  // `bits`: views in which nothing fades.
  bool Run(const std::vector<View>& bits) {
    if (part_ == "fade_bits") return Bits(bits);
    if (!Measure()) return false;
    if (part_ == "fade") return Stands() && Tiles();
    if (part_ == "fade_lamps") return Stands() && Moves() && LeftAtJoints();
    if (part_ == "fade_moves") return Moves();
    const std::string bridge = "rt_rtxdi_pt_bridge.hlsli";
    const std::string shift = "rt_pt_fade_number.hlsli";
    const std::string of_new = "fade_number = PtFadeNumber(random.replayRandomSamplerState);";
    const std::string of_moved = "fade_number = PtFadeNumber(RTXDI_GetRngForShading(path));";
    // The number is the asking pixel's, as before.
    if (part_ == "fade_pixel") return Faulted({{bridge, of_new, ""}, {shift, of_moved, ""}});
    // A move takes the number from the place where the path's numbers begin, not from behind the library's four.
    if (part_ == "fade_place") return Faulted({{shift, "RTXDI_GetRngForShading(path)", "RTXDI_CreateRandomSamplerFromDirectSeed(path.randomSeed, path.randomIndex)"}});
    // The library's calls go past PtShiftWithNumber.
    if (part_ == "fade_wrapper") return Faulted({{shift, "#define RTXDI_ComputeHybridShift PtShiftWithNumber", ""}});
    // A new path asks its pixel, its moves the path.
    if (part_ == "fade_new") return Faulted({{bridge, of_new, "if (!initial) " + of_new}});
    return part_ == "fade_ask" && AskedAnew();
  }

 private:
  static constexpr uint32_t STARTS = 16;
  static constexpr uint32_t WHOLE = 255;
  static constexpr std::array<uint32_t, 3> SHARES = {64, 110, 166};
  static constexpr uint32_t STANDING = 110;  // the share of the tiles and the faults
  static constexpr uint32_t SETTLED = 8;     // the first frame that counts where nothing moves
  static constexpr uint32_t FRAMES = 72;
  static constexpr uint32_t MOVES_FROM = 24;
  static constexpr uint32_t MOVES_OVER = 12;
  static constexpr double FAULT = 0.05;       // how far off a planted fault has to be
  static constexpr double SCATTER = 0.2;      // and how much more a pixel's mean square, over the right number's

  // The light of the ground under the box and beside it, a pixel's mean, and the mean square of a pixel's under it.
  struct Light {
    double inside = 0.;
    double beside = 0.;
    double square = 0.;
  };

  static double ShareOf(uint32_t share) { return static_cast<double>(share) / WHOLE; }

  // The box, `share_at` of it left in each frame.
  View Fading(const std::string& name, const std::function<std::optional<uint32_t>(uint32_t)>& share_at, float aside = 0.f) const {
    return {.name = (lamps_ ? "lamps_" : "sky_") + name, .at = [share_at, aside, lamps = lamps_](uint32_t number) {
              constexpr double PI = 3.14159265358979;
              BodyPose box = {.share = share_at(number)};
              box.rows[0][3] = aside;
              Moment moment = {.camera = PictureCameraAt({3.5, 5., 3.5}, 0., -PI / 2.), .sun = lamps, .bodies = {box}, .marked = false};
              if (!lamps) {
                moment.lamps = {};
              }
              return moment;
            },
            .bounces = 1, .shade = false, .sky_first = !lamps_, .one_material = true};
  }
  View Standing(uint32_t share) const {
    return Fading(std::format("fade_{}", share), [share](uint32_t) { return share; });
  }
  // The share `step` frames after the move began, 1 to MOVES_OVER of them.
  static uint32_t Moved(bool comes, uint32_t step) {
    const uint32_t passed = std::min(step, MOVES_OVER);
    return WHOLE * (comes ? passed : MOVES_OVER - passed) / MOVES_OVER;
  }
  View Moving(bool comes) const {
    return Fading(comes ? "fade_comes" : "fade_goes", [comes](uint32_t number) { return Moved(comes, (number < MOVES_FROM) ? 0 : number - MOVES_FROM + 1); });
  }

  static Form Fresh() { return {.name = "fresh", .arm = PtArm::INITIAL_ONLY, .no_word = true}; }  // new paths, no reuse
  static std::vector<Form> Reusing() {
    return {{.name = "near1"}, PairTest::PairForm(1, false, Setting::UNBIASED), {.name = "anew", .no_word = true, .module_defines = {"PT_BODY_POINTS=3"}, .last_scene = true}};
  }

  // The two truths, and which pixels are the ground under the box (1) and beside it (2).
  bool Measure() {
    const View open = Fading("fade_open", [](uint32_t) { return std::nullopt; }, 1000.f);
    open_ = crew_->Truth(open, 0);
    solid_ = open_.empty() ? std::vector<Row4>{} : crew_->Truth(Standing(WHOLE), 0);
    if (solid_.empty() || stage_->Truth(open, 0, 1).empty()) return false;
    const std::vector<Row4> positions = stage_->Shown()->Positions();
    regions_.assign(PICTURE_PIXELS, 0);
    for (size_t pixel = 0; pixel < regions_.size(); ++pixel) {
      const Row4& at = positions[pixel];
      const double away = std::max(std::max(BOX_CORNER[0] - at[0], at[0] - BOX_CORNER[0] - BOX_SIZE[0]), std::max(BOX_CORNER[2] - at[2], at[2] - BOX_CORNER[2] - BOX_SIZE[2]));
      if (at[3] > 0.f && at[1] < 0.01f && away < 1.) {
        regions_[pixel] = (away < 0.) ? 1 : 2;
      }
    }
    const auto light_of = [&](const std::vector<Row4>& sum) {
      std::vector<Row4> mean(PICTURE_PIXELS);
      for (size_t pixel = 0; pixel < mean.size(); ++pixel) {
        for (size_t channel = 0; channel < 3; ++channel) mean[pixel][channel] = (sum[pixel * 2][channel] + sum[(pixel * 2) + 1][channel]) / TRUTH_FRAMES;
      }
      return LightOf(mean);
    };
    without_ = light_of(open_);
    with_ = light_of(solid_);
    const auto under = std::ranges::count(regions_, uint8_t{1});
    const auto beside = std::ranges::count(regions_, uint8_t{2});
    // The sun and the lamps shine on the box: it adds light beside it.
    Check(under > 3000 && beside > 3000 && with_.inside < without_.inside * 0.001 && (lamps_ ? with_.beside > without_.beside * 1.1 : with_.beside < without_.beside * 0.9),
          std::format("fade: the box takes all light of the ground under it ({:.5f} of {:.5f}, {} pixels) and {:.1f} % beside it ({} pixels)", with_.inside, without_.inside, under, 100. * (1. - (with_.beside / without_.beside)), beside));
    return true;
  }
  Light LightOf(const std::vector<Row4>& picture) const {
    std::array<double, 3> sums = {};
    std::array<double, 3> squares = {};
    std::array<double, 3> pixels = {};
    for (size_t pixel = 0; pixel < picture.size(); ++pixel) {
      const double luminance = Luminance(picture[pixel]);
      sums[regions_[pixel]] += luminance;
      squares[regions_[pixel]] += luminance * luminance;
      ++pixels[regions_[pixel]];
    }
    return {.inside = sums[1] / pixels[1], .beside = sums[2] / pixels[2], .square = squares[1] / pixels[1]};
  }

  // The light in each of `frames` frames of each start; empty: the run pauses here, or a pass failed.
  std::vector<Light> Played(const View& view, const Form& form, uint32_t frames) const {
    std::vector<Light> light(size_t{STARTS} * frames);
    const auto play = [&] {
      return crew_->Each(STARTS, [&](Stage* stage, uint32_t start) {
        return stage->Play(view, form, start, frames, [&](uint32_t number, Chain*) {
          light[(size_t{start} * frames) + number] = LightOf(stage->Shown()->Bounce());
          return true;
        });
      });
    };
    if (!crew_->Kept(std::format("light_{}_{}", view.name, form.name), &light, play)) return {};
    return light;
  }
  // A standing share as the light tells it: what is left of the open ground's under the box, and the box's part of what it takes beside it;
  // `square`: a pixel's mean square under the box.
  struct Told {
    Mean passed;
    Mean taken;
    Mean square;
  };
  std::optional<Told> Standing(uint32_t share, const Form& form) const {
    const std::vector<Light> light = Played(Standing(share), form, FRAMES);
    if (light.empty()) return std::nullopt;
    std::vector<double> passed(STARTS);
    std::vector<double> taken(STARTS);
    std::vector<double> square(STARTS);
    for (uint32_t start = 0; start < STARTS; ++start) {
      for (uint32_t frame = SETTLED; frame < FRAMES; ++frame) {
        const Light& at = light[(size_t{start} * FRAMES) + frame];
        passed[start] += at.inside / without_.inside / (FRAMES - SETTLED);
        taken[start] += (without_.beside - at.beside) / (without_.beside - with_.beside) / (FRAMES - SETTLED);
        square[start] += at.square / (FRAMES - SETTLED);
      }
    }
    return Told{.passed = MeanOf(passed), .taken = MeanOf(taken), .square = MeanOf(square)};
  }
  // The light under the box while its share moves, over the exact light of the same frames; `caught_up`: the first frame after the move with
  // 90 % of it.
  std::optional<Mean> OnTheMove(bool comes, const Form& form, uint32_t* caught_up = nullptr) const {
    constexpr uint32_t PLAYED = MOVES_FROM + MOVES_OVER + 60;
    const std::vector<Light> light = Played(Moving(comes), form, PLAYED);
    if (light.empty()) return std::nullopt;
    double exact = 0.;
    for (uint32_t step = 1; step <= MOVES_OVER; ++step) exact += without_.inside * (1. - ShareOf(Moved(comes, step)));
    std::vector<double> shown(STARTS);
    std::vector<double> by_frame(PLAYED);
    for (uint32_t start = 0; start < STARTS; ++start) {
      for (uint32_t frame = 0; frame < PLAYED; ++frame) {
        const double inside = light[(size_t{start} * PLAYED) + frame].inside;
        shown[start] += (frame >= MOVES_FROM && frame < MOVES_FROM + MOVES_OVER) ? inside / exact : 0.;
        by_frame[frame] += inside / without_.inside / STARTS;
      }
    }
    if (caught_up != nullptr) {
      *caught_up = 0;
      while (MOVES_FROM + MOVES_OVER + *caught_up < PLAYED && by_frame[MOVES_FROM + MOVES_OVER + *caught_up] < 0.9) ++*caught_up;
    }
    return MeanOf(shown);
  }

  bool Stands() {
    std::vector<Form> forms = Reusing();
    forms.insert(forms.begin(), Fresh());
    for (const uint32_t share : SHARES) {
      for (const Form& form : forms) {
        const std::optional<Told> told = Standing(share, form);
        if (!told) return false;
        const double right = ShareOf(share);
        Check(std::abs(told->passed.value - (1. - right)) <= 0.02 && told->passed.error <= 0.005 && std::abs(told->taken.value - right) <= 0.06 && told->taken.error <= 0.012,
              std::format("fade, {}, share {:.3f}: under the box {:.4f} of the open light (right {:.4f}, error {:.4f}), beside it the box takes {:.4f} of its part (right {:.4f}, error {:.4f})", form.name, right, told->passed.value, 1. - right, told->passed.error, told->taken.value, right, told->taken.error));
      }
    }
    return true;
  }
  // The share STANDING in tiles, NVIDIA's new paths without reuse as the base (reuse_judge.py, bar A).
  bool Tiles() {
    std::vector<Form> forms = Reusing();
    forms.insert(forms.begin(), Fresh());
    Plays plays(crew_, part_);
    const View view = Standing(STANDING);
    constexpr double HALF = TRUTH_FRAMES / 2.;
    const std::array<double, 2> parts = {1. - ShareOf(STANDING), ShareOf(STANDING)};
    std::vector<Row4> truth(open_.size());
    for (size_t entry = 0; entry < truth.size(); ++entry) {
      double squares = 0.;  // of the two parts' errors, as if one sum had them
      for (size_t part = 0; part < 2; ++part) {
        const Row4& sum = ((part == 0) ? open_ : solid_)[entry];
        for (size_t channel = 0; channel < 3; ++channel) truth[entry][channel] += static_cast<float>(parts[part] * sum[channel]);
        squares += parts[part] * parts[part] * (sum[3] - (Luminance(sum) * Luminance(sum) / HALF));
      }
      truth[entry][3] = static_cast<float>(squares + (Luminance(truth[entry]) * Luminance(truth[entry]) / HALF));
    }
    plays.Line(std::format("view name={} clock=moves", view.name));
    if (!plays.SaveTruth(view.name + "_truth", truth)) return false;
    plays.Line(std::format("truth view={} file={}_truth.npy paths={},{}", view.name, view.name, TRUTH_FRAMES / 2, TRUTH_FRAMES / 2));
    bool ran = plays.Frames(view, forms[0], 1, StartsFrom(2, 2), 40, 40, 8);
    for (const Form& form : forms) {
      ran = ran && plays.Frames(view, form, 0, StartsFrom(0, 2), 40, 40, 8);
      if (form.name != forms[0].name) {
        plays.Line(std::format("judge bar=A view={} setting=u arm={} base={}", view.name, form.name, forms[0].name));
      }
    }
    return ran;
  }

  // A thing that comes takes the kept paths under its new share, whatever the form, where the light comes to a path's joint past nothing that
  // moves: the sky's. One that goes lets paths through that no history has: only last frame's scene knows that they were stopped there, so
  // that the new ones count whole; the other forms' light trails. The sun's light on the ground that the box closes over (fade_lamps) stays
  // stored at the kept paths' joints for RTXDI's 20 frames, which asks a joint's way and never its light (spec:rtxdi-lib@b67f61c:Include/
  // Rtxdi/PT/TemporalResampling.hlsli:234-246): there only the form with last frame's scene, which asks it anew, is judged.
  bool Moves() {
    for (const bool comes : {true, false}) {
      for (const Form& form : Reusing()) {
        uint32_t caught_up = 0;
        const std::optional<Mean> shown = OnTheMove(comes, form, &caught_up);
        if (!shown) return false;
        const bool judged = (comes && !lamps_) || form.last_scene;
        Check(!judged || (std::abs(shown->value - 1.) <= 0.05 && shown->error <= 0.012),
              std::format("fade, {}, a thing that {} in {} frames: the light under it is {:.4f} of the exact one's on the way (error {:.4f}){}", form.name, comes ? "comes" : "goes", MOVES_OVER, shown->value, shown->error,
                          (comes ? "" : std::format("; 90 % of it {} frames after", caught_up)) + (judged ? "" : " (told, not judged)")));
      }
    }
    return true;
  }

  // What RTXDI's form keeps under the box when it stands whole again: the light of joints on the ground inside it (Moves). The new paths there
  // bring none.
  bool LeftAtJoints() const {
    constexpr uint32_t CLOSED = MOVES_FROM + MOVES_OVER + 4;
    std::array<double, 2> left = {};  // of joints on that ground, of all
    if (!stage_->Play(Moving(true), Reusing().front(), 0, CLOSED + 1, [&](uint32_t number, Chain* chain) {
          if (number != CLOSED) return true;
          const std::vector<Stored> kept = stage_->Shown()->Reservoirs(chain->Slot());
          for (size_t pixel = 0; pixel < kept.size(); ++pixel) {
            if (regions_[pixel] != 1) continue;
            std::array<float, 3> joint;
            std::memcpy(joint.data(), kept[pixel].words.data(), sizeof(joint));
            const bool inside = joint[1] < 0.01f && joint[0] > BOX_CORNER[0] && joint[0] < BOX_CORNER[0] + BOX_SIZE[0] && joint[2] > BOX_CORNER[2] && joint[2] < BOX_CORNER[2] + BOX_SIZE[2];
            const double light = kept[pixel].Luminance();
            left[0] += inside ? light : 0.;
            left[1] += light;
          }
          return true;
        })) {
      return false;
    }
    Check(left[1] > 0. && left[0] > left[1] * 0.95, std::format("fade, near1, the box whole again for {} frames: {:.4f} of the light kept under it is joined on the ground inside it", CLOSED - MOVES_FROM - MOVES_OVER + 1, left[0] / left[1]));
    return true;
  }

  // The pixel's number, asked by the new path and by the moves alike, takes light from a standing share. Any other wrong number leaves its mean
  // right: where a way back is refused the new path counts whole, and what the kept ones lose is what they had too much
  // (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/TemporalResampling.hlsli:356-360, :429-438). It shows in the scatter: a pixel's mean square is
  // 6 to 6.5 times the right one's in fade_place and fade_new and 1.4 to 1.5 times in fade_wrapper (calculated from those weights).
  bool Faulted(const std::vector<TextChange>& changes) {
    const bool by_light = part_ == "fade_pixel";
    for (Form form : Reusing()) {
      const std::optional<Told> right = Standing(STANDING, form);
      if (!right) return false;
      form.name += part_.substr(4);
      form.changes = changes;
      const std::optional<Told> told = Standing(STANDING, form);
      if (!told) return false;
      const double passes = 1. - ShareOf(STANDING);
      const double scatter = told->square.value / right->square.value;
      const double error = scatter * std::hypot(told->square.error / told->square.value, right->square.error / right->square.value);
      Check(by_light ? std::abs(told->passed.value - passes) > FAULT + (5. * told->passed.error) : scatter > 1. + SCATTER + (5. * error),
            std::format("control {}: under the box {:.4f} of the open light (right {:.4f}, error {:.4f}), a pixel's mean square {:.3f} of the right number's (error {:.3f}); judged by the {}", form.name, told->passed.value, passes, told->passed.error, scatter, error, by_light ? "light" : "square"));
      for (const bool comes : {true, false}) {
        if (!comes && !form.last_scene) continue;
        const std::optional<Mean> shown = OnTheMove(comes, form);
        if (!shown) return false;
        // With last frame's scene the light of these faults is nearly right on the way (calculated 1.00 to 1.01 for a thing that goes, .93 in
        // fade_wrapper for one that comes): told, not judged.
        const bool judged = by_light || (comes && !(form.last_scene && part_ == "fade_wrapper"));
        Check(!judged || std::abs(shown->value - 1.) > FAULT + (5. * shown->error), std::format("control {}, a thing that {}: {:.4f} of the exact light on the way (error {:.4f}){}", form.name, comes ? "comes" : "goes", shown->value, shown->error, judged ? "" : " (told, not judged)"));
      }
    }
    return true;
  }
  // A new number at each question: a path past the box is asked a second time for the light it brings, so the box takes more beside it.
  bool AskedAnew() {
    Form form = Fresh();
    form.name += part_.substr(4);
    form.changes = {{"rt_scene.hlsli", "if (fade_number >= 0.f) return fade_number;", "if (fade_number >= 0.f) return fade_number = frac(fade_number * 977.f + 0.37f);"}};
    const std::optional<Told> told = Standing(STANDING, form);
    if (!told) return false;
    Check(std::abs(told->taken.value - ShareOf(STANDING)) > FAULT + (5. * told->taken.error), std::format("control {}: beside it the box takes {:.4f} of its part (right {:.4f}, error {:.4f})", form.name, told->taken.value, ShareOf(STANDING), told->taken.error));
    return true;
  }

  // Where nothing fades the number is asked by nothing: the light and the kept paths have the bits they had without it (this part on two
  // trees, their lines compared).
  bool Bits(const std::vector<View>& views) const {
    for (const View& view : views) {
      for (const Form& form : Reusing()) {
        uint64_t hash = 0xCBF29CE484222325u;  // FNV-1a
        const auto add = [&hash](const auto& values) {
          const auto* bytes = reinterpret_cast<const uint8_t*>(values.data());
          for (size_t at = 0; at < values.size() * sizeof(values[0]); ++at) hash = (hash ^ bytes[at]) * 0x100000001B3u;
        };
        double light = 0.;
        if (!stage_->Play(view, form, 0, 8, [&](uint32_t, Chain* chain) {
              const std::vector<Row4> shown = stage_->Shown()->Bounce();
              for (const Row4& pixel : shown) light += Luminance(pixel);
              add(shown);
              add(stage_->Shown()->Reservoirs(chain->Slot()));
              return true;
            })) {
          return false;
        }
        Check(light > 0., std::format("bits {} {}: {:016x}", view.name, form.name, hash));
      }
    }
    return true;
  }

  const Crew* crew_;
  Stage* stage_;
  std::string part_;
  const bool lamps_ = part_ == "fade_lamps";  // the sun and the lamps shine in place of the sky
  std::vector<Row4> open_, solid_;  // Crew::Truth's sums
  std::vector<uint8_t> regions_;
  Light without_, with_;
};

}  // namespace tw_rt_pt
