/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The distance NRD is told of ReSTIR PT's light (R-2801, rt_pt_initial.hlsl PT_NRD): the pixel's own first ray's length, of its first
// path whose first ray met something; where none did 65504 with the first ray's sky, else 0. In the corner of two walls on the ground, open to the sky on the other
// side (picture.hpp HOUSE). Expected: the first rays by the library's own random numbers (picture.hlsl PICTURE_FIRST_RAYS), each cut
// here with the three planes in doubles. N-3: a first direction under the pixel's drawn triangle has no ray and is told 0. The reservoirs and the kept sky must be the plain kernel's, byte for byte. Both again for the pass without the shine's code (PT_MATTE).

#pragma once

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "../tw_drawn_normal.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"

namespace tw_rt_pt {

inline void CheckNrdDistance(Gpu* gpu, const std::string& repository, const std::string& include) {
  using twattila::dlaa_helper::MakePtConstants;
  using twattila::dlaa_helper::PtConstants;
  using twattila::dlaa_helper::PtFrame;
  constexpr double MET_NOTHING = 65504.;
  // Where a ray from `from` along `direction` meets the scene, as its distance from `surface`; `near_edge`: within a millimetre of a
  // wall's end, where the triangle test may say either.
  const auto distance_of = [](const Row4& surface, const Row4& from, const Row4& direction, bool* near_edge) {
    double nearest = std::numeric_limits<double>::infinity();
    std::array<double, 3> place = {};
    const auto plane = [&](size_t axis, const std::array<std::array<double, 2>, 3>& sides) {
      if (direction[axis] == 0.f) return;
      const double along = -double{from[axis]} / direction[axis];
      if (along <= 0. || along >= nearest) return;
      std::array<double, 3> at = {};
      bool inside = true;
      bool edge = false;
      for (size_t other = 0; other < 3; ++other) {
        at[other] = (other == axis) ? 0. : from[other] + (along * direction[other]);
        if (other == axis) continue;
        inside = inside && at[other] >= sides[other][0] && at[other] <= sides[other][1];
        edge = edge || std::abs(at[other] - sides[other][0]) < 1e-3 || std::abs(at[other] - sides[other][1]) < 1e-3;
      }
      *near_edge = *near_edge || edge;
      if (!inside) return;
      nearest = along;
      place = at;
    };
    plane(1, {{{-3000., 3000.}, {}, {-3000., 3000.}}});
    plane(0, {{{}, {0., 12.}, {0., 60.}}});
    plane(2, {{{-60., 0.}, {0., 12.}, {}}});
    if (!std::isfinite(nearest)) return MET_NOTHING;
    return std::hypot(place[0] - surface[0], place[1] - surface[1], place[2] - surface[2]);
  };

  Picture picture(gpu, repository, include);
  picture.lamps_lit = false;
  picture.sun_up = false;
  picture.sky_cube = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
  picture.more_defines = {"PICTURE_FLAT"};
  const PictureCamera camera = PictureCameraAt({-9., 4., 13.}, 2.35, -0.25);
  // The helper's is R16_FLOAT, which cuts the value down to its last step; here the value itself is judged.
  const ComPtr<ID3D12Resource> told = gpu->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32_FLOAT);
  picture.added["nrd_hit_distance"] = {.resource = told.Get(), .format = DXGI_FORMAT_R32_FLOAT};
  if (!picture.CreateUnderSky(SkyScene::HOUSE)) return Check(false, "N-1: the corner");
  for (const auto& [paths, sky_first] : {std::pair{1u, true}, std::pair{4u, true}, std::pair{1u, false}}) {
    const double met_nothing_told = sky_first ? MET_NOTHING : 0.;
    PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 700, .reconstructed = false, .sky_first = sky_first, .eye = camera.eye, .previous_eye = camera.eye, .second_previous_eye = camera.eye};
    twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &frame);
    const PtConstants constants = MakePtConstants(frame);
    const std::string count = std::format("TEST_PT_PATHS={}", paths);
    const uint32_t slot = constants.restirPT.bufferIndices.initialPathTracerOutputBufferIndex;
    const auto run = [&](const std::string& file, const std::vector<std::string>& defines) { return picture.Run(file, defines, constants, camera, camera); };
    if (!run("", {"PICTURE_GBUFFER"}) || !run("", {"PICTURE_FIRST_RAYS"})) return Check(false, "N-1: the first rays");
    const std::vector<Row4> rays = picture.Rows(size_t{PICTURE_PIXELS} * 6);
    const std::vector<std::array<uint8_t, 4>> albedo = picture.Albedo();
    if (!run("rt_pt_initial.hlsl", {count})) return Check(false, "N-1: the plain pass");
    const std::vector<Stored> plain = picture.Reservoirs(slot);
    const std::vector<Row4> plain_sky = picture.OwnSky();
    // PT_MATTE is no fault: the pass of the frames without the shine's code must tell the same.
    for (const std::string mutant : {"", "PT_MATTE", sky_first ? "MUTANT_LAST_DISTANCE" : "MUTANT_MISS_FAR"}) {
      const std::vector<std::string> defines = mutant.empty() ? std::vector<std::string>{"PT_NRD", count} : std::vector<std::string>{"PT_NRD", count, mutant};
      if (!run("rt_pt_initial.hlsl", defines)) return Check(false, "N-1: the pass for NRD");
      const std::vector<Stored> stored = picture.Reservoirs(slot);
      const std::vector<Row4> sky = picture.OwnSky();
      const bool same = std::memcmp(stored.data(), plain.data(), stored.size() * sizeof(Stored)) == 0 && std::memcmp(sky.data(), plain_sky.data(), sky.size() * sizeof(Row4)) == 0;
      const std::vector<uint8_t> bytes = gpu->ReadTexture(told.Get(), 4);
      const bool planted = !mutant.empty() && mutant != "PT_MATTE";
      size_t judged = 0;
      size_t off = 0;
      size_t skipped = 0;
      size_t nothing = 0;
      size_t by_later_path = 0;
      double worst = 0.;
      std::string examples;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const Row4* const row = &rays[pixel * 6];
        if (row[0][3] <= 0.f) continue;
        const bool colourless = (albedo[pixel][0] | albedo[pixel][1] | albedo[pixel][2]) == 0;  // no path: nothing met
        double expected = MET_NOTHING;
        bool near_edge = false;
        for (uint32_t path = 0; path < paths && expected == MET_NOTHING && !colourless; ++path) {
          expected = distance_of(row[0], row[1], row[2 + path], &near_edge);
          by_later_path += (path != 0 && expected != MET_NOTHING) ? 1 : 0;
        }
        if (near_edge) {
          ++skipped;
          continue;
        }
        float read = 0.f;
        std::memcpy(&read, &bytes[pixel * 4], sizeof(read));
        const uint16_t half = DirectX::PackedVector::XMConvertFloatToHalf(read);
        const double step = double{DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(half + 1))} - DirectX::PackedVector::XMConvertHalfToFloat(half);  // the helper's format's
        const double error = std::abs(read - expected);
        ++judged;
        nothing += (expected == MET_NOTHING) ? 1 : 0;
        const bool right = (expected == MET_NOTHING) ? (read == met_nothing_told) : (read != MET_NOTHING && error <= std::max(1e-3, step));
        off += right ? 0 : 1;
        if (!right && off <= 6 && !planted) {
          examples += std::format("\n    pixel {} {}: told {}, its ray's {:.5f}, its way {} {} {}, from {} {} {}", pixel % PICTURE_WIDTH, pixel / PICTURE_WIDTH, read, expected,
                                  row[2][0], row[2][1], row[2][2], row[1][0], row[1][1], row[1][2]);
        }
        if (right && expected != MET_NOTHING) worst = std::max(worst, error);
      }
      const std::string text = std::format("{}{}{} first path{}: {} of {} pixels told another distance than their first ray's (the right ones within {:.4f} m; {} met nothing, {} took a later path's, {} at an edge left out)",
                                           (mutant == "PT_MATTE") ? "without the shine's code, " : "", sky_first ? "" : "without its first ray's sky, ", paths, (paths == 1) ? "" : "s", off, judged, worst, nothing, by_later_path, skipped);
      if (!planted) {
        Check(off == 0 && judged >= 20000 && nothing >= 500 && skipped * 50 <= judged && (paths == 1 || by_later_path >= 500), "N-1: " + text + examples);
        Check(same, std::format("N-2: {}{} first path{}: the reservoirs and the kept sky are the plain kernel's, byte for byte", mutant.empty() ? "" : "without the shine's code, ", paths, (paths == 1) ? "" : "s"));
      } else if (paths != 1 || !sky_first) {
        Check(off * 10 >= judged, std::format("N-1 control, {}: ", sky_first ? "the last path's distance" : "the farthest where nothing was met") + text);
      }
    }
  }

  // Open ground whose normal leans 115 degrees from its triangle (sky.hpp's overhang): of the first directions 0.71 lie under the triangle, the others meet the sky.
  // FIELD: off a ground of 6 km triangles one in seventeen of those others met its own triangle and told that hit's distance.
  Picture ground(gpu, repository, include);
  ground.lamps_lit = false;
  ground.sun_up = false;
  ground.sky_cube = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
  ground.more_defines = {"PICTURE_ONE_COLOUR", "PICTURE_ONE_NORMAL=float3(0.f,-0.43f,0.9f)"};
  ground.added["nrd_hit_distance"] = {.resource = told.Get(), .format = DXGI_FORMAT_R32_FLOAT};
  const PictureCamera above = PictureCameraAt({0., 3., 0.}, 0.3, -0.7);
  if (!ground.CreateUnderSky(SkyScene::FIELD) || !ground.SetDrawnNormals(std::vector<uint32_t>(PICTURE_PIXELS, tw_test::DrawnNormal({0., 1., 0.}, false)))) return Check(false, "N-3: the ground");
  PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 700, .reconstructed = false, .sky_first = true, .eye = above.eye, .previous_eye = above.eye, .second_previous_eye = above.eye};
  twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &frame);
  const PtConstants constants = MakePtConstants(frame);
  if (!ground.Run("", {"PICTURE_GBUFFER"}, constants, above, above) || !ground.Run("", {"PICTURE_FIRST_RAYS"}, constants, above, above)) return Check(false, "N-3: the first rays");
  const std::vector<Row4> rays = ground.Rows(size_t{PICTURE_PIXELS} * 6);
  for (const bool planted : {false, true}) {
    if (planted) {
      ground.fault = Fault{"rt_rtxdi_pt_bridge.hlsli", "if (primary && initial && user_data.nrd_distance == PT_NRD_FAR) user_data.nrd_distance = 0.f;", ""};
    }
    if (!ground.Run("rt_pt_initial.hlsl", {"PT_NRD"}, constants, above, above)) return Check(false, "N-3: the pass for NRD");
    const std::vector<uint8_t> bytes = gpu->ReadTexture(told.Get(), 4);
    size_t judged = 0;
    size_t under = 0;
    size_t off = 0;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const Row4* const row = &rays[pixel * 6];
      if (row[0][3] <= 0.f || std::abs(row[2][1]) < 1e-4f) continue;
      float read = 0.f;
      std::memcpy(&read, &bytes[pixel * 4], sizeof(read));
      const bool below = row[2][1] < 0.f;
      ++judged;
      under += below ? 1 : 0;
      off += (read == (below ? 0.f : 65504.f)) ? 0 : 1;
    }
    const std::string text = std::format("{} of {} pixels told another distance than 0 under their triangle ({} of them) and 65504 for the sky", off, judged, under);
    Check(judged >= 20000 && under * 2 >= judged && (planted ? off * 2 >= judged : off == 0), (planted ? "N-3 PLANTED a direction without a ray told as the farthest, is found: " : "N-3: ") + text);
  }
}

}  // namespace tw_rt_pt
