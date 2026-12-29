/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sheets of sheets.hpp in the Light Bounce's own paths (rt_path.hlsli PathTraceTexel) and ReSTIR GI's passes (rt_gi_*.hlsl): the part
// `sheets_hybrid`, on the card that is cloth on its left half and solid on its right. The right light is worked out as there, without a sum:
// t x the far side's + (1 - t) x the near side's on cloth, the near side's on the solid half.
// H-1 the light without the reuse and with it (its two bias corrections; still, turning, from the camera's place, the card sliding with the
//   game's motion and without): under Attila's sky of two strengths, over a ground that shines with the paths' sky and with the game's own
//   ambient, under an even sky, and with the start in front moved far off (a shape hidden before the sheet, rt_camera.hlsli StartPast), there
//   also with a thin card of smoke 1 m before the cloth, which no ray that leaves on the other side meets.
// H-2 the direction NRD gets: each ray's own [NV: NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:158-170], from behind cloth too.
// H-3 the first ray's cone: the density and the share of the side it left on.
// H-4 ReSTIR GI's moved history (gi_history_moved): it is asked with today's share and today's place behind.
// H-5 without a sheet in the picture every stored number has the bits of the other tree's.
// H-6 why cloth goes without NVIDIA's resolve: the light as NRD holds it is right, her resolve of it by those directions, worked out here, is not. The finish itself: test\tw_nrd_front part 11.
// The planted faults stand beside what they must miss, by three times its limit.

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <Rtxdi/GI/ReSTIRGIParameters.h>
#include <Rtxdi/RtxdiUtils.h>

