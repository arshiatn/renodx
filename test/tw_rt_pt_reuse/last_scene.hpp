/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Falcor's option for moving scenes in the temporal pass (-D PT_BODY_POINTS=3; rt_pt_last_scene.hlsli), path by path (last_scene.hlsl):
// T-1, a kept point's light traced anew in a scene that stands still against the light it was stored with; T-2, the kept path's way back
// worked out in last frame's scene against its stored target, which the pass takes in its place; T-2n, the new path taken to last frame's
// scene and back, and where it left from; T-2c, those with an eye that moves and every place told from it. Each with a wrong build that
// must miss it. T-2 also with the cluster as a cut soldier, a masked plant and a flat soldier's card (ClusterLook), each changed between two frames.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_rt_pt/check.hpp"
#include "./views.hpp"

namespace tw_rt_pt {

class LastSceneLight {
  using Rows = std::array<Row4, 6>;  // a pixel's (last_scene.hlsl)
  static constexpr const char* HAZE_FORGOTTEN = "MUTANT_HAZE_NOT_ANEW";  // a planted fault: the light traced anew has no haze on its way
  static constexpr const char* PLACES_TODAY = "MUTANT_PLACES_TODAY";
  static constexpr const char* LIGHTS_WITH_SCENE = "MUTANT_LIGHTS_WITH_SCENE";  // a planted fault: today's lamps where no scene was built anew
  // T-1's haze takes a fifth of the light on every part past the kept point, from the first nanometre of it on: the kept point's place is
  // off by up to a millimetre on the ground of 120 m (last_scene.hlsl PtNoteStep), as much as tw_haze::HALF's fog needs to come up. A fifth
  // and no half: every part the haze halves leaves half as many long paths to judge.
  static constexpr tw_haze::Fog THIN_HAZE = {{{3.f, 3.f, 3.f, 1e30f}, {0.2f, 0.f, 0.f, 0.f}, {1e9f, 0.f, 1.f, tw_haze::FOG_MARK}}};

 public:
  explicit LastSceneLight(Stage* stage) : stage_(stage) {}

