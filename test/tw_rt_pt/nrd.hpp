/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The distance NRD is told of ReSTIR PT's light (R-2801, rt_pt_initial.hlsl PT_NRD): the pixel's own first ray's length, of its first
// path whose first ray met something; where none did 65504 with the first ray's sky, else 0. In the corner of two walls on the ground, open to the sky on the other
// side (picture.hpp HOUSE). Expected: the first rays by the library's own random numbers (picture.hlsl PICTURE_FIRST_RAYS), each cut
// here with the three planes in doubles. N-5: a first direction under the pixel's drawn triangle has no ray and is told 0. The reservoirs and the kept sky must be the plain kernel's, byte for byte. Both again for the pass without the shine's code (PT_MATTE).
// N-3, `grass`: with a level plate of grass 20 cm over the ground, which a path's own rays pass. A first ray that meets nothing else but the
// plate within half a metre brings no sky and tells the plate's distance; one that meets the plate and then a wall tells the wall's.
// N-4: the same lengths for Ray Reconstruction (specular_hit_distance) in a frame with the shine. No surface here has one, so the matte lobe
// draws every ray and Ray Reconstruction hears 0; its lengths are judged with that rule taken out (MUTANT_DISTANCE_OF_MATTE).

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

inline void CheckNrdDistance(Gpu* gpu, const std::string& repository, const std::string& include, bool grass) {
  using twattila::dlaa_helper::MakePtConstants;
  using twattila::dlaa_helper::PtConstants;
  using twattila::dlaa_helper::PtFrame;
  constexpr double MET_NOTHING = 65504.;
  // The length of a ray from `from` along `direction` to the scene [NV: RTXDI FullSample PSRUtils.hlsli:198-201 committedRayT];
  // `near_edge`: within a millimetre of a wall's end, where the triangle test may say either.
  const auto distance_of = [](const Row4& from, const Row4& direction, bool* near_edge) {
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
    return std::hypot(place[0] - from[0], place[1] - from[1], place[2] - from[2]);
  };
  // The same for a ray that met nothing there: the grass plate within its reach (rt_scene.hlsli GRASS_AMBIENT_RANGE), along the ray.
  const auto grass_of = [](const Row4& from, const Row4& direction, bool* near_edge) {
    constexpr double REACH = 0.5;
    if (direction[1] <= 0.f) return MET_NOTHING;
    const double along = (double{GRASS_CORNER[1]} - from[1]) / direction[1];
    if (along <= 0.) return MET_NOTHING;
    bool inside = along <= REACH;
    bool edge = std::abs(along - REACH) < 1e-3;
    for (const size_t axis : {size_t{0}, size_t{2}}) {
      const double past = from[axis] + (along * direction[axis]) - GRASS_CORNER[axis];
      inside = inside && past >= 0. && past <= GRASS_SIDE;
      edge = edge || std::abs(past) < 1e-3 || std::abs(past - GRASS_SIDE) < 1e-3;
    }
    *near_edge = *near_edge || edge;
    return inside ? along : MET_NOTHING;
  };
  const std::string number = (grass ? "N-3" : "N-1");

  Picture picture(gpu, repository, include);
  picture.lamps_lit = false;
  picture.sun_up = false;
  picture.sky_cube = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
  picture.more_defines = {"PICTURE_FLAT"};
  const PictureCamera camera = PictureCameraAt({-9., 4., 13.}, 2.35, -0.25);
  // The helper's is R16_FLOAT, which cuts the value down to its last step; here the value itself is judged.
  const ComPtr<ID3D12Resource> told = gpu->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32_FLOAT);
  picture.added["nrd_hit_distance"] = {.resource = told.Get(), .format = DXGI_FORMAT_R32_FLOAT};
  if (!picture.CreateUnderSky(SkyScene::HOUSE, grass)) return Check(false, number + ": the corner");
  for (const auto& [paths, sky_first] : {std::pair{1u, true}, std::pair{4u, true}, std::pair{1u, false}}) {
    if (grass && !sky_first) continue;  // no ray asks for grass there
    const double met_nothing_told = sky_first ? MET_NOTHING : 0.;
    PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 700, .reconstructed = false, .sky_first = sky_first, .eye = camera.eye, .previous_eye = camera.eye, .second_previous_eye = camera.eye};
    twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &frame);
    const PtConstants constants = MakePtConstants(frame);
    const std::string count = std::format("TEST_PT_PATHS={}", paths);
    const uint32_t slot = constants.restirPT.bufferIndices.initialPathTracerOutputBufferIndex;
    const auto run = [&](const std::string& file, const std::vector<std::string>& defines) { return picture.Run(file, defines, constants, camera, camera); };
    if (!run("", {"PICTURE_GBUFFER"}) || !run("", {"PICTURE_FIRST_RAYS"})) return Check(false, number + ": the first rays");
    const std::vector<Row4> rays = picture.Rows(size_t{PICTURE_PIXELS} * 6);
    const std::vector<std::array<uint8_t, 4>> albedo = picture.Albedo();
    if (!run("rt_pt_initial.hlsl", {count})) return Check(false, number + ": the plain pass");
    const std::vector<Stored> plain = picture.Reservoirs(slot);
    const std::vector<Row4> plain_sky = picture.OwnSky();
    // PT_SKY_UNREAD: the same paths and told distances.
    if (!run("rt_pt_initial.hlsl", {"PT_NRD", count})) return Check(false, "N-1: the pass for NRD");
    const std::vector<Stored> paths_read = picture.Reservoirs(slot);
    const std::vector<uint8_t> told_read = gpu->ReadTexture(told.Get(), 4);
    frame.sky_unread = true;
    if (!picture.Run("rt_pt_initial.hlsl", {"PT_NRD", count}, MakePtConstants(frame), camera, camera)) return Check(false, "N-1: the pass without own_sky");
    const std::vector<Stored> paths_unread = picture.Reservoirs(slot);
    Check(told_read == gpu->ReadTexture(told.Get(), 4) && std::memcmp(paths_unread.data(), paths_read.data(), paths_read.size() * sizeof(Stored)) == 0,
          std::format("N-1: PT_SKY_UNREAD, {} paths: the same paths and distances", paths));
    // PT_MATTE is no fault: the pass of the frames without the shine's code must tell the same.
    for (const std::string mutant : grass ? std::vector<std::string>{"", "PT_MATTE", "MUTANT_GRASS_FAR"}
                                          : std::vector<std::string>{"", "PT_MATTE", "CONTROL_SURFACE_PLACE", sky_first ? "MUTANT_LAST_DISTANCE" : "MUTANT_MISS_FAR"}) {
      const std::vector<std::string> defines = mutant.empty() ? std::vector<std::string>{"PT_NRD", count} : std::vector<std::string>{"PT_NRD", count, mutant};
      if (!run("rt_pt_initial.hlsl", defines)) return Check(false, number + ": the pass for NRD");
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
      size_t in_grass = 0;
      size_t through_grass = 0;  // a wall behind it
      double worst = 0.;
      std::string examples;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const Row4* const row = &rays[pixel * 6];
        if (row[0][3] <= 0.f) continue;
        const bool colourless = (albedo[pixel][0] | albedo[pixel][1] | albedo[pixel][2]) == 0;  // no path: nothing met
        double expected = MET_NOTHING;
        bool near_edge = false;
        for (uint32_t path = 0; path < paths && expected == MET_NOTHING && !colourless; ++path) {
          expected = distance_of(row[1], row[2 + path], &near_edge);
          if (grass) {
            const double blade = grass_of(row[1], row[2 + path], &near_edge);
            in_grass += (expected == MET_NOTHING && blade != MET_NOTHING) ? 1 : 0;
            through_grass += (expected != MET_NOTHING && blade != MET_NOTHING) ? 1 : 0;
            if (expected == MET_NOTHING) expected = blade;
          }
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
      const std::string text = std::format("{}{}{} first path{}: {} of {} pixels told another distance than their first ray's (the right ones within {:.4f} m; {} met nothing, {} took a later path's, {} the grass's, {} a wall's behind grass, {} at an edge left out)",
                                           (mutant == "PT_MATTE") ? "without the shine's code, " : "", sky_first ? "" : "without its first ray's sky, ", paths, (paths == 1) ? "" : "s", off, judged, worst, nothing, by_later_path, in_grass, through_grass, skipped);
      if (!planted) {
        Check(off == 0 && judged >= 20000 && nothing >= 500 && skipped * 50 <= judged && (paths == 1 || by_later_path >= 500) && (!grass || (in_grass >= 500 && through_grass >= 300)), number + ": " + text + examples);
        Check(same, std::format("N-2: {}{}{} first path{}: the reservoirs and the kept sky are the plain kernel's, byte for byte", grass ? "with grass, " : "", mutant.empty() ? "" : "without the shine's code, ", paths, (paths == 1) ? "" : "s"));
      } else if (grass) {
        Check(off >= 500, "N-3 control, a miss told where grass stopped the ray: " + text);
      } else if (mutant == "CONTROL_SURFACE_PLACE") {
        Check(off * 10 >= judged, "N-1 control, from the surface point, not the ray's start: " + text);
      } else if (paths != 1 || !sky_first) {
        Check(off * 10 >= judged, std::format("N-1 control, {}: ", sky_first ? "the last path's distance" : "the farthest where nothing was met") + text);
      }
    }
    if (!grass || paths != 1) continue;
    // N-4: a frame with the shine tells Ray Reconstruction how long the same first ray was, up to the grass too. Bars before any data: none more
    // than 1 cm from what NRD is told (its way starts at the surface's own point); the fault wrong at 300 pixels and more, all of them in grass.
    // With the rule: 0 at every surface.
    frame.lobes = true;
    const PtConstants shines = MakePtConstants(frame);
    if (!picture.Run("rt_pt_initial.hlsl", {"PT_NRD", count}, shines, camera, camera)) return Check(false, "N-4: the pass as it ships");
    const std::vector<float> matte = picture.HitDistance();
    size_t surfaces = 0;
    size_t lengths = 0;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (rays[pixel * 6][3] <= 0.f) continue;
      ++surfaces;
      lengths += (matte[pixel] != 0.f) ? 1 : 0;
    }
    Check(surfaces >= 5000 && lengths == 0, std::format("N-4: {} of {} surfaces without a shine tell Ray Reconstruction the length of a matte draw", lengths, surfaces));
    for (const std::string mutant : {"", "MUTANT_GRASS_FAR_SHINE"}) {
      std::vector<std::string> defines = {"PT_NRD", count, "MUTANT_DISTANCE_OF_MATTE"};
      if (!mutant.empty()) {
        defines.push_back(mutant);
      }
      if (!picture.Run("rt_pt_initial.hlsl", defines, shines, camera, camera)) return Check(false, "N-4: the pass");
      const std::vector<uint8_t> bytes = gpu->ReadTexture(told.Get(), 4);
      const std::vector<float> reconstruction = picture.HitDistance();
      size_t met = 0;
      size_t wrong = 0;
      size_t wrong_far = 0;  // past the grass's reach: no grass can be the reason
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        float denoiser = 0.f;
        std::memcpy(&denoiser, &bytes[pixel * 4], sizeof(denoiser));
        if (rays[pixel * 6][3] <= 0.f || denoiser == MET_NOTHING) continue;
        ++met;
        if (std::abs(double{reconstruction[pixel]} - denoiser) <= 0.01) continue;
        ++wrong;
        wrong_far += (denoiser > 0.51f) ? 1 : 0;
      }
      const std::string text = std::format("{} of {} pixels tell Ray Reconstruction another distance than NRD, {} of them past the grass's reach", wrong, met, wrong_far);
      if (mutant.empty()) {
        Check(wrong == 0 && met >= 5000, "N-4: " + text);
      } else {
        Check(wrong >= 300 && wrong_far == 0, "N-4 control, the sky's distance where grass stopped the ray: " + text);
      }
    }
  }

  if (grass) return;
  // Open ground whose normal leans 115 degrees from its triangle (sky.hpp's overhang, its camera): of the first directions about the bent normal 0.32 lie under the triangle, the others
  // meet the sky.
  // FIELD: off a ground of 6 km triangles one in seventeen of those others met its own triangle and told that hit's distance.
  Picture ground(gpu, repository, include);
  ground.lamps_lit = false;
  ground.sun_up = false;
  ground.sky_cube = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
  ground.more_defines = {"PICTURE_ONE_COLOUR", "PICTURE_ONE_NORMAL=float3(0.f,-0.43f,0.9f)"};
  ground.added["nrd_hit_distance"] = {.resource = told.Get(), .format = DXGI_FORMAT_R32_FLOAT};
  const PictureCamera above = PictureCameraAt({0., 3., 0.}, 0.3 + 3.14159265358979, -0.7);
  if (!ground.CreateUnderSky(SkyScene::FIELD) || !ground.SetDrawnNormals(std::vector<uint32_t>(PICTURE_PIXELS, tw_test::DrawnNormal({0., 1., 0.}, false)))) return Check(false, "N-5: the ground");
  PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 700, .reconstructed = false, .sky_first = true, .eye = above.eye, .previous_eye = above.eye, .second_previous_eye = above.eye};
  twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &frame);
  const PtConstants constants = MakePtConstants(frame);
  if (!ground.Run("", {"PICTURE_GBUFFER"}, constants, above, above) || !ground.Run("", {"PICTURE_FIRST_RAYS"}, constants, above, above)) return Check(false, "N-5: the first rays");
  const std::vector<Row4> rays = ground.Rows(size_t{PICTURE_PIXELS} * 6);
  for (const bool planted : {false, true}) {
    if (planted) {
      ground.fault = Fault{"rt_rtxdi_pt_bridge.hlsli", "if (primary && initial && user_data.nrd_distance == PT_NRD_FAR) user_data.nrd_distance = 0.f;", ""};
    }
    if (!ground.Run("rt_pt_initial.hlsl", {"PT_NRD"}, constants, above, above)) return Check(false, "N-5: the pass for NRD");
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
    Check(judged >= 20000 && under * 4 >= judged && (planted ? off * 4 >= judged : off == 0), (planted ? "N-5 PLANTED a direction without a ray told as the farthest, is found: " : "N-5: ") + text);
  }
}

}  // namespace tw_rt_pt
