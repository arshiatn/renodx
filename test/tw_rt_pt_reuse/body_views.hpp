/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light that bounces off moving bodies, on the card (R-2735, M-0 to M-7): the views, their plays and what reuse_judge.py asks of them
// (bars BODY and NOISE). The kept point as a triangle of its body (-D PT_BODY_POINTS) against the exact picture of the same frame,
// NVIDIA's shipped form (a place in the world) beside it. The ground within 1 m of a body is judged as two halves, ahead of its walk
// and behind it. planes\limits.txt, written before the judged starts are played: what a view's uncovered ground takes behind it.

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <limits>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include "../tw_rt_pt/check.hpp"
#include "./last_scene.hpp"
#include "./last_water.hpp"
#include "./mirror_step.hpp"
#include "./views.hpp"

namespace tw_rt_pt {

class BodyPlays {
 public:
  BodyPlays(const Crew* crew, Stage* stage, std::string part) : crew_(crew), stage_(stage), part_(std::move(part)), plays_(crew, part_) {}

  static bool Has(const std::string& part) { return part.starts_with("body_"); }

  // Falcor's option for moving scenes; without `last_scene` a frame that has none.
  static Form Anew(bool last_scene = true, Setting setting = Setting::UNBIASED) {
    return {.name = last_scene ? "anew" : "anew_off", .setting = setting, .no_word = true, .module_defines = {"PT_BODY_POINTS=3"}, .last_scene = last_scene};
  }

  bool Run() {
    if (part_ == "body_last_light") return LastSceneLight(stage_).StoredLight();
    if (part_ == "body_last_light_torch") return LastSceneLight(stage_).StoredLight(LastSceneLight::Sized::LAMPS);
    if (part_ == "body_last_light_cells") return LastSceneLight(stage_).StoredLight(LastSceneLight::Sized::LAMPS_BY_CELLS);
    if (part_ == "body_last_light_sun") return LastSceneLight(stage_).StoredLight(LastSceneLight::Sized::SUN);
    if (part_ == "body_last_light_sky") return LastSceneLight(stage_).StoredSky();
    if (LastSceneWater::Has(part_)) return LastSceneWater(stage_).Run(part_ == "body_last_water_bent");
    if (part_ == "body_last_torch") return LastSceneTorches();
    if (part_ == "body_last_proof") return LastSceneProof();
    if (part_.starts_with("body_last_way")) return LastSceneLight(stage_).WayBack(part_);
    if (part_ == "body_last_mirror" || part_ == "body_last_mirror_faults") return MirrorStep(stage_).Run(part_ == "body_last_mirror_faults");
    if (part_ == "body_last_rays") return LastSceneLight(stage_).Rays();
    if (part_ == "body_last") return LastScene();
    if (part_ == "body_last_off") return LastSceneMissing();
    if (part_ == "body_last_why") return LastSceneApart();
    if (part_ == "body_last_unit") return LastSceneUnit(false);
    if (part_ == "body_last_unit_gone") return LastSceneUnit(true);
    if (part_ == "body_last_wall") return LastSceneWall();
    if (part_ == "body_last_noise") return LastSceneSpread();
    if (part_ == "body_metal") return Metal();
    if (part_ == "body_metal_wall") return MetalWall();
    if (part_ == "body_last_stretch") return LastSceneStretching();
    if (part_ == "body_last_start") return LastSceneMarks();
    if (part_ == "body_price") return Price();
    if (part_ == "body_all") return AllAsTriangles();
    if (part_ == "body_cause") return Cause();
    if (part_ == "body_light") return OldLight();
    if (part_ == "body_near") return Nearness();
    if (part_ == "body_walk") return WalkingBox();
    if (part_ == "body_horse") return Horse();
    if (part_ == "body_unit") return Unit(false);
    if (part_ == "body_unit_gone") return Unit(true);
    if (part_ == "body_wall") return FallingWall();
    if (part_ == "body_fall") return FallingLight();
    if (part_ == "body_rays") return Rays();
    if (part_ == "body_noise") return Spread();
    if (part_ == "body_sky") return SkysPoint();
    if (part_ == "body_stretch") return Stretching();
    if (part_ == "body_mark") return Marked();
    return part_ == "body_start" && StartAndStop();
  }

 private:
  using Vector = std::array<double, 3>;
  static constexpr double PI = 3.14159265358979;
  static constexpr double WALK = 0.023;  // metres a frame: 1.4 m/s at 60 frames a second
  static constexpr double RING = 1.;
  static constexpr uint32_t STARTS = 64;
  static constexpr uint32_t CONTROL_STARTS = 16;
  static constexpr uint32_t CAUSE_FIRST = 1000;  // starts that are never judged
  static constexpr const char* AS_BODIES = "PT_BODY_POINTS=1";

