/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sky at the first surface (R-2801, PT_SKY_FIRST; its design's H-1): the module's passes at NVIDIA's Medium preset, every
// reuse on and without its known small errors (PtArm::UNBIASED), in scenes whose light is known. The paths' hits are black and
// there are no lamps, so nothing but the first surface's sky comes back; no sun but in the row that names it. Expected: the
// test's own sum over 1024 x 256 directions, and the closed form where there is one. Then a path moved onto its own surface
// (rt_pt_bridge_lab.hlsl PT_LAB_IDENTITY). Each with a planted fault that must miss the same limit.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <string>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class SkyTest {
 public:
  SkyTest(Gpu* gpu, std::string repository, std::string include) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)) {}

  void Run() {
    OpenGround();
    BesideAWall();
    House();
    Ridge();
    WithTheSun();
    OntoItself();
    OntoItselfFurtherOn();
    LostTargets();
  }

  // Part dark (OP-007, rt_pt_common.hlsli PtBaseColour): the light on the ground beside a wall in the sun, at Medium without the first
  // surface's sky is the same whether the ground's colour is 0.5 or 1 / 255. The minimum throughput is 0.01 (SetPtQuality, OP-324), and
  // the wall so dark that it ends the path there on either ground (0.5 x |its colour| is 0.0078), so the ground's colour is in nothing
  // but the throughput, the target and the last pass's division. On a brighter wall only the bright ground's path would go on, and the
  // light past the wall be missing over the dark one (-16.8 % at a wall of 0.078): the minimum throughput's own loss, not the floor's.
  // Without the floor every path ends at the dark ground (|1 / 255| is 0.0068; 2 / 255's 0.0136 would go on): no light at all.
  void RunDark() {
    Picture picture = Scene({0.4f, 0.1f, 0.1f, 0.025f, 0.1f, 0.1f}, {0.010f, 0.009f, 0.008f, 1.f});
    picture.sun_up = true;
    picture.more_defines.emplace_back("PICTURE_ONE_COLOUR");
    if (!picture.CreateUnderSky(SkyScene::WALL)) return Check(false, "Dark ground: the scene");
    const std::vector<Region> regions = {{"the ground up to 4 m from the wall", [](const Row4& at, size_t) { return at[1] < 0.001f && at[0] > 0.3f && at[0] < 4.f; }, [](const Row4&) { return 1.; }}};
    constexpr uint32_t SEEDS = 24;
    std::vector<Shown> light;
    if (!Light(&picture, BesideTheWall(), regions, SEEDS, &light, "", false)) return Check(false, "Dark ground: the passes");
    const std::vector<double> bright = light[0].light;
    const double mean = MeanOf(bright).value;
    picture.more_defines.emplace_back("PICTURE_DARK_GROUND");
    for (const std::string mutant : {"", "MUTANT_NO_ALBEDO_FLOOR"}) {
      if (!Light(&picture, BesideTheWall(), regions, SEEDS, &light, mutant, false)) return Check(false, "Dark ground: the passes");
      std::vector<double> apart;
      for (size_t seed = 0; seed < SEEDS; ++seed) apart.push_back((light[0].light[seed] - bright[seed]) / mean);
      const Mean off = MeanOf(apart);
      const std::string text = std::format("Dark ground, {}: {:.6f} on colour 1 / 255 for {:.6f} on 0.5, {:+.3f} % +- {:.3f} (limit 1.0; {} pixels)", regions[0].name, MeanOf(light[0].light).value, mean,
                                           100. * off.value, 100. * off.error, light[0].pixels);
      if (mutant.empty()) {
        Check(mean > 0. && std::abs(off.value) <= 0.01 && off.error * 3. <= 0.01, text);
      } else {
        Check(off.value < -0.9, mutant + " loses it: " + text);  // the picture's edge pixels keep the hits' colour
      }
    }
  }

 private:
  using Vector = std::array<double, 3>;
  using Cube = std::array<float, 6>;
  static constexpr Cube EVEN = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
  // Six colours of which no turn or mirroring of the sky keeps every row's light.
  static constexpr Cube UNEVEN = {4.f, 1.f, 1.f, 0.25f, 2.f, 0.5f};
  static constexpr uint32_t FRAMES = 4;

  // Part of the picture, and the light each of its pixels should show.
  struct Region {
    std::string name;
    std::function<bool(const Row4& position, size_t pixel)> holds;
    std::function<double(const Row4& position)> expected;
  };
  // A region's mean light, one value a seed.
  struct Shown {
    std::vector<double> light;
    double expected = 0.;
    size_t pixels = 0;
  };

  // rt_path.hlsli AmbientCube, OpenSky (Attila's normal) in doubles.
  static double CubeAt(const Cube& cube, const Vector& direction) {
    double light = 0.;
    for (size_t axis = 0; axis < 3; ++axis) light += direction[axis] * direction[axis] * cube[(axis * 2) + (direction[axis] < 0. ? 1 : 0)];
    return light;
  }
  static double OpenSky(const Cube& cube, const Vector& normal) {
    const double length = std::hypot(normal[0], 4. * normal[1], normal[2]);
    return CubeAt(cube, {normal[0] / length, 4. * normal[1] / length, normal[2] / length});
  }
  // The light of the sky's `open` part on a surface facing `normal`, scaled so that the whole sky brings OpenSky there: 1024 x
  // 256 directions, each of the same cosine / pi.
  static double SkyOn(const Cube& cube, const Vector& normal, const std::function<bool(const Vector&)>& open) {
    constexpr uint32_t ROUND = 1024;
    constexpr uint32_t UP = 256;
    const Vector other = (std::abs(normal[1]) < 0.9) ? Vector{0., 1., 0.} : Vector{1., 0., 0.};
    Vector across = {(normal[1] * other[2]) - (normal[2] * other[1]), (normal[2] * other[0]) - (normal[0] * other[2]), (normal[0] * other[1]) - (normal[1] * other[0])};
    const double length = std::hypot(across[0], across[1], across[2]);
    for (double& part : across) part /= length;
    const Vector along = {(normal[1] * across[2]) - (normal[2] * across[1]), (normal[2] * across[0]) - (normal[0] * across[2]), (normal[0] * across[1]) - (normal[1] * across[0])};
    double whole = 0.;
    double seen = 0.;
    for (uint32_t up = 0; up < UP; ++up) {
      const double cosine = std::sqrt((up + 0.5) / UP);
      const double sine = std::sqrt(1. - (cosine * cosine));
      for (uint32_t round = 0; round < ROUND; ++round) {
        const double angle = (round + 0.5) * 2. * 3.14159265358979 / ROUND;
        Vector direction;
        for (size_t axis = 0; axis < 3; ++axis) direction[axis] = (normal[axis] * cosine) + (sine * ((across[axis] * std::cos(angle)) + (along[axis] * std::sin(angle))));
        const double light = CubeAt(cube, direction);
        whole += light;
        if (open(direction)) {
          seen += light;
        }
      }
    }
    return OpenSky(cube, normal) * seen / whole;
  }

  // A scene of its own, hits black unless `hits` says otherwise.
  Picture Scene(const Cube& cube, const Row4& hits = {0.f, 0.f, 0.f, 1.f}) const {
    Picture picture(gpu_, repository_, include_);
    picture.lamps_lit = false;
    picture.sun_up = false;
    picture.sky_cube = cube;
    picture.hit_colour = hits;
    picture.more_defines = {"PICTURE_FLAT", "PICTURE_EVEN_HITS"};
    return picture;
  }

  // The regions' light by the shown frame of `seeds` runs of FRAMES frames, the camera held. `mutant`: the kernels' define. A pixel
  // without a base colour shows none by design ([OURS] 35) and is left out.
  static bool Light(Picture* picture, const PictureCamera& camera, const std::vector<Region>& regions, uint32_t seeds, std::vector<Shown>* shown, const std::string& mutant = "", bool sky_first = true) {
    const std::vector<std::string> scene_defines = picture->more_defines;
    if (!mutant.empty()) {
      picture->more_defines.push_back(mutant);
    }
    std::vector<std::vector<size_t>> pixels(regions.size());
    shown->assign(regions.size(), {});
    for (uint32_t seed = 0; seed < seeds; ++seed) {
      Chain chain(picture);
      chain.frame.sky_first = sky_first;
      twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &chain.frame);
      chain.frame.arm = PtArm::UNBIASED;
      chain.Restart(900'000 + (seed * 8));
      for (uint32_t number = 0; number < FRAMES; ++number) {
        if (!chain.WholeFrame(camera)) return false;
      }
      if (seed == 0) {
        const std::vector<Row4> positions = picture->Positions();
        const std::vector<std::array<uint8_t, 4>> albedo = picture->Albedo();
        for (size_t region = 0; region < regions.size(); ++region) {
          double expected = 0.;
          for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
            if (positions[pixel][3] <= 0.f || (albedo[pixel][0] | albedo[pixel][1] | albedo[pixel][2]) == 0 || !regions[region].holds(positions[pixel], pixel)) continue;
            pixels[region].push_back(pixel);
            expected += regions[region].expected(positions[pixel]);
          }
          if (pixels[region].empty() && !tw_test::TranslatesAhead()) return false;
          (*shown)[region].pixels = pixels[region].size();
          (*shown)[region].expected = expected / static_cast<double>(pixels[region].size());
        }
      }
      const std::vector<Row4> bounce = picture->Bounce();
      for (size_t region = 0; region < regions.size(); ++region) {
        double sum = 0.;
        for (const size_t pixel : pixels[region]) sum += (bounce[pixel][0] * 0.2126) + (bounce[pixel][1] * 0.7152) + (bounce[pixel][2] * 0.0722);
        (*shown)[region].light.push_back(sum / static_cast<double>(pixels[region].size()));
      }
    }
    picture->more_defines = scene_defines;
    return true;
  }

  // Each region within `limit` of its light, measured to a third of that; or, with a `mutant`, one of them past it by five errors.
  static void Judge(const std::string& test, Picture* picture, const PictureCamera& camera, const std::vector<Region>& regions, double limit, uint32_t seeds, const std::string& mutant = "") {
    std::vector<Shown> shown;
    if (!Light(picture, camera, regions, seeds, &shown, mutant)) return Check(false, test + ": the passes");
    bool caught = false;
    for (size_t region = 0; region < regions.size(); ++region) {
      const Mean mean = MeanOf(shown[region].light);
      const double off = (mean.value / shown[region].expected) - 1.;
      const double error = mean.error / shown[region].expected;
      const std::string text = std::format("{}{}{}, {}: {:.5f} for {:.5f}, {:+.3f} % +- {:.3f} (limit {:.1f}; {} pixels)", mutant, mutant.empty() ? "" : ": ", test, regions[region].name, mean.value, shown[region].expected, 100. * off, 100. * error, 100. * limit, shown[region].pixels);
      if (mutant.empty()) {
        Check(std::abs(off) <= limit && error * 3. <= limit, text);
      } else {
        caught = caught || std::abs(off) > limit + (5. * error);
        std::printf("     %s\n", text.c_str());
      }
    }
    if (!mutant.empty()) Check(caught, std::format("{} misses the limit: {}", mutant, test));
  }

  void OpenGround() {
    Picture picture = Scene(UNEVEN);
    if (!picture.CreateUnderSky(SkyScene::OPEN)) return Check(false, "Sky, open ground: the scene");
    const PictureCamera camera = PictureCameraAt({0., 3., 0.}, 0.3, -0.7);
    const double expected = OpenSky(UNEVEN, {0., 1., 0.});
    const std::vector<Region> regions = {{"all", [](const Row4&, size_t) { return true; }, [expected](const Row4&) { return expected; }}};
    Judge("Sky, open ground", &picture, camera, regions, 0.005, 8);
    for (const std::string mutant : {"MUTANT_BRIDGE_PATHRADIANCE_SKY_OPEN", "MUTANT_SKY_TWICE", "MUTANT_SKY_TURNED_X"}) Judge("Sky, open ground", &picture, camera, regions, 0.005, 4, mutant);
  }

  static PictureCamera BesideTheWall() { return PictureCameraAt({9.5, 6., 0.}, -1.5707963, -0.8726646); }

  // An even sky on the ground at x beside an endless wall of height h: (1 + x / sqrt(x^2 + h^2)) / 2 of it is open.
  void BesideAWall() {
    Picture picture = Scene(EVEN);
    if (!picture.CreateUnderSky(SkyScene::WALL)) return Check(false, "Sky, beside a wall: the scene");
    std::vector<Region> regions;
    for (const float distance : {0.5f, 1.f, 2.f, 4.f, 7.f}) {
      regions.push_back({std::format("{} m from it", distance), [distance](const Row4& at, size_t) { return at[1] < 0.001f && at[0] > distance * 0.75f && at[0] < distance * 1.25f; },
                         [](const Row4& at) { return 0.5 * (1. + (at[0] / std::hypot(at[0], 4.))); }});
    }
    Judge("Sky, ground beside a wall 4 m high", &picture, BesideTheWall(), regions, 0.01, 80);
  }

  // Two upright walls over endless black ground, seen across their edge; the one facing +x also by its closed form.
  void House() {
    const auto above = [](const Vector& direction) { return direction[1] > 0.; };
    const double facing_x = SkyOn(UNEVEN, {1., 0., 0.}, above);
    const double facing_z = SkyOn(UNEVEN, {0., 0., -1.}, above);
    const Cube& c = UNEVEN;
    const double raw = (c[0] / 2.) + ((c[2] + c[3] + c[4] + c[5]) / 8.);
    const double closed = c[0] / raw * ((c[0] / 4.) + (c[2] / 8.) + ((c[4] + c[5]) / 16.));
    Check(std::abs((facing_x / closed) - 1.) < 1e-3, std::format("Sky, the test's own sum on a wall facing +x: {:.5f}, by the closed form {:.5f}", facing_x, closed));
    Picture picture = Scene(UNEVEN);
    if (!picture.CreateUnderSky(SkyScene::HOUSE)) return Check(false, "Sky, a house: the scene");
    const auto on_x = [](const Row4& at) { return std::abs(at[0]) < 0.001f && at[1] > 0.01f; };
    const auto on_z = [](const Row4& at) { return std::abs(at[2]) < 0.001f && at[1] > 0.01f; };
    const auto at_edge = [](size_t pixel) { return pixel % PICTURE_WIDTH >= (PICTURE_WIDTH / 2) - 8 && pixel % PICTURE_WIDTH < (PICTURE_WIDTH / 2) + 8; };
    const PictureCamera camera = PictureCameraAt({3., 2., -3.}, -0.78539816, 0.);
    const std::vector<Region> regions = {
        {"the wall facing +x, closed form", [=](const Row4& at, size_t) { return on_x(at); }, [=](const Row4&) { return closed; }},
        {"8 pixels at the edge facing +x", [=](const Row4& at, size_t pixel) { return on_x(at) && at_edge(pixel); }, [=](const Row4&) { return facing_x; }},
        {"8 pixels at the edge facing -z", [=](const Row4& at, size_t pixel) { return on_z(at) && at_edge(pixel); }, [=](const Row4&) { return facing_z; }}};
    Judge("Sky, two walls over black ground", &picture, camera, regions, 0.01, 72);
    Judge("Sky, two walls over black ground", &picture, camera, regions, 0.01, 4, "MUTANT_SKY_MIRROR_Z");
  }

  // Two roof planes with nothing before them: each has the whole sky, by its own normal. The passes join them, so both have one
  // colour: by the picture's tiles NVIDIA's material test would keep most neighbours across the ridge apart.
  void Ridge() {
    Picture picture = Scene(UNEVEN);
    picture.more_defines.emplace_back("PICTURE_ONE_COLOUR");
    if (!picture.CreateUnderSky(SkyScene::RIDGE)) return Check(false, "Sky, a ridge: the scene");
    std::vector<Region> regions;
    for (const bool beside : {false, true}) {
      for (const double side : {1., -1.}) {
        const double expected = OpenSky(UNEVEN, {0.38268343 * side, 0.92387953, 0.});
        regions.push_back({std::format("{} facing {}", beside ? "the 32 pixels beside the ridge" : "the plane", (side > 0.) ? "+x" : "-x"),
                           [=](const Row4& at, size_t pixel) {
                             const auto column = static_cast<int>(pixel % PICTURE_WIDTH);
                             return at[0] * side > 0. && (!beside || std::abs((2 * column) + 1 - static_cast<int>(PICTURE_WIDTH)) < 64);
                           },
                           [=](const Row4&) { return expected; }});
      }
    }
    const PictureCamera camera = PictureCameraAt({0., 3., -6.}, 0., -0.5);
    Judge("Sky, a ridge of 45 degrees", &picture, camera, regions, 0.01, 12);
    Judge("Sky, a ridge of 45 degrees", &picture, camera, regions, 0.01, 8, "MUTANT_SENDERS_SKY");
  }

  // What the sun adds is the same with the first surface's sky in the samples and without it: only the sky is worked out anew.
  // A tenth of the other rows' sky, whose noise would hide the sun's share.
  void WithTheSun() {
    Picture picture = Scene({0.4f, 0.1f, 0.1f, 0.025f, 0.1f, 0.1f}, {0.40f, 0.36f, 0.30f, 1.f});
    if (!picture.CreateUnderSky(SkyScene::WALL)) return Check(false, "Sky, with the sun: the scene");
    const std::vector<Region> regions = {{"the ground up to 4 m from the wall", [](const Row4& at, size_t) { return at[1] < 0.001f && at[0] > 0.3f && at[0] < 4.f; }, [](const Row4&) { return 1.; }}};
    constexpr uint32_t SEEDS = 72;
    const auto light = [&](bool sun, bool sky_first, const std::string& mutant, std::vector<double>* values) {
      std::vector<Shown> shown;
      picture.sun_up = sun;
      if (!Light(&picture, BesideTheWall(), regions, SEEDS, &shown, mutant, sky_first)) return false;
      *values = shown[0].light;
      return true;
    };
    std::array<std::vector<double>, 5> values;
    if (!light(true, true, "", &values[0]) || !light(false, true, "", &values[1]) || !light(true, false, "", &values[2]) || !light(false, false, "", &values[3])
        || !light(true, true, "MUTANT_SUN_AS_SKY", &values[4])) {
      return Check(false, "Sky, with the sun: the passes");
    }
    for (const size_t with_sky : {size_t{0}, size_t{4}}) {
      std::vector<double> apart;
      std::vector<double> alone;
      for (size_t seed = 0; seed < SEEDS; ++seed) {
        alone.push_back(values[2][seed] - values[3][seed]);
        apart.push_back(values[with_sky][seed] - values[1][seed] - alone.back());
      }
      const double sun = MeanOf(alone).value;
      const Mean mean = MeanOf(apart);
      const double off = mean.value / sun;
      const double error = mean.error / sun;
      const std::string text = std::format("Sky, with the sun, {}: what the sun adds ({:.5f} without the first surface's sky) differs by {:+.3f} % +- {:.3f} (limit 0.5)", regions[0].name, sun, 100. * off, 100. * error);
      if (with_sky == 0) {
        Check(std::abs(off) <= 0.005 && error * 3. <= 0.005, text);
      } else {
        Check(std::abs(off) > 0.005 + (5. * error), "MUTANT_SUN_AS_SKY misses the limit: " + text);
      }
    }
  }

  // The identity kernel over the picture's first scene, bumps on: a sky sample shifted onto the surface it came from. The
  // Jacobian within 1e-5 of 1; the target within 1e-5 of itself, or 1e-6 of what the same light would give from straight above.
  // The kernel's own bound (rt_pt_identity.hlsli IdentitySkyBound) holds too.
  void OntoItself() {
    Picture picture = Scene(UNEVEN);
    picture.more_defines.clear();
    if (!picture.Create()) return Check(false, "Sky, a path onto its own surface: the scene");
    constexpr double UNIT = 0x1p-20;
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    for (const std::string mutant : {"", "MUTANT_IDENT_1E3"}) {
      size_t first = 0;
      size_t over = 0;
      size_t over_kernel = 0;
      double largest_jacobian = 0.;
      double largest_target = 0.;  // over its limit
      double largest_relative = 0.;
      std::vector<std::string> defines = {"PATH_PROBE", "PT_LAB_IDENTITY", "PT_LAB_IDENTITY_RAW"};
      if (!mutant.empty()) {
        defines.push_back(mutant);
      }
      for (uint32_t number = 1; number <= 16; ++number) {
        const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = number, .eye = camera.eye});
        if (!picture.Run("", {"PICTURE_GBUFFER"}, constants, camera, camera) || !picture.Run("rt_pt_bridge_lab.hlsl", defines, constants, camera, camera)) return Check(false, "Sky, a path onto its own surface: the kernel");
        for (const Row4& path : picture.Bounce()) {
          const auto bits = static_cast<uint32_t>(path[0]);
          if ((bits & 3u) != 1u || (bits & 8u) == 0) continue;  // rt_pt_bridge_lab.hlsl: joined at the second vertex, the sky's
          ++first;
          const double limit = std::max(1e-5, 1e-6 / path[3]);
          largest_jacobian = std::max(largest_jacobian, double{path[2]});
          largest_target = std::max(largest_target, path[1] / limit);
          largest_relative = std::max(largest_relative, double{path[1]});
          over += (path[1] <= limit && path[2] <= 1e-5) ? 0 : 1;
          over_kernel += (path[1] <= 1e-5 + (UNIT / path[3])) ? 0 : 1;
        }
      }
      const std::string text = std::format("Sky, a path onto its own surface: {} of {} sky samples over the limit ({} over the kernel's own); |Jacobian - 1| at most {:.2e}, the target off by at most {:.2e} of itself, {:.3f} of its limit", over, first, over_kernel, largest_jacobian, largest_relative,
                                           largest_target);
      if (mutant.empty()) {
        Check(first >= 10'000 && over == 0 && over_kernel == 0, text);
      } else {
        Check(over == first && first > 0, mutant + ": " + text);
      }
    }
  }

  // The same for a path whose kept point is the sky past its second surface: the sky's map (rt_env.hlsli, NVIDIA's form) with a MIP 2
  // twice as bright as MIP 0, so a path stored with another MIP than its targets read is off by half. MUTANT_SKY_MIPS: the hybrid's
  // MIPs, two down from the second diffuse bounce on.
  void OntoItselfFurtherOn() {
    constexpr uint32_t SIDE = 64;
    constexpr uint16_t MIPS = 3;
    Picture picture = Scene(UNEVEN);
    picture.more_defines.clear();
    if (!picture.Create()) return Check(false, "Sky, a path onto its own surface further on: the scene");
    const ComPtr<ID3D12Resource> map = gpu_->Texture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT, 6, MIPS);
    for (uint32_t face = 0; face < 6; ++face) {
      for (uint32_t mip = 0; mip < MIPS; ++mip) {
        const float light = ((mip == 2) ? 2.f : 1.f);
        const std::vector<Row4> texels(size_t{SIDE >> mip} * (SIDE >> mip), {light, light, light, 1.f});
        gpu_->Fill(map.Get(), (face * MIPS) + mip, texels.data(), 16);
      }
    }
    std::array<uint32_t, 72> record = {};  // EnvFit
    record[2] = 2;                         // ENV_FORM_NVIDIA
    record[3] = std::bit_cast<uint32_t>(1.f);
    const ComPtr<ID3D12Resource> fit = gpu_->Upload(record.data(), sizeof(record));
    picture.added["env_map"] = {.resource = map.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
    picture.added["env_fit"] = {.resource = fit.Get(), .elements = 1, .stride = sizeof(record)};
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    for (const std::string mutant : {"", "MUTANT_SKY_MIPS"}) {
      size_t paths = 0;
      size_t over = 0;
      double largest = 0.;  // over its limit
      std::vector<std::string> defines = {"PATH_PROBE", "PT_LAB_IDENTITY", "PT_LAB_IDENTITY_RAW"};
      if (!mutant.empty()) {
        defines.push_back(mutant);
      }
      for (uint32_t number = 1; number <= 96; ++number) {
        const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = number, .eye = camera.eye});
        if (!picture.Run("", {"PICTURE_GBUFFER"}, constants, camera, camera) || !picture.Run("rt_pt_bridge_lab.hlsl", defines, constants, camera, camera)) {
          return Check(false, "Sky, a path onto its own surface further on: the kernel");
        }
        for (const Row4& path : picture.Bounce()) {
          const auto bits = static_cast<uint32_t>(path[0]);
          if ((bits & 3u) != 2u || (bits & 8u) == 0) continue;  // joined further on, at the sky
          ++paths;
          const double limit = std::max(1e-5, 1e-6 / path[3]);
          largest = std::max(largest, path[1] / limit);
          over += (path[1] <= limit) ? 0 : 1;
        }
      }
      const std::string text = std::format("Sky, a path onto its own surface further on: {} of {} sky samples over the limit, the target off by at most {:.3f} of it", over, paths, largest);
      if (mutant.empty()) {
        Check(paths >= 100 && over == 0, text);
      } else {
        Check(paths >= 100 && over == paths, mutant + ": " + text);
      }
    }
  }

  // A target the visibility ray took is let go only where that ray lies within the vertex's rounding of the one the path drew, and
  // the drawn one is open (rt_pt_bridge_lab.hlsl). Every ray here was open when it was drawn. Each said blocked: all are let go, so
  // no right ray is too far off. Turned back, or started inside the solid: they FAIL. The scene has no path joined at a point past
  // its second vertex.
  void LostTargets() {
    Picture picture = Scene(UNEVEN);
    picture.more_defines.clear();
    if (!picture.Create()) return Check(false, "Sky, lost targets: the scene");
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    for (const std::string mutant : {"MUTANT_VERTEX_RAY_LOST", "MUTANT_VERTEX_RAY_BACK", "MUTANT_VERTEX_START_UNDER"}) {
      std::array<size_t, 4> paths = {};  // at the second vertex: the sky, a point; further on: the sky, a point
      std::array<size_t, 4> lost = {};
      std::array<size_t, 4> let_go = {};
      for (uint32_t number = 1; number <= 16; ++number) {
        const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = number, .eye = camera.eye});
        if (!picture.Run("", {"PICTURE_GBUFFER"}, constants, camera, camera)
            || !picture.Run("rt_pt_bridge_lab.hlsl", {"PATH_PROBE", "PT_LAB_IDENTITY", "PT_LAB_IDENTITY_RAW", mutant}, constants, camera, camera)) {
          return Check(false, "Sky, lost targets: the kernel");
        }
        for (const Row4& path : picture.Bounce()) {
          const auto bits = static_cast<uint32_t>(path[0]);
          const uint32_t joined = bits & 3u;
          if (joined != 1u && joined != 2u) continue;
          const size_t kind = ((joined - 1u) * 2u) + (((bits & 8u) == 0) ? 1u : 0u);
          ++paths[kind];
          if ((bits & 32u) == 0) continue;
          ++lost[kind];
          let_go[kind] += (path[1] < 0.5f) ? 1 : 0;  // a lost one's own error is 1
        }
      }
      const std::string text = std::format("{}: at the second vertex the sky {} let go of {} lost of {}, a point {} of {} of {}; further on the sky {} of {} of {}, a point {} of {} of {}", mutant, let_go[0], lost[0], paths[0], let_go[1], lost[1], paths[1],
                                           let_go[2], lost[2], paths[2], let_go[3], lost[3], paths[3]);
      if (mutant == "MUTANT_VERTEX_RAY_LOST") {
        Check(lost[0] >= 10'000 && lost[1] >= 100 && lost[2] > 0 && let_go == lost, text);
      } else if (mutant == "MUTANT_VERTEX_RAY_BACK") {
        Check(lost[0] >= 10'000 && lost[1] >= 100 && lost[2] > 0 && let_go == std::array<size_t, 4>{}, text);
      } else {
        Check(lost[0] - let_go[0] >= 10'000 && lost[1] - let_go[1] >= 100, text);
      }
    }
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
};

}  // namespace tw_rt_pt
