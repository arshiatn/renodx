/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Part slots: the sun's and the torches' light on a surface a ray met, by its own material, at a point (slots.hlsl): the module's bridge,
// the helper's own paths and the exact picture, each against the test's own value in doubles (tw_hit_value.hpp). A lone upright sheet, seen
// from either side in turn, three lamps on both sides of it.
//   lit      stone, stone with a shine, leaves (half open, whole, bent 50 degrees off their triangle) and cloth, the lamps and the sun at
//            once, plain and unified: 1 %. Planted: every ray from the front, light behind a sheet and the whole front, a leaf's side by
//            its shading normal, a try weighed without the material (the torch cells), the exact picture in the other form.
//            Also without a sun, its texel all 0, as at night. Planted: the exact picture asks for the sun's point there too (no number).
//   sun      a sun of 0.53 and of 2 degrees that the surface's own plane covers half, and three quarters of: 2 %. Planted: the angle
//            by the disk's middle; the sun's size not told.
//   close    a torch of the Game's Look 5 and 10 cm before a wall, its softness 0.25 m: its middle's light, for the share of its sphere's
//            seen points that stand before the wall: 2 %. Planted: a ray that starts inside the wall.
//   same     surfaces without a material of the game's: the module's first pass under the sun alone gives what the build without
//            materials gives, 0.5 %, and the helper's paths 0.1 %. Planted: the sun's own ray beside the one light a path takes; the base
//            colour a second time.
//   counted  three numbers a surface, whatever it is. Planted: two at a surface without a material.
//   budget   two polished plates face to face: a mirror's path goes on for the one bounce more of its budget, no further. Planted: the
//            budget not counted down (the plates take half of the light at each meeting, so a path ends).
//   probe    the light probe's first ray has the camera's cone, a pixel's, as wide as its way is long (5 cm, less beside an edge): at its
//            hit's texture 0.01 of a level. Planted: the cone of no path.
//   density  what the library is told of a draw's chance at polished stone and metal, 0.04 to 0.1 radians beside the mirror: that of a lobe of
//            roughness 0.04 there [NV: RTXDI FullSample RAB_Surface.hlsli:273-279], each direction 1 %. Planted: 0 for the mirror's part. No
//            picture shows that: from a mirror the library refuses a joint only where the next hit is near.
//   picked   the module's one light a surface against every light whole, all surfaces leaves: 0.5 % (LightsTest::RunHits).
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
#include "../../src/games/twattila/rt_material_forms.h"
#include "../tw_hit_value.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"