  // A body `size` large with its low corner at `corner` of a frame that is turned by `fall` about x (its up toward the camera, -z) at `foot`.
  static BodyPose Posed(uint32_t name, const Vector& corner, const Vector& size, const Vector& foot = {}, double fall = 0.) {
    const std::array<Vector, 3> turn = {{{1., 0., 0.}, {0., std::cos(fall), std::sin(fall)}, {0., -std::sin(fall), std::cos(fall)}}};
    BodyPose pose = {.name = name};
    for (size_t row = 0; row < 3; ++row) {
      double offset = foot[row];
      for (size_t column = 0; column < 3; ++column) {
        const double scale = size[column] / BOX_SIZE[column];
        pose.rows[row][column] = static_cast<float>(turn[row][column] * scale);
        offset += turn[row][column] * (corner[column] - (BOX_CORNER[column] * scale));
      }
      pose.rows[row][3] = static_cast<float>(offset);
    }
    return pose;
  }
  static PictureCamera Front() { return PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12); }
  // The box, walked `along` metres to the left and away.
  static BodyPose WalkedBox(double along) { return Posed(0, {2. - (along * std::sqrt(0.5)), 0., 2. + (along * std::sqrt(0.5))}, BOX_SIZE); }
  static View Walking(const std::string& name, double step) {
    return {.name = name, .at = [step](uint32_t number) { return Moment{.camera = Front(), .bodies = {WalkedBox(step * number)}}; }};
  }
  // One of the walk's lights alone.
  static View OneLight(bool sun) {
    View view = Walking(sun ? "body_sun" : "body_lamps", WALK);
    view.shade = false;
    view.at = [at = view.at, sun](uint32_t number) {
      Moment moment = at(number);
      moment.sun = sun;
      if (sun) {
        moment.lamps = {};
      }
      return moment;
    };
    return view;
  }

  static Form World(Setting setting = Setting::UNBIASED) { return {.name = "near1", .setting = setting}; }
  static Form Bodies(Setting setting = Setting::UNBIASED) { return {.name = "bodies", .setting = setting, .no_word = true, .module_defines = {AS_BODIES}}; }
  static Form Broken(const std::string& name, const std::string& define, TableFault table = TableFault::NONE) {
    Form form = Bodies();
    form.name = name;
    form.table = table;
    if (!define.empty()) {
      form.module_defines.push_back(define);
    }
    return form;
  }

  // A view's frame as the judge knows it: its exact picture and its regions.
  bool Tell(const View& view, uint32_t frame, double walk_x = -1., double walk_z = 1.) {
    const std::string name = std::format("{}_{}", view.name, frame);
    if (!plays_.SaveTruth(name + "_truth", crew_->Truth(view, frame)) || stage_->Truth(view, frame, 1).empty()) return false;
    const std::vector<uint8_t> regions = Regions(view.at(frame).Bodies(), walk_x, walk_z);
    Stack labels("planes\\" + name + "_regions.npy", std::format("{}, {}", PICTURE_HEIGHT, PICTURE_WIDTH), "|u1");
    labels.Add(regions.data(), regions.size());
    plays_.Line(std::format("view name={} regions={}_regions.npy names=body,ahead,behind,rest", name, name));
    plays_.Line(std::format("truth view={} file={}_truth.npy paths={},{}", name, name, TRUTH_FRAMES / 2, TRUTH_FRAMES / 2));
    return true;
  }
  // 1 a body, 2 the ground within 1 m of the nearest body ahead of its walk, 3 behind it, 4 the rest.
  std::vector<uint8_t> Regions(const std::vector<BodyPose>& bodies, double walk_x, double walk_z) const {
    struct Foot {
      std::array<double, 2> low, high;
    };
    std::vector<Foot> feet;
    for (const BodyPose& body : bodies) {
      Foot foot = {.low = {1e9, 1e9}, .high = {-1e9, -1e9}};
      for (uint32_t corner = 0; corner < 8; ++corner) {
        Vector p = BOX_CORNER;
        for (size_t axis = 0; axis < 3; ++axis) p[axis] += (((corner >> axis) & 1u) != 0) ? BOX_SIZE[axis] : 0.;
        p = PlaceOf(body, p);
        foot.low = {std::min(foot.low[0], p[0]), std::min(foot.low[1], p[2])};
        foot.high = {std::max(foot.high[0], p[0]), std::max(foot.high[1], p[2])};
      }
      feet.push_back(foot);
    }
    const std::vector<Row4> positions = stage_->Shown()->Positions();
    const std::vector<Row4> instances = stage_->Shown()->Rows(PICTURE_PIXELS);
    std::vector<uint8_t> regions(PICTURE_PIXELS, 4);
    for (size_t pixel = 0; pixel < regions.size(); ++pixel) {
      const Row4& at = positions[pixel];
      if (instances[pixel][0] >= BODY_INSTANCE) {
        regions[pixel] = 1;
      } else if (at[3] > 0.f && at[1] < 0.01f) {
        double nearest = RING;
        for (const Foot& foot : feet) {
          const double away = std::max(std::max(foot.low[0] - at[0], at[0] - foot.high[0]), std::max(foot.low[1] - at[2], at[2] - foot.high[1]));
          if (away >= nearest) continue;
          nearest = away;
          regions[pixel] = (((at[0] - ((foot.low[0] + foot.high[0]) / 2.)) * walk_x) + ((at[2] - ((foot.low[1] + foot.high[1]) / 2.)) * walk_z) > 0.) ? 2 : 3;
        }
      }
    }
    return regions;
  }

  // `form` on `view` at `frames`, each judged by `rules`. A control has fewer starts and must fail in at least one frame.
  bool Judged(const View& view, const Form& form, const std::vector<uint32_t>& frames, const std::string& rules, uint32_t starts = STARTS, uint32_t first = 0, uint32_t set = 0) {
    const bool ran = plays_.At(view, form, set, StartsFrom(first, starts), frames, true);
    if (!rules.empty()) {
      std::string named;
      for (const uint32_t frame : frames) named += std::format("{}{}_{}", named.empty() ? "" : ",", view.name, frame);
      plays_.Line(std::format("judge {} view={} setting={} arm={}", rules, named, static_cast<char>(form.setting), form.name));
    }
    return ran;
  }
  // Beside form A's own plays of the same starts, so that what form A itself loses proves nothing (rulings of 12-23, 05:12, (d)).
  static constexpr const char* BESIDE = "bar=BODY against=bodies";
  bool Control(const View& view, const Form& form, const std::vector<uint32_t>& frames, const std::string& rules, uint32_t first = 0) {
    return Judged(view, form, frames, rules + " expect=FAIL", CONTROL_STARTS, first);
  }

