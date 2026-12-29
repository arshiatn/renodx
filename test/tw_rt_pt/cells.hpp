/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Part cells: which rays the own light cache answers where a hit is lit by its own material (rt_path.hlsli CellAnswers). A wall 10 m ahead under a
// sky of 1, its cells full of a false light of 100, asked head on by cells.hlsl; its own light is under 1. Over 50 came back = a cell answered.
// Expected, by the SHaRC guide's rule in the test's own numbers: a cell of 0.25 m answers from 0.43 m on (its diagonal) and where the ray's
// footprint, its length x sqrt(a^4 / 2 / (1 - a^4)) with a the roughness, is wider than the cell: a mirror's never, roughness 0.3 from 3.9 m, a
// matte surface's from the diagonal on. A wall 20.5 m from the eye has cells of 0.5 m, though the ray starts where they have 0.25. With RTXPT's 3.5
// cells: a matte ray's cone is 0.70 m wide after 1 m and 1.33 after 2, the bar 0.875. A refused hit teaches the cache nothing.
// A test of our own, for no program of NVIDIA's has this cache: no picture against an exact one shows a wrong question here, both ask the same one.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./slots.hpp"

namespace tw_rt_pt {

// A ray that cells.hlsl asks for, and who should answer it.
struct CellAsk {
  const char* name;
  float length;
  bool answered;  // by a cell
  float roughness = 0.f;
  float density = 1e30f;  // a mirror's (rt_path.hlsli ScatteredCone)
  float voxels = 0.f;     // PathConstants' sharc_cone_voxels; 0: the guide's rule
  float eye = 1.f;        // the camera's place along the wall's axis
};

inline constexpr float COSINE_DENSITY = std::numbers::inv_pi_v<float>;  // a matte draw's, straight on
inline constexpr std::array CELL_ASKS = {CellAsk{.name = "a mirror's ray of 1 m", .length = 1.f, .answered = false},
                                         CellAsk{.name = "a mirror's ray of 3 m", .length = 3.f, .answered = false},
                                         CellAsk{.name = "a mirror's ray of 10 m", .length = 10.f, .answered = false},
                                         CellAsk{.name = "a matte ray of 0.3 m", .length = 0.3f, .answered = false, .roughness = 1.f, .density = COSINE_DENSITY},
                                         CellAsk{.name = "a matte ray of 0.6 m", .length = 0.6f, .answered = true, .roughness = 1.f, .density = COSINE_DENSITY},
                                         CellAsk{.name = "a matte ray of 3 m", .length = 3.f, .answered = true, .roughness = 1.f, .density = COSINE_DENSITY},
                                         CellAsk{.name = "roughness 0.3, 3 m", .length = 3.f, .answered = false, .roughness = 0.3f, .density = 10.f},
                                         CellAsk{.name = "roughness 0.3, 5 m", .length = 5.f, .answered = true, .roughness = 0.3f, .density = 10.f},
                                         CellAsk{.name = "a matte ray of 0.6 m from smaller cells to larger ones", .length = 0.6f, .answered = false, .roughness = 1.f, .density = COSINE_DENSITY, .eye = -10.5f},
                                         CellAsk{.name = "a matte ray of 1 m by RTXPT's 3.5 cells", .length = 1.f, .answered = false, .roughness = 1.f, .density = COSINE_DENSITY, .voxels = 3.5f},
                                         CellAsk{.name = "a matte ray of 2 m by RTXPT's 3.5 cells", .length = 2.f, .answered = true, .roughness = 1.f, .density = COSINE_DENSITY, .voxels = 3.5f}};

class CellsTest {
 public:
  CellsTest(Gpu* gpu, std::string repository, std::string include) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)) {}

  void Run() const {
    Judge({.asked = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10}});
    Judge({.name = "MUTANT_CELL_ANY_CONE", .asked = {0, 1, 2, 3}});
    Judge({.name = "MUTANT_CELL_OF_START", .asked = {8}});
    Judge({.name = "MUTANT_CELL_TAUGHT", .asked = {0}, .teaches = true});
    Judge({.name = "a gate that never opens", .plant = {{"rt_path.hlsli", "  return !(ray_length <= cell * 1.7320508f || reach <= cell);", "  return false;"}}, .asked = {4, 5}});
    Judge({.name = "the roughness not handed over", .plant = {{"rt_path.hlsli", "  cone.roughness += roughness;", ""}}, .asked = {4, 7}});
    Judge({.name = "the cone before its ray",
           .plant = {{"rt_path.hlsli", "!CellAnswers(query.CommittedRayT(), cone, CacheCellSize(position))", "!CellAnswers(query.CommittedRayT(), path_start, CacheCellSize(position))"},
                     {"rt_reference.hlsli", "!CellAnswers(hit_distance, cone, CacheCellSize(hit))", "!CellAnswers(hit_distance, path_start, CacheCellSize(hit))"}},
           .asked = {10}});
  }

 private:
  static constexpr uint32_t PATH_CACHE_VALID = 16;     // rt_path.hlsli
  static constexpr uint32_t CACHE_ENTRIES = 1u << 20;  // rt_path.hlsli
  static constexpr float FALSE_LIGHT = 100.f;

  // The rays asked of a build, and what is wrong with it: a define (MUTANT_*) or the changed texts. Each of its rays must then go wrong.
  struct Build {
    std::string name;
    std::vector<Planted> plant;
    std::vector<size_t> asked;
    bool teaches = false;  // the fault shows in what the cache was taught, not in the rays
  };

  bool Pass(Picture* picture, const std::vector<std::string>& defines, const CellAsk& ask) const {
    const PictureCamera camera = PictureCameraAt({0., 5., ask.eye}, 0., 0.);
    const twattila::dlaa_helper::PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 1, .reconstructed = true, .eye = camera.eye, .previous_eye = camera.eye, .second_previous_eye = camera.eye};
    picture->cone_voxels = ask.voxels;
    picture->more_constants["CellsAsked"] = BytesOf(std::array<float, 4>{ask.length, ask.roughness, ask.density, FALSE_LIGHT});
    return picture->Run("..\\..\\..\\..\\test\\tw_rt_pt\\cells.hlsl", defines, twattila::dlaa_helper::MakePtConstants(frame), camera, camera);  // from the helper's folder
  }

  void Judge(const Build& build) const {
    const std::string test = build.name.empty() ? "Cells" : "Cells, " + build.name;
    Picture picture(gpu_, repository_, include_);
    picture.lamps_lit = picture.sun_up = false;
    picture.sky_cube = std::array<float, 6>{1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    picture.path_bounces = 0;
    picture.more_flags = PATH_CACHE_VALID;
    const ComPtr<ID3D12Resource> material = GiveMaterial(gpu_, repository_, {}, &picture);
    if (build.name.starts_with("MUTANT_")) {
      picture.module_defines.push_back(build.name);
    }
    const ComPtr<ID3D12Resource> keys = gpu_->Writable(uint64_t{CACHE_ENTRIES} * 4);
    const ComPtr<ID3D12Resource> radiance = gpu_->Writable(uint64_t{CACHE_ENTRIES} * 16);
    const ComPtr<ID3D12Resource> sums = gpu_->Writable(uint64_t{CACHE_ENTRIES} * 16);
    picture.added["cache_keys"] = {.resource = keys.Get(), .format = DXGI_FORMAT_R32_UINT, .elements = CACHE_ENTRIES};
    picture.added["cache_radiance"] = {.resource = radiance.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT, .elements = CACHE_ENTRIES};
    picture.added["cache_sums"] = {.resource = sums.Get(), .format = DXGI_FORMAT_R32_UINT, .elements = CACHE_ENTRIES * 4};
    gpu_->planted = build.plant;
    bool ran = picture.CreateWallAhead();
    for (const size_t number : build.asked) {
      const CellAsk& ask = CELL_ASKS[number];
      ran = ran && Pass(&picture, {"CELLS_FILL"}, ask) && Pass(&picture, {}, ask);
      if (!ran) break;
      const std::vector<Row4> rows = picture.Rows(PICTURE_PIXELS);
      size_t met = 0;
      std::array<size_t, 2> answered = {};
      for (const Row4& row : rows) {
        met += (row[3] == 1.f && row[0] >= 0.f && row[1] >= 0.f && std::abs(row[2] - ask.length) <= 1e-3f * ask.length) ? 1 : 0;
        for (size_t who = 0; who < answered.size(); ++who) answered[who] += (row[who] > FALSE_LIGHT / 2.f) ? 1 : 0;
      }
      if (build.teaches) continue;
      constexpr std::array NAMES = {"the helper's paths", "the exact picture's route form"};
      // One in eight of the route form's hits leaves the cache out (CACHE_RELEARN), the reflections' rays none.
      constexpr std::array<double, 2> LEAST = {0.999, 0.8};
      for (size_t who = 0; who < NAMES.size(); ++who) {
        const bool right = ask.answered ? static_cast<double>(answered[who]) >= LEAST[who] * PICTURE_PIXELS : answered[who] == 0;
        Check(met == PICTURE_PIXELS && right == build.name.empty(), std::format("{}: {}, {}: a cell answers {} of {} rays, expected {} ({} met the wall)", test, ask.name, NAMES[who], answered[who], PICTURE_PIXELS, ask.answered ? "all" : "none", met));
      }
    }
    const bool planted = std::ranges::all_of(gpu_->planted, [](const Planted& plant) { return plant.found == 1; });
    gpu_->planted.clear();
    if (!ran || !planted) return Check(false, test + (ran ? ": the planted text is not there once" : ": the pass"));
    if (!build.name.empty() && !build.teaches) return;
    const std::vector<uint8_t> taught = gpu_->ReadBuffer(sums.Get(), uint64_t{CACHE_ENTRIES} * 16);
    const auto bytes = std::ranges::count_if(taught, [](uint8_t byte) { return byte != 0; });
    Check(!taught.empty() && (bytes != 0) == build.teaches, std::format("{}: {} bytes of what refused hits taught the cache", test, bytes));
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
};

}  // namespace tw_rt_pt