namespace tw_rt_pt {

// slots_room.hlsli's constants.
struct SlotsRoom {
  float base = 0.5f;
  float opacity = 1.f;
  uint32_t kind = MATERIAL_KIND_RIGID;
  uint32_t there = 1;
  float bent = 0.f;
  float diffuse = 0.5f;
  float f0 = 0.f;
  float roughness = 1.f;
  uint32_t record = 0;
  uint32_t unified = 0;
  uint32_t samples = 1;
  uint32_t padding = 0;
};
inline constexpr float LEAF_LIGHT = 0.38f;  // Light Through Leaves' default

// Every surface of `picture` has `room`'s material. `frame`: rt_hit_materials.hlsli HitFrame.
inline ComPtr<ID3D12Resource> GiveMaterial(Gpu* gpu, const std::string& repository, const SlotsRoom& room, Picture* picture) {
  std::string file = repository + "/test/tw_rt_pt/slots_room.hlsli";
  std::ranges::replace(file, '\\', '/');
  picture->module_defines = {"RT_HIT_MATERIALS", "HIT_MATERIAL_ROOM=\"" + file + "\""};
  picture->hits_room = BytesOf(room);
  std::array<float, 16> frame = {};
  frame[12] = LEAF_LIGHT;
  const ComPtr<ID3D12Resource> buffer = gpu->Upload(frame.data(), sizeof(frame));
  picture->added["hit_frame"] = {.resource = buffer.Get(), .elements = 1, .stride = sizeof(frame)};
  return buffer;
}

class SlotsTest {
 public:
  SlotsTest(Gpu* gpu, std::string repository, std::string include) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)) {}

  void Run() const {
    const Surface stone = {.name = "stone bent 35 degrees", .room = {.bent = 35.f}};
    const Surface shiny = {.name = "stone with a shine", .room = {.bent = 20.f, .f0 = 0.3f, .roughness = 0.45f}};
    const Surface leaf = {.name = "a leaf", .room = {.base = 0.3f, .kind = MATERIAL_KIND_LEAF, .diffuse = 0.3f}};
    const Surface open_leaf = {.name = "a half-open leaf bent 50 degrees", .room = {.base = 0.3f, .opacity = 0.5f, .kind = MATERIAL_KIND_LEAF, .bent = 50.f, .diffuse = 0.3f}};
    const Surface cloth = {.name = "cloth", .room = {.base = 0.8f, .diffuse = 0.8f, .record = RECORD_THIN}};
    const Surface bent_cloth = {.name = "cloth bent 35 degrees", .room = {.base = 0.8f, .bent = 35.f, .diffuse = 0.8f, .record = RECORD_THIN}};
    for (const Surface& surface : {stone, shiny, leaf, open_leaf, cloth, bent_cloth}) {
      for (const bool unified : {false, true}) Judge("lit", surface, {.unified = unified});
    }
    for (const Surface& surface : {leaf, cloth}) {
      Judge("lit", surface, {.unified = false, .cells = true});
      Judge("lit", surface, {.mutant = "MUTANT_SLOT_START_FRONT", .seen_by = BRIDGE | PATHS | EXACT});
      Judge("lit", surface, {.mutant = "MUTANT_SLOT_TRY_BARE", .seen_by = PATHS, .cells = true});
    }
    Judge("lit", cloth, {.mutant = "a sheet's front whole", .plant = {{"rt_material_slot.hlsli", "slot.front = base * (1.f - through);", "slot.front = base;"}}, .seen_by = BRIDGE | PATHS | EXACT});
    Judge("lit", open_leaf, {.mutant = "MUTANT_SLOT_LEAF_SIDE", .seen_by = BRIDGE | PATHS | EXACT});
    Judge("lit", shiny, {.unified = true, .mutant = "the exact picture in the other form", .other_form = true, .seen_by = EXACT});

    for (const Surface& surface : {shiny, leaf}) Judge("lit", surface, {.unified = true, .night = true});
    Judge("lit", leaf, {.unified = true, .mutant = "the sun's point without a sun", .plant = {{"rt_reference.hlsli", "  if (sun[uint2(0, 0)].w != 0.f) {  // without a sun its point has no direction", "  {"}, {"rt_reference.hlsli", "  if (toward_sun.w == 0.f) return 0.f;", ""}}, .seen_by = EXACT, .night = true});

    // The sun's middle this many of its radii above the plane of the side it lights.
    for (const float degrees : {0.53f, 2.f}) {
      for (const float above : {0.f, 0.5f}) Judge("sun", SQUARE, {.unified = true, .sun_degrees = degrees, .sun_above = above});
    }
    Judge("sun", SQUARE, {.unified = true, .mutant = "MUTANT_SLOT_SUN_CENTRE", .seen_by = BRIDGE | PATHS, .sun_degrees = 2.f});
    Judge("sun", SQUARE, {.unified = true, .mutant = "the sun's size not told", .seen_by = BRIDGE | PATHS | EXACT, .sun_degrees = 2.f, .sun_told = false});

    for (const float before : {0.05f, 0.1f}) Judge("close", SQUARE, {.unified = true, .torch_before = before});
    Judge("close", SQUARE, {.unified = true, .mutant = "MUTANT_SLOT_SOLID_BEHIND", .seen_by = BRIDGE, .torch_before = 0.05f});

    SameWithoutMaterials();
    for (const std::string mutant : {"", "MUTANT_SLOT_NUMBERS"}) CountsNumbers(mutant);
    KeepsItsBudget();
    for (const std::string mutant : {"", "MUTANT_SLOT_MIRROR_DENSITY_0"}) {
      for (const float diffuse : {0.3f, 0.f}) TellsAMirrorsDensity({.base = 0.8f, .diffuse = diffuse, .f0 = 0.5f, .roughness = 0.f, .unified = 1}, mutant);
    }
    ProbesWithTheCamerasCone({});
    ProbesWithTheCamerasCone({{"rt_path.hlsli", "  path_start = CameraCone();", "  const PathCone no_path = {1.f, 1.f, 0.f, 1.f};\n  path_start = no_path;"}});
  }

 private:
  using Vector = tw_hit::Vector;
  static constexpr uint32_t RECORD_THIN = 2;  // rt_scene.hlsli
  static constexpr uint32_t BRIDGE = 1;
  static constexpr uint32_t PATHS = 2;
  static constexpr uint32_t EXACT = 4;
  static constexpr float TORCH_SIZE = 0.25f;
  static constexpr size_t ROWS = 4;  // a pixel's

  struct Surface {
    std::string name;
    SlotsRoom room;  // `bent` in degrees
  };
  inline static const Surface SQUARE = {.name = "a wall", .room = {}};
  struct Light {
    bool unified = false;
    std::string mutant;  // a define, or what `plant` or the switches do
    std::vector<Planted> plant;
    bool other_form = false;  // expected: the other form's light
    uint32_t seen_by = 0;     // who must be off with the fault
    bool cells = false;       // the paths pick a torch by RTXDI's cells
    float sun_degrees = 0.f;  // over 0: the sun alone
    float sun_above = 0.f;
    bool sun_told = true;
    float torch_before = 0.f;  // metres; over 0: one torch alone
    bool night = false;        // no sun
  };

  // Whether a ray along `light` leaves the surface on the side its material is lit from: a leaf by its triangle, a sheet by its shading
  // normal; else it meets its own triangle.
  static bool Leaves(const tw_hit::Hit& hit, const Vector& light) {
    const double by_face = tw_hit::Dot(hit.face, light);
    const double by_normal = tw_hit::Dot(hit.normal, light);
    if (hit.kind == tw_hit::Hit::LEAF) return true;
    return (hit.kind == tw_hit::Hit::SHEET) ? (by_face > 0.) == (by_normal > 0.) : (by_face > 0. && by_normal > 0.);
  }
  // The sum of `each` over 64 x 64 directions of a cone round `axis`, in rings of one size: by height (a sphere's) or by the square of the
  // sine's tangent (a disk's), `most` the outermost ring's.
  template <typename Each>
  static double Around(const Vector& axis, double most, bool disk, const Each& each) {
    constexpr int STEPS = 64;
    const tw_hit::Around frame(axis);
    double sum = 0.;
    for (int ring = 0; ring < STEPS; ++ring) {
      const double part = (ring + 0.5) / STEPS;
      const double tangent = disk ? most * std::sqrt(part) : std::sqrt((1. / ((1. - (part * most)) * (1. - (part * most)))) - 1.);
      for (int step = 0; step < STEPS; ++step) {
        const double angle = 2. * tw_hit::PI * (step + 0.5) / STEPS;
        sum += each(tw_hit::Unit(tw_hit::Sum(frame.axis, tw_hit::Sum(tw_hit::Scaled(frame.tangent, tangent * std::cos(angle)), tw_hit::Scaled(frame.bitangent, tangent * std::sin(angle))))));
      }
    }
    return sum / (STEPS * STEPS);
  }

  void Judge(const std::string& row, const Surface& surface, const Light& light) const {
    const bool by_sun = light.sun_degrees > 0.f;
    const bool by_torch = light.torch_before > 0.f;
    const std::string test = std::format("Slots, {}, {}{}{}{}", row, surface.name, light.unified ? ", unified" : ", plain", light.cells ? ", the torch cells" : "",
                                         by_sun ? std::format(", a sun of {} degrees {} radii above its plane", light.sun_degrees, light.sun_above) : by_torch ? std::format(", a torch {} m before it", light.torch_before) : light.night ? ", no sun" : "");
    Picture picture(gpu_, repository_, include_);
    picture.sky_cube = std::array<float, 6>{};
    picture.lamp_colours.fill({6.f, 6.f, 6.f, 0.f});
    picture.sun_light = {3.f, 3.f, 3.f, 1.f};
    picture.torch_cells = light.cells;
    picture.sun_up = !by_torch && !light.night;
    picture.lamps_lit = !by_sun;
    if (light.night) picture.sun_direction = {};
    if (by_sun) {
      const float up = std::tan(light.sun_degrees * std::numbers::pi_v<float> / 180.f) * light.sun_above;
      const float whole = std::sqrt(1.f + (up * up));
      picture.sun_direction = {up / whole, 0.8f / whole, 0.6f / whole};
      picture.LightWithSoftSun(light.sun_told ? light.sun_degrees : 0.f);
    }
    if (by_torch) {
      picture.lamp_shift = {6.f + light.torch_before, -1.9f, -4.f};  // the first at (`torch_before`, 0.6, 2)
      picture.lamp_power = {1.f, 0.f, 0.f};
      picture.SizeLamps(TORCH_SIZE);
    }
    SlotsRoom room = surface.room;
    room.bent *= std::numbers::pi_v<float> / 180.f;
    room.unified = light.unified ? 1 : 0;
    room.samples = 16;
    const ComPtr<ID3D12Resource> frame = GiveMaterial(gpu_, repository_, room, &picture);
    if (light.mutant.starts_with("MUTANT_")) picture.module_defines.push_back(light.mutant);
    gpu_->planted = light.plant;
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 3.3, -0.12);
    std::vector<std::array<double, 3>> frames;
    std::vector<Row4> rows;
    bool ran = picture.CreateLoneSheet();
    for (uint32_t index = 1; ran && index <= 16; ++index) {
      ran = Run(&picture, "slots.hlsl", {"SLOTS_LIGHT"}, camera, index);
      if (!ran) break;
      rows = picture.Rows(PICTURE_PIXELS * ROWS);
      frames.push_back({});
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        for (size_t who = 0; who < 3; ++who) frames.back()[who] += Judged(rows[pixel * ROWS], light) ? rows[(pixel * ROWS) + 1][who] : 0.f;
      }
    }
    const bool planted = std::ranges::all_of(gpu_->planted, [](const Planted& plant) { return plant.found == 1; });
    gpu_->planted.clear();
    if (!ran || !planted) return Check(false, test + (ran ? ": the planted text is not there once" : ": the pass"));

    const std::array<Row4, 3> lamps = picture.LampPlaces();
    const double sun_edge = std::tan(light.sun_degrees * tw_hit::PI / 180.);
    const Vector to_sun = light.night ? Vector{0., 1., 0.} : tw_hit::Unit({picture.sun_direction[0], picture.sun_direction[1], picture.sun_direction[2]});
    double known = 0.;
    size_t points = 0;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const Row4& at = rows[pixel * ROWS];
      const Row4& arriving = rows[(pixel * ROWS) + 2];
      if (!Judged(at, light)) continue;
      ++points;
      tw_hit::Hit hit = {.kind = (room.record == RECORD_THIN) ? tw_hit::Hit::SHEET : (room.kind == MATERIAL_KIND_LEAF) ? tw_hit::Hit::LEAF : tw_hit::Hit::SOLID,
                         .base = {room.base, room.base, room.base},
                         .opacity = room.opacity,
                         .leaf_light = LEAF_LIGHT,
                         .with_shine = light.unified != light.other_form,
                         .roughness = room.roughness,
                         .f0 = {room.f0, room.f0, room.f0}};
      hit.face = {at[1], 0., 0.};
      hit.normal = {at[1] * std::cos(double{room.bent}), std::sin(double{room.bent}), 0.};
      hit.view = tw_hit::Unit({at[1], 0.35, 0.25});
      const auto sent = [&hit](const Vector& direction) { return Leaves(hit, direction) ? tw_hit::PI * hit.Value(direction) : 0.; };
      if (!by_torch) known += arriving[3] * (by_sun ? Around(to_sun, sun_edge, true, sent) : sent(to_sun));
      for (size_t lamp = 0; lamp < lamps.size() && !by_sun; ++lamp) {
        if (arriving[lamp] <= 0.f) continue;
        const Vector way = {lamps[lamp][0], double{lamps[lamp][1]} - at[2], double{lamps[lamp][2]} - at[3]};
        if (by_torch) {
          // The torch's middle gives the light, a point of the sphere that is seen from here the ray.
          const double most = 1. - std::sqrt(1. - (TORCH_SIZE * TORCH_SIZE / tw_hit::Dot(way, way)));
          known += arriving[lamp] * tw_hit::PI * hit.Value(tw_hit::Unit(way)) * Around(way, most, false, [&hit](const Vector& direction) { return (tw_hit::Dot(hit.face, direction) > 0.) ? 1. : 0.; });
        } else {
          known += arriving[lamp] * sent(tw_hit::Unit(way));
        }
      }
    }
    const double limit = (by_sun || by_torch) ? 0.02 : 0.01;
    constexpr std::array NAMES = {"the module's bridge", "the helper's paths", "the exact picture"};
    for (size_t who = 0; who < NAMES.size(); ++who) {
      if (by_torch && who != 0) continue;  // the paths without the light cache and the exact picture send the ray to a torch's middle
      if (light.seen_by != 0 && (light.seen_by & (1u << who)) == 0) continue;
      std::vector<double> shares;
      for (const auto& sums : frames) shares.push_back(sums[who] / known);
      const Mean mean = MeanOf(shares);
      const std::string text = std::format("{}, {}: {:.4f} of the known light +- {:.4f} (limit {}, {} points)", test, NAMES[who], mean.value, mean.error, limit, points);
      if (light.seen_by == 0) {
        Check(points >= 500 && known > 0. && std::abs(mean.value - 1.) <= limit && 3. * mean.error <= limit, text);
      } else {
        Check(points >= 500 && known > 0. && (light.night ? std::isnan(mean.value) : std::abs(mean.value - 1.) > limit + (3. * mean.error)), std::format("{} is seen: {}", light.mutant, text));
      }
    }
  }
  // Beside a close torch: the side it lights, from outside its sphere up to 1 m on.
  static bool Judged(const Row4& at, const Light& light) {
    if (at[0] == 0.f) return false;
    if (light.torch_before == 0.f) return true;
    const float across = std::hypot(at[2] - 0.6f, at[3] - 2.f);
    return at[1] > 0.f && across > TORCH_SIZE + 0.05f && across < 1.f;
  }

  bool Run(Picture* picture, const std::string& file, std::vector<std::string> defines, const PictureCamera& camera, uint32_t index) const {
    twattila::dlaa_helper::PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = index, .bounces = 1, .reconstructed = true, .eye = camera.eye, .previous_eye = camera.eye, .second_previous_eye = camera.eye, .arm = twattila::dlaa_helper::PtArm::INITIAL_ONLY};
    frame.mirror_bounces = 1;
    const twattila::dlaa_helper::PtConstants constants = twattila::dlaa_helper::MakePtConstants(frame);
    const std::string own = file.starts_with("rt_") || file.empty() ? file : "..\\..\\..\\..\\test\\tw_rt_pt\\" + file;
    return picture->Run(own, std::move(defines), constants, camera, camera);
  }

  // The light of whole passes, summed over the picture. Below 0: a pass failed.
  double WholeLight(bool module, bool materials, const std::string& mutant, const std::vector<Planted>& plant) const {
    Picture picture(gpu_, repository_, include_);
    picture.sky_cube = std::array<float, 6>{};
    picture.lamps_lit = false;
    picture.LightWithSoftSun(0.53f);
    ComPtr<ID3D12Resource> frame;
    if (materials) frame = GiveMaterial(gpu_, repository_, {.there = 0}, &picture);
    if (!mutant.empty()) picture.module_defines.push_back(mutant);
    gpu_->planted = plant;
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    double sum = 0.;
    bool ran = picture.Create() && Run(&picture, "", {"PICTURE_GBUFFER"}, camera, 1);
    for (uint32_t index = 1; ran && index <= 32; ++index) {
      if (module) {
        ran = Run(&picture, "rt_pt_initial.hlsl", {}, camera, index) && Run(&picture, "", {"PICTURE_STORED"}, camera, index);
      } else {
        ran = Run(&picture, "slots.hlsl", {"SLOTS_PATH"}, camera, index);
      }
      if (!ran) break;
      const std::vector<Row4> rows = picture.Rows(PICTURE_PIXELS * (module ? 1 : ROWS));
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const Row4& row = rows[pixel * (module ? 1 : ROWS)];
        sum += double{row[0]} + row[1] + row[2];
      }
    }
    ran = ran && std::ranges::all_of(gpu_->planted, [](const Planted& planted) { return planted.found == 1; });
    gpu_->planted.clear();
    return ran ? sum : -1.;
  }
  void SameWithoutMaterials() const {
    const std::vector<Planted> twice = {{"rt_rtxdi_pt_bridge.hlsli", "      PtPickLight(ctx, surface,",
                                         "      {\n"
                                         "        RTXDI_DIReservoir own_sun = RTXDI_EmptyDIReservoir();\n"
                                         "        const float2 own_uv = RTXDI_RandomlySelectLocalLightUV(random.initialRandomSamplerState);\n"
                                         "        RTXDI_StreamSample(own_sun, PT_SUN_LIGHT, own_uv, 0.f, PtTryTarget(PT_SUN_LIGHT, surface, own_uv), 1.f);\n"
                                         "        RTXDI_FinalizeResampling(own_sun, 1.f, 1.f);\n"
                                         "        PtSampleLight(ctx, surface, own_sun, suffix_left, random.initialRandomSamplerState);\n"
                                         "      }\n"
                                         "      PtPickLight(ctx, surface,"}};
    for (const bool module : {true, false}) {
      const double before = WholeLight(module, false, "", {});
      const double after = WholeLight(module, true, "", {});
      const double fault = module ? WholeLight(true, true, "", twice) : WholeLight(false, true, "MUTANT_SLOT_ALBEDO_LEFT", {});
      const double limit = module ? 0.005 : 0.001;
      const std::string test = std::format("Slots, same, {}", module ? "the module's first pass under the sun" : "the helper's paths under the sun");
      Check(before > 0. && after >= 0. && std::abs((after / before) - 1.) <= limit, std::format("{}: {:.6f} of the light without the materials' code (limit {})", test, after / before, limit));
      Check(before > 0. && fault >= 0. && std::abs((fault / before) - 1.) > 10. * limit, std::format("{} is seen: {}: {:.4f}", module ? "the sun's own ray beside the pick" : "MUTANT_SLOT_ALBEDO_LEFT", test, fault / before));
    }
  }

  // Every surface of every path takes three numbers, with a material or without (leaf.hlsl LEAF_NUMBERS).
  void CountsNumbers(const std::string& mutant) const {
    for (const uint32_t there : {0u, 1u}) {
      if (there != 0 && !mutant.empty()) continue;
      Picture picture(gpu_, repository_, include_);
      const ComPtr<ID3D12Resource> frame = GiveMaterial(gpu_, repository_, {.kind = MATERIAL_KIND_LEAF, .there = there}, &picture);
      if (!mutant.empty()) picture.module_defines.push_back(mutant);
      const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
      if (!picture.Create() || !Run(&picture, "", {"PICTURE_GBUFFER"}, camera, 1) || !Run(&picture, "leaf.hlsl", {"LEAF_NUMBERS"}, camera, 100)) return Check(false, "Slots, counted: the pass");
      const std::vector<Row4> rows = picture.Rows(PICTURE_PIXELS * ROWS);
      size_t longer = 0;
      size_t off = 0;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const Row4& row = rows[pixel * ROWS];
        if (row[0] == 0.f || row[1] < 2.f) continue;  // the first surface is the picture's
        ++longer;
        off += (row[2] != 4.f + (3.f * row[1])) ? 1 : 0;
      }
      const std::string text = std::format("Slots, counted, surfaces with{} a material: {} of {} paths that left two surfaces did not take 4 and three numbers a surface", there != 0 ? "" : "out", off, longer);
      if (mutant.empty()) {
        Check(longer >= 2'000 && off == 0, text);
      } else {
        Check(longer >= 2'000 && off * 2 >= longer, std::format("{} is seen: {}", mutant, text));
      }
    }
  }

  // The most surfaces a path between the plates left. 0: a pass failed.
  float MostSurfaces(const SlotsRoom& room, const std::string& mutant) const {
    Picture picture(gpu_, repository_, include_);
    const ComPtr<ID3D12Resource> frame = GiveMaterial(gpu_, repository_, room, &picture);
    if (!mutant.empty()) picture.module_defines.push_back(mutant);
    const PictureCamera camera = PictureCameraAt({0., 1.5, 0.}, 0., -0.6);
    if (!picture.CreateFarCorners(false) || !Run(&picture, "", {"PICTURE_GBUFFER"}, camera, 1)) return 0.f;
    float most = 0.f;
    for (uint32_t index = 1; index <= 4; ++index) {
      if (!Run(&picture, "leaf.hlsl", {"LEAF_NUMBERS"}, camera, index)) return 0.f;
      const std::vector<Row4> rows = picture.Rows(PICTURE_PIXELS * ROWS);
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) most = std::max(most, rows[pixel * ROWS][1]);
    }
    return most;
  }
  void KeepsItsBudget() const {
    const SlotsRoom polished = {.diffuse = 0.f, .f0 = 0.5f, .roughness = 0.f};
    const float rough = MostSurfaces({.base = 0.9f, .diffuse = 0.9f}, "");
    const float kept = MostSurfaces(polished, "");
    const float endless = MostSurfaces(polished, "MUTANT_SLOT_MIRROR_ENDLESS");
    Check(rough >= 2.f && kept == rough + 1.f, std::format("Slots, budget: a path between polished plates leaves at most {} surfaces, between rough ones {}", kept, rough));
    Check(rough >= 2.f && endless > rough + 1.f, std::format("MUTANT_SLOT_MIRROR_ENDLESS is seen: Slots, budget: {} surfaces", endless));
  }

  void TellsAMirrorsDensity(const SlotsRoom& room, const std::string& mutant) const {
    const std::string test = std::format("Slots, density, polished {}", (room.diffuse > 0.f) ? "stone" : "metal");
    Picture picture(gpu_, repository_, include_);
    const ComPtr<ID3D12Resource> frame = GiveMaterial(gpu_, repository_, room, &picture);
    if (!mutant.empty()) picture.module_defines.push_back(mutant);
    if (!picture.CreateLoneSheet() || !Run(&picture, "slots.hlsl", {"SLOTS_DENSITY"}, PictureCameraAt({-2., 3.1, -9.}, 3.3, -0.12), 1)) return Check(false, test + ": the pass");
    const tw_hit::Hit hit = {.f0 = {room.f0, room.f0, room.f0}};
    const Vector view = tw_hit::Unit({1., 0.6, 0.});  // the surface's normal is x
    const double matte = room.diffuse / (room.diffuse + tw_hit::Hit::Luminance(hit.Fresnel(view[0])));
    constexpr double ALPHA_SQUARED = 0.0016 * 0.0016;
    const std::vector<Row4> rows = picture.Rows(PICTURE_PIXELS * ROWS);
    size_t points = 0;
    double least = 1e9;
    double most = 0.;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const Row4& told = rows[pixel * ROWS];
      const Row4& along = rows[(pixel * ROWS) + 1];
      if (told[0] == 0.f) continue;
      ++points;
      const Vector light = tw_hit::Unit({along[0], along[1], along[2]});
      const Vector half = tw_hit::Unit(tw_hit::Sum(view, light));
      const double sine_squared = (half[1] * half[1]) + (half[2] * half[2]);
      const double base = sine_squared + (ALPHA_SQUARED * (1. - sine_squared));
      // The facets' own share x the chance of a visible one: at this roughness no facet hides another.
      const double known = (matte * light[0] / tw_hit::PI) + ((1. - matte) * ALPHA_SQUARED / (tw_hit::PI * base * base) / (4. * view[0]));
      const double off = std::abs((told[1] / known) - 1.);
      least = std::min(least, off);
      most = std::max(most, off);
    }
    const std::string text = std::format("{}: {:.4f} to {:.4f} of the known chance off ({} directions, limit 0.01)", test, least, most, points);
    if (mutant.empty()) return Check(points == PICTURE_PIXELS && most <= 0.01, text);
    Check(points == PICTURE_PIXELS && least >= 0.05, std::format("{} is seen: {}", mutant, text));
  }

  void ProbesWithTheCamerasCone(const std::vector<Planted>& plant) const {
    Picture picture(gpu_, repository_, include_);
    const ComPtr<ID3D12Resource> frame = GiveMaterial(gpu_, repository_, {}, &picture);
    picture.probe_mode = 2u | (1u << 8);  // rt_path.hlsli ProbeTexel: a mode whose rays go to the texel's own surface, one of them
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    if (!picture.Create() || !Run(&picture, "", {"PICTURE_GBUFFER"}, camera, 1)) return Check(false, "Slots, probe: the scene");
    gpu_->planted = plant;
    const bool ran = Run(&picture, "slots.hlsl", {"SLOTS_PROBE", "PATH_PROBE"}, camera, 1);
    const bool planted = std::ranges::all_of(gpu_->planted, [](const Planted& one) { return one.found == 1; });
    gpu_->planted.clear();
    if (!ran || !planted) return Check(false, "Slots, probe: the pass");
    const Row4& up = camera.registers[1];
    const double angle = std::atan(2. / (std::sqrt((up[0] * up[0]) + (up[1] * up[1]) + (up[2] * up[2])) * PICTURE_HEIGHT));
    const std::vector<Row4> rows = picture.Rows(PICTURE_PIXELS * ROWS);
    size_t judged = 0;
    size_t sooner = 0;
    size_t lost = 0;
    size_t far_off = 0;
    size_t off = 0;
    double worst = 0.;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const Row4& row = rows[pixel * ROWS];
      if (!(row[1] > 0.f)) continue;  // the sky
      if (row[1] > 30.f) {
        ++far_off;
        continue;
      }
      if (!(row[0] >= 0.f)) {
        ++lost;
        continue;
      }
      // The ray leaves 5 cm over the pixel's surface, straight at it. Beside an edge it meets the next wall sooner, that much nearer its start.
      const double way = std::max(0.05 - row[2], 1e-6);
      const double levels = std::abs(std::log2(std::max(double{row[0]}, 1e-12) / (angle * way)));
      ++judged;
      sooner += (way < 0.0495) ? 1 : 0;
      off += (levels <= 0.01) ? 0 : 1;
      worst = std::max(worst, levels);
    }
    const std::string text = std::format("Slots, probe: {} of {} first hits read their texture at another level than the camera's cone, at most {:.4f} off ({} met another wall sooner; left out: {} met nothing, {} past 30 m)", off, judged, worst, sooner, lost, far_off);
    Check(judged >= 5'000 && lost == 0 && (plant.empty() ? off == 0 : off == judged), plant.empty() ? text : "the cone of no path is seen: " + text);
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
};

}  // namespace tw_rt_pt