  // T0: what a cell of M-1 costs; nothing is judged.
  bool Price() {
    const View view = Walking("body_walk", WALK);
    constexpr uint32_t FRAMES = 37;
    for (const Form& form : {World(), Bodies(), World(), Bodies()}) {
      const auto begin = std::chrono::steady_clock::now();
      if (!crew_->Each(32, [&](Stage* stage, uint32_t start) { return stage->Play(view, form, CAUSE_FIRST + 500 + start, FRAMES, [](uint32_t, Chain*) { return true; }); })) return false;
      std::printf("     price: %s: %.2f ms a frame of a start (each form's first turn compiles)\n", form.name.c_str(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() / (32 * FRAMES));
    }
    return true;
  }

  // M-0: nothing moves, and every hit is kept as a triangle, the ground's too. The control takes the light to another place of the same
  // triangle with the right factor for it: the mean hardly shows that, the noise does.
  bool AllAsTriangles() {
    const View view = {.name = "body_still", .at = [](uint32_t) { return Moment{.camera = Front()}; }};
    Form all = Bodies();
    all.name = "all";
    all.module_defines = {"PT_BODY_POINTS=2"};
    Form swapped = all;
    swapped.name = "swapped";
    swapped.module_defines.emplace_back("MUTANT_BODY_SWAPPED");
    return Tell(view, 36) && Judged(view, World(), {36}, "") && Judged(view, all, {36}, "bar=BODY against=near1") && Judged(view, all, {36}, "bar=NOISE") && Control(view, swapped, {36}, "bar=NOISE");
  }

  // What last frame's scene costs in rays (form B): the ways a path goes on from its kept point to its light, which form B traces anew,
  // beside the rays the temporal pass sends today (the replay to the vertex before the kept point, then the way to that point).
  bool Rays() {
    for (const View& view : {Walking("body_walk", WALK), Walking("body_horse", 0.1)}) {
      for (const Setting setting : {Setting::UNBIASED, Setting::SHIPPED}) {
        const bool ran = stage_->Play(view, Bodies(setting), CAUSE_FIRST, 37, [](uint32_t, Chain*) { return true; }, [&](uint32_t number, Chain* chain) {
          if (number != 36) return true;
          const auto count = [](const std::vector<Stored>& paths, const char* whose) {
            double paths_there = 0., after = 0., before = 0., apart = 0.;
            for (const Stored& path : paths) {
              if (!(path.Weight() > 0.f) || path.PathLength() == 0) continue;
              ++paths_there;
              const auto point = static_cast<double>(path.ReconnectionLength());
              const auto length = static_cast<double>(path.PathLength());
              after += std::max(length - point, 0.);
              before += std::min(point, length) - 2.;
              apart += (point > 2.) ? 1. : 0.;
            }
            std::printf("     %s: %.1f %% of the pixels have a path; from its kept point on %.3f rays, before it %.3f (%.1f %% are replayed)\n", whose, 100. * paths_there / paths.size(), after / paths_there, before / paths_there, 100. * apart / paths_there);
          };
          std::printf("     rays: %s, setting %c\n", view.name.c_str(), static_cast<char>(setting));
          count(stage_->Shown()->Reservoirs(chain->Slot()), "kept");
          count(stage_->Shown()->Reservoirs(2), "new");
          return true;
        });
        if (!ran) return false;
      }
    }
    return true;
  }

  // M-1's three plays before its limit is written.
  bool Cause() {
    const View view = Walking("body_walk", WALK);
    Form fresh = Bodies();
    fresh.name = "no_history";
    fresh.no_history = true;
    return Tell(view, 36) && Judged(view, fresh, {36}, "bar=BODY ahead=2 behind=2", STARTS, CAUSE_FIRST) && Tell(OneLight(false), 36) && Judged(OneLight(false), Bodies(), {36}, "bar=BODY report=1", STARTS, CAUSE_FIRST)
           && Tell(OneLight(true), 36) && Judged(OneLight(true), Bodies(), {36}, "bar=BODY report=1", STARTS, CAUSE_FIRST);
  }

  // The walk under the sky's light alone.
  static View Sky(double step = WALK) {
    View sky = Walking(step == WALK ? "body_sky" : "body_sky_still", step);
    sky.at = [at = sky.at](uint32_t number) {
      Moment moment = at(number);
      moment.lamps = {};
      moment.sun = false;
      return moment;
    };
    return sky;
  }
  // Whether the ground ahead loses what may not be joined: the library joins no point nearer than its footprint's threshold, and a
  // body's point comes nearer. With no threshold, and the shipped ones on the box as it stands.
  bool Nearness() {
    Form joined = Bodies();
    joined.name = "always_joined";
    joined.always_joined = true;
    return Tell(Sky(), 36) && Judged(Sky(), joined, {36}, "bar=BODY ahead=5", STARTS, CAUSE_FIRST) && Tell(Sky(0.), 36) && Judged(Sky(0.), Bodies(), {36}, "bar=BODY ahead=5 behind=5", STARTS, CAUSE_FIRST)
           && Judged(Sky(0.), joined, {36}, "bar=BODY ahead=5 behind=5", STARTS, CAUSE_FIRST);
  }

  // The sky's own point kept as a triangle of the surface its ray left: M-1's fifth control, which shows only where the sky is the light.
  bool SkysPoint() {
    const View sky = Sky();
    return Tell(sky, 36) && Judged(sky, Bodies(), {36}, "bar=BODY report=1", 2 * STARTS, STARTS) && Judged(sky, Broken("of_the_sky", "MUTANT_BODY_OF_THE_SKY"), {36}, std::string(BESIDE) + " expect=FAIL", 2 * STARTS, STARTS);
  }

  // Which light the plays (ii) and (iii) lose: a kept point's is what arrived there when its path was made (Falcor's default). Where it
  // does not change on the way, the sky's alone or the lamps riding with the box, the ground ahead has to be exact.
  bool OldLight() {
    const View sky = Sky();
    View riding = OneLight(false);
    riding.name = "body_riding";
    riding.at = [at = riding.at](uint32_t number) {
      Moment moment = at(number);
      const auto along = static_cast<float>(WALK * number * std::sqrt(0.5));
      moment.lamps_moved = {-along, 0.f, along};
      return moment;
    };
    Form fresh = Bodies();
    fresh.name = "no_history";
    fresh.no_history = true;
    const View walk = Walking("body_walk", WALK);
    bool ran = Tell(walk, 36) && Judged(walk, fresh, {36}, "bar=BODY ahead=2 behind=2", 256, CAUSE_FIRST + 64);
    for (const View& view : {sky, riding}) {
      ran = ran && Tell(view, 36) && Judged(view, World(), {36}, "bar=BODY report=1", STARTS, CAUSE_FIRST) && Judged(view, Bodies(), {36}, "bar=BODY ahead=5", STARTS, CAUSE_FIRST);
    }
    for (const bool sun : {false, true}) ran = ran && Tell(OneLight(sun), 36) && Judged(OneLight(sun), World(), {36}, "bar=BODY report=1", STARTS, CAUSE_FIRST);
    return ran;
  }

  // M-1, and M-5 on its plays.
  bool WalkingBox() {
    const View view = Walking("body_walk", WALK);
    const std::string rules = "bar=BODY whole=.01 ahead=5 behind=body_walk";
    // 64 starts leave 3.2 % of error behind the box, over the 3 % the bar asks for.
    bool ran = Tell(view, 36) && Judged(view, World(), {36}, "bar=BODY report=1", 2 * STARTS) && Judged(view, Bodies(), {36}, rules, 2 * STARTS);
    plays_.Line("judge bar=NOISE view=body_walk_36 setting=u arm=bodies");
    Form last_scene = World();
    last_scene.name = "last_scene";
    last_scene.no_word = last_scene.temporal_in_last_scene = true;
    for (const Form& form : {last_scene, Broken("factor_1", "MUTANT_BODY_JACOBIAN_1"), Broken("factor_turned", "MUTANT_BODY_JACOBIAN_TURNED"), Broken("next_triangle", "", TableFault::NEXT_TRIANGLE)}) {
      ran = ran && Control(view, form, {36}, BESIDE);
    }
    ran = ran && Judged(view, Broken("no_body_history", "MUTANT_BODY_NO_HISTORY"), {36}, "bar=NOISE expect=FAIL", CONTROL_STARTS);
    return ran && Judged(view, World(Setting::SHIPPED), {36}, "bar=BODY report=1") && Judged(view, Bodies(Setting::SHIPPED), {36}, "bar=BODY report=1");
  }

  // M-1 and M-2 with last frame's scene: the ground ahead and behind as exact as each other.
  bool LastScene() {
    const View walk = Walking("body_walk", WALK);
    const View horse = Walking("body_horse", 0.1);
    Form today = Anew();
    today.name = "place_today";
    today.module_defines.emplace_back("MUTANT_LAST_PLACE_TODAY");
    return Tell(walk, 36) && Judged(walk, Anew(), {36}, "bar=BODY whole=.01 ahead=5 behind=5 body=5", 4 * STARTS, 2 * STARTS) && Tell(horse, 36)
           && Judged(horse, Anew(), {36}, "bar=BODY within=5 ahead=5 behind=5", 4 * STARTS, 2 * STARTS) && Judged(horse, today, {36}, "bar=BODY whole=.01 ahead=5 behind=5 expect=FAIL");
  }
  // M-1's walk with the lamps alone, as spheres.
  static View WalkingTorches() {
    View walk = OneLight(false);
    walk.name = "body_torch";
    walk.spheres = true;
    return walk;
  }
  // M-1: the half shadows of real torches, in the light that comes back from what they light.
  bool LastSceneTorches() {
    const View walk = WalkingTorches();
    Form front = Anew();
    front.name = "front";
    front.module_defines.emplace_back("CONTROL_POINT_FRONT");
    return Tell(walk, 36) && Judged(walk, Anew(), {36}, "bar=BODY whole=.01 ahead=5 behind=5 body=5", 4 * STARTS, 2 * STARTS)
           && Judged(walk, front, {36}, "bar=BODY report=1", 4 * STARTS, 2 * STARTS);
  }
  // Every pick's point asked again from the number that is stored for it, by the own picks and by the torch cells': where another point
  // comes out, the light is Picture::proof_gain times as strong. One shader with the gains 1 and 1000, so no rounding of its own: from the
  // stored number (PT_POINT_PROOF=0) the pictures' sums keep their bytes; from the next draw's (2) at least 90 % of the lit ones can not,
  // as all light here is the lamps'.
  bool LastSceneProof() {
    for (const bool cells : {false, true}) {
      View walk = WalkingTorches();
      walk.cells = cells;
      for (const std::string proof : {"PT_POINT_PROOF=0", "PT_POINT_PROOF=2"}) {
        Form form = Anew();
        form.module_defines.push_back(proof);
        std::array<std::vector<Row4>, 2> sums;
        for (size_t strong = 0; strong < 2; ++strong) {
          stage_->Shown()->proof_gain = (strong != 0) ? 1000 : 1;
          stage_->ClearSum();
          if (!stage_->Play(walk, form, 0, 4, [this](uint32_t, Chain* chain) { return stage_->AddToSum(*chain); })) return false;
          sums[strong] = stage_->Sum();
        }
        size_t lit = 0;
        size_t other = 0;
        bool numbers = true;
        for (size_t entry = 0; entry < sums[0].size(); ++entry) {
          const Row4& plain = sums[0][entry];
          numbers = numbers && AllNumbers(plain) && AllNumbers(sums[1][entry]);
          lit += (plain[0] + plain[1] + plain[2] > 0.f) ? 1 : 0;
          other += (std::memcmp(&plain, &sums[1][entry], sizeof(Row4)) != 0) ? 1 : 0;
        }
        Check(numbers && lit != 0 && ((proof == "PT_POINT_PROOF=0") ? other == 0 : other * 10 >= lit * 9),
              std::format("the lamps' points from their stored numbers, {} picks, {}: {} sums have other bytes, {} of {} are lit", cells ? "the torch cells'" : "the own", proof, other, lit, sums[0].size()));
      }
    }
    return true;
  }
  // A frame without last frame's scene is form A, in the other words: M-1 and M-4 beside form A's own plays of the same starts.
  bool LastSceneMissing() {
    const View walk = Walking("body_walk", WALK);
    const View wall = Wall();
    const Form off = Anew(false);
    bool ran = Tell(walk, 36) && Judged(walk, Bodies(), {36}, "bar=BODY report=1") && Judged(walk, off, {36}, BESIDE);
    for (const uint32_t frame : WALL_FRAMES) ran = ran && Tell(wall, frame, 0., -1.);
    return ran && Judged(wall, Bodies(), WALL_FRAMES, "bar=BODY report=1") && Judged(wall, off, WALL_FRAMES, BESIDE);
  }
  // What the light on the box itself and behind it is short of or over, apart: no way over frames, every point joined however near (where a
  // path that left the surface point and not its ray's start loses a third of the light at the box's foot: the control), and the box as it
  // stands.
  bool LastSceneApart() {
    const View walk = Walking("body_walk", WALK);
    const View stands = {.name = "body_stands", .at = [](uint32_t) { return Moment{.camera = Front(), .bodies = {WalkedBox(WALK * 36)}}; }};
    Form fresh = Anew();
    fresh.name = "anew_no_history";
    fresh.no_history = true;
    Form joined = Anew();
    joined.name = "anew_always_joined";
    joined.always_joined = true;
    Form surface = joined;
    surface.name = "surface_place";
    surface.module_defines.emplace_back("CONTROL_SURFACE_PLACE");
    return Tell(walk, 36) && Judged(walk, fresh, {36}, "bar=BODY report=1", 4 * STARTS, 2 * STARTS) && Judged(walk, joined, {36}, "bar=BODY whole=.01 body=5", 4 * STARTS, 2 * STARTS)
           && Judged(walk, surface, {36}, "bar=BODY whole=.01 body=5 expect=FAIL", 4 * STARTS, 2 * STARTS)
           && Tell(stands, 36) && Judged(stands, Anew(), {36}, "bar=BODY whole=.01 ahead=5 behind=5", 4 * STARTS, 2 * STARTS);
  }
  // M-3a, and M-3b on starts of its own.
  bool LastSceneUnit(bool gone) {
    const View view = Marching(gone);
    return Tell(view, UNIT_LAST, -1., 0.) && Judged(view, Anew(), {UNIT_LAST}, "bar=BODY whole=.01 ahead=5 behind=5", STARTS, gone ? STARTS : 0);
  }
  // M-4: the wall's own light too.
  bool LastSceneWall() {
    const View view = Wall();
    bool ran = true;
    for (const uint32_t frame : WALL_FRAMES) ran = ran && Tell(view, frame, 0., -1.);
    // 64 starts leave 4.3 % of error on the wall, over the 3 % the bar asks for.
    return ran && Judged(view, Anew(), WALL_FRAMES, "bar=BODY whole=.015 body=5", 4 * STARTS, 2 * STARTS);
  }
  // The hits' materials with the bodies' points (rt_pt_point_material.hlsli): everything is rough metal over a dark matte part, whose answer
  // hangs on who looks. Without a move of the scene, two surfaces past the first: form A and Falcor's option both give the new paths' light.
  // Planted: the point asked from one side for all, and the light traced anew without its first 1 / pi (3.14 times too bright behind the point).
  static constexpr SlotsRoom METAL = {.base = .7f, .diffuse = .1f, .f0 = .6f, .roughness = .3f};
  static constexpr const char* VIEW_KEPT = "MUTANT_POINT_VIEW_KEPT";
  static Form Planted(Form form, const std::string& define) {
    form.name = "view_kept";
    form.module_defines.push_back(define);
    return form;
  }
  bool Metal() {
    View view = {.name = "body_metal", .at = [](uint32_t) { return Moment{.camera = Front(), .bodies = {WalkedBox(0.)}}; }, .bounces = 2, .material = METAL};
    const std::string rules = "bar=BODY whole=.01 body=5";
    Form bright = Anew();
    bright.name = "whole_throughput";
    bright.changes = {{"rt_pt_point_material.hlsli", "  float3 throughput = 1.f / 3.14159265f;", "  float3 throughput = 1.f;"}};
    return Tell(view, 36) && Judged(view, Anew(false), {36}, rules, 2 * STARTS) && Judged(view, Anew(), {36}, rules, 2 * STARTS)
           && Control(view, Planted(Anew(false), VIEW_KEPT), {36}, rules) && Control(view, bright, {36}, rules);
  }
  // M-3 in metal: the falling wall turns under every look, and breaks.
  bool MetalWall() {
    View view = Wall();
    view.name = "body_metal_wall";
    view.material = METAL;
    bool ran = true;
    for (const uint32_t frame : WALL_FRAMES) ran = ran && Tell(view, frame, 0., -1.);
    const std::string rules = "bar=BODY whole=.015 body=5";  // LastSceneWall's
    return ran && Judged(view, Anew(), WALL_FRAMES, rules, 4 * STARTS, 2 * STARTS) && Control(view, Planted(Anew(), VIEW_KEPT), WALL_FRAMES, rules);
  }
  // M-5: beside the same box standing there from the start, after as many frames as a pixel's ground has been in sight. A kept path has
  // the odds of the place it was found at: while the box walks they fit its light less each frame. With NVIDIA's 20 frames of history a
  // model whose every step is exact is 1.78 x as noisy as beside the standing box.
  bool LastSceneSpread() {
    const View walking = Walking("body_spread", WALK);
    const View still = {.name = "body_spread_still", .at = [](uint32_t) { return Moment{.camera = Front(), .bodies = {WalkedBox(WALK * 36)}}; }};
    if (!Tell(walking, 36)) return false;
    const Row4 eye = Front().eye;
    std::vector<uint8_t> sight(PICTURE_PIXELS);
    const std::vector<Row4> positions = stage_->Shown()->Positions();
    for (size_t pixel = 0; pixel < sight.size(); ++pixel) {
      const auto covered = [&](uint32_t frame) {
        const BodyPose box = WalkedBox(WALK * frame);
        double enters = 0.;
        double leaves = 1.;
        for (size_t axis = 0; axis < 3; ++axis) {
          const double way = double{positions[pixel][axis]} - eye[axis];
          const double low = (BOX_CORNER[axis] + box.rows[axis][3] - eye[axis]) / way;
          const double high = (BOX_CORNER[axis] + BOX_SIZE[axis] + box.rows[axis][3] - eye[axis]) / way;
          enters = std::max(enters, std::min(low, high));
          leaves = std::min(leaves, std::max(low, high));
        }
        return enters < leaves;
      };
      while (sight[pixel] < 36 && !covered(35u - sight[pixel])) ++sight[pixel];
    }
    Stack("planes\\body_spread_36_sight.npy", std::format("{}, {}", PICTURE_HEIGHT, PICTURE_WIDTH), "|u1").Add(sight.data(), sight.size());
    Form fresh = Anew();
    fresh.name = "anew_no_history";
    fresh.no_history = true;
    bool ran = plays_.At(still, World(), 0, StartsFrom(CAUSE_FIRST, STARTS), {0, 1, 2, 4, 8, 12, 16, 20, 28, 36}, true);
    for (const Form& form : {Anew(), fresh}) {
      ran = ran && plays_.At(walking, form, 0, StartsFrom(CAUSE_FIRST, STARTS), {36}, true);
      plays_.Line(std::format("judge bar=NOISE view=body_spread_36 setting=u arm={} still=body_spread_still sight=body_spread_36_sight.npy walks=1.78{}", form.name, form.no_history ? " expect=FAIL" : ""));
    }
    return ran;
  }
  // M-6.
  bool LastSceneStretching() {
    const View view = Breathing();
    bool ran = true;
    for (const uint32_t frame : BREATHS) ran = ran && Tell(view, frame);
    return ran && Judged(view, Anew(), BREATHS, "bar=BODY within=5 ahead=5 behind=5");
  }
  // M-7, both.
  bool LastSceneMarks() {
    const View start = Starting();
    const std::vector<uint32_t> marks = {20, 21, 40, 61, 80};
    const std::vector<uint32_t> starts = {21, 24, 30, 41, 60};
    Form plain = Anew();
    plain.name = "anew_unmarked";
    bool ran = true;
    for (const uint32_t frame : marks) ran = ran && Tell(Standing(20, 60), frame);
    ran = ran && Judged(Standing(1000, 0), plain, marks, "") && Judged(Standing(20, 60), Anew(), marks, "bar=BODY against=anew_unmarked");
    for (const uint32_t frame : starts) ran = ran && Tell(start, frame);
    return ran && Judged(start, Anew(), starts, "bar=BODY whole=.01 ahead=5 behind=5", 4 * STARTS, 2 * STARTS);
  }

  // M-2.
  bool Horse() {
    const View view = Walking("body_horse", 0.1);
    return Tell(view, 36) && Judged(view, World(), {36}, "bar=BODY report=1") && Judged(view, Bodies(), {36}, "bar=BODY third=near1");
  }

  // M-3: 80 bodies 1 m apart march to the left at 6 m/s, every frame in another order. `gone`: of 100 places 80 are taken; each frame
  // 4 of them empty and 4 others fill.
  static constexpr uint32_t UNIT_LAST = 59;
  static View Marching(bool gone) {
    constexpr uint32_t RANKS = 10;
    constexpr uint32_t LAST = UNIT_LAST;
    const uint32_t files = gone ? 10 : 8;
    std::vector<std::vector<int32_t>> taken(LAST + 1, std::vector<int32_t>(size_t{RANKS} * files, -1));  // a place's body in each frame
    std::mt19937 random(80);
    std::vector<uint32_t> places(taken[0].size());
    std::iota(places.begin(), places.end(), 0u);
    std::ranges::shuffle(places, random);
    int32_t bodies = 0;
    for (uint32_t frame = 0; frame <= LAST; ++frame) {
      if (frame == 0) {
        for (size_t place = 0; place < 80; ++place) taken[0][places[place]] = bodies++;
        continue;
      }
      taken[frame] = taken[frame - 1];
      if (!gone) continue;
      std::array<std::vector<uint32_t>, 2> of;  // the empty places, the taken ones
      for (uint32_t place = 0; place < taken[frame].size(); ++place) of[taken[frame][place] >= 0 ? 1 : 0].push_back(place);
      for (std::vector<uint32_t>& kind : of) std::ranges::shuffle(kind, random);
      for (size_t each = 0; each < 4; ++each) {
        taken[frame][of[1][each]] = -1;
        taken[frame][of[0][each]] = bodies++;
      }
    }
    return {.name = gone ? "body_unit_gone" : "body_unit", .at = [taken, files](uint32_t number) {
                         Moment moment = {.camera = PictureCameraAt({-2.5, 9., -14.}, 0., -0.54)};
                         for (uint32_t place = 0; place < taken[number].size(); ++place) {
                           if (taken[number][place] < 0) continue;
                           moment.bodies.push_back(Posed(static_cast<uint32_t>(taken[number][place]), {-3. + (1.3 * (place / files)) - (0.1 * number), 0., -6.5 + (1.5 * (place % files))}, {0.3, 1.8, 0.5}));
                         }
                         std::mt19937 order(number + 1);
                         std::ranges::shuffle(moment.bodies, order);
                         return moment;
                       }};
  }
  bool Unit(bool gone) {
    constexpr uint32_t LAST = UNIT_LAST;
    const View view = Marching(gone);
    if (!Tell(view, LAST, -1., 0.)) return false;
    if (!gone) {
      const std::string rules = "bar=BODY whole=.01 ahead=5 behind=body_unit";
      return Judged(view, World(), {LAST}, "bar=BODY report=1") && Judged(view, Bodies(), {LAST}, rules) && Control(view, Broken("order_kept", "", TableFault::ORDER_KEPT), {LAST}, BESIDE);
    }
    // Starts 0 to 15 were seen before this forecast was written.
    return Judged(view, World(), {LAST}, "bar=BODY report=1", STARTS, STARTS) && Judged(view, Bodies(), {LAST}, "bar=BODY", STARTS, STARTS)
           && Control(view, Broken("new_ignored", "MUTANT_BODY_NEW_IGNORED"), {LAST}, BESIDE, STARTS) && Control(view, Broken("gone_kept", "", TableFault::GONE_KEPT), {LAST}, BESIDE, STARTS);
  }

  // M-5's measure without a judge (moving_bounce_c6\\noise.py): the walk's last frame and the same frame with the box standing there from
  // the start, which loses no light, after 0 to 36 frames of history.
  bool Spread() {
    const View walking = Walking("body_spread", WALK);
    const View still = {.name = "body_spread_still", .at = [](uint32_t) { return Moment{.camera = Front(), .bodies = {WalkedBox(WALK * 36)}}; }};
    Form fresh = Bodies();
    fresh.name = "no_history";
    fresh.no_history = true;
    const std::vector<uint32_t> starts = StartsFrom(CAUSE_FIRST, STARTS);
    bool ran = Tell(walking, 36) && plays_.At(still, World(), 0, starts, {0, 1, 2, 4, 8, 12, 16, 20, 28, 36}, true);
    for (const Form& form : {World(), Bodies(), fresh}) ran = ran && plays_.At(walking, form, 0, starts, {36}, true);
    return ran;
  }

  // Why the falling wall is too bright on itself (M-4). Its front faces the ground it falls on. One lamp low before it, whose light on
  // that ground nothing changes on the way: the wall has to be exact. Sky and sun alone, whose light there the wall takes away: too
  // bright by what the kept points hold of it, and exact again where the ray from the point toward its light is traced anew.
  bool FallingLight() {
    const auto falling = [](bool lamp) {
      return [lamp](uint32_t number) {
        Moment moment = {.camera = Front(), .lamps = {}, .bodies = {Posed(0, {-2., 0., 0.}, {4., 3., 0.3}, {-2., 0., 1.}, PI / 2. * number / 45.)}};
        if (lamp) {
          moment.lamps = {0.f, 1.f, 0.f};
          moment.lamps_moved = {-5.f, -2.8f, -3.f};
          moment.sun = false;
        }
        return moment;
      };
    };
    const View near_lamp = {.name = "body_fall_lamp", .at = falling(true), .bounces = 0, .shade = false};
    const View far_light = {.name = "body_fall_far", .at = falling(false), .bounces = 0};
    Form all = Bodies();
    all.name = "all";
    all.module_defines = {"PT_BODY_POINTS=2"};
    Form anew = all;
    anew.name = "light_anew";
    anew.module_defines.emplace_back("CONTROL_LIGHT_ANEW");
    // And every point joined, however near: what is left then is not the library's threshold.
    Form joined = Bodies();
    joined.name = "always_joined";
    joined.always_joined = true;
    Form anew_joined = anew;
    anew_joined.name = "light_anew_joined";
    anew_joined.always_joined = true;
    bool ran = true;
    for (const View& view : {near_lamp, far_light}) {
      ran = ran && Tell(view, 20, 0., -1.);
      for (const Form& form : (view.name == near_lamp.name) ? std::vector<Form>{World(), Bodies(), all, joined} : std::vector<Form>{World(), Bodies(), all, anew, anew_joined}) {
        ran = ran && Judged(view, form, {20}, "bar=BODY report=1", STARTS, CAUSE_FIRST);
      }
    }
    return ran;
  }

  // M-4: 4 x 3 x 0.3 m, falls toward the camera in 45 frames and is 12 pieces that drift apart from frame 30 on.
  static inline const std::vector<uint32_t> WALL_FRAMES = {20, 31, 33, 44};
  static View Wall() {
    constexpr uint32_t BREAKS = 30;
    return {.name = "body_wall", .at = [](uint32_t number) {
                         Moment moment = {.camera = Front()};
                         const Vector foot = {-2., 0., 1.};
                         const double fall = PI / 2. * std::min(number, 45u) / 45.;
                         if (number < BREAKS) {
                           moment.bodies = {Posed(0, {-2., 0., 0.}, {4., 3., 0.3}, foot, fall)};
                           return moment;
                         }
                         const double gap = 0.01 * (number - BREAKS + 1);
                         for (uint32_t piece = 0; piece < 12; ++piece) {
                           const double column = piece % 4;
                           const double row = piece / 4;
                           moment.bodies.push_back(Posed(1 + piece, {-2. + column + (gap * (column - 1.5)), row + (gap * (row + 1.)), 0.}, {1., 1., 0.3}, foot, fall));
                         }
                         return moment;
                       }, .one_material = true};
  }
  bool FallingWall() {
    const View view = Wall();
    const std::vector<uint32_t>& frames = WALL_FRAMES;
    bool ran = true;
    for (const uint32_t frame : frames) ran = ran && Tell(view, frame, 0., -1.);
    const std::string rules = "bar=BODY whole=.015";
    ran = ran && Judged(view, World(), frames, "bar=BODY report=1") && Judged(view, Bodies(), frames, rules);
    for (const Form& form : {Broken("old_numbers", "", TableFault::GONE_KEPT), Broken("last_normal", "MUTANT_BODY_LAST_NORMAL"), Broken("gone_uncounted", "MUTANT_BODY_GONE_M_0"), Broken("light_leaving", "MUTANT_BODY_LIGHT_LEAVING")}) {
      ran = ran && Control(view, form, frames, BESIDE);
    }
    return ran;
  }

  // M-6: the standing box's sides grow and shrink by a fifth in 40 frames.
  static inline const std::vector<uint32_t> BREATHS = {31, 41, 51};
  static View Breathing() {
    return {.name = "body_stretch", .at = [](uint32_t number) { return Moment{.camera = Front(), .bodies = {Posed(0, BOX_CORNER, {BOX_SIZE[0], BOX_SIZE[1] * (1. + (0.2 * std::sin(2. * PI * number / 40.))), BOX_SIZE[2]})}}; }};
  }
  bool Stretching() {
    const View view = Breathing();
    const std::vector<uint32_t>& frames = BREATHS;
    bool ran = true;
    for (const uint32_t frame : frames) ran = ran && Tell(view, frame);
    const std::string rules = "bar=BODY within=5 ahead=5 behind=5";
    return ran && Judged(view, World(), frames, "bar=BODY report=1") && Judged(view, Bodies(), frames, rules) && Control(view, Broken("without_area", "MUTANT_BODY_NO_AREA"), frames, BESIDE);
  }

  // M-7 (a): nothing moves; the motion tells of the box in frames 20 to 60.
  // One name for both, so that their plays are beside each other: without a mark it is played as `unmarked`.
  static View Standing(uint32_t first, uint32_t last) {
    return {.name = "body_mark", .at = [first, last](uint32_t number) { return Moment{.camera = Front(), .marked = number >= first && number <= last}; }};
  }
  bool Marked() {
    const View marked = Standing(20, 60);
    const View unmarked = Standing(1000, 0);
    const std::vector<uint32_t> frames = {20, 21, 40, 61, 80};
    bool ran = true;
    for (const uint32_t frame : frames) ran = ran && Tell(marked, frame);
    Form plain = Bodies();
    plain.name = "unmarked";
    return ran && Judged(unmarked, plain, frames, "") && Judged(marked, Bodies(), frames, "bar=BODY against=unmarked") && Control(marked, Broken("only_marked", "", TableFault::ONLY_MARKED), frames, "bar=BODY against=unmarked");
  }

  // M-7 (b): the box stands to frame 20, walks to frame 40 and stands; the motion tells of it 3 frames late.
  static View Starting() {
    return {.name = "body_start", .at = [](uint32_t number) { return Moment{.camera = Front(), .bodies = {WalkedBox(WALK * (std::clamp(number, 20u, 40u) - 20u))}, .marked = number >= 24 && number <= 43}; }};
  }
  bool StartAndStop() {
    const View view = Starting();
    const std::vector<uint32_t> frames = {21, 24, 30, 41, 60};
    bool ran = true;
    for (const uint32_t frame : frames) ran = ran && Tell(view, frame);
    return ran && Judged(view, World(), frames, "bar=BODY report=1") && Judged(view, Bodies(), frames, "bar=BODY whole=.01 ahead=5 behind=body_walk");
  }

  const Crew* crew_;
  Stage* stage_;
  std::string part_;
  Plays plays_;
};

}  // namespace tw_rt_pt