  // T-1. `sized`: which light has a size, so that its light comes from the path's own point of it: none, the lamps as real torches, the
  // same picked as with torch cells, or a sun of 5 degrees.
  enum class Sized : uint8_t { NONE,
                               LAMPS,
                               LAMPS_BY_CELLS,
                               SUN };
  // None of them once more through the game's haze on every part past the kept point. It leaves few paths with two and more surfaces past
  // that point: 60 starts, or a path or two whose rounded point sees past another edge decide over 999 of 1,000.
  bool StoredLight(Sized sized = Sized::NONE) { return StoredLight(sized, std::nullopt) && (sized != Sized::NONE || StoredLight(sized, THIN_HAZE)); }
  bool StoredLight(Sized sized, const std::optional<tw_haze::Fog>& haze) {
    const bool cells = sized == Sized::LAMPS_BY_CELLS;
    const bool spheres = cells || sized == Sized::LAMPS;
    const View view = {.name = (sized == Sized::SUN) ? "last_still_sun" : cells ? "last_still_cells" : (spheres ? "last_still_torch" : (haze ? "last_still_haze" : "last_still")), .at = [](uint32_t) { return Moment{.camera = Camera(0.)}; }, .bounces = 3, .sheet = LEAVES, .spheres = spheres, .cells = cells, .sun_degrees = (sized == Sized::SUN) ? 5.f : 0.f, .haze = haze};
    const std::vector<std::string> builds = (sized != Sized::NONE) ? std::vector<std::string>{"LAB_KEPT_WAY_TRACED", "CONTROL_POINT_FRONT", "MUTANT_POINT_SURFACE", "MUTANT_POINT_DRAW_LOST"}
                                                                   : std::vector<std::string>{"LAB_KEPT_WAY_TRACED", haze ? HAZE_FORGOTTEN : "MUTANT_REPLAY_PLACE"};
    for (const std::string& fault : builds) {
      Tally first;  // paths of last frame, by class
      Tally older;
      constexpr std::array<const char*, 4> NAMES = {"a lamp", "the sun", "the sky", "through a leaf"};
      Tally head_on;
      const bool good = fault == "LAB_KEPT_WAY_TRACED";
      const uint32_t judged_light = (sized == Sized::SUN) ? 1 : 0;
      uint64_t gone = 0;  // the judged light's paths whose light traced anew is 0
      // A path takes one light a surface: a class that is short of its 1,000 paths gets three times the starts, never another bar.
      const uint32_t least = good ? (haze ? 60 : 12) : 4;
      const auto is_short = [&] {
        return (sized != Sized::NONE && first[NAMES[judged_light]].count < 1'000) || (fault.starts_with("LAB") && std::ranges::any_of(first, [](const auto& entry) { return entry.second.count < 1'000; }));
      };
      for (uint32_t start = 0; start < least || (start < 3 * least && is_short()); ++start) {
        const bool ran = Each(view, fault, start, 10, [&](uint32_t number, const Rows& rows) {
          const Kept kept(rows);
          if (!kept.anew || !(rows[2][1] > 0.f)) return;
          if (kept.age > 1) return older["age 2 and more"].Add(rows[1][0] <= 1e-6f, rows[1][0]);
          const bool holds = rows[1][0] <= rows[1][1];
          first[(kept.past == 0) ? NAMES[kept.light] : (kept.past == 1) ? "one surface on" : "two and more on"].Add(holds, rows[1][0]);
          if (good && !holds) {
            std::printf("     off%s: start %u, frame %u, %s, %d surfaces past the point%s: %.2e, allowed %.2e; the light anew is %.4f of the stored\n", haze ? " through haze" : "", start, number, NAMES[kept.light], kept.past, kept.through_leaf ? ", through a leaf" : "", rows[1][0], rows[1][1], rows[3][3]);
          }
          gone += (kept.past == 0 && kept.light == judged_light && rows[1][0] == 1.f) ? 1 : 0;
          if (kept.past > 0) {
            head_on["further on, as if every hit were met head on"].Add(rows[1][0] <= rows[3][2], rows[1][0]);
          }
          if (kept.through_leaf) {
            first[NAMES[3]].Add(holds, rows[1][0]);
          }
        });
        if (!ran) return false;
      }
      // Without the haze anew every path past the point has other light.
      const Count one_on = first["one surface on"];
      const bool found = Missed(first) && (fault != HAZE_FORGOTTEN || one_on.off * 10 >= one_on.count * 9);
      Check(good ? Whole(first, 6) : found, std::format("T-1{} {}: light traced anew against the stored, paths of last frame:{} (report:{})", haze ? " through haze" : "", good ? "as built" : fault, Told(first), Told(head_on)));
      if (good) {
        Check(Whole(older, 1), std::format("T-1{}: paths traced anew before, 1e-6:{}", haze ? " through haze" : "", Told(older)));
      }
      if (sized != Sized::NONE) {
        // Any other point is another light for nearly every path; a lost draw is a point no try had.
        const Count light = first[NAMES[judged_light]];
        const double share = static_cast<double>(light.off) / static_cast<double>(std::max<uint64_t>(light.count, 1));
        const bool as_forecast = good ? share <= 0.001 : share >= 0.9;
        Check(light.count >= 1'000 && as_forecast, std::format("T-1 {}{} {}: {:.2f} % of {} paths at {} have other light, {} of them none", spheres ? "spheres" : "a disk", cells ? ", torch cells' picks," : "", fault, 100. * share, light.count, NAMES[judged_light], gone));
      }
    }
    return true;
  }

