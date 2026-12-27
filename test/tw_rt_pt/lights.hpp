/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The one light a path takes at a surface (rt_rtxdi_pt_bridge.hlsli PtPickLight): the sun and the torches tried together, one of them
// kept, one shadow ray. On small pictures without a sky, so that all light is a picked one's.
// P1a, the mean: the initial pass's light against the same tries with a ray for the sun and one for a torch (CONTROL_TWO_RAYS).
//      Planted fault: the kept light weighed as if the other kind had not been asked.
// P1c, the level: P1a's two builds share the tries, what they are divided by and the sun's own weight. The pass by 2, 4 and 6 tries, all sizes
//      0, against the same paths lit by every light whole (CONTROL_EVERY_LIGHT: no pick), the sun and the lamps apart. Both ask the same
//      functions for a light, its lobe and its ray: a fault in those is seen only against the initial pass of another tree, where one is
//      told. Planted faults: the tries' sum in place of their mean; the sun weighed as one of two tries.
//      RunHits: the sun and the lamps at once on hits with a material, leaves everywhere (part slots).
// P2, a light's size: a wall in the shade sees a plate of 0.1 m whose middle lies in the hard shadow of a straight edge 5 m on, and
//     nothing else that is lit. The sun of 5 degrees: its disk's radius at the edge is 0.4374 m, the edge stands 0.22 m past the plate's
//     middle, so the plate sees (acos(d) - d sqrt(1 - d^2)) / pi = 0.194 of it, d = 0.22 / 0.4374. A torch of 1.5 m 10 m on: 0.7586 m at
//     the edge, which covers its middle and half its radius more: 0.1955. Planted fault: the pass is given sizes of 0.
// P4a, identity: a path that ends at a light, moved onto the surface it came from, for the sun and the lamps apart. Planted fault: the
//      path forgets its light's point.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./slots.hpp"