#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./sheets.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class SheetHybridTest : private SheetTest {
 public:
  using SheetTest::SheetTest;

  void Run() {
    if (!ReadsTheShare() || !Tables()) return Check(false, "Sheets in the hybrid: the share, the cube");
    for (const View view : {View::BELOW, View::ABOVE}) {
      SendsTheRightLight({.view = view, .reuse = false});
      SendsTheRightLight({.view = view});
      SendsTheRightLight({.view = view, .ray_traced = false});
      SendsTheRightLight({.view = view, .turns = false});
      SendsTheRightLight({.view = view, .from_eye = true});
      SendsTheRightLight({.view = view, .even = true, .reuse = false});
      SendsTheRightLight({.view = view, .even = true});
      SendsTheRightLight({.view = view, .ground = 0.5});
      for (const bool reuse : {false, true}) {
        SendsTheRightLight({.view = view, .ground = 1., .paths_sky = false, .reuse = reuse});
        SendsTheRightLight({.view = view, .ground = 1., .paths_sky = false, .reuse = reuse, .fault = WITH_THE_GAMES_AMBIENT});
        SendsTheRightLight({.view = view, .reuse = reuse, .fault = SHARE_LEFT_OUT});
        SendsTheRightLight({.view = view, .reuse = reuse, .fault = PATH_STARTS_IN_FRONT});
      }
      SendsTheRightLight({.view = view, .reuse = false, .fault = PATH_SKY_OF_THE_FRONT});
      for (const Fault& fault : {FRONT_WHOLE, SHARES_TURNED, WEIGHT_WITHOUT_SHARE, SKY_OF_THE_FRONT}) SendsTheRightLight({.view = view, .fault = fault});
    }
    // The light behind is a thirteenth of the cloth's from above, four fifths from below.
    for (const Fault& fault : {TARGET_WITHOUT_BACK, RAY_STARTS_IN_FRONT}) SendsTheRightLight({.fault = fault});
    for (const Slide slide : {Slide::TOLD, Slide::UNTOLD}) {
      for (const bool ray_traced : {true, false}) SendsTheRightLight({.ray_traced = ray_traced, .slide = slide});
    }
    SendsTheRightLight({.slide = Slide::UNTOLD, .fault = LAST_SHARE_OF_TODAY});
    // From above over the ground: the start turned round lies under it and misses it.
    for (const bool reuse : {false, true}) {
      SendsTheRightLight({.view = View::ABOVE, .ground = 0.5, .reuse = reuse, .far_front = true});
      SendsTheRightLight({.view = View::ABOVE, .ground = 0.5, .reuse = reuse, .far_front = true, .fault = START_TURNED_ROUND});
    }
    for (const Fault& fault : {Fault{}, SMOKE_ASKED_IN_FRONT}) SendsTheRightLight({.view = View::ABOVE, .ground = 0.5, .far_front = true, .smoke_before = true, .fault = fault});
    for (const View view : {View::BELOW, View::ABOVE}) {
      for (const bool reuse : {false, true}) {
        for (const Fault& fault : {Fault{}, reuse ? NRD_TURNED_AFTER_THE_REUSE : NRD_TURNED}) HandsNrdTheRaysOwnWay({.view = view, .even = true, .reuse = reuse, .nrd = true, .fault = fault});
        ShowsClothUnresolved({.view = view, .reuse = reuse, .nrd = true});
      }
      for (const Fault& fault : {Fault{}, CONE_WITHOUT_THE_SHARE, CONE_OF_THE_WHOLE_LOBE}) HasItsSidesCone({.view = view, .fault = fault});
      for (const Fault& fault : {Fault{}, MOVED_WITH_ITS_OWN_SHARE, MOVED_WITH_ITS_OWN_START}) MovesWithTodaysShare({.view = view, .fault = fault});
    }
    if (other_tree_.empty()) {
      std::printf("     H-5 against another tree: none was given\n");
      return;
    }
    for (const bool marked : {false, true}) {
      for (const bool nrd : {false, true}) {
        KeepsTheOthers({.view = View::ABOVE, .reuse = false, .nrd = nrd}, marked);
        KeepsTheOthers({.view = View::BELOW, .ray_traced = !nrd, .nrd = nrd}, marked);
      }
    }
  }

 private:
  struct Light {
    View view = View::BELOW;
    double ground = 0.;      // Setup's
    bool paths_sky = true;   // Setup's
    bool even = false;       // the sky 1 on every side
    bool reuse = true;       // ReSTIR GI, else the paths' light as it comes
    bool ray_traced = true;  // its bias correction, else RTXDI's Basic
    bool turns = true;       // the camera, a little a frame
    bool from_eye = false;   // the places stand from the camera
    Slide slide = Slide::NONE;
    bool far_front = false;  // the start in front 2 m off the surface, the ground 1.5 m behind it
    bool smoke_before = false;  // half of the light goes through a thin card of smoke 1 m before the cloth (with far_front and the reuse)
    bool nrd = false;        // the builds and the word for NRD
    Fault fault = {};
  };

  inline static const std::string PATHS = "rt_path.hlsli";
  inline static const std::string GI = "rt_gi_bridge.hlsli";
  inline static const Fault FRONT_WHOLE = {"FAULT_HYBRID_SHEET_FRONT_WHOLE", {{"rt_gi_final.hlsl", "SideCosine(surface.normal, direction, surface.transmittance)", "((dot(surface.normal, direction) > 0.f) ? dot(surface.normal, direction) : -surface.transmittance * dot(surface.normal, direction))"}}};
  inline static const Fault SHARES_TURNED = {"FAULT_HYBRID_SHEET_SHARES_TURNED", {{"rt_gi_final.hlsl", "SideCosine(surface.normal, direction, surface.transmittance)", "SideCosine((surface.transmittance > 0.f) ? -surface.normal : surface.normal, direction, surface.transmittance)"}}};
  inline static const Fault TARGET_WITHOUT_BACK = {"FAULT_HYBRID_SHEET_TARGET_WITHOUT_BACK", {{"rt_gi_bridge.hlsli", "saturate(SideCosine(surface.normal, direction, surface.transmittance))", "saturate(dot(surface.normal, direction))"}}};
  inline static const Fault WEIGHT_WITHOUT_SHARE = {"FAULT_HYBRID_SHEET_WEIGHT_WITHOUT_SHARE", {{"rt_path.hlsli", "SideCosine(normal, ray_direction, SeenSheetShare(shown_pixel));", "abs(dot(normal, ray_direction));"}}};
  // The paths' own half of it: every ray in front, none of its light left out.
  inline static const Fault SHARE_LEFT_OUT = {"FAULT_HYBRID_SHEET_NEVER_THROUGH", {{"rt_path.hlsli", "sheet_share > 0.f && Random(uint4(id, frame, DIM_SEEN_SHEET + path)) < sheet_share;", "false;"}}};
  inline static const Fault PATH_STARTS_IN_FRONT = {"FAULT_HYBRID_SHEET_PATH_STARTS_IN_FRONT", {{"rt_path.hlsli", "through ? StartBehind(position, face, normal, view_projection[1], view_projection[3]) : origin;", "origin;"}}};
  inline static const Fault RAY_STARTS_IN_FRONT = {"FAULT_HYBRID_SHEET_RAY_STARTS_IN_FRONT", {{"rt_gi_bridge.hlsli", "? surface.behind : surface.position;", "? surface.position : surface.position;"}}};
  inline static const Fault START_TURNED_ROUND = {"FAULT_HYBRID_SHEET_START_TURNED_ROUND", {{"rt_path.hlsli", "through ? StartBehind(position, face, normal, view_projection[1], view_projection[3]) : origin;", "through ? 2.f * position.xyz - origin : origin;"}}};
  inline static const Fault SMOKE_ASKED_IN_FRONT = {"FAULT_HYBRID_SHEET_SMOKE_ASKED_IN_FRONT", {{"rt_path.hlsli", "smoke_start = StartBehind(positions[shown_pixel], DrawnFaceAt(int2(shown_pixel), positions[shown_pixel]), surface_normal[id].xyz, view_projection[1], view_projection[3]);", ";"}}};
  inline static const Fault LAST_SHARE_OF_TODAY = {"FAULT_HYBRID_SHEET_LAST_SHARE_OF_TODAY", {{"rt_gi_bridge.hlsli", "previous), uint2(texel), start, previous);", "previous), uint2(texel), surface_origins[REUSE_SET][texel], previous);"}}};
  inline static const Fault PATH_SKY_OF_THE_FRONT = {"FAULT_HYBRID_SHEET_PATH_SKY_OF_THE_FRONT", {{"rt_path.hlsli", "    const float3 sky_calibration = SkyCalibration(leaving_normal);", "    const float3 sky_calibration = SkyCalibration(normal);"}}};
  inline static const Fault SKY_OF_THE_FRONT = {"FAULT_HYBRID_SHEET_SKY_OF_THE_FRONT", {{"rt_gi_bridge.hlsli", "surface.normal = -surface.normal;  // the sky on the side it falls on", ";"}}};
  // Before: the bounced light shared beside the game's own ambient too.
  inline static const Fault WITH_THE_GAMES_AMBIENT = {"FAULT_HYBRID_SHEET_WITH_THE_GAMES_AMBIENT", {{"rt_path.hlsli", "const uint asked = PATH_GUIDES | PATH_AMBIENT;", "const uint asked = PATH_GUIDES;"}}};
  // Before 12-29: a ray from behind mirrored to the front.
  inline static const Fault NRD_TURNED = {"FAULT_HYBRID_SHEET_NRD_TURNED", {{"rt_path.hlsli", "direction_sum += direction * first_weight;", "direction_sum += (direction - 2.f * min(dot(normal, direction), 0.f) * normal) * first_weight;"}, {"rt_path.hlsli", "direction_sum = ray_direction * first_weight;", "const float3 fault_normal = PixelNormal(shown_pixel, position);\n  direction_sum = (ray_direction - 2.f * min(dot(fault_normal, ray_direction), 0.f) * fault_normal) * first_weight;"}}};
  inline static const Fault NRD_TURNED_AFTER_THE_REUSE = {"FAULT_HYBRID_SHEET_NRD_TURNED_AFTER_THE_REUSE", {{"rt_gi_final.hlsl", "coming = direction;", "coming = direction - 2.f * min(dot(surface.normal, direction), 0.f) * surface.normal;"}, {"rt_gi_final.hlsl", "coming = (direction * chosen_light + initial_direction * initial_light) / (chosen_light + initial_light);", "coming = (coming * chosen_light + (initial_direction - 2.f * min(dot(surface.normal, initial_direction), 0.f) * surface.normal) * initial_light) / (chosen_light + initial_light);"}}};
  inline static const Fault CONE_WITHOUT_THE_SHARE = {"FAULT_HYBRID_SHEET_CONE_WITHOUT_THE_SHARE", {{"rt_path.hlsli", "side_share * dot(leaving_normal, direction) / 3.14159265f, 1.f, side_share);", "dot(leaving_normal, direction) / 3.14159265f, 1.f, side_share);"}}};
  inline static const Fault CONE_OF_THE_WHOLE_LOBE = {"FAULT_HYBRID_SHEET_CONE_OF_THE_WHOLE_LOBE", {{"rt_path.hlsli", "side_share * dot(leaving_normal, direction) / 3.14159265f, 1.f, side_share);", "side_share * dot(leaving_normal, direction) / 3.14159265f, 1.f);"}}};
  inline static const Fault MOVED_WITH_ITS_OWN_SHARE = {"FAULT_HYBRID_SHEET_MOVED_WITH_ITS_OWN_SHARE", {{"rt_gi_bridge.hlsli", "      surface.transmittance = gi_today.transmittance;\n", ""}}};
  inline static const Fault MOVED_WITH_ITS_OWN_START = {"FAULT_HYBRID_SHEET_MOVED_WITH_ITS_OWN_START", {{"rt_gi_bridge.hlsli", "      surface.behind = gi_today.behind;\n", ""}}};

  // rt_gi_bridge.hlsli's cbuffer GiPass (rt_d3d12.hpp GiPass); the host's settings, RTXPT's, which test/tw_rt_gi part 0 holds against its source.
  struct GiPass {
    RTXDI_GITemporalResamplingParameters temporal = {.depthThreshold = 0.1f, .normalThreshold = 0.6f, .maxHistoryLength = 10, .enableFallbackSampling = 1, .biasCorrectionMode = RTXDI_GIBiasCorrectionMode::Basic, .maxReservoirAge = 50, .enablePermutationSampling = 1};
    RTXDI_GISpatialResamplingParameters spatial = {.depthThreshold = 0.1f, .normalThreshold = 0.5f, .numSamples = 2, .samplingRadius = 32.f, .biasCorrectionMode = RTXDI_GIBiasCorrectionMode::Basic};
    uint32_t block_row_pitch = 0;
    uint32_t array_pitch = 0;
    float boil_strength = 0.f;
    uint32_t roles = 0;
  };
  static constexpr uint32_t OFFSETS = 8192;

  // What the passes keep, from frame to frame.
  struct Kept {
    std::map<std::string, ComPtr<ID3D12Resource>> resources;
    RTXDI_ReservoirBufferParameters layout = {};
  };
  Kept Bind(Picture* picture) const {
    Kept kept = {.layout = rtxdi::CalculateReservoirBufferParameters(PICTURE_WIDTH, PICTURE_HEIGHT, rtxdi::CheckerboardMode::Off)};
    const auto texture = [&](const std::string& name, DXGI_FORMAT format) {
      kept.resources[name] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, format);
      picture->added[name] = {.resource = kept.resources[name].Get(), .format = format};
    };
    for (const std::string set : {"[0]", "[1]"}) {
      texture("surface_origins" + set, DXGI_FORMAT_R32G32B32A32_FLOAT);
      texture("reuse_samples" + set, DXGI_FORMAT_R32G32B32A32_FLOAT);
      texture("reuse_data" + set, DXGI_FORMAT_R32G32B32A32_UINT);
      texture("gi_surfaces" + set, DXGI_FORMAT_R32G32_UINT);
    }
    texture("surface_normal", DXGI_FORMAT_R32G32B32A32_FLOAT);
    texture("nrd_direction", DXGI_FORMAT_R32G32B32A32_FLOAT);
    texture("nrd_hit_distance", DXGI_FORMAT_R32_FLOAT);
    texture("guide_specular_albedo", DXGI_FORMAT_R8G8B8A8_UNORM);
    texture("sheet_seen", DXGI_FORMAT_R32G32B32A32_FLOAT);  // Record's
    const uint32_t reservoirs = kept.layout.reservoirArrayPitch * 2;
    kept.resources["gi_reservoirs"] = gpu_->Writable(uint64_t{reservoirs} * sizeof(RTXDI_PackedGIReservoir));
    picture->added["gi_reservoirs"] = {.resource = kept.resources["gi_reservoirs"].Get(), .elements = reservoirs, .stride = sizeof(RTXDI_PackedGIReservoir)};
    std::vector<uint8_t> pairs(size_t{OFFSETS} * 2);
    rtxdi::FillNeighborOffsetBuffer(pairs.data(), OFFSETS);
    std::vector<float> offsets;
    for (const uint8_t value : pairs) offsets.push_back(static_cast<float>(static_cast<int8_t>(value)) / 127.f);
    kept.resources["gi_offsets"] = gpu_->Writable(offsets.size() * 4);
    const ComPtr<ID3D12Resource> upload = gpu_->Upload(offsets.data(), offsets.size() * 4);
    gpu_->List()->CopyBufferRegion(kept.resources["gi_offsets"].Get(), 0, upload.Get(), 0, offsets.size() * 4);
    gpu_->Execute();  // a device that is gone fails the next pass
    picture->added["gi_offsets"] = {.resource = kept.resources["gi_offsets"].Get(), .format = DXGI_FORMAT_R32G32_FLOAT, .elements = OFFSETS};
    return kept;
  }

  bool HangLight(Picture* picture, const Light& at) const {
    if (at.far_front) {
      picture->ground_height = 1.5f;
    }
    if (at.from_eye) {
      picture->scene_eye = CameraOf(at.view, FRAMES - 1).eye;  // before the scene is built
    }
    if (!Hang(picture, {.view = at.view, .ground = at.ground, .paths_sky = at.paths_sky, .fault = at.fault})) return false;
    if (at.even) {
      picture->sky_cube = std::array<float, 6>{1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    }
    if (at.ground > 0.) {
      // The ground as Hang's: it sends its light and ends the path. The rays reach it wherever it is.
      picture->bounce_range = picture->sky_range = 5000.f;
      const std::string known = "    const uint known = KnownLight(position, normal, query.CommittedRayT(),";
      picture->changes.push_back({PATHS, known, std::format("    if (vertex == 0u) first_normal = normal;\n    radiance += throughput * {:.2f}f;\n    break;\n", at.ground) + known});
    }
    if (at.far_front) {
      picture->changes.push_back({PATHS, "BounceOrigin(start_place, normal, planar, view_projection[1], view_projection[3]), start_place);\n", "BounceOrigin(start_place, normal, planar, view_projection[1], view_projection[3]), start_place);\n    origin += normal * 2.f;\n"});
    }
    if (at.smoke_before) {
      picture->changes.push_back({PATHS, "smoke = SmokeOnWay(smoke_start, direction, way, smoke_light);", "smoke = (dot(smoke_start - positions[shown_pixel].xyz, surface_normal[id].xyz) > 1.f && dot(surface_normal[id].xyz, direction) < 0.f) ? 0.5f : 1.f;"});
    }
    return true;
  }
  // A line of the passes' own that writes what they work with at a texel (`sheet_seen`).
  static void Record(Picture* picture, const std::string& file, const std::string& line, const std::string& record) {
    picture->changes.push_back({PATHS, "static const float GI_SKY_DISTANCE = 50000.f;\n", "static const float GI_SKY_DISTANCE = 50000.f;\nRWTexture2D<float4> sheet_seen : register(u0, space9);\n"});
    picture->changes.push_back({file, line, record + line});
  }

  // A frame of the paths and, with the reuse, ReSTIR GI's three passes. `motion`: the game's.
  static bool Frame(Picture* picture, const Kept& kept, const Light& at, uint32_t number, uint32_t index, bool motion) {
    constexpr uint32_t PATH_REUSE = 1024;
    constexpr uint32_t PATH_REUSE_HISTORY = 2048;
    constexpr uint32_t PATH_REUSE_PARITY = 4096;
    constexpr uint32_t PATH_NRD = 268435456;
    // rt_reuse_bits.h: the arrays as ReSTIRGIContext gives them for a temporal and a spatial pass, the final ray, MIS and the bright spots' filter.
    constexpr uint32_t GI_TEMPORAL_INPUT = 1;
    constexpr uint32_t GI_SPATIAL_OUTPUT = 8;
    constexpr uint32_t GI_FINAL_INPUT = 16;
    constexpr uint32_t GI_FINAL_VISIBILITY = 32;
    constexpr uint32_t GI_FINAL_MIS = 64;
    constexpr uint32_t GI_OBJECT_MOTION = 128;
    constexpr uint32_t GI_FILTER_SHOWN = 256;
    constexpr uint32_t GI_OBJECT_DEPTH = 32768;
    const PictureCamera now = CameraOf(at.view, at.turns ? number : FRAMES - 1);
    const PictureCamera before = CameraOf(at.view, (at.turns && number != 0) ? number - 1 : (at.turns ? 0 : FRAMES - 1));
    const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = index, .eye = now.eye});
    picture->hybrid_flags = (at.reuse ? PATH_REUSE | ((number != 0) ? PATH_REUSE_HISTORY : 0u) | (((number & 1u) != 0) ? PATH_REUSE_PARITY : 0u) : 0u) | (at.nrd ? PATH_NRD : 0u);
    GiPass pass = {.block_row_pitch = kept.layout.reservoirBlockRowPitch, .array_pitch = kept.layout.reservoirArrayPitch, .roles = ((OFFSETS - 1) << 16) | GI_TEMPORAL_INPUT | GI_SPATIAL_OUTPUT | GI_FINAL_INPUT | GI_FINAL_VISIBILITY | GI_FINAL_MIS | GI_FILTER_SHOWN | (motion ? GI_OBJECT_MOTION | GI_OBJECT_DEPTH : 0u)};
    pass.temporal.uniformRandomNumber = rtxdi::JenkinsHash(index);
    if (at.ray_traced) {
      pass.temporal.biasCorrectionMode = pass.spatial.biasCorrectionMode = RTXDI_GIBiasCorrectionMode::Raytraced;
    }
    picture->more_constants["GiPass"] = BytesOf(pass);
    std::vector<std::string> paths = {"PATH_ONE_SAMPLE"};
    if (at.reuse) {
      paths.emplace_back("GI_RTXDI");
    }
    if (at.nrd) {
      paths.emplace_back("NRD_HIT_CLAMP");
    }
    const std::vector<std::string> bias = at.ray_traced ? std::vector<std::string>{"GI_BIAS_RAYTRACED"} : std::vector<std::string>{};
    bool ran = picture->Run("", {"PICTURE_GBUFFER"}, constants, now, before) && picture->Run("rt_path.cs_6_5.hlsl", paths, constants, now, before);
    if (at.reuse) {
      ran = ran && picture->Run("rt_gi_temporal.hlsl", bias, constants, now, before) && picture->Run("rt_gi_spatial.hlsl", bias, constants, now, before)
            && picture->Run("rt_gi_final.hlsl", at.nrd ? std::vector<std::string>{"NRD_SH"} : std::vector<std::string>{}, constants, now, before);
    }
    return ran;
  }
  // FRAMES of them from a new history, the card sliding before the last one as Light::slide says.
  bool Frames(Picture* picture, const Kept& kept, const Light& at, uint32_t seed) const {
    for (uint32_t number = 0; number < FRAMES; ++number) {
      const bool last = number + 1 == FRAMES;
      if (at.slide != Slide::NONE && (number == 0 || last) && !picture->SlideCard(last ? 0.f : static_cast<float>(-SLIDE))) return false;
      const bool told = last && at.slide == Slide::TOLD;
      if (told && !SetSlidMotion(picture, at, number)) return false;
      if (!Frame(picture, kept, at, number, first_index_ + (seed * 8) + number, told) || !picture->KeepPositions()) return false;
    }
    return true;
  }
  // Where the last frame showed what each pixel shows of the card, if that stood SLIDE metres to the left then.
  bool SetSlidMotion(Picture* picture, const Light& at, uint32_t number) const {
    const PictureCamera now = CameraOf(at.view, number);
    const PictureCamera before = CameraOf(at.view, number - 1);
    if (!picture->Run("", {"PICTURE_GBUFFER"}, MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 1, .eye = now.eye}), now, before)) return false;
    const std::vector<Row4> positions = picture->Positions();
    std::vector<Row4> motion(positions.size());
    for (size_t pixel = 0; pixel < motion.size(); ++pixel) {
      const Row4& place = positions[pixel];
      if (!(place[3] > 0.f)) continue;
      const std::array<double, 3> here = PixelOf(now, {place[0], place[1], place[2]});
      const std::array<double, 3> there = PixelOf(before, {place[0] - SLIDE, place[1], place[2]});
      motion[pixel] = {static_cast<float>(there[0] - here[0]), static_cast<float>(there[1] - here[1]), static_cast<float>(there[2] - here[2])};
    }
    return picture->SetMotion(motion);
  }

  // The card's two halves, without the tile whose normal is not the card's: 0 cloth, 1 solid, 2 neither.
  static std::vector<size_t> HalvesOf(Picture* picture) {
    std::vector<Row4> positions = picture->Positions();
    if (picture->scene_eye) {
      for (Row4& at : positions) {
        for (size_t axis = 0; axis < 3; ++axis) at[axis] += (*picture->scene_eye)[axis];
      }
    }
    std::vector<size_t> halves = TilesOf(positions);
    for (size_t& tile : halves) {
      if (tile == NO_TILE || tile == LEAF_TILE) {
        tile = 2;
      } else {
        tile = IsCloth(tile) ? 0 : 1;
      }
    }
    return halves;
  }
  static std::array<size_t, 3> CountOf(const std::vector<size_t>& halves) {
    std::array<size_t, 3> pixels = {};
    for (const size_t half : halves) ++pixels[half];
    return pixels;
  }

  static std::string TitleOf(const std::string& what, const Light& at) {
    return std::format("{}{}, {}{}{}{}{}{}{}{}{}{}", at.fault.name.empty() ? "" : at.fault.name + ": ", what, NameOf(at.view), NameOf(at.slide), OverGround({.ground = at.ground, .paths_sky = at.paths_sky}), at.even ? ", under an even sky" : "", at.from_eye ? ", from the camera's place" : "",
                       at.far_front ? ", a shape hidden before it" : "", at.smoke_before ? ", thin smoke before that" : "", at.turns ? "" : ", still", at.nrd ? ", for NRD" : "", !at.reuse ? ", without the reuse" : (at.ray_traced ? "" : ", Basic"));
  }

  // H-1. The bars: 1 % on cloth without the reuse and under the even sky, else 2 %; 0.2 % on the solid half, whose every path brings the same
  // light, so that only what the reuse takes from the cloth can move it.
  void SendsTheRightLight(const Light& at) const {
    const bool faulty = !at.fault.name.empty();
    const std::string title = TitleOf("H-1", at);
    Picture picture(gpu_, repository_, include_);
    if (!HangLight(&picture, at)) return Check(false, title + ": the scene");
    const Kept kept = Bind(&picture);
    const Setup setup = {.view = at.view, .ground = at.ground, .paths_sky = at.paths_sky};
    const std::array<double, 2> right = {at.even ? 1. : LightOn(setup, true).Both(), at.even ? 1. : LightOn(setup, false).Both()};
    const std::array<double, 2> limit = {(at.reuse && !at.even) ? 2. * LIMIT : LIMIT, 0.2 * LIMIT};
    std::vector<size_t> halves;
    std::array<size_t, 3> pixels = {};
    std::array<std::vector<double>, 2> light;
    const uint32_t most = faulty ? 8 : 256;
    uint32_t seeds = 0;
    while (seeds < most) {
      if (!Frames(&picture, kept, at, seeds)) return Check(false, title + ": the passes");
      if (seeds == 0) {
        halves = HalvesOf(&picture);
        pixels = CountOf(halves);
      }
      const std::vector<Row4> shown = picture.Bounce();
      std::array<double, 3> sums = {};
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) sums[halves[pixel]] += shown[pixel][1];
      for (size_t half = 0; half < 2; ++half) light[half].push_back((sums[half] / static_cast<double>(std::max<size_t>(pixels[half], 1))) + GamesAmbient(setup));
      ++seeds;
      if (faulty || seeds % 8 != 0) continue;
      if (MeanOf(light[0]).error <= limit[0] * right[0] / 6. && MeanOf(light[1]).error <= limit[1] * right[1] / 6.) break;
    }
    for (size_t half = 0; half < 2; ++half) {
      const Mean mean = MeanOf(light[half]);
      const double off = (mean.value / right[half]) - 1.;
      const double error = mean.error / right[half];
      const std::string text = std::format("{}, {}: {:.4f} for {:.4f}, {:+.2f} % +- {:.2f} (limit {}; {} pixels, {} times)", title, (half == 0) ? "cloth" : "the solid half", mean.value, right[half], 100. * off, 100. * error, 100. * limit[half], pixels[half], seeds);
      if (!faulty) {
        Check(pixels[half] >= 6000 && std::abs(off) <= limit[half] && error * 3. <= limit[half], text);
      } else if (half == 0) {
        Check(pixels[half] >= 6000 && std::abs(off) > 3. * (limit[half] + error), text);
      }
    }
  }

  // Pixels' light and the ways it came, each way x its light: what NRD's SH form holds of them (NRD.hlsli:1193-1206).
  struct Seen {
    double light = 0.;
    std::array<double, 3> ways = {};
  };
  // A seed's means over the two halves, from what the passes hand to NRD. False: a pass failed.
  bool SeenBySeed(Picture* picture, const Kept& kept, const Light& at, uint32_t seed, std::array<Seen, 2>* seen) const {
    if (!Frames(picture, kept, at, seed)) return false;
    const std::vector<size_t> halves = HalvesOf(picture);
    const std::array<size_t, 3> pixels = CountOf(halves);
    const std::vector<Row4> shown = picture->Bounce();
    const std::vector<Row4> directions = gpu_->ReadTexture<Row4>(kept.resources.at("nrd_direction").Get(), 16);
    *seen = {};
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (halves[pixel] > 1) continue;
      const double light = double{shown[pixel][1]} / static_cast<double>(pixels[halves[pixel]]);
      Seen& half = (*seen)[halves[pixel]];
      half.light += light;
      for (size_t axis = 0; axis < 3; ++axis) half.ways[axis] += light * directions[pixel][axis];
    }
    return true;
  }

  // H-2: under an even sky, where a side's light comes alike from every way: the solid half's mean way is 2 / 3 of its normal, and cloth's
  // (1 - 2 t) times that, its share t from behind with its own ways.
  void HandsNrdTheRaysOwnWay(const Light& at) const {
    const bool faulty = !at.fault.name.empty();
    const std::string title = TitleOf("H-2 the direction for NRD", at);
    Picture picture(gpu_, repository_, include_);
    if (!HangLight(&picture, at)) return Check(false, title + ": the scene");
    const Kept kept = Bind(&picture);
    const double front = (at.view == View::ABOVE) ? 1. : -1.;
    std::array<std::vector<double>, 2> along;  // the normal, a seed's mean
    for (uint32_t seed = 0; seed < 32; ++seed) {
      std::array<Seen, 2> seen;
      if (!SeenBySeed(&picture, kept, at, seed, &seen)) return Check(false, title + ": the passes");
      for (size_t half = 0; half < 2; ++half) along[half].push_back(front * seen[half].ways[1] / seen[half].light);
    }
    const Mean cloth = MeanOf(along[0]);
    const Mean solid = MeanOf(along[1]);
    const double right = (1. - (2. * through_share_)) * solid.value;
    const double off = (cloth.value - right) / solid.value;
    const double error = std::hypot(cloth.error, solid.error) / solid.value;
    const double limit = 2. * LIMIT;
    const std::string text = std::format("{}: along the normal {:.4f} on cloth for {:.4f}, {:.4f} on the solid half, {:+.2f} % of that +- {:.2f} (limit {})", title, cloth.value, right, solid.value, 100. * off, 100. * error, 100. * limit);
    if (!faulty) {
      Check(solid.value > 0.6 && std::abs(off) <= limit && error * 3. <= limit, text);
    } else {
      Check(std::abs(off) > 3. * (limit + error), text);
    }
  }

  // H-6: the cloth's light as the finish shows it (rt_nrd_finish_sh.hlsl): as NRD holds it, within 3 %; the solid half's through NVIDIA's
  // resolve [NV: NRD.hlsli NRD_SG_ResolveDiffuse]. From below, where most light comes from behind, that resolve left on for cloth must be
  // three times as far off.
  void ShowsClothUnresolved(const Light& at) const {
    const std::string title = TitleOf("H-6 cloth's light as NRD holds it", at);
    Picture picture(gpu_, repository_, include_);
    if (!HangLight(&picture, at)) return Check(false, title + ": the scene");
    const Kept kept = Bind(&picture);
    const Setup setup = {.view = at.view, .ground = at.ground, .paths_sky = at.paths_sky};
    constexpr uint32_t SEEDS = 32;
    std::array<Seen, 2> sum = {};
    std::vector<double> cloth;
    for (uint32_t seed = 0; seed < SEEDS; ++seed) {
      std::array<Seen, 2> seen;
      if (!SeenBySeed(&picture, kept, at, seed, &seen)) return Check(false, title + ": the passes");
      cloth.push_back(seen[0].light);
      for (size_t half = 0; half < 2; ++half) {
        sum[half].light += seen[half].light / SEEDS;
        for (size_t axis = 0; axis < 3; ++axis) sum[half].ways[axis] += seen[half].ways[axis] / SEEDS;
      }
    }
    const auto resolved = [&](const Seen& seen) {
      const double length = std::hypot(seen.ways[0], seen.ways[1], seen.ways[2]);
      const double d = std::sqrt(5. + (4. * ((at.view == View::ABOVE) ? 1. : -1.) * seen.ways[1] / length));
      return seen.light * std::max(3. / (1. - std::exp(-6.)) * std::exp(d - 3.) * (1. - std::exp(-2. * d)) / d, 1. / 3.14159265358979);
    };
    constexpr double SHOWN_LIMIT = 0.03;
    const double right = LightOn(setup, true).Both();
    const double shown = (sum[0].light / right) - 1.;
    const double fault = (resolved(sum[0]) / right) - 1.;
    const double error = MeanOf(cloth).error / right;
    Check(std::abs(shown) <= SHOWN_LIMIT && error * 3. <= SHOWN_LIMIT && (at.view == View::ABOVE || std::abs(fault) > 3. * SHOWN_LIMIT),
          std::format("{}: {:+.2f} % +- {:.2f} off the right light (limit {}); her resolve left on {:+.1f} %; the solid half through it {:+.1f} %", title, 100. * shown, 100. * error, 100. * SHOWN_LIMIT, 100. * fault,
                      100. * ((resolved(sum[1]) / LightOn(setup, false).Both()) - 1.)));
  }

  // H-3: what the first ray hands to the cone (rt_path.hlsli ScatteredCone), whose own form is NVIDIA's.
  void HasItsSidesCone(const Light& at) const {
    const bool faulty = !at.fault.name.empty();
    const std::string title = TitleOf("H-3 the first ray's cone", at);
    Picture picture(gpu_, repository_, include_);
    if (!HangLight(&picture, at)) return Check(false, title + ": the scene");
    picture.changes.push_back({PATHS, "#if defined(SHARC) || defined(PATH_FIREFLY) || defined(RT_HIT_MATERIALS)\n#define PATH_CONE\n", "static float2 cone_seen;\n#if 1\n#define PATH_CONE\n"});
    picture.changes.push_back({PATHS, "  cone.roughness += roughness;\n", "  cone.roughness += roughness;\n  cone_seen = float2(density, lobe_share);\n"});
    Record(&picture, PATHS, "  if (sky_kept) own_sky[sky_set][id] = float4(sky / samples", "#if defined(PATH_ONE_SAMPLE)\n  sheet_seen[id] = float4(cone_seen, dot(PixelNormal(shown_pixel, position), ray_direction), 1.f);\n#endif\n");
    const Kept kept = Bind(&picture);
    if (!Frame(&picture, kept, at, 0, first_index_, false)) return Check(false, title + ": the pass");
    const std::vector<size_t> halves = HalvesOf(&picture);
    const std::vector<Row4> seen = gpu_->ReadTexture<Row4>(kept.resources.at("sheet_seen").Get(), 16);
    std::array<size_t, 3> sides = {};  // cloth's in front, behind, the solid half's
    std::array<size_t, 3> off = {};
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (halves[pixel] == 2) continue;
      const bool behind = seen[pixel][2] < 0.f;
      const size_t side = (halves[pixel] == 1) ? 2 : (behind ? 1 : 0);
      const double share = (side == 2) ? 1. : (behind ? through_share_ : 1. - through_share_);
      ++sides[side];
      off[side] += (std::abs(seen[pixel][1] - share) <= 1e-5 && std::abs(seen[pixel][0] - (share * std::abs(seen[pixel][2]) / 3.14159265)) <= 1e-4) ? 0 : 1;
    }
    const double part = static_cast<double>(sides[1]) / static_cast<double>(std::max<size_t>(sides[0] + sides[1], 1));
    const std::string text = std::format("{}: wrong on {} of {} rays in front of cloth, {} of {} behind it ({:.3f} of them for {:.3f}), {} of {} on the solid half", title, off[0], sides[0], off[1], sides[1], part, through_share_, off[2], sides[2]);
    const bool enough = sides[0] >= 2000 && sides[1] >= 1000 && sides[2] >= 6000 && std::abs(part - through_share_) <= 0.03;
    // A ray along the surface has no density with either share.
    Check(enough && (faulty ? off[0] * 10 > sides[0] * 9 && off[1] * 10 > sides[1] * 9 : off == std::array<size_t, 3>{}), text);
  }

  // H-4: the game's motion says that the card slid, though it stood: last frame's half beside a pixel is the other one for a part of them.
  void MovesWithTodaysShare(const Light& at) const {
    const bool faulty = !at.fault.name.empty();
    const std::string title = TitleOf("H-4 a moved history", at);
    Picture picture(gpu_, repository_, include_);
    if (!HangLight(&picture, at)) return Check(false, title + ": the scene");
    // Which of the two shares was last frame's own: gi_surfaces' neighbour in surface_origins, w - 1, before the function changes it.
    picture.changes.push_back({GI, "  if (surface.place.w > 0.f) {  // last frame's surface\n", "  const float own_share = surface.transmittance;\n  const bool last_surface = surface.place.w > 0.f;\n  if (surface.place.w > 0.f) {  // last frame's surface\n"});
    Record(&picture, GI, "  const float3 to_sample = GiToSample(surface, sample_position);\n  const float sample_distance = length(to_sample);\n  return\n",
           "#if defined(GI_BIAS_RAYTRACED)\n  if (last_surface && gi_history_moved && own_share != gi_today.transmittance) sheet_seen[fade_pixel] = float4(surface.transmittance, gi_today.transmittance, distance(surface.behind, gi_today.behind), 1.f);\n#endif\n");
    const Kept kept = Bind(&picture);
    for (uint32_t number = 0; number < 2; ++number) {
      if ((number == 1 && !SetSlidMotion(&picture, at, number)) || !Frame(&picture, kept, at, number, first_index_ + number, number == 1) || !picture.KeepPositions()) return Check(false, title + ": the passes");
    }
    size_t asked = 0;
    size_t off = 0;
    for (const Row4& row : gpu_->ReadTexture<Row4>(kept.resources.at("sheet_seen").Get(), 16)) {
      if (row[3] == 0.f) continue;
      ++asked;
      off += (row[0] == row[1] && row[2] == 0.f) ? 0 : 1;
    }
    Check(asked >= 1000 && (faulty ? off == asked : off == 0), std::format("{}: {} of {} histories of the other half without today's share or start", title, off, asked));
  }

  // H-5. `marked`: a branch marked as a sheet, which must be seen.
  void KeepsTheOthers(const Light& at, bool marked) const {
    const std::string title = TitleOf(marked ? "PICTURE_BRANCH_MARKED: H-5" : "H-5", at);
    std::array<std::vector<uint32_t>, 2> words;
    for (size_t which = 0; which < 2; ++which) {
      Picture picture(gpu_, repository_, include_);
      if (!HangLight(&picture, at)) return Check(false, title + ": the scene");
      picture.more_defines = {"PICTURE_FLAT", "PICTURE_SHEETS=0"};
      if (marked && which == 0) {
        picture.more_defines.emplace_back("PICTURE_BRANCH_MARKED");
      }
      picture.module_defines.emplace_back(STRICT_DEFINE);
      if (which == 1) {
        picture.TakePassesOf(other_tree_);
      }
      const Kept kept = Bind(&picture);
      for (uint32_t number = 0; number < FRAMES; ++number) {
        if (!Frame(&picture, kept, at, number, first_index_ + number, false) || !picture.KeepPositions()) return Check(false, title + ": the passes");
        for (const std::vector<Row4>& texels : {picture.Bounce(), picture.OwnSky(), gpu_->ReadTexture<Row4>(kept.resources.at("nrd_direction").Get(), 16)}) {
          for (const Row4& texel : texels) {
            for (const float value : texel) words[which].push_back(std::bit_cast<uint32_t>(value));
          }
        }
        if (!at.reuse) continue;
        const std::vector<uint8_t> bytes = gpu_->ReadBuffer(kept.resources.at("gi_reservoirs").Get(), uint64_t{kept.layout.reservoirArrayPitch} * 2 * sizeof(RTXDI_PackedGIReservoir));
        const size_t first = words[which].size();
        words[which].resize(first + (bytes.size() / 4));
        std::memcpy(words[which].data() + first, bytes.data(), bytes.size());
      }
    }
    size_t off = 0;
    size_t filled = 0;
    for (size_t word = 0; word < words[0].size(); ++word) {
      off += (words[0][word] != words[1][word]) ? 1 : 0;
      filled += (words[1][word] != 0) ? 1 : 0;
    }
    Check(filled >= PICTURE_PIXELS && (marked ? off >= 2000 : off == 0), std::format("{}: {} of {} words have other bits than the other tree's ({} of its are not 0)", title, off, words[0].size(), filled));
  }
};

}  // namespace tw_rt_pt
