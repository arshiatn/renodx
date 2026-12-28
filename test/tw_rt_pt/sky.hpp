/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sky at the first surface (R-2801, PT_SKY_FIRST; its design's H-1): two roof planes at NVIDIA's Medium preset, every reuse on and without
// its known small errors (PtArm::UNBIASED). The paths' hits are black, there are no lamps and no sun: nothing but the first surface's sky comes
// back, the closed form's. Then a path moved onto its own surface (rt_pt_bridge_lab.hlsl PT_LAB_IDENTITY). Each with a planted fault that must
// miss the same limit.
// NVIDIA room: RTXPT's convergence-test against NVIDIA's vk_gltf_renderer (the maintainer's rooms.py) asks for the open sky, walls, which way round
// the sky lies, the sun beside it and a base colour of 1 / 255. The ridge stays: the sender's sky differs under Game's Look's factor alone, which
// no picture of hers holds; the identity rows ask our own lab kernel.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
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
    Ridge();
    OntoItself();
    OntoItselfFurtherOn();
    LostTargets();
  }

 private:
  // A colour a side: each plane has a light of its own.
  static constexpr std::array<float, 6> UNEVEN = {4.f, 1.f, 1.f, 0.25f, 2.f, 0.5f};

  // rt_sky.hlsli AmbientCube, OpenSky (Attila's normal) in doubles.
  static double OpenSky(const std::array<double, 3>& normal) {
    const double length = std::hypot(normal[0], 4. * normal[1], normal[2]);
    const std::array<double, 3> direction = {normal[0] / length, 4. * normal[1] / length, normal[2] / length};
    double light = 0.;
    for (size_t axis = 0; axis < 3; ++axis) light += direction[axis] * direction[axis] * UNEVEN[(axis * 2) + (direction[axis] < 0. ? 1 : 0)];
    return light;
  }

  // A scene of its own under UNEVEN, hits black.
  Picture Scene() const {
    Picture picture(gpu_, repository_, include_);
    picture.lamps_lit = false;
    picture.sun_up = false;
    picture.sky_cube = UNEVEN;
    picture.hit_colour = {0.f, 0.f, 0.f, 1.f};
    picture.more_defines = {"PICTURE_FLAT", "PICTURE_EVEN_HITS"};
    return picture;
  }

  // Two roof planes with nothing before them: each has the whole sky, by its own normal, within 1 %, measured to a third of that. The passes
  // join them, so both have one colour: by the picture's tiles NVIDIA's material test would keep most neighbours across the ridge apart. The
  // planted fault: one region past the limit by five errors. A pixel without a base colour (the picture's edge) shows none by design
  // ([OURS] 35) and is left out.
  void Ridge() {
    constexpr uint32_t FRAMES = 4;
    constexpr double LIMIT = 0.01;
    struct Region {
      bool beside = false;  // the 32 pixels at the ridge alone
      double side = 0.;
      std::vector<size_t> pixels;
      std::vector<double> light;  // their mean, one value a seed
    };
    Picture picture = Scene();
    picture.more_defines.emplace_back("PICTURE_ONE_COLOUR");
    if (!picture.CreateUnderSky(SkyScene::RIDGE)) return Check(false, "Sky, a ridge: the scene");
    const PictureCamera camera = PictureCameraAt({0., 3., -6.}, 0., -0.5);
    for (const std::string mutant : {"", "MUTANT_SENDERS_SKY"}) {
      if (!mutant.empty()) {
        picture.more_defines.push_back(mutant);
      }
      std::array<Region, 4> regions = {{{.side = 1.}, {.side = -1.}, {.beside = true, .side = 1.}, {.beside = true, .side = -1.}}};
      for (uint32_t seed = 0; seed < (mutant.empty() ? 12u : 8u); ++seed) {
        Chain chain(&picture);
        chain.frame.sky_first = true;
        twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &chain.frame);
        chain.frame.arm = PtArm::UNBIASED;
        chain.Restart(900'000 + (seed * 8));
        for (uint32_t number = 0; number < FRAMES; ++number) {
          if (!chain.WholeFrame(camera)) return Check(false, "Sky, a ridge: the passes");
        }
        if (seed == 0) {
          const std::vector<Row4> positions = picture.Positions();
          const std::vector<std::array<uint8_t, 4>> albedo = picture.Albedo();
          for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
            if (positions[pixel][3] <= 0.f || (albedo[pixel][0] | albedo[pixel][1] | albedo[pixel][2]) == 0) continue;
            const int from_ridge = (2 * static_cast<int>(pixel % PICTURE_WIDTH)) + 1 - static_cast<int>(PICTURE_WIDTH);
            for (Region& region : regions) {
              if (positions[pixel][0] * region.side > 0. && (!region.beside || std::abs(from_ridge) < 64)) region.pixels.push_back(pixel);
            }
          }
        }
        const std::vector<Row4> bounce = picture.Bounce();
        for (Region& region : regions) {
          double sum = 0.;
          for (const size_t pixel : region.pixels) sum += (bounce[pixel][0] * 0.2126) + (bounce[pixel][1] * 0.7152) + (bounce[pixel][2] * 0.0722);
          region.light.push_back(sum / static_cast<double>(region.pixels.size()));
        }
      }
      bool caught = false;
      for (const Region& region : regions) {
        const double expected = OpenSky({0.38268343 * region.side, 0.92387953, 0.});
        const Mean mean = MeanOf(region.light);
        const double off = (mean.value / expected) - 1.;
        const double error = mean.error / expected;
        const std::string text = std::format("Sky, a ridge of 45 degrees, {} facing {}: {:.5f} for {:.5f}, {:+.3f} % +- {:.3f} (limit {:.1f}; {} pixels)", region.beside ? "the 32 pixels beside the ridge" : "the plane", (region.side > 0.) ? "+x" : "-x", mean.value, expected, 100. * off, 100. * error, 100. * LIMIT, region.pixels.size());
        if (mutant.empty()) {
          Check(std::abs(off) <= LIMIT && error * 3. <= LIMIT, text);
        } else {
          caught = caught || std::abs(off) > LIMIT + (5. * error);
          std::printf("     %s\n", (mutant + ": " + text).c_str());
        }
      }
      if (!mutant.empty()) Check(caught, mutant + " misses the limit: Sky, a ridge of 45 degrees");
    }
  }

  // The identity kernel over the picture's first scene, bumps on: a sky sample shifted onto the surface it came from. The
  // Jacobian within 1e-5 of 1; the target within 1e-5 of itself, or 1e-6 of what the same light would give from straight above.
  // The kernel's own bound (rt_pt_identity.hlsli IdentitySkyBound) holds too.
  void OntoItself() {
    Picture picture = Scene();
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
    Picture picture = Scene();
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
    Picture picture = Scene();
    picture.more_defines.clear();
    if (!picture.Create()) return Check(false, "Sky, lost targets: the scene");
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    for (const std::string mutant : {"MUTANT_VERTEX_RAY_LOST", "MUTANT_VERTEX_RAY_BACK"}) {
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
      } else {
        Check(lost[0] >= 10'000 && lost[1] >= 100 && lost[2] > 0 && let_go == std::array<size_t, 4>{}, text);
      }
    }
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
};

}  // namespace tw_rt_pt