  // T-1 under a map of the sky, without a sun and with the lamps at a tenth: the sky a path picked, and the one its own ray left to, each with
  // its share. Planted faults: either share left out where the light is traced anew, which the other kind of path must not see; and both.
  bool StoredSky() {
    const SkyMap map(stage_->Card(), SkyMap::Form::GAME_LOOK);
    stage_->Shown()->sky_cube = {4.f, 1.f, 1.f, 0.25f, 2.f, 0.5f};
    const View view = {.name = "last_still_sky", .at = [](uint32_t) { return Moment{.camera = Camera(0.), .lamps = {0.1f, 0.1f, 0.1f}, .sun = false}; }, .bounces = 3, .sky_map = &map};
    struct Build {
      std::string name;
      std::vector<TextChange> changes;
      std::vector<std::string> wrong;  // the classes it has to miss
    };
    const TextChange picked = {"rt_pt_reservoir.hlsli", " * light_sample.share;", ";"};
    const TextChange left = {"rt_pt_reservoir.hlsli", "PtLeavingSky(from, direction, RAB_SurfaceEvaluateBrdfPdf(from, direction))", "PtSkyToward(from, direction)"};
    const std::vector<Build> builds = {{"as built", {}, {}},
                                       {"the pick's share left out", {picked}, {"the picked sky"}},
                                       {"the leaving ray's share left out", {left}, {"the sky"}},
                                       {"both shares left out", {picked, left}, {"the picked sky", "the sky"}}};
    for (const Build& build : builds) {
      constexpr std::array<const char*, 4> NAMES = {"a lamp", "the sun", "the sky", "the picked sky"};
      Tally first;  // paths of last frame, by class
      changes_ = build.changes;
      for (uint32_t start = 0; start < (build.changes.empty() ? 12u : 4u); ++start) {
        const bool ran = Each(view, "LAB_KEPT_WAY_TRACED", start, 10, [&](uint32_t, const Rows& rows) {
          const Kept kept(rows);
          if (!kept.anew || !(rows[2][1] > 0.f) || kept.age > 1 || kept.light == 0) return;
          first[(kept.past == 0) ? NAMES[kept.light] : "further on"].Add(rows[1][0] <= rows[1][1], rows[1][0]);
        });
        if (!ran) return false;
      }
      changes_.clear();
      const std::string text = std::format("T-1 under the sky's map, {}: light traced anew against the stored, paths of last frame:{}", build.name, Told(first));
      if (build.changes.empty()) {
        Check(Whole(first, 3), text);
      } else {
        // "further on" holds both kinds and misses with either.
        Check(std::ranges::all_of(std::array<std::string, 2>{NAMES[2], NAMES[3]}, [&](const std::string& name) {
                const Count judged = first[name];
                return judged.count >= 1'000 && (std::ranges::find(build.wrong, name) != build.wrong.end() ? judged.off * 10 >= judged.count * 9 : judged.off * 1'000 <= judged.count);
              }),
              text);
      }
    }
    return true;
  }

  // The temporal pass's rays as it ships; nothing is judged.
  bool Rays() {
    for (const Setting setting : {Setting::UNBIASED, Setting::SHIPPED}) {
      for (const bool last_scene : {true, false}) {
        std::array<double, 2> rays = {};
        uint64_t paths = 0;
        if (!Each(Walk(false), "", 0, FRAMES, [&](uint32_t number, const Rows& rows) {
              if (number == MISSES_LAST) return;
              ++paths;
              for (size_t scene = 0; scene < 2; ++scene) rays[scene] += rows[2][2 + scene];
            }, setting, last_scene)) return false;
        std::printf("     rays a pixel with a kept path, setting %c, last frame's scene %s: %.3f into today's scene, %.3f into last frame's (%llu pixels)\n", static_cast<char>(setting), last_scene ? "given" : "not given", rays[0] / paths, rays[1] / paths, static_cast<unsigned long long>(paths));
      }
    }
    return true;
  }

  // T-2 on the walking box and the marching unit, T-2c: a view or a wrong build a part, most of a part's time is its build.
  bool WayBack(const std::string& part) {
    const std::map<std::string, std::string> wrong = {{"body_last_way_today", "MUTANT_LAST_PLACE_TODAY"}, {"body_last_way_number", "MUTANT_LIGHT_NUMBER_KEPT"}, {"body_last_way_new", "MUTANT_NEW_LIGHT_TODAY"}, {"body_last_way_place", "CONTROL_SURFACE_PLACE"}, {"body_last_way_pieces", PLACES_TODAY}, {"body_last_way_lights", LIGHTS_WITH_SCENE}};
    if (part == "body_last_way_unit") return Ways("T-2 a marching unit", Unit(), "");
    if (part == "body_last_way_eye") return Ways("T-2c an eye that moves", Walk(true), "");
    if (part == "body_last_way_step") return Ways("T-2c an eye that moves", Walk(true), "MUTANT_LAST_STEP_0");
    if (part == "body_last_way") return Ways("T-2 a walking box", Walk(false), "");
    if (part == "body_last_way_torch" || part == "body_last_way_cells") {
      View walk = Walk(false);
      walk.spheres = true;
      walk.cells = part == "body_last_way_cells";
      walk.name = walk.cells ? "last_cells" : "last_torch";
      return Ways(walk.cells ? "T-2 a walking box, lamps as spheres, torch cells' picks" : "T-2 a walking box, lamps as spheres", walk, "");
    }
    // Each look as built, then as if last frame's scene had it whole, or not at all.
    for (const auto& [look, name, word, faulty] : LOOKS) {
      const std::string own = std::format("body_last_way_{}", word);
      if (part == own || part == own + "_fault") return Ways(std::format("T-2 {}", name), Walk(false, look), part == own ? "" : faulty, look == ClusterLook::CARD ? 2 : 3);
    }
    const auto fault = wrong.find(part);
    return fault != wrong.end() && Ways("T-2 a walking box", Walk(false), fault->second);
  }

 private:
  struct Count {
    uint64_t count = 0;
    uint64_t off = 0;
    double worst = 0.;

    void Add(bool good, double apart) {
      ++count;
      off += good ? 0 : 1;
      worst = std::max(worst, apart);
    }
  };
  using Tally = std::map<std::string, Count>;
  static std::string Told(const Tally& tally) {
    std::string text;
    for (const auto& [name, count] : tally) text += std::format(" {} {} off of {} (worst {:.1e});", name, count.off, count.count, count.worst);
    return text;
  }
  // Every class of the `classes` has its 1,000 paths and holds for 999 of 1,000.
  static bool Whole(const Tally& tally, size_t classes) {
    return tally.size() == classes && std::ranges::all_of(tally, [](const auto& entry) { return entry.second.count >= 1'000 && entry.second.off * 1'000 <= entry.second.count; });
  }
  // A wrong build has to miss in a class that has its paths.
  static bool Missed(const Tally& tally) {
    return std::ranges::any_of(tally, [](const auto& entry) { return entry.second.count >= 1'000 && entry.second.off * 1'000 > entry.second.count; });
  }
  struct Kept {
    explicit Kept(const Rows& rows)
        : age(static_cast<uint32_t>(rows[0][0])), past(static_cast<int32_t>(rows[0][1])), light(static_cast<uint32_t>(rows[0][2])), there((static_cast<uint32_t>(rows[0][3]) & 1u) != 0), anew((static_cast<uint32_t>(rows[0][3]) & 2u) != 0), through_leaf((static_cast<uint32_t>(rows[0][3]) & 4u) != 0), back((static_cast<uint32_t>(rows[0][3]) & 8u) != 0), cluster((static_cast<uint32_t>(rows[0][3]) & 16u) != 0) {}

    uint32_t age;
    int32_t past;
    uint32_t light;
    bool there, anew, through_leaf, back, cluster;
  };

  struct Look {
    ClusterLook look;
    const char* name;
    const char* part;
    const char* fault;
  };
  static constexpr const char* CUT_STANDS = "MUTANT_LAST_CUT_STANDS";
  static constexpr const char* LEAVES_SOLID = "MUTANT_LAST_LEAVES_SOLID";
  static constexpr const char* CARDS_GONE = "MUTANT_LAST_CARDS_GONE";
  static constexpr std::array<Look, 3> LOOKS = {{{ClusterLook::CUT, "a cut soldier", "cut", CUT_STANDS},
                                                 {ClusterLook::LEAVES, "a masked plant that moves", "leaves", LEAVES_SOLID},
                                                 {ClusterLook::CARD, "a flat soldier's card", "card", CARDS_GONE}}};

  static constexpr uint32_t FRAMES = 14;
  static constexpr uint32_t BUILDS_NONE = 6;
  static constexpr uint32_t MISSES_LAST = 10;
  static constexpr uint32_t JUDGED_FROM = 3;

  static PictureCamera Camera(double along) { return PictureCameraAt({-2. + along, 3.1, -9. + (0.2 * along)}, 0.15, -0.12); }
  static BodyPose Placed(uint32_t name, const std::array<double, 3>& corner, const std::array<double, 3>& size) {
    BodyPose pose = {.name = name};
    for (size_t axis = 0; axis < 3; ++axis) {
      const double scale = size[axis] / BOX_SIZE[axis];
      pose.rows[axis] = {};
      pose.rows[axis][axis] = static_cast<float>(scale);
      pose.rows[axis][3] = static_cast<float>(corner[axis] - (BOX_CORNER[axis] * scale));
    }
    return pose;
  }
  // What moves stands still in the frame that builds no scene, and with the lamps in the one without last frame's: there a kept point
  // keeps the light it had (form A), which is last frame's only where that did not change. The lamps' order still does.
  static double Time(uint32_t number) { return number - (number >= BUILDS_NONE ? 1. : 0.) - (number >= MISSES_LAST ? 1. : 0.); }
  static Moment Lit(uint32_t number, const PictureCamera& camera) {
    return {.camera = camera, .lamps_moved = {static_cast<float>(0.05 * (number - (number >= MISSES_LAST ? 1. : 0.))), 0.f, 0.f}, .lamps_turned = (number & 1u) != 0};
  }
  // The card stands 4 m wide and high: as small as the others it takes light from a pixel in a thousand, and its planted fault would not show.
  static View Walk(bool from_eye, ClusterLook look = ClusterLook::SOLID) {
    return {.name = (look != ClusterLook::SOLID) ? std::format("last_look_{}", static_cast<uint32_t>(look)) : (from_eye ? "last_eye" : "last_walk"), .at = [from_eye, look](uint32_t number) {
              const double time = Time(number);
              Moment moment = Lit(number, Camera(from_eye ? 0.3 * time : 0.));
              const double along = 0.023 * time * std::sqrt(0.5);
              moment.bodies = {Placed(0, {2. - along, 0., 2. + along}, BOX_SIZE)};
              const double size = (look == ClusterLook::CARD) ? 4. : 1.5;
              moment.cluster = Placed(99, {-5. + (0.05 * time), 0., 1.}, {size, size, size});
              moment.look = look;
              moment.step = static_cast<uint32_t>(time);
              return moment;
            }, .from_eye = from_eye, .builds_none = BUILDS_NONE, .misses_last = MISSES_LAST};
  }
  // M-3a's boxes, in their order's reverse every other frame.
  static View Unit() {
    return {.name = "last_unit", .at = [](uint32_t number) {
              const double time = Time(number);
              Moment moment = Lit(number, PictureCameraAt({-2.5, 9., -14.}, 0., -0.54));
              for (uint32_t place = 0; place < 80; ++place) moment.bodies.push_back(Placed(place, {-3. + (1.3 * (place / 8)) - (0.1 * time), 0., -6.5 + (1.5 * (place % 8))}, {0.3, 1.8, 0.5}));
              if ((static_cast<uint32_t>(time) & 1u) != 0) {
                std::ranges::reverse(moment.bodies);
              }
              moment.cluster = Placed(99, {-5. + (0.05 * time), 0., -1.}, {1.5, 1.5, 1.5});
              return moment;
            }, .builds_none = BUILDS_NONE, .misses_last = MISSES_LAST};
  }

  // `seen` for every pixel with a kept path of the frames from JUDGED_FROM on, the kernels with `fault`.
  bool Each(const View& view, const std::string& fault, uint32_t start, uint32_t frames, const std::function<void(uint32_t, const Rows&)>& seen, Setting setting = Setting::UNBIASED, bool last_scene = true) {
    Form form = {.name = "anew_told", .setting = setting, .no_word = true, .module_defines = {"PT_BODY_POINTS=3"}, .temporal_pass = "..\\..\\..\\..\\test\\tw_rt_pt_reuse\\last_scene.hlsl", .last_scene = last_scene};
    if (!fault.empty()) {
      form.module_defines.push_back(fault);
    }
    if (fault.starts_with("MUTANT")) {
      form.module_defines.emplace_back("LAB_KEPT_WAY_TRACED");
    }
    // T-1 needs the paths' true age: the spatial pass starts a neighbour's path at 0 again, though earlier frames have lit it anew.
    if (view.name.starts_with("last_still")) {
      form.module_defines.emplace_back("MUTANT_KEEP_AGE");
    }
    form.changes = changes_;
    // A planted fault: last frame's records by today's places, so a cluster's corners of today.
    if (fault == PLACES_TODAY) {
      form.changes = {{"rt_scene.hlsli", "  if (pt_asks_last) return places_last.Load2(index * 8u);\n", ""}};
    }
    // Last frame's scene as before it was asked whole: its cuts and alpha tests answered without its corners, its boxes passed.
    const std::string asks_last = "#if defined(PT_LAST_SCENE_BUILD)\n  if (pt_asks_last) return {};\n#endif\n";
    const std::map<std::string, std::pair<std::string, std::string>> stops = {
        {CUT_STANDS, {"bool StandsAt(uint3 fourth, bool leaf, float2 barycentrics) {\n", "true"}},
        {LEAVES_SOLID, {"bool AlphaPasses(uint record_index, uint primitive, float2 barycentrics, uint instance_word, float3 origin, float3 way) {\n", "true"}},
        {CARDS_GONE, {"uint CardRayFlags() {\n", "RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES"}}};
    if (const auto stop = stops.find(fault); stop != stops.end()) {
      const auto& [line, answer] = stop->second;
      form.changes = {{"rt_scene.hlsli", line, line + std::vformat(asks_last, std::make_format_args(answer))}};
    }
    if (fault == HAZE_FORGOTTEN) {
      form.changes = {{"rt_pt_reservoir.hlsli", "throughput *= FogBetween(from.position, surface_point.position, false).left;", ""}};
    }
    return stage_->Play(view, form, start, frames, [](uint32_t, Chain*) { return true; }, [&](uint32_t number, Chain*) {
      if (number < JUDGED_FROM) return true;
      const std::vector<Row4> rows = stage_->Shown()->Rows(size_t{PICTURE_PIXELS} * std::tuple_size_v<Rows>);
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        Rows of;
        std::copy_n(rows.begin() + static_cast<ptrdiff_t>(pixel * of.size()), of.size(), of.begin());
        if (Kept(of).there) seen(number, of);
      }
      return true;
    });
  }

  // Several starts as built: few paths are joined further on, where the first surface is too near.
  bool Ways(const std::string& what, const View& view, const std::string& fault, size_t classes = 3) {
    Tally ways;
    Tally factors;
    Tally fresh;   // T-2n: this frame's new paths that last frame's scene has too
    Tally leaves;  // and whether the library's vertex is where their first ray started
    Tally lamps;   // the frame after the one without last frame's scene: a lamp's light anew is about the stored one
    std::array<uint64_t, FRAMES> off = {};
    const auto seen = [&](uint32_t number, const Rows& rows) {
      const Kept kept(rows);
      const auto told = static_cast<uint32_t>(rows[4][0]);
      if ((told & 2u) != 0) {
        fresh[(rows[4][1] < 0.f) ? "the light is the point" : (rows[4][3] > 2.f) ? "joined further on" : "joined at the first hit"].Add((told & 4u) != 0 && rows[5][0] <= 1e-3f && rows[5][1] <= 1e-3f, std::max(rows[5][0], rows[5][1]));
      }
      if ((told & 8u) != 0) {
        leaves["the point's density"].Add(rows[5][2] <= rows[5][3], rows[5][2]);
      }
      if (number == MISSES_LAST + 1 && kept.anew && kept.age > 1 && kept.light == 0) {
        lamps["a lamp's light"].Add(rows[1][0] <= 0.5f, rows[1][0]);
      }
      if (!kept.back) return;
      const bool first = kept.age <= 1;
      const bool good = rows[1][2] <= (first ? rows[1][3] : 1e-3f);
      off[number] += good ? 0 : 1;
      ways[first ? "age 1" : "age 2 and more"].Add(good, rows[1][2]);
      if (kept.cluster) {
        ways["on the cluster"].Add(good, rows[1][2]);
      }
      if (!first) {
        factors["the two ways' factors, 1e-3,"].Add(rows[2][0] <= 1e-3f, rows[2][0]);
      }
    };
    bool ran = true;
    for (uint32_t start = 0; ran && start < (fault.empty() ? 16u : 1u); ++start) ran = Each(view, fault.empty() ? "LAB_KEPT_WAY_TRACED" : fault, start, FRAMES, seen);
    if (!ran) return false;
    std::string by_frame;
    for (uint32_t number = JUDGED_FROM; number < FRAMES; ++number) by_frame += std::format(" {}", off[number]);
    // Each wrong build has to miss the row it is about.
    const bool of_way = fault != "MUTANT_NEW_LIGHT_TODAY" && fault != "CONTROL_SURFACE_PLACE" && fault != "MUTANT_LIGHT_NUMBER_KEPT";
    if (of_way) {
      Check(fault.empty() ? Whole(ways, classes) : Missed(ways), std::format("{} {}: the kept path's way back against its stored target:{}{} off in frames {} up:{}", what, fault, Told(ways), Told(factors), JUDGED_FROM, by_frame));
    }
    if (fault.empty() || fault == "MUTANT_NEW_LIGHT_TODAY") {
      Check(fault.empty() ? Whole(fresh, 3) : Missed(fresh), std::format("{} {}: T-2n, the new path there and back:{}", what, fault, Told(fresh)));
    }
    if (fault.empty() || fault == "CONTROL_SURFACE_PLACE") {
      Check(fault.empty() ? Whole(leaves, 1) : Missed(leaves), std::format("{} {}: a new path counts with the density its ray had:{}", what, fault, Told(leaves)));
    }
    if (fault.empty() || fault == "MUTANT_LIGHT_NUMBER_KEPT") {
      const Count lamp = lamps["a lamp's light"];
      Check(lamp.count >= 1'000 && (lamp.off * 20 <= lamp.count) == fault.empty(), std::format("{} {}: frame {}, the light of the lamp a path ended at, traced anew, within half of the stored for 19 of 20:{}", what, fault, MISSES_LAST + 1, Told(lamps)));
    }
    return true;
  }

  Stage* stage_;
  std::vector<TextChange> changes_;  // StoredSky's planted fault
};

}  // namespace tw_rt_pt