namespace tw_rt_pt {

using twattila::dlaa_helper::MakePtConstants;
using twattila::dlaa_helper::PtArm;
using twattila::dlaa_helper::PtConstants;

class LightsTest {
 public:
  LightsTest(Gpu* gpu, std::string repository, std::string include) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)) {}

  void Run() const {
    for (const bool real : {false, true}) MeanOfOneRay(real);
    HalfShadow("the sun", {.sun = true, .edge = 0.22f});
    HalfShadow("a torch, Game's Look", {.edge = 0.3793f});
    HalfShadow("a torch, Real", {.real = true, .edge = 0.3793f});
    for (const bool lost : {false, true}) OntoItself(lost);
  }
  // `other_tree`: a repository whose initial pass gives the same light, or empty.
  void RunLevel(const std::string& other_tree) const {
    for (const uint32_t tries : {2u, 4u, 6u}) Level({.tries = tries}, other_tree);
    Level({.tries = 4, .real = true}, other_tree);
    Level({.tries = 4, .sun = true}, other_tree);
  }
  void RunHits() const { Level({.tries = 4, .leaves = true}, ""); }

 private:
  static constexpr float SUN_DEGREES = 5.f;
  static constexpr std::array<float, 6> NO_SKY = {};

  // A picture without a sky.
  Picture Dark(const std::string& repository) const {
    Picture picture(gpu_, repository, include_);
    picture.sky_cube = NO_SKY;
    return picture;
  }
  // What the initial pass of frame `index` stores, a pixel's three channels summed; nothing if a pass fails. The G-buffer is there.
  static std::vector<double> Stored(Picture* picture, const PictureCamera& camera, uint32_t index, uint32_t bounces, const std::vector<std::string>& defines, uint32_t tries = 4) {
    const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = index, .bounces = bounces, .reconstructed = true, .eye = camera.eye, .previous_eye = camera.eye, .second_previous_eye = camera.eye, .arm = PtArm::INITIAL_ONLY, .minimum_throughput = 0.01f, .torch_tries = tries});  // SetPtQuality's without a map
    if (!picture->Run("rt_pt_initial.hlsl", defines, constants, camera, camera) || !picture->Run("", {"PICTURE_STORED"}, constants, camera, camera)) return {};
    std::vector<double> light;
    light.reserve(PICTURE_PIXELS);
    for (const Row4& row : picture->Rows(PICTURE_PIXELS)) light.push_back(double{row[0]} + row[1] + row[2]);
    return light;
  }
  static bool Look(Picture* picture, const PictureCamera& camera) {
    return picture->Run("", {"PICTURE_GBUFFER"}, MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 1, .eye = camera.eye}), camera, camera);
  }

  // P1a. Both builds walk the same rays of a frame, so their difference, frame by frame, has the picks' noise alone. More frames until three
  // of its standard errors are under the bar; never another bar.
  void MeanOfOneRay(bool real) const {
    constexpr double BAR = 0.005;
    constexpr uint32_t LEAST = 256;
    constexpr uint32_t MOST = 8192;
    constexpr std::array<const char*, 3> GROUPS = {"the picture", "pixels whose next surfaces the sun reaches", "pixels whose next surfaces only lamps reach"};
    const std::string test = std::format("P1a, {}", real ? "Real torches" : "Game's Look");
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    Picture picture = Dark(repository_);
    if (!picture.Create() || !Look(&picture, camera)) return Check(false, test + ": the scene");
    picture.LightWithSoftSun(SUN_DEGREES);
    picture.LightWithRealTorches(real);
    // By the second surface's light alone, each kind for itself.
    std::array<std::vector<double>, 2> alone = {std::vector<double>(PICTURE_PIXELS), std::vector<double>(PICTURE_PIXELS)};
    for (size_t kind = 0; kind < alone.size(); ++kind) {
      picture.lamps_lit = kind == 1;
      picture.sun_up = kind == 0;
      for (uint32_t index = 1; index <= 64; ++index) {
        const std::vector<double> light = Stored(&picture, camera, 1'000'000 + index, 0, {"CONTROL_TWO_RAYS"});
        if (light.empty()) return Check(false, test + ": the pass");
        for (size_t pixel = 0; pixel < light.size(); ++pixel) alone[kind][pixel] += light[pixel];
      }
    }
    picture.lamps_lit = true;
    picture.sun_up = true;
    std::array<size_t, 3> pixels = {PICTURE_PIXELS, 0, 0};
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      pixels[1] += (alone[0][pixel] > 0.) ? 1 : 0;
      pixels[2] += (alone[0][pixel] == 0. && alone[1][pixel] > 0.) ? 1 : 0;
    }
    const auto light_of = [&](uint32_t index, const std::vector<std::string>& defines) -> std::optional<std::array<double, 3>> {
      const std::vector<double> light = Stored(&picture, camera, index, 1, defines);
      if (light.empty()) return std::nullopt;
      std::array<double, 3> sum = {};
      for (size_t pixel = 0; pixel < light.size(); ++pixel) {
        sum[0] += light[pixel];
        if (alone[0][pixel] > 0.) {
          sum[1] += light[pixel];
        } else if (alone[1][pixel] > 0.) {
          sum[2] += light[pixel];
        }
      }
      return sum;
    };
    for (const std::string fault : {"", "MUTANT_JOIN_WEIGHT"}) {
      const std::vector<std::string> build = fault.empty() ? std::vector<std::string>{} : std::vector{fault};
      std::array<std::vector<double>, 3> apart;
      std::array<double, 3> known = {};
      std::array<Mean, 3> off;
      bool settled = false;
      uint32_t frames = 0;
      while (!settled && frames < (fault.empty() ? MOST : LEAST)) {
        ++frames;
        const auto one = light_of(frames, build);
        const auto two = light_of(frames, {"CONTROL_TWO_RAYS"});
        if (!one || !two) return Check(false, test + ": the pass");
        for (size_t group = 0; group < apart.size(); ++group) {
          apart[group].push_back((*one)[group] - (*two)[group]);
          known[group] += (*two)[group];
        }
        if (frames % LEAST != 0) continue;
        settled = true;
        for (size_t group = 0; group < apart.size(); ++group) {
          off[group] = MeanOf(apart[group]);
          const double whole = std::max(known[group] / frames, 1e-9);
          off[group].value /= whole;
          off[group].error /= whole;
          settled = settled && 3. * off[group].error <= BAR;
        }
      }
      for (size_t group = 0; group < apart.size(); ++group) {
        const std::string text = std::format("{}{}, {}: one ray against two {:+.3f} % +- {:.3f} ({} pixels, {} frames)", fault.empty() ? "" : fault + " is seen: ", test, GROUPS[group], 100. * off[group].value, 100. * off[group].error, pixels[group], frames);
        if (fault.empty()) {
          Check(EnoughOf(pixels[group], 1000) && known[group] > 0. && std::abs(off[group].value) <= BAR && 3. * off[group].error <= BAR, text);
        } else if (group == 0) {
          Check(std::abs(off[group].value) - (3. * off[group].error) > 3. * BAR, text);
        } else {
          std::printf("     %s\n", text.c_str());
        }
      }
    }
  }

  struct Case {
    uint32_t tries = 0;
    bool real = false;
    bool sun = false;  // else the lamps
    bool leaves = false;  // the hits' material, the sun and the lamps at once
  };
  // More frames until three standard errors are under the bar, as P1a.
  void Level(const Case& lit, const std::string& other_tree) const {
    constexpr double BAR = 0.005;
    constexpr uint32_t LEAST = 256;
    constexpr uint32_t MOST = 8192;
    const std::string test = std::format("P1c, {} tries, {}", lit.tries, lit.leaves ? "every light on leaves" : lit.sun ? "the sun" : lit.real ? "Real torches" : "Game's Look");
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    Picture picture = Dark(repository_);
    Picture other = Dark(other_tree);
    for (Picture* one : {&picture, &other}) {
      if (one == &other && other_tree.empty()) continue;
      if (!one->Create() || !Look(one, camera)) return Check(false, test + ": the scene");
      one->LightWithRealTorches(lit.real);
      one->SizeLamps(0.f);
      one->lamps_lit = !lit.sun;
      one->sun_up = lit.sun || lit.leaves;
    }
    const ComPtr<ID3D12Resource> frame = lit.leaves ? GiveMaterial(gpu_, repository_, {.base = 0.3f, .opacity = 0.5f, .kind = MATERIAL_KIND_LEAF, .bent = 0.6f, .diffuse = 0.3f}, &picture) : nullptr;
    struct Row {
      std::string name;
      std::string fault;
      Picture* against;
      std::vector<std::string> known;
    };
    std::vector<Row> rows = {{.name = "every light whole", .against = &picture, .known = {"CONTROL_EVERY_LIGHT"}},
                             {.name = "every light whole", .fault = lit.sun ? "MUTANT_SUN_WEIGHT" : "MUTANT_TRIES_DIVISOR", .against = &picture, .known = {"CONTROL_EVERY_LIGHT"}}};
    if (!other_tree.empty()) {
      rows.push_back({.name = "the other tree's pass", .against = &other});
    }
    for (const auto& [name, fault, against, known_build] : rows) {
      const std::vector<std::string> build = fault.empty() ? std::vector<std::string>{} : std::vector{fault};
      std::vector<double> apart;
      double known = 0.;
      Mean off;
      while (apart.size() < (fault.empty() ? MOST : LEAST)) {
        const auto index = static_cast<uint32_t>(apart.size()) + 1;
        const std::vector<double> picked = Stored(&picture, camera, index, 1, build, lit.tries);
        const std::vector<double> whole = Stored(against, camera, index, 1, known_build, lit.tries);
        if (picked.empty() || whole.empty()) return Check(false, test + ": the pass");
        const double light = std::accumulate(whole.begin(), whole.end(), 0.);
        apart.push_back(std::accumulate(picked.begin(), picked.end(), 0.) - light);
        known += light;
        if (apart.size() % LEAST != 0) continue;
        off = MeanOf(apart);
        const double mean = std::max(known / static_cast<double>(apart.size()), 1e-9);
        off.value /= mean;
        off.error /= mean;
        if (3. * off.error <= BAR) break;
      }
      const std::string text = std::format("{}{}: against {} {:+.3f} % +- {:.3f} ({} frames)", fault.empty() ? "" : fault + " is seen: ", test, name, 100. * off.value, 100. * off.error, apart.size());
      if (fault.empty()) {
        Check(known > 0. && std::abs(off.value) <= BAR && 3. * off.error <= BAR, text);
      } else {
        Check(std::abs(off.value) - (3. * off.error) > 3. * BAR, text);
      }
    }
  }

  struct Source {
    bool sun = false;  // else a torch
    bool real = false;
    float edge = 0.f;  // CreatePlate's
  };
  // The wall's light by the plate, `sized`: the pass gets the light's size. Below 0: a pass failed.
  double WallLight(const Source& source, bool edged, bool sized) const {
    constexpr uint32_t FRAMES = 256;
    const PictureCamera camera = PictureCameraAt({0., 0.15, -0.2}, 0., 0.);
    Picture picture = Dark(repository_);
    picture.sun_direction = {0.f, 1.f, 0.f};
    picture.sun_up = source.sun;
    picture.lamps_lit = !source.sun;
    picture.lamp_shift = {6.f, 7.5f, -6.f};  // the first at (0, 10, 0)
    picture.lamp_power = {1.f, 0.f, 0.f};
    if (!picture.CreatePlate(edged ? std::optional(source.edge) : std::nullopt) || !Look(&picture, camera)) return -1.;
    picture.LightWithRealTorches(source.real);
    picture.SizeLamps((sized && !source.sun) ? 1.5f : 0.f);
    picture.LightWithSoftSun((sized && source.sun) ? SUN_DEGREES : 0.f);
    const std::vector<Row4> positions = picture.Positions();
    double sum = 0.;
    for (uint32_t index = 1; index <= FRAMES; ++index) {
      const std::vector<double> light = Stored(&picture, camera, index, 0, {});
      if (light.empty()) return -1.;
      for (size_t pixel = 0; pixel < light.size(); ++pixel) sum += (positions[pixel][3] > 0.f && positions[pixel][2] > 0.14f) ? light[pixel] : 0.;
    }
    return sum;
  }
  void HalfShadow(const std::string& name, const Source& source) const {
    const double open = WallLight(source, false, true);
    const double edged = WallLight(source, true, true);
    const double sizeless = WallLight(source, true, false);
    if (!(open > 0.) || edged < 0. || sizeless < 0.) return Check(false, std::format("P2, {}: the passes (open {:.3f})", name, open));
    Check(std::abs((edged / open) - 0.195) <= 0.02, std::format("P2, {}: the plate behind the edge sends {:.4f} of the light without it, known 0.195", name, edged / open));
    Check(sizeless == 0., std::format("P2 control, {} of size 0: {:.4f} of it", name, sizeless / open));
  }

  // P4a, the identity kernel with lamps that are spheres and a sun of 5 degrees.
  void OntoItself(bool lost) const {
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    Picture picture(gpu_, repository_, include_);
    if (!picture.Create()) return Check(false, "P4a: the scene");
    picture.LightWithSoftSun(SUN_DEGREES);
    picture.LightWithRealTorches(true);
    std::vector<std::string> defines = {"PATH_PROBE", "PT_LAB_IDENTITY", "PT_LAB_IDENTITY_RAW"};
    if (lost) {
      defines.emplace_back("MUTANT_RECORD_POINT_LOST");
    }
    std::array<std::vector<float>, 2> errors;  // the sun's, the lamps'
    for (uint32_t number = 1; number <= 16; ++number) {
      const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = number, .eye = camera.eye});
      if (!picture.Run("", {"PICTURE_GBUFFER"}, constants, camera, camera) || !picture.Run("rt_pt_bridge_lab.hlsl", defines, constants, camera, camera)) return Check(false, "P4a: the kernel");
      for (const Row4& path : picture.Bounce()) {
        const auto bits = static_cast<uint32_t>(path[0]);
        if ((bits & 3u) == 3u) errors[((bits & 8u) != 0) ? 1 : 0].push_back(std::max(path[1], path[2]));  // rt_pt_bridge_lab.hlsl IDENTITY_*
      }
    }
    for (size_t kind = 0; kind < errors.size(); ++kind) {
      std::vector<float>& all = errors[kind];
      const char* name = (kind == 0) ? "the sun" : "a lamp";
      if (all.size() < 1000) {
        Check(false, std::format("P4a: {} paths end at {}", all.size(), name));
        continue;
      }
      std::ranges::sort(all);
      const auto over = static_cast<size_t>(std::ranges::count_if(all, [](float error) { return !(error <= 0.01f); }));
      const float median = all[all.size() / 2];
      Check(lost ? over * 2 >= all.size() : (over * 1000 <= all.size() && median < 1e-4f),
            std::format("P4a{}, a path ending at {} onto its own surface: {} of {} more than 1 % off, the median {:.1e}", lost ? " control, the point forgotten" : "", name, over, all.size(), median));
    }
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
};

}  // namespace tw_rt_pt
