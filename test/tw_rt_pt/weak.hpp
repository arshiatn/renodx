/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The roll before a weak torch's shadow ray (rt_path.hlsli WEAK_RAY, a build's own word), in ReSTIR PT (rt_rtxdi_pt_bridge.hlsli PtSampleLight):
// a picture without a sky and a sun, its lamps so dim that a clear share of the paths' torch light lies under the limit. Both builds walk the
// same paths of a frame, so their difference, frame by frame, has the rolls' noise alone.
// W-1, no other number moves: with a limit of 0 every sample gets its ray, and the pass stores the same light to the bit.
//      Planted fault: the roll takes a number of the paths' own stream.
// W-2, the light of the initial pass, roll against no roll: the whole picture and its darkest tenth (chosen by frames of their own) hold their
//      mean, and one frame's variance rises by 1 % at most. Planted faults: a lit sample does not count 1 / p times (it has to miss one of the
//      two bars of the light, as NVIDIA's plain cut); a limit 1000 times as high (the mean holds, the noise does not).
// W-3, both reuse passes against one frame's paths, by CompareLight's own bars, every second torch sample without its ray whatever its light:
//      by the limit alone too little of the light rolls to show anything there. Planted fault: the library's chance of the light (neePdf) does
//      not know the roll, so a path whose kept point is the lamp itself loses half its light once it is moved.
//      The same roll in a kept path's odds: test\tw_rt_pt_reuse, part body_last_light_weak.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class WeakTest {
 public:
  WeakTest(Gpu* gpu, std::string repository, std::string include) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)) {}

  void Run() const {
    for (const bool real : {false, true}) {
      Picture picture(gpu_, repository_, include_);
      const std::string test = real ? "Real torches" : "Game's Look";
      if (!Dim(&picture, real)) {
        Check(false, "W, " + test + ": the scene");
        continue;
      }
      MovesNothing(&picture, test);
      KeepsTheLight(&picture, test);
      Reused(&picture, test);
    }
  }

 private:
  static constexpr double LIMIT = 1e-4;  // rt_path.hlsli WEAK_RAY_LIGHT
  inline static const std::string ROLL = "RENODX_TW_WEAK_RAY=1";
  inline static const std::string CUT = "RENODX_TW_WEAK_RAY=2";
  using Changes = std::vector<TextChange>;
  static TextChange Limit(const std::string& value) { return {"rt_path.hlsli", "WEAK_RAY_LIGHT = 1e-4f;", "WEAK_RAY_LIGHT = " + value + ";"}; }

  struct Build {
    std::vector<std::string> defines;
    Changes changes;
  };
  // What the initial pass of frame `index` stores, a pixel's luminance; nothing if a pass fails.
  static std::vector<double> Stored(Picture* picture, const Build& build, uint32_t index, uint32_t bounces) {
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    const auto constants = twattila::dlaa_helper::MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = index, .bounces = bounces, .reconstructed = true, .eye = camera.eye, .previous_eye = camera.eye, .second_previous_eye = camera.eye, .arm = twattila::dlaa_helper::PtArm::INITIAL_ONLY});
    picture->changes = build.changes;
    const bool ran = picture->Run("rt_pt_initial.hlsl", build.defines, constants, camera, camera) && picture->Run("", {"PICTURE_STORED"}, constants, camera, camera);
    picture->changes.clear();
    std::vector<double> light;
    if (!ran) return light;
    light.reserve(PICTURE_PIXELS);
    for (const Row4& row : picture->Rows(PICTURE_PIXELS)) light.push_back((row[0] * 0.2126) + (row[1] * 0.7152) + (row[2] * 0.0722));
    return light;
  }

  // The lamps so dim that a sixth of the lit paths' light at the first hit lies under the limit.
  static bool Dim(Picture* picture, bool real) {
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    picture->sky_cube = std::array<float, 6>{};
    picture->sun_up = false;
    if (!picture->Create() || !picture->Run("", {"PICTURE_GBUFFER"}, twattila::dlaa_helper::MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 1, .eye = camera.eye}), camera, camera)) return false;
    picture->LightWithRealTorches(real);
    std::vector<double> lit;
    for (uint32_t index = 1; index <= 16; ++index) {
      const std::vector<double> light = Stored(picture, {}, 2'000'000 + index, 0);
      std::ranges::copy_if(light, std::back_inserter(lit), [](double one) { return one > 0.; });
    }
    if (lit.empty()) return false;
    std::ranges::nth_element(lit, lit.begin() + static_cast<ptrdiff_t>(lit.size() / 6));
    picture->lamp_power.fill(static_cast<float>(LIMIT / lit[lit.size() / 6]));
    return true;
  }

  static void MovesNothing(Picture* picture, const std::string& test) {
    const TextChange own_stream = {"rt_rtxdi_pt_bridge.hlsli", "    const float ray_chance = WeakRayChance(", "    RTXDI_GetNextRandom(rng);\n    const float ray_chance = WeakRayChance("};
    for (const bool fault : {false, true}) {
      size_t apart = 0;
      size_t lit = 0;
      for (uint32_t index = 1; index <= 16; ++index) {
        const std::vector<double> without = Stored(picture, {}, index, 2);
        const std::vector<double> with = Stored(picture, {.defines = {ROLL}, .changes = fault ? Changes{Limit("0.f"), own_stream} : Changes{Limit("0.f")}}, index, 2);
        if (without.empty() || with.empty()) return Check(false, "W-1, " + test + ": the pass");
        for (size_t pixel = 0; pixel < without.size(); ++pixel) {
          lit += (without[pixel] > 0.) ? 1 : 0;
          apart += (without[pixel] != with[pixel]) ? 1 : 0;
        }
      }
      Check(lit > 0 && (fault ? apart * 10 >= lit : apart == 0), std::format("W-1, {}{}: {} of {} lit pixels have other light with a limit of 0", test, fault ? ", the roll from the paths' own numbers is seen" : "", apart, lit));
    }
  }

  static void KeepsTheLight(Picture* picture, const std::string& test) {
    enum class Shows : uint8_t { NOTHING,
                                 DARKER,
                                 NOISE };
    struct Arm {
      std::string name;
      Build build;
      Shows shows = Shows::NOTHING;
      uint32_t bounces = 0;
      double whole_bar = 0.0002;
    };
    const std::vector<Arm> arms = {{.name = "the roll", .build = {.defines = {ROLL}}},
                                   {.name = "the roll, one surface more", .build = {.defines = {ROLL}}, .bounces = 1, .whole_bar = 0.001},
                                   {.name = "NVIDIA's plain cut", .build = {.defines = {CUT}}, .shows = Shows::DARKER},
                                   {.name = "a roll whose light does not count 1 / p times", .build = {.defines = {ROLL}, .changes = {{"rt_path.hlsli", "< chance) ? chance : 0.f;", "< chance) ? 1.f : 0.f;"}}}, .shows = Shows::DARKER},
                                   {.name = "a limit 1000 times as high", .build = {.defines = {ROLL}, .changes = {Limit("1e-1f")}}, .shows = Shows::NOISE}};
    constexpr double DARK_BAR = 0.005;
    constexpr double NOISE_BAR = 0.01;
    constexpr uint32_t LEAST = 512;
    constexpr uint32_t MOST = 4096;
    // The darkest tenth of the lit pixels, by frames of their own.
    std::array<std::vector<uint8_t>, 2> dark;
    for (uint32_t bounces = 0; bounces < dark.size(); ++bounces) {
      std::vector<std::pair<double, size_t>> sums(PICTURE_PIXELS);
      for (uint32_t index = 1; index <= 256; ++index) {
        const std::vector<double> light = Stored(picture, {}, 1'000'000 + index, bounces);
        if (light.empty()) return Check(false, "W-2, " + test + ": the pass");
        for (size_t pixel = 0; pixel < light.size(); ++pixel) sums[pixel] = {sums[pixel].first + light[pixel], pixel};
      }
      std::erase_if(sums, [](const auto& sum) { return sum.first <= 0.; });
      std::ranges::sort(sums);
      dark[bounces].assign(PICTURE_PIXELS, 0);
      for (size_t place = 0; place < sums.size() / 10; ++place) dark[bounces][sums[place].second] = 1;
    }
    for (const Arm& arm : arms) {
      std::array<std::vector<double>, 3> apart;  // a frame's sums, the arm less none: the light, the darkest tenth's, the light's squares
      std::array<Mean, 3> off;
      std::vector<double> sums(PICTURE_PIXELS);
      std::vector<double> squares(PICTURE_PIXELS);
      std::array<double, 2> known = {};
      uint64_t lit = 0;
      uint64_t lost = 0;  // lit without the roll, dark with it
      bool settled = false;
      while (!settled && apart[0].size() < (arm.shows == Shows::NOTHING ? MOST : LEAST)) {
        const auto index = static_cast<uint32_t>(apart[0].size()) + 1;
        const std::vector<double> without = Stored(picture, {}, index, arm.bounces);
        const std::vector<double> with = Stored(picture, arm.build, index, arm.bounces);
        if (without.empty() || with.empty()) return Check(false, "W-2, " + test + ": the pass");
        std::array<double, 3> frame = {};
        for (size_t pixel = 0; pixel < without.size(); ++pixel) {
          const double here = without[pixel];
          const double there = with[pixel];
          const bool darkest = dark[arm.bounces][pixel] != 0;
          frame[0] += there - here;
          frame[1] += darkest ? there - here : 0.;
          frame[2] += (there * there) - (here * here);
          known[0] += here;
          known[1] += darkest ? here : 0.;
          sums[pixel] += here;
          squares[pixel] += here * here;
          lit += (here > 0.) ? 1 : 0;
          lost += (here > 0. && there == 0.) ? 1 : 0;
        }
        for (size_t kind = 0; kind < apart.size(); ++kind) apart[kind].push_back(frame[kind]);
        if (apart[0].size() % LEAST != 0) continue;
        const auto frames = static_cast<double>(apart[0].size());
        double variance = 0.;
        for (size_t pixel = 0; pixel < sums.size(); ++pixel) variance += (squares[pixel] / frames) - (sums[pixel] / frames * sums[pixel] / frames);
        const std::array<double, 3> wholes = {known[0] / frames, known[1] / frames, variance};
        for (size_t kind = 0; kind < off.size(); ++kind) {
          off[kind] = MeanOf(apart[kind]);
          off[kind].value /= std::max(wholes[kind], 1e-30);
          off[kind].error /= std::max(wholes[kind], 1e-30);
        }
        settled = 3. * off[0].error <= arm.whole_bar && 3. * off[1].error <= DARK_BAR && 3. * off[2].error <= NOISE_BAR;
      }
      const double share = static_cast<double>(lost) / static_cast<double>(std::max<uint64_t>(lit, 1));
      const std::string text = std::format("W-2, {}, {}{}: the whole light {:+.4f} % +- {:.4f}, the darkest tenth {:+.3f} % +- {:.3f}, one frame's variance {:+.2f} % +- {:.2f}, no ray for {:.1f} % of the lit pixels ({} frames)", test, arm.name, arm.shows == Shows::NOTHING ? "" : " is seen",
                                           100. * off[0].value, 100. * off[0].error, 100. * off[1].value, 100. * off[1].error, 100. * off[2].value, 100. * off[2].error, 100. * share, apart[0].size());
      const bool darker = -off[1].value - (3. * off[1].error) > DARK_BAR || -off[0].value - (3. * off[0].error) > arm.whole_bar;
      if (arm.shows == Shows::NOTHING) {
        Check(settled && std::abs(off[0].value) <= arm.whole_bar && std::abs(off[1].value) <= DARK_BAR && off[2].value <= NOISE_BAR && share >= 0.02 && share <= 0.5, text);
      } else if (arm.shows == Shows::DARKER) {
        Check(darker, text);
      } else {
        Check(!darker && std::abs(off[0].value) <= std::max(3.5 * off[0].error, arm.whole_bar) && off[2].value - (3. * off[2].error) > NOISE_BAR, text);
      }
    }
  }

  static void Reused(Picture* picture, const std::string& test) {
    const auto one_neighbour = [](twattila::dlaa_helper::PtConstants* constants) {
      constants->restirPT.spatialResampling.numSpatialSamples = 1;
      constants->restirPT.spatialResampling.numDisocclusionBoostSamples = 1;
      constants->restirPT.spatialResampling.samplingRadius = 32.f;
    };
    const TextChange every_second = {"rt_path.hlsli", "min(1.f, Luminance(light) / WEAK_RAY_LIGHT)", "(any(light > 0.f) ? 0.5f : 0.f)"};
    picture->more_defines = {ROLL};
    picture->changes = {every_second};
    CompareLight(picture, {{.name = "W-3, " + test + ": both reuse passes, one neighbour", .lean = false, .change = one_neighbour, .good = true, .seeds = 96}});
    picture->changes = Changes{every_second, {"rt_rtxdi_pt_bridge.hlsli", "    factor /= ray_chance;", ""}};
    CompareLight(picture, {{.name = "W-3, " + test + ", the light's chance without the roll is seen", .lean = false, .change = one_neighbour, .seeds = 48}});
    picture->more_defines.clear();
    picture->changes.clear();
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
};

}  // namespace tw_rt_pt
