/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The part `water_way` (R-2386): light that goes straight through water on its way (rt_water_way.hlsli), in the Light Bounce's own paths, whole
// reflections, ReSTIR PT and the exact picture.
// NVIDIA room: none asks this. Looked at: RTXPT's room-glass-sphere and transparent-machines, Khronos' AttenuationTest, CompareVolume,
// CompareTransmission and IORTestGrid, Falcor's nested_dielectrics: closed glass bodies seen by the camera, whose colour is taken on every way. Here an
// open sheet lies between two surfaces, and the game's two laws take the colour once. RTX Remix has the straight way (a437ee8
// integrator_indirect.slangh:236) and ships no room for it. So: a sky of 1 everywhere, a white bed, level sheets, and what is left worked out in doubles.
//   W-1 single ways at 0, 45 and 75 degrees: from above to a bed 1 m down by the river's law (.630, .603, .466 of 1 at F0 0) and the sea's (.700,
//       .604, .252); up from the bed without the colour; from bed to bed under a sheet with it; beside the water nothing; two sheets 5 cm apart as one.
//   W-2 a bed under a sheet gets .8095 (F0 .15) or .9333 (.02) of the sky: the first ray's sky.
//   (W-2 and W-3 with ReSTIR PT too: without reuse, with the history and the neighbours, with the sky by its own picks. W-2 also with the sky that the
//   direct light's memory brings in the paths' place, rt_di_shade.hlsl StoreSky, by the ray of a surface without a memory: the water stands behind both.)
//   W-3 a plate high over the bed gets what comes up through the sheet from a bed lit through it: the parts between, and the sky behind a hit.
//   W-4 haze over water that lets nothing through sends its own light whole.
//   W-5 a hit without a material behind a crossing takes the picture's mean colour in a mirror, not the pixel's that shows the water there.
//   W-6 a mirror's ray from the water's own pixel does not meet the sheet, 2 cm over it; the planted one's sky is dimmed by it.
//   W-7 without water in the frame's words every byte is as without a sheet.
// And the part `water_bent`: water as a surface of the path, which mirrors or bends it (rt_water_way.hlsli WaterDraw), in ReSTIR PT and the exact picture.
//   V-1 single crossings from above at 0, 45 and 75 degrees and from below at 30, 48 and 60 (all of it mirrored from 48.6): the share by the number where
//       the way turns from mirrored to bent, the angle, and the loss behind it at 10,000 places of the sheet.
//   V-2 a black bed under a sheet gets what the first ray brings of an even sky: .5253 (F0 .02) or .4556 (.15) [RTXPT PathTracer.hlsli HandleMiss: whole
//       behind a crossing], a white one with 8 bounces all of it, two sheets 5 cm apart the same as one.
//   V-3 the plate over the bed: what the water mirrors, and the bed's light by both crossings and the loss of the bent way; at one bounce, at eight and
//       without an end.
//   V-4 a shiny bed under water, its two skies of different strength: as the exact picture's.
// The planted faults stand beside what they must miss, by three times its limit.

#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "../tw_haze_curve.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./sky_map.hpp"
#include "./temporal.hpp"

#include "../tw_fog_of_war.hpp"

namespace tw_rt_pt {

// rt_hit_materials.hlsli's HIT_CONSTANT_WATER_*.
struct WayWater {
  const char* name = "clear water";
  float f0 = 0.15f;
  std::array<double, 3> colour = {1., 1., 1.};  // what is left a metre
  double way = -1.;                             // a river's: what a metre of the way leaves; under 0: a sea, whose colour goes by the way
  bool shroud = false;                          // under the campaign's fog of war (tw_fog_of_war.hpp)
  double Seen() const { return shroud ? tw_fog_of_war::Left() : 1.; }
};

// Every surface of `picture` matte and of `land`'s colours, water_room.hlsli's (`shiny_bed`: what lies under its height shines too), its sheets
// `water`. `told`: the frame's words name the sheets. `kept` holds the buffers. Back come the HitFrame and each record's word.
struct WaterTables {
  std::array<uint32_t, 16> frame = {};                 // rt_hit_materials.hlsli HitFrame
  std::array<std::array<uint32_t, 2>, 64> words = {};  // by record: the box's is the water's
};
inline WaterTables GiveWater(Gpu* gpu, const std::string& repository, const WayWater& water, const std::array<float, 3>& land, bool shiny_bed, bool told, Picture* picture,
                             std::vector<ComPtr<ID3D12Resource>>* kept) {
  std::string file = repository + "/test/tw_rt_pt/water_room.hlsli";
  std::ranges::replace(file, '\\', '/');
  picture->module_defines = {"RT_HIT_MATERIALS", "HIT_MATERIAL_ROOM=\"" + file + "\""};
  picture->hits_room = BytesOf(std::array<float, 4>{land[0], land[1], land[2], shiny_bed ? 1.f : 0.f});
  WaterTables tables;
  tables.frame[14] = UINT32_MAX;
  if (told && !picture->water_heights.empty()) {
    tables.frame[14] = std::bit_cast<uint32_t>(picture->water_heights.front()) | 0x80000000u;
    tables.frame[15] = std::bit_cast<uint32_t>(picture->water_heights.back()) | 0x80000000u;
  }
  std::array<std::array<uint32_t, 32>, 2> surfaces = {};  // HitSurface; 1: the water's
  const auto word = [](double value) { return std::bit_cast<uint32_t>(static_cast<float>(value)); };
  surfaces[1][8] = word(water.f0);
  for (size_t channel = 0; channel < 3; ++channel) surfaces[1][9 + channel] = word(-std::log(water.colour[channel]));
  surfaces[1][12] = word((water.way < 0.) ? -1. : -std::log(water.way));
  tables.words[1][0] = 1;
  const auto give = [&](const char* name, const auto& rows) {
    kept->push_back(gpu->Upload(rows.data(), sizeof(rows)));
    picture->added[name] = {.resource = kept->back().Get(), .elements = static_cast<UINT>(rows.size()), .stride = sizeof(rows[0])};
  };
  give("hit_frame", std::array{tables.frame});
  give("hit_surfaces", surfaces);
  give("hit_words", tables.words);
  return tables;
}

class WaterWayTest {
 public:
  void RunBent() {
    environment_ = gpu_->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    const std::vector<std::array<uint16_t, 4>> twos(16, {0x4000, 0x4000, 0x4000, 0x3C00});
    for (uint32_t side = 0; side < 6; ++side) gpu_->Fill(environment_.Get(), side, twos.data(), 8);
    if (!gpu_->Execute()) return Check(false, "Bent water: the cube");
    bent_ = true;
    for (const Water& water : {RIVER, SEA}) SingleCrossings(water, std::nullopt);
    SingleCrossings(RIVER, Mutant("MUTANT_WATER_OWN_WAY"));
    SingleCrossings(RIVER, Fault{WAY, "above ? (1.f / WATER_INDEX) : WATER_INDEX", "1.f"});

    const Fault exact_no_loss = {EXACT, "    throughput *= fog.left * water_left;\n#if defined(RT_HIT_MATERIALS)\n    ConeReaches", "    throughput *= fog.left;\n#if defined(RT_HIT_MATERIALS)\n    ConeReaches"};
    const Fault wrong_angle = {WAY, "above ? dot(normal, view) : -dot(normal, bent)", "dot(normal, view)"};
    for (const By by : {By::EXACT, By::MODULE, By::MODULE_REUSE, By::MODULE_PICKS}) {
      for (const float f0 : {0.15f, 0.02f}) BedUnderBent({.f0 = f0}, by, {}, std::nullopt);
      BedUnderBent({.f0 = 0.15f}, by, {.pair = true}, std::nullopt);
      BedUnderBent({.f0 = 0.15f}, by, {.white = true, .bounces = 8}, std::nullopt);
      for (const Water& water : {RIVER, SEA}) {
        for (const uint32_t bounces : {1u, 8u}) PlateOverBent(water, by, bounces, std::nullopt);
      }
      PlateOverBent(DARK_SEA, by, 8, std::nullopt);
    }
    for (const double depth : {0.5, 2.}) PlateOverBent(RIVER, By::MODULE_REUSE, 1, std::nullopt, depth);
    BedUnderBent({.f0 = 0.02f}, By::EXACT, {}, wrong_angle);
    PlateOverBent(RIVER, By::EXACT, 8, exact_no_loss);
    PlateOverBent(DARK_SEA, By::EXACT, 8, Fault{PATHS, "    if (sheet.face_normal.y > 0.f) throughput *= WaterInSight(sheet.position);  // met from above\n", ""});
    PlateOverBent(DARK_SEA, By::MODULE, 8, Mutant("MUTANT_WATER_IN_SIGHT"));
    PlateOverBent(SEA, By::MODULE_PICKS, 1, Mutant("MUTANT_WATER_JOINED"));  // the bed is the second surface there, which picks a sky
    BedUnderBent({.f0 = 0.02f}, By::MODULE_PICKS, {}, Mutant("MUTANT_WATER_LEAVING_PART"));
    BedUnderBent({.f0 = 0.15f}, By::MODULE, {.pair = true}, Mutant("MUTANT_WATER_TWICE"));
    PlateOverBent(RIVER, By::MODULE, 1, Mutant("MUTANT_WATER_LATE_BUDGET"));
    ShinyBed(std::nullopt);
    ShinyBed(Mutant("MUTANT_WATER_SKY_MATTE"));
    for (const Mirror mirror : {Mirror::MODULE, Mirror::HYBRID, Mirror::LATE}) {
      for (const bool bent : {false, true}) MirrorUnder(mirror, bent, std::nullopt);
    }
    for (const bool bent : {false, true}) MirrorRecord(bent, std::nullopt);
    MirrorRecord(false, Mutant("MUTANT_MIRROR_PLAYER_RANGE"));
    MirrorUnder(Mirror::MODULE, false, Mutant("MUTANT_MIRROR_PLAYER_RANGE"));
    MirrorUnder(Mirror::HYBRID, false, Fault{PATHS, "water_mirror_start = mirror;", "water_mirror_start = false;"});
    MirrorUnder(Mirror::LATE, false, Fault{LATE, "water_mirror_start = mirror;", "water_mirror_start = false;"});
    bent_ = false;
  }

  WaterWayTest(Gpu* gpu, std::string repository, std::string include) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)) {}

  void Run() {
    environment_ = gpu_->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    const std::vector<std::array<uint16_t, 4>> twos(16, {0x4000, 0x4000, 0x4000, 0x3C00});
    for (uint32_t side = 0; side < 6; ++side) gpu_->Fill(environment_.Get(), side, twos.data(), 8);
    if (!gpu_->Execute()) return Check(false, "Water on the way: the cube");
    for (const Water& water : {RIVER, SEA}) SingleWays(water, {.sheets = {3.f}}, std::nullopt);
    SingleWays(RIVER, {.sheets = {3.f, 3.05f}}, std::nullopt);
    SingleWays(RIVER, {.sheets = {3.f}}, Fault{WAY, "left *= WaterThrough(sheet.f0, sheet.cosine);\n      inside = false;", "left *= WaterThrough(sheet.f0, sheet.cosine) * WaterLoss(sheet.water, direction.y * sheet.at, sheet.at);\n      inside = false;"});
    SingleWays(RIVER, {.sheets = {3.f}}, Fault{WAY, "exp(-water.loss * height - water.loss_way * way)", "exp(-water.loss * way)"});
    SingleWays(SEA, {.sheets = {3.f}}, Fault{WAY, "if (!crossed && max(start_height, end_height) < highest)", "if (false)"});
    SingleWays(RIVER, {.sheets = {3.f, 3.05f}}, Fault{WAY, "if (sheet.from_above && !inside)", "if (sheet.from_above)"});
    for (const std::optional<Fault>& fault : {std::optional<Fault>{}, std::optional<Fault>{Fault{WAY, "way_crossed_water = crossed || (!first && way_crossed_water);", "way_crossed_water = false;"}}}) ColourBehind(fault);

    const Fault no_sky = {PATHS, "        sky_there *= WATER_LEFT(vertex == 0u, origin, direction, ray.TMax);\n", ""};
    const Fault no_part = {PATHS, "    throughput *= water_left;\n", ""};
    const Fault exact_no_sky = {EXACT, "radiance += throughput * sky * WATER_LEFT(vertex == 0u, origin, direction, range);", "radiance += throughput * sky;"};
    const Fault exact_no_part = {EXACT, "    throughput *= fog.left * water_left;\n#if defined(RT_HIT_MATERIALS)\n    ConeReaches", "    throughput *= fog.left;\n#if defined(RT_HIT_MATERIALS)\n    ConeReaches"};
    for (const By by : {By::PATHS, By::EXACT}) {
      const bool exact = by == By::EXACT;
      for (const float f0 : {0.15f, 0.02f}) UnderAnEvenSky({.f0 = f0}, by, false, std::nullopt);
      UnderAnEvenSky({.f0 = 0.15f}, by, false, exact ? exact_no_sky : no_sky);
      for (const Water& water : {RIVER, SEA, DARK_SEA}) UnderAnEvenSky(water, by, true, std::nullopt);
      UnderAnEvenSky(RIVER, by, true, exact ? exact_no_sky : no_sky);
      UnderAnEvenSky(RIVER, by, true, exact ? exact_no_part : no_part);
    }
    const Fault pick_dry = {BRIDGE, "if (density > 0.f) light_sample.radiance = PtSkyToward(surface, direction) * (1.f / 3.14159265f);", "if (density > 0.f) light_sample.radiance = PtDome(surface.normal, direction) * (1.f / 3.14159265f);"};
    const Fault joint_dry = {BRIDGE, "left *= PtWaterLeft(surface, to_vertex / max(vertex_distance, 1e-6f), vertex_distance);", "left *= 1.f;"};
    const Fault part_dry = {BRIDGE, "      suffix_left *= water_left;\n    } else {\n      ctx.MultiplyPathThroughput(water_left);", "    } else {"};
    for (const By by : {By::MODULE, By::MODULE_REUSE, By::MODULE_PICKS}) {
      UnderAnEvenSky({.f0 = 0.15f}, by, false, std::nullopt);
      for (const Water& water : {RIVER, SEA, DARK_SEA}) UnderAnEvenSky(water, by, true, std::nullopt);
    }
    for (const float f0 : {0.15f, 0.02f}) UnderAnEvenSky({.f0 = f0}, By::MEMORY, false, std::nullopt);
    UnderAnEvenSky({.f0 = 0.15f}, By::MEMORY, false, Fault{"rt_di_shade.hlsl", "    arriving *= WaterOnWay(start, direction, sky_range, crossed);\n", ""});
    // Joints through a sheet near what they join and far from it.
    for (const double depth : {0.5, 2.}) UnderAnEvenSky(RIVER, By::MODULE_REUSE, true, std::nullopt, depth);
    UnderAnEvenSky(RIVER, By::MODULE_REUSE, true, joint_dry, 2.);
    UnderAnEvenSky(RIVER, By::MODULE, true, part_dry);
    UnderAnEvenSky(RIVER, By::MODULE_REUSE, true, joint_dry);
    UnderAnEvenSky(RIVER, By::MODULE_PICKS, true, pick_dry);
    UnderAnEvenSky(DARK_SEA, By::PATHS, true, Fault{WAY, " * WaterInSight(start + direction * sheet.at)", ""});
    HazeOverWater(std::nullopt);
    HazeOverWater(Fault{PATHS, "      radiance += throughput * fog.light * ((direction.y > 0.f) ? water_left : 1.f);", "      radiance += throughput * fog.light * water_left;"});
    OwnPixel(std::nullopt);
    OwnPixel(Fault{PATHS, "water_dry_start = specular_f0_guide[id].a >= 0.5f;", ""});
    WithoutWater();
  }

 private:
  using PtConstants = twattila::dlaa_helper::PtConstants;
  inline static const std::string WAY = "rt_water_way.hlsli";
  inline static const std::string PATHS = "rt_path.hlsli";
  inline static const std::string LATE = "rt_late_reflect.hlsl";
  inline static const std::string EXACT = "rt_reference.hlsli";
  inline static const std::string BRIDGE = "rt_rtxdi_pt_bridge.hlsli";
  // One of the bridge's own words for tests.
  static Fault Mutant(const std::string& word) {
    const std::string head = "#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_RTXDI_PT_BRIDGE_HLSLI_\n";
    return {BRIDGE, head, head + "#define " + word + "\n"};
  }
  static std::string Planted(const std::optional<Fault>& fault) {
    return fault ? ", PLANTED " + ((fault->file == BRIDGE) ? fault->to.substr(fault->from.size() + 8, fault->to.size() - fault->from.size() - 9) : fault->to.substr(0, 60)) : "";
  }
  // Whose light: the Light Bounce's own paths, the exact picture's, ReSTIR PT's without reuse, with all of it, or with it and the sky picked too, or the
  // sky from the direct light's memory.
  enum class By : uint8_t { PATHS,
                            EXACT,
                            MODULE,
                            MODULE_REUSE,
                            MODULE_PICKS,
                            MEMORY };
  static std::string Name(By by) {
    constexpr std::array<const char*, 6> NAMES = {"the Light Bounce's paths", "the exact picture", "ReSTIR PT without reuse", "ReSTIR PT", "ReSTIR PT with a picked sky", "the direct light's sky"};
    return NAMES[static_cast<size_t>(by)];
  }
  static constexpr double LIMIT = 0.005;       // of a picture's mean
  static constexpr double WAY_LIMIT = 0.0005;  // of a single way

  using Water = WayWater;
  inline static const Water RIVER = {.name = "a river", .f0 = 0.15f, .colour = {0.7, 0.8, 0.9}, .way = 0.9};
  inline static const Water DARK_SEA = {.name = "a sea in the fog of war", .f0 = 0.02f, .colour = {0.7, 0.8, 0.9}, .shroud = true};
  inline static const Water SEA = {.name = "a sea", .f0 = 0.02f, .colour = {0.7, 0.8, 0.9}};
  struct Room {
    std::vector<float> sheets;         // their heights
    std::optional<float> plate;        // Picture::plate_height
    SkyScene scene = SkyScene::OPEN;   // Picture::CreateUnderSky's
    std::array<float, 3> land = {1.f, 1.f, 0.5f};  // water_room.hlsli's
    bool shiny_bed = false;
    bool told = true;                  // the frame's words name the sheets
  };

  static double Through(const Water& water, double cosine) { return (1. - water.f0) * (1. - std::pow(1. - cosine, 5.)); }
  static double Loss(const Water& water, size_t channel, double height, double way) {
    return (water.way < 0.) ? std::pow(water.colour[channel], way) : std::pow(water.colour[channel], height) * std::pow(water.way, way);
  }
  // The cosine's mean over the half sphere of `each`.
  template <typename Each>
  static double OverTheHalf(const Each& each) {
    constexpr int STEPS = 20000;
    double sum = 0.;
    for (int step = 0; step < STEPS; ++step) sum += each(std::sqrt((step + 0.5) / STEPS));
    return sum / STEPS;
  }
  static PtConstants ConstantsAt(uint32_t index, const PictureCamera& camera) { return twattila::dlaa_helper::MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = index, .eye = camera.eye}); }

  // A picture of `room` whose sheets are `water`. The buffers live as long as the test.
  std::optional<Picture> Make(const Water& water, const Room& room) {
    Picture picture(gpu_, repository_, include_);
    picture.sky_cube = std::array<float, 6>{1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    picture.lamps_lit = picture.sun_up = false;
    picture.water_heights = room.sheets;
    picture.plate_height = room.plate;
    picture.shared_defines = {"PATH_REGIR"};
    // One colour: ReSTIR PT shows no light on the tiles without any, one in 16 of the picture's own.
    picture.more_defines = {"PICTURE_FLAT", "PICTURE_EVEN_HITS", "PICTURE_ONE_COLOUR"};
    picture.bounce_range = picture.sky_range = 1.0e4f;
    GiveWater(gpu_, repository_, water, room.land, room.shiny_bed, room.told, &picture, &kept_);
    if (bent_) picture.more_lights_in_bounce |= 8192;  // rt_camera.hlsli LIGHTS_WATER_BENT
    picture.path_bounces = bounces_;
    if (water.shroud) {
      const std::vector<std::array<uint32_t, 4>> ground = tw_fog_of_war::Ground();
      kept_.push_back(gpu_->Upload(ground.data(), ground.size() * sizeof(ground[0])));
      picture.added["hit_ground"] = {.resource = kept_.back().Get(), .elements = static_cast<UINT>(ground.size()), .stride = sizeof(ground[0])};
    }
    picture.added["environment"] = {.resource = environment_.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
    if (!picture.CreateUnderSky(room.scene)) return std::nullopt;
    return picture;
  }

  struct Way {
    std::array<float, 3> start = {};
    float reach = 0.f;
    std::array<float, 3> direction = {};
    uint32_t padding = 0;
  };
  // The unit's two rows a way.
  std::optional<std::vector<Row4>> Ask(Picture* picture, const std::vector<Way>& ways, const PictureCamera& camera) {
    const ComPtr<ID3D12Resource> list = gpu_->Upload(ways.data(), ways.size() * sizeof(Way));
    picture->added["ways"] = {.resource = list.Get(), .elements = static_cast<UINT>(ways.size()), .stride = sizeof(Way)};
    picture->shared_defines = {"UNIFIED_PT", "PATH_REGIR"};
    if (!picture->Run("..\\..\\..\\..\\test\\tw_rt_pt\\water_way.hlsl", {}, ConstantsAt(1, camera), camera, camera)) return std::nullopt;
    return picture->Rows(ways.size() * 2);
  }

  void SingleWays(const Water& water, const Room& room, const std::optional<Fault>& fault) {
    const bool pair = room.sheets.size() > 1;
    const std::string test = std::format("W-1 single ways, {}{}{}", water.name, pair ? ", two sheets 5 cm apart" : "", fault ? ", PLANTED " + fault->to.substr(0, 60) : "");
    std::optional<Picture> picture = Make(water, room);
    if (!picture) return Check(false, test + ": the scene");
    std::vector<Way> ways;
    std::vector<std::array<double, 4>> expected;  // the last: crossed
    std::vector<std::string> names;
    const double sheet = room.sheets.front();
    const double top = room.sheets.back();
    const auto add = [&](const std::string& name, double height, double angle, bool up, double reach, bool crosses, double under_height, double under_way) {
      const double slope = angle * 3.14159265358979 / 180.;
      ways.push_back({.start = {0.3f, static_cast<float>(height), 0.7f}, .reach = static_cast<float>(reach), .direction = {static_cast<float>(std::sin(slope)), static_cast<float>(up ? std::cos(slope) : -std::cos(slope)), 0.f}});
      std::array<double, 4> left = {1., 1., 1., crosses ? 1. : 0.};
      for (size_t channel = 0; channel < 3; ++channel) left[channel] = (crosses ? Through(water, std::cos(slope)) : 1.) * ((under_way > 0.) ? Loss(water, channel, under_height, under_way) : 1.);
      expected.push_back(left);
      names.push_back(name);
    };
    for (const double angle : {0., 45., 75.}) {
      const double cosine = std::cos(angle * 3.14159265358979 / 180.);
      add(std::format("down at {}", angle), top + 2., angle, false, (3. + top - sheet) / cosine, true, 1. + top - sheet, (1. + top - sheet) / cosine);
      add(std::format("up at {}", angle), sheet - 1., angle, true, (3. + top - sheet) / cosine, true, 0., 0.);
      add(std::format("over the water at {}", angle), top + 1., angle, true, 5., false, 0., 0.);
    }
    if (!pair) {
      add("bed to bed", sheet - 1., 90., true, 3., false, 1., 3.);
      add("bed up to under the sheet", sheet - 2., 0., true, 1., false, 1., 1.);
    }
    picture->fault = fault;
    const std::optional<std::vector<Row4>> rows = Ask(&*picture, ways, PictureCameraAt({0., 8., 0.}, 0.3, -0.9));
    if (!rows) return Check(false, test + ": the unit");
    double worst = 0.;
    std::string at;
    for (size_t way = 0; way < ways.size(); ++way) {
      for (size_t channel = 0; channel < 4; ++channel) {
        const double found = (*rows)[way * 2][channel];
        const double off = std::isfinite(found) ? std::abs(found - expected[way][channel]) / std::max(expected[way][channel], 0.05) : 1e9;
        if (off <= worst && !at.empty()) continue;
        worst = off;
        at = std::format("{}, channel {}: {:.5f} for {:.5f}", names[way], channel, found, expected[way][channel]);
      }
    }
    Check(fault ? worst > 3. * WAY_LIMIT : worst <= WAY_LIMIT, std::format("{}: {} ways, the farthest off by {:.6f} ({})", test, ways.size(), worst, at));
  }

  void ColourBehind(const std::optional<Fault>& fault) {
    constexpr uint32_t PATH_REFLECTIONS = 2;
    const std::string test = std::format("W-5 the colour of a hit without a material{}", fault ? ", PLANTED the crossing not told" : "");
    std::optional<Picture> picture = Make(RIVER, {.sheets = {1.f}});
    if (!picture) return Check(false, test + ": the scene");
    const PictureCamera camera = PictureCameraAt({0., 8., 0.}, 0.3, -0.9);
    if (!picture->Run("", {"PICTURE_GBUFFER"}, ConstantsAt(1, camera), camera, camera)) return Check(false, test + ": the picture");
    picture->more_path_flags = PATH_REFLECTIONS;
    picture->fault = fault;
    const std::vector<Row4> positions = picture->Positions();
    const std::vector<std::array<uint8_t, 4>> albedo = picture->Albedo();
    const size_t pixel = (size_t{PICTURE_WIDTH} * (PICTURE_HEIGHT / 2)) + (PICTURE_WIDTH / 2);
    const Row4& place = positions[pixel];
    const std::vector<Way> ways = {{.start = {place[0], 2.f, place[2]}, .reach = 2.f, .direction = {0.f, -1.f, 0.f}}, {.start = {place[0], 0.5f, place[2]}, .reach = 0.5f, .direction = {0.f, -1.f, 0.f}}};
    const std::optional<std::vector<Row4>> rows = Ask(&*picture, ways, camera);
    if (!rows) return Check(false, test + ": the unit");
    const double behind = std::abs((*rows)[1][0] - picture->hit_colour[0]) + std::abs((*rows)[1][2] - picture->hit_colour[2]);
    const double plain = std::abs((*rows)[3][0] - (albedo[pixel][0] / 255.));
    const std::string text = std::format("{}: {:.4f} {:.4f} {:.4f} behind the sheet for the mean {:.2f} {:.2f} {:.2f}, {:.4f} under it for the pixel's {:.4f}", test, (*rows)[1][0], (*rows)[1][1], (*rows)[1][2],
                                         picture->hit_colour[0], picture->hit_colour[1], picture->hit_colour[2], (*rows)[3][0], albedo[pixel][0] / 255.);
    Check(place[3] > 0.f && plain < 0.01 && (fault ? behind > 0.03 : behind < 0.001), text);
  }

  // The mean of the pixels that `counts` says, by channel.
  template <typename Counts>
  static std::array<double, 4> MeanAt(const std::vector<Row4>& light, const std::vector<Row4>& positions, const Counts& counts) {
    std::array<double, 4> sum = {};
    for (size_t pixel = 0; pixel < light.size(); ++pixel) {
      if (!(positions[pixel][3] > 0.f) || !counts(positions[pixel])) continue;
      for (size_t channel = 0; channel < 3; ++channel) sum[channel] += light[pixel][channel];
      sum[3] += 1.;
    }
    for (size_t channel = 0; channel < 3; ++channel) sum[channel] /= std::max(sum[3], 1.);
    return sum;
  }

  // The light that arrives at the first surfaces.
  std::optional<std::vector<Row4>> Light(Picture* picture, const PictureCamera& camera, By by, const std::optional<Fault>& fault) {
    constexpr uint32_t SAMPLES = 16;
    if (by == By::MEMORY) return MemorySky(picture, camera, fault);
    if (by != By::PATHS && by != By::EXACT) return ModuleLight(picture, camera, by, fault);
    picture->fault.reset();
    picture->path_samples = SAMPLES;
    if (!picture->Run("", {"PICTURE_GBUFFER"}, ConstantsAt(1, camera), camera, camera)) return std::nullopt;
    picture->fault = fault;
    if (by == By::PATHS) {
      if (!picture->Run("rt_path.cs_6_5.hlsl", {}, ConstantsAt(1, camera), camera, camera)) return std::nullopt;
      return picture->Bounce();
    }
    constexpr uint32_t REF_STATE_WORDS = 260;
    const ComPtr<ID3D12Resource> state = gpu_->Writable(uint64_t{REF_STATE_WORDS} * 4);
    const ComPtr<ID3D12Resource> sums = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    picture->added["ref_state"] = {.resource = state.Get(), .format = DXGI_FORMAT_R32_UINT, .elements = REF_STATE_WORDS};
    picture->added["ref_group_sum"] = {.resource = sums.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
    picture->more_constants["ReferenceParameters"] = std::vector<uint8_t>(80);
    picture->more_constants["Reference"] = BytesOf(std::array<uint32_t, 8>{unified_hits_ ? 1u << 21 : 0u, SAMPLES, 0, 0, SAMPLES, 300, PICTURE_WIDTH, PICTURE_HEIGHT});  // rt_reference.hlsli REF_FULL, REF_UNIFIED_HITS
    if (!picture->Run("rt_reference.cs_6_5.hlsl", {"REF_PATHS"}, ConstantsAt(1, camera), camera, camera)) return std::nullopt;
    std::vector<Row4> light = gpu_->ReadTexture<Row4>(sums.Get(), sizeof(Row4));
    for (Row4& texel : light) {
      for (size_t channel = 0; channel < 3; ++channel) texel[channel] /= std::max(texel[3], 1.f);
    }
    return light;
  }

  // The mean of FRAMES frames of the sky that rt_di_shade.hlsl writes.
  std::optional<std::vector<Row4>> MemorySky(Picture* picture, const PictureCamera& camera, const std::optional<Fault>& fault) {
    constexpr uint32_t FRAMES = 16;
    constexpr uint32_t DI_SKY = 4096;  // rt_di_surface.hlsli
    const ComPtr<ID3D12Resource> sky = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    picture->fault.reset();
    if (!picture->Run("", {"PICTURE_GBUFFER"}, ConstantsAt(1, camera), camera, camera)) return std::nullopt;
    picture->fault = fault;
    picture->added["di_sky"] = {.resource = sky.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
    picture->more_constants["DiPass"] = BytesOf(std::array<uint32_t, 8>{0, 0, DI_SKY});
    std::vector<Row4> sum(PICTURE_PIXELS);
    for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
      if (!picture->Run("rt_di_shade.hlsl", {"PATH_DI"}, ConstantsAt(frame, camera), camera, camera)) return std::nullopt;
      const std::vector<Row4> light = gpu_->ReadTexture<Row4>(sky.Get(), sizeof(Row4));
      for (size_t pixel = 0; pixel < sum.size(); ++pixel) {
        for (size_t channel = 0; channel < 3; ++channel) sum[pixel][channel] += light[pixel][channel] / FRAMES;
      }
    }
    return sum;
  }

  // The mean of SEEDS last frames of FRAMES from no history, at Medium.
  std::optional<std::vector<Row4>> ModuleLight(Picture* picture, const PictureCamera& camera, By by, const std::optional<Fault>& fault) {
    using twattila::dlaa_helper::PtArm;
    // Bent, a pixel's light is all or nothing: 4 frames' mean is off by up to 0.46 % by chance, near the limit; 64 frames' by 0.12 %.
    const uint32_t SEEDS = bent_ ? 64 : 4;
    const uint32_t FRAMES = (bent_ && by == By::MODULE) ? 1 : 4;  // without reuse the frames before are nothing to it
    picture->shared_defines = {"UNIFIED_PT", "PATH_REGIR"};
    if (by == By::MODULE_PICKS) {
      if (!even_sky_) even_sky_.emplace(gpu_, SkyMap::Form::GAME_LOOK, true);
      even_sky_->HangOver(picture);
    }
    picture->fault = fault;
    std::vector<Row4> sum(PICTURE_PIXELS);
    for (uint32_t seed = 0; seed < SEEDS; ++seed) {
      Chain chain(picture);
      chain.frame.sky_first = true;
      chain.frame.sky_picked = by == By::MODULE_PICKS;
      twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, bounces_, &chain.frame);
      chain.frame.water_bent = bent_;
      if (bent_) chain.frame.mirror_bounces = 16;
      chain.frame.arm = (by == By::MODULE) ? PtArm::INITIAL_ONLY : PtArm::UNBIASED;
      chain.Restart(900'000 + (seed * 8));
      for (uint32_t number = 0; number < FRAMES; ++number) {
        if (!chain.WholeFrame(camera)) return std::nullopt;
      }
      const std::vector<Row4> light = picture->Bounce();
      for (size_t pixel = 0; pixel < sum.size(); ++pixel) {
        for (size_t channel = 0; channel < 4; ++channel) sum[pixel][channel] += light[pixel][channel] / SEEDS;
      }
    }
    return sum;
  }

  // W-2 and, with `plate`, W-3: the light with the sheet over the light without it.
  void UnderAnEvenSky(const Water& water, By by, bool plate, const std::optional<Fault>& fault, double depth = 1.) {
    constexpr float PLATE = 60.f;
    const std::string test = std::format("{} {}, F0 {}, {}{}", plate ? "W-3 a plate over" : "W-2 the bed of", (depth == 1.) ? std::string(water.name) : std::format("{} {} m deep", water.name, depth), water.f0, Name(by), fault ? ", PLANTED one place without the water" : "");
    const PictureCamera camera = plate ? PictureCameraAt({0., PLATE - 1.5, 0.}, 0., 1.5) : PictureCameraAt({0., 6., 0.}, 0.3, -0.9);
    const std::optional<float> plate_height = plate ? std::optional{PLATE} : std::nullopt;
    std::optional<Picture> wet = Make(water, {.sheets = {static_cast<float>(depth)}, .plate = plate_height});
    std::optional<Picture> dry = Make(water, {.plate = plate_height});
    if (!wet || !dry) return Check(false, test + ": the scenes");
    const std::optional<std::vector<Row4>> with = Light(&*wet, camera, by, fault);
    const std::optional<std::vector<Row4>> without = Light(&*dry, camera, by, fault);
    if (!with || !without) return Check(false, test + ": the kernels");
    const auto counts = [&](const Row4& place) { return !plate || place[1] > PLATE - 0.01f; };
    const std::array<double, 4> lit = MeanAt(*with, wet->Positions(), counts);
    const std::array<double, 4> bare = MeanAt(*without, dry->Positions(), counts);
    const double sky = OverTheHalf([&](double cosine) { return Through(water, cosine); });
    double worst = 0.;
    std::string text;
    for (size_t channel = 0; channel < 3; ++channel) {
      const double expected = plate ? sky * water.Seen() * OverTheHalf([&](double cosine) { return Through(water, cosine) * Loss(water, channel, depth, depth / cosine); }) : sky;
      const double share = lit[channel] / bare[channel];
      worst = std::max(worst, std::isfinite(share) ? std::abs((share / expected) - 1.) : 1e9);
      text += std::format(" {:.4f} for {:.4f}", share, expected);
    }
    // Without the sheet all of the sky arrives: the scene is what the sums above take it for.
    const bool whole = lit[3] >= PICTURE_PIXELS / 4. && std::abs(bare[1] - 1.) < 0.02;
    Check(whole && (fault ? worst > 3. * LIMIT : worst <= LIMIT), std::format("{}:{} of the light without it ({:.4f}; {:.0f} pixels)", test, text, bare[1], lit[3]));
  }

  // Two walls in a corner, their light by paths of two parts; the haze leaves half of the light on every part and sends its own. A sheet that lets nothing
  // through (F0 1) over a white bed, or no sheet and all black up to its height: the same light, for black land sends none and the haze before it does.
  void HazeOverWater(const std::optional<Fault>& fault) {
    constexpr float HEIGHT = 1.f;
    const std::string test = std::format("W-4 haze over water that lets nothing through{}", fault ? ", PLANTED dimmed by the water" : "");
    const PictureCamera camera = PictureCameraAt({-6., 6., 6.}, 1.5707963, 0.2);
    std::array<double, 2> light = {};
    for (const bool sheet : {true, false}) {
      const Water shut = {.name = "shut water", .f0 = 1.f};
      std::optional<Picture> picture = Make(shut, {.sheets = sheet ? std::vector<float>{HEIGHT} : std::vector<float>{}, .scene = SkyScene::HOUSE, .land = {sheet ? 1.f : 0.f, 0.8f, HEIGHT}});
      if (!picture) return Check(false, test + ": the scene");
      picture->haze = tw_haze::HALF;
      picture->path_bounces = 2;
      const std::optional<std::vector<Row4>> seen = Light(&*picture, camera, By::PATHS, fault);
      if (!seen) return Check(false, test + ": the kernels");
      const std::array<double, 4> mean = MeanAt(*seen, picture->Positions(), [](const Row4& place) { return place[1] > 2.f; });
      if (mean[3] < PICTURE_PIXELS / 4.) return Check(false, std::format("{}: {} pixels", test, mean[3]));
      light[sheet ? 0 : 1] = mean[1];
    }
    const double off = std::abs((light[0] / light[1]) - 1.);
    Check(fault ? off > 3. * LIMIT : off <= LIMIT, std::format("{}: {:.5f} for {:.5f}", test, light[0], light[1]));
  }

  static constexpr double INDEX = 1.333;  // rt_water_way.hlsli WATER_INDEX
  // What a sheet mirrors of a way that comes from under it at `cosine`.
  static double MirroredBelow(const Water& water, double cosine) {
    const double sine = INDEX * std::sqrt(1. - (cosine * cosine));
    return (sine >= 1.) ? 1. : 1. - Through(water, std::sqrt(1. - (sine * sine)));
  }
  static double BentCosine(double cosine) { return std::sqrt(1. - ((1. - (cosine * cosine)) / (INDEX * INDEX))); }  // from the air

  void SingleCrossings(const Water& water, const std::optional<Fault>& fault) {
    struct Crossing {
      std::array<float, 3> view = {};
      float pick = 0.f;
      std::array<float, 3> normal = {};
      float f0 = 0.f;
      std::array<float, 3> place = {};
      float reach = 0.f;
    };
    constexpr float SHEET = 3.1f;
    constexpr size_t PLACES = 10'000;
    constexpr double EDGE = 1e-4;  // how near the number stands to where the way turns
    const std::string test = std::format("V-1 single crossings, {}{}", water.name, Planted(fault));
    std::optional<Picture> picture = Make(water, {.sheets = {SHEET}});
    if (!picture) return Check(false, test + ": the scene");
    std::vector<Crossing> crossings;
    std::vector<std::array<double, 6>> expected;  // the direction, the light left
    const auto add = [&](double angle, bool above, bool bends, size_t place) {
      const double slope = angle * 3.14159265358979 / 180.;
      const double cosine = std::cos(slope);
      const double sine = std::sin(slope);
      const double side = above ? 1. : -1.;
      const double mirrored = above ? 1. - Through(water, cosine) : MirroredBelow(water, cosine);
      const bool whole = mirrored >= 1.;
      // The pick stands a hair on either side of the share.
      const double pick = whole ? 0.9999 : (bends ? mirrored + EDGE : std::max(mirrored - EDGE, 0.));
      const double bent_sine = above ? sine / INDEX : sine * INDEX;
      const bool bent = bends && !whole;
      const std::array<double, 3> way = {bent ? bent_sine : sine, bent ? -side * std::sqrt(1. - (bent_sine * bent_sine)) : side * cosine, 0.};
      crossings.push_back({.view = {static_cast<float>(-sine), static_cast<float>(side * cosine), 0.f}, .pick = static_cast<float>(pick), .normal = {0.f, static_cast<float>(side), 0.f}, .f0 = water.f0,
                           .place = {-40.f + (0.0083f * static_cast<float>(place)), SHEET, 17.f - (0.0031f * static_cast<float>(place))}, .reach = static_cast<float>(1. / std::abs(way[1]))});
      std::array<double, 6> row = {way[0], way[1], way[2], 1., 1., 1.};
      if (way[1] < 0.) {
        for (size_t channel = 0; channel < 3; ++channel) row[3 + channel] = Loss(water, channel, 1., 1. / -way[1]);
      }
      expected.push_back(row);
    };
    for (size_t place = 0; place < PLACES; ++place) {
      const bool above = place % 2 == 0;
      add(std::array{0., 45., 75., 30., 48., 60.}[(place / 4 % 3) + (above ? 0 : 3)], above, place / 2 % 2 == 0, place);
    }
    picture->fault = fault;
    const ComPtr<ID3D12Resource> list = gpu_->Upload(crossings.data(), crossings.size() * sizeof(Crossing));
    picture->added["crossings"] = {.resource = list.Get(), .elements = static_cast<UINT>(crossings.size()), .stride = sizeof(Crossing)};
    picture->shared_defines = {"UNIFIED_PT", "PATH_REGIR"};
    const PictureCamera camera = PictureCameraAt({0., 8., 0.}, 0.3, -0.9);
    if (!picture->Run("..\\..\\..\\..\\test\\tw_rt_pt\\water_bent.hlsl", {}, ConstantsAt(1, camera), camera, camera)) return Check(false, test + ": the unit");
    const std::vector<Row4> rows = picture->Rows(crossings.size() * 2);
    double farthest_way = 0.;
    double farthest_loss = 0.;
    size_t without = 0;
    for (size_t place = 0; place < crossings.size(); ++place) {
      double way = 0.;
      double loss = 0.;
      for (size_t axis = 0; axis < 3; ++axis) {
        way = std::max(way, std::abs(rows[place * 2][axis] - expected[place][axis]));
        loss = std::max(loss, std::abs((rows[(place * 2) + 1][axis] / expected[place][3 + axis]) - 1.));
      }
      farthest_way = std::isfinite(way) ? std::max(farthest_way, way) : 1e9;
      farthest_loss = std::isfinite(loss) ? std::max(farthest_loss, loss) : 1e9;
      if (!(loss <= LIMIT)) ++without;
    }
    const bool good = farthest_way <= 0.001 && farthest_loss <= LIMIT;
    Check(fault ? farthest_way > 0.003 || farthest_loss > 3. * LIMIT : good, std::format("{}: {} places, a direction off by {:.6f}, a loss by {:.6f}, {} places with another loss", test, crossings.size(), farthest_way, farthest_loss, without));
  }

  struct Bed {
    bool pair = false;   // a second sheet 5 cm over the first
    bool white = false;  // else black for the paths, so that the first ray alone brings light
    uint32_t bounces = 1;
  };
  void BedUnderBent(const Water& water, By by, const Bed& bed, const std::optional<Fault>& fault) {
    const std::string test = std::format("V-2 the bed under bending water, F0 {}, {}{}{}{}", water.f0, bed.white ? "white, 8 bounces, " : "", bed.pair ? "two sheets, " : "", Name(by),
                                         Planted(fault));
    const PictureCamera camera = PictureCameraAt({0., 6., 0.}, 0.3, -0.9);
    bounces_ = bed.bounces;
    const float colour = bed.white ? 1.f : 0.f;
    std::optional<Picture> wet = Make(water, {.sheets = bed.pair ? std::vector<float>{1.f, 1.05f} : std::vector<float>{1.f}, .land = {colour, colour, 0.5f}});
    if (!wet) return Check(false, test + ": the scene");
    const std::optional<std::vector<Row4>> light = Light(&*wet, camera, by, fault);
    if (!light) return Check(false, test + ": the kernels");
    const std::array<double, 4> lit = MeanAt(*light, wet->Positions(), [](const Row4&) { return true; });
    const double expected = bed.white ? 1. : OverTheHalf([&](double cosine) { return 1. - MirroredBelow(water, cosine); });
    const double limit = bed.white ? 0.01 : LIMIT;
    const double off = std::isfinite(lit[1]) ? std::abs((lit[1] / expected) - 1.) : 1e9;
    Check(lit[3] >= PICTURE_PIXELS / 4. && (fault ? off > 3. * limit : off <= limit), std::format("{}: {:.4f} for {:.4f} ({:.0f} pixels)", test, lit[1], expected, lit[3]));
  }

  void PlateOverBent(const Water& water, By by, uint32_t bounces, const std::optional<Fault>& fault, double depth = 1.) {
    constexpr float PLATE = 60.f;
    constexpr double BED = 0.5;
    const std::string test = std::format("V-3 a plate over bending water, {}, {} bounce(s), {}{}", (depth == 1.) ? std::string(water.name) : std::format("{} {} m deep", water.name, depth), bounces, Name(by), Planted(fault));
    const PictureCamera camera = PictureCameraAt({0., PLATE - 1.5, 0.}, 0., 1.5);
    bounces_ = bounces;
    std::optional<Picture> wet = Make(water, {.sheets = {static_cast<float>(depth)}, .plate = PLATE, .land = {static_cast<float>(BED), static_cast<float>(BED), 0.5f}});
    if (!wet) return Check(false, test + ": the scene");
    const std::optional<std::vector<Row4>> light = Light(&*wet, camera, by, fault);
    if (!light) return Check(false, test + ": the kernels");
    const std::array<double, 4> lit = MeanAt(*light, wet->Positions(), [](const Row4& place) { return place[1] > PLATE - 0.01f; });
    double worst = 0.;
    std::string text;
    for (size_t channel = 0; channel < 3; ++channel) {
      const double mirrored = OverTheHalf([&](double cosine) { return 1. - Through(water, cosine); });
      const double down = OverTheHalf([&](double cosine) { return Through(water, cosine) * Loss(water, channel, depth, depth / BentCosine(cosine)); });
      const double out = OverTheHalf([&](double cosine) { return 1. - MirroredBelow(water, cosine); });
      const double kept = OverTheHalf([&](double cosine) { return MirroredBelow(water, cosine) * Loss(water, channel, depth, depth / cosine); });
      const bool one = bounces == 1 && by != By::EXACT;  // the exact picture's paths have no end
      const double expected = water.Seen() * (mirrored + (down * BED * out / (one ? 1. : 1. - (BED * kept))));
      worst = std::max(worst, std::isfinite(lit[channel]) ? std::abs((lit[channel] / expected) - 1.) : 1e9);
      text += std::format(" {:.4f} for {:.4f}", lit[channel], expected);
    }
    Check(lit[3] >= PICTURE_PIXELS / 4. && (fault ? worst > 3. * LIMIT : worst <= LIMIT), std::format("{}:{} ({:.0f} pixels)", test, text, lit[3]));
  }

  void ShinyBed(const std::optional<Fault>& fault) {
    constexpr float PLATE = 60.f;
    const std::string test = std::format("V-4 a shiny bed under bending water{}", fault ? ", PLANTED its matte sky alone" : "");
    const PictureCamera camera = PictureCameraAt({0., PLATE - 1.5, 0.}, 0., 1.5);
    bounces_ = 8;
    unified_hits_ = true;
    std::array<std::array<double, 4>, 2> lit = {};
    for (const By by : {By::EXACT, By::MODULE}) {
      std::optional<Picture> wet = Make({.f0 = 0.02f}, {.sheets = {1.f}, .plate = PLATE, .land = {0.3f, 0.3f, 0.5f}, .shiny_bed = true});
      if (!wet) return Check(false, test + ": the scene");
      const std::optional<std::vector<Row4>> light = Light(&*wet, camera, by, (by == By::MODULE) ? fault : std::nullopt);
      if (!light) return Check(false, test + ": the kernels");
      lit[(by == By::EXACT) ? 0 : 1] = MeanAt(*light, wet->Positions(), [](const Row4& place) { return place[1] > PLATE - 0.01f; });
    }
    unified_hits_ = false;
    const double off = std::isfinite(lit[1][1]) ? std::abs((lit[1][1] / lit[0][1]) - 1.) : 1e9;
    Check(lit[0][3] >= PICTURE_PIXELS / 4. && lit[0][1] > 0.1 && (fault ? off > 3. * LIMIT : off <= LIMIT), std::format("{}: {:.4f} for the exact picture's {:.4f}", test, lit[1][1], lit[0][1]));
  }

  // Polished metal 20 m under a sheet, the player's Range 10 m: the mirror shows the sky by what the sheet lets out at each pixel's own angle, at every
  // level alike. What the sheet mirrors comes from black ground, so the light is the same where the sheet is no surface: there the hybrid's and a late
  // surface's hit distance, the sheet's own at every pixel, says it.
  enum class Mirror : uint8_t { MODULE,
                                HYBRID,
                                LATE };
  void MirrorUnder(Mirror mirror, bool bent, const std::optional<Fault>& fault) {
    constexpr std::array<const char*, 3> NAMES = {"ReSTIR PT's", "the hybrid's", "a late surface's"};
    constexpr uint32_t PATH_REFLECTIONS = 2;
    constexpr uint32_t PATH_RAW = 512;
    constexpr uint32_t PATH_REFLECT_WHOLE = 2048;
    constexpr uint32_t PATH_REFLECT_ENVIRONMENT = 65536;
    constexpr float RANGE = 10.f;
    constexpr uint32_t SEEDS = 64;
    const std::string test = std::format("V-5 {} mirror under a sheet past the player's Range, {}{}", NAMES[static_cast<size_t>(mirror)], bent ? "bent" : "straight", Planted(fault));
    const Water water = {.f0 = 0.15f};
    const std::array<double, 3> eye = {0., 2., -1.};
    const PictureCamera camera = PictureCameraAt(eye, 0., -0.6);
    std::array<double, 2> light = {};
    double expected = 0.;
    size_t pixels = 0;
    size_t elsewhere = 0;  // of them with another hit distance than the sheet's
    for (const bool sheet : {true, false}) {
      std::optional<Picture> picture = Make(water, {.sheets = sheet ? std::vector<float>{2.f * RANGE} : std::vector<float>{}, .land = {0.f, 0.f, 0.5f}});
      if (!picture) return Check(false, test + ": the scene");
      picture->more_defines = {"PICTURE_FLAT", "PICTURE_EVEN_HITS", "PICTURE_WATER=0"};
      picture->bounce_range = RANGE;
      const ComPtr<ID3D12Resource> late = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      if (mirror == Mirror::MODULE) {
        picture->shared_defines = {"UNIFIED_PT", "PATH_REGIR"};
        picture->fault = fault;
      } else {
        if (!picture->Run("", {"PICTURE_GBUFFER"}, ConstantsAt(1, camera), camera, camera)) return Check(false, test + ": the picture");
        picture->more_path_flags = PATH_REFLECTIONS | PATH_RAW | PATH_REFLECT_WHOLE | PATH_REFLECT_ENVIRONMENT;
        // rt_camera.hlsli LIGHTS_WATER_BENT, which Make gives every picture of RunBent: straight, the mirror alone asks for the sheet.
        picture->more_lights_in_bounce = bent ? (picture->more_lights_in_bounce | 8192u) : (picture->more_lights_in_bounce & ~8192u);
        picture->added["late_reflection"] = {.resource = late.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
        picture->fault = fault;
        // The late surface is the ground itself, polished metal.
        if (mirror == Mirror::LATE) {
          picture->changes = {{LATE, "const LateSurface late = LateSurfaceAt(int2(id.xy));", "LateSurface late;\n  late.position = positions[id.xy];\n  late.normal = float3(0.f, 1.f, 0.f);"},
                              {LATE, "const ForwardSurface own = UnpackForwardSurface(late_material[id.xy], late_drawn[id.xy]);",
                               "ForwardSurface own = (ForwardSurface)0;\n  own.normal = float3(0.f, 1.f, 0.f);\n  own.specular = own.reflectance = 1.f;"}};
        }
      }
      std::vector<double> sums(PICTURE_PIXELS);
      std::vector<float> distances;
      for (uint32_t seed = 0; seed < SEEDS; ++seed) {
        if (mirror != Mirror::MODULE) {
          const bool ran = (mirror == Mirror::LATE) ? picture->Run(LATE, {"LATE_SURFACE", "REFLECT_WHOLE_FORM"}, ConstantsAt(1 + seed, camera), camera, camera)
                                                    : picture->Run("rt_path.cs_6_5.hlsl", {"REFLECT", "REFLECT_WHOLE_FORM"}, ConstantsAt(1 + seed, camera), camera, camera);
          if (!ran) return Check(false, test + ": the kernel");
          const std::vector<Row4> shown = (mirror == Mirror::LATE) ? gpu_->ReadTexture<Row4>(late.Get(), sizeof(Row4)) : picture->Reflection();
          for (size_t pixel = 0; pixel < sums.size(); ++pixel) sums[pixel] += shown[pixel][1] / SEEDS;
          if (mirror == Mirror::HYBRID) {
            distances = picture->HitDistance();
          } else {
            distances.clear();
            for (const Row4& pixel : shown) distances.push_back(pixel[3]);
          }
          continue;
        }
        Chain chain(&*picture);
        chain.frame.lobes = true;
        chain.frame.shine_whole = true;
        chain.frame.sky_first = true;
        twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &chain.frame);
        chain.frame.water_bent = bent;
        chain.frame.reach = RANGE;  // the player's: without it MUTANT_MIRROR_PLAYER_RANGE changes nothing
        chain.frame.arm = twattila::dlaa_helper::PtArm::INITIAL_ONLY;
        chain.Restart(700'000 + (seed * 8));
        if (!chain.WholeFrame(camera)) return Check(false, test + ": the kernels");
        const std::vector<Row4> shown = picture->Reflection();
        for (size_t pixel = 0; pixel < sums.size(); ++pixel) sums[pixel] += shown[pixel][1] / SEEDS;
      }
      const std::vector<Row4> positions = picture->Positions();
      for (size_t pixel = 0; pixel < sums.size(); ++pixel) {
        const Row4& place = positions[pixel];
        if (!(place[3] > 0.f) || std::abs(place[1]) > 0.001f || std::abs(place[0]) > 3.2f || place[2] < 0.35f || place[2] > 5.4f) continue;
        light[sheet ? 0 : 1] += sums[pixel];
        if (!sheet) continue;
        ++pixels;
        const double cosine = eye[1] / std::hypot(place[0] - eye[0], eye[1], place[2] - eye[2]);
        expected += 1. - MirroredBelow(water, cosine);
        elsewhere += (!distances.empty() && !(std::abs((distances[pixel] * cosine / (2. * RANGE)) - 1.) < 0.002)) ? 1 : 0;
      }
    }
    const double count = std::max<double>(static_cast<double>(pixels), 1.);
    const double off = std::isfinite(light[0]) ? std::abs((light[0] / light[1] * count / expected) - 1.) : 1e9;
    const bool whole = pixels >= PICTURE_PIXELS / 20 && std::abs((light[1] / count / 2.) - 1.) < 0.02;  // the cube's light without a sheet
    Check(whole && (fault ? off > 3. * LIMIT || elsewhere > pixels * 9 / 10 : off <= LIMIT && elsewhere == 0),
          std::format("{}: {:.4f} for {:.4f} of the light without the sheet ({:.4f}; {} pixels, {} with another hit distance than the sheet's)", test, light[0] / light[1], expected / count, light[1] / count, pixels, elsewhere));
  }

  // What the denoiser is told of a mirror under a sheet: the water, at its own distance along the mirrored way and with its own level face, at every level.
  void MirrorRecord(bool bent, const std::optional<Fault>& fault) {
    constexpr float SHEET = 20.f;
    const std::string test = std::format("V-6 the record of a mirror under a sheet, {}{}", bent ? "bent" : "straight", Planted(fault));
    const std::array<double, 3> eye = {0., 2., -1.};
    const PictureCamera camera = PictureCameraAt(eye, 0., -0.6);
    std::optional<Picture> picture = Make({.f0 = 0.02f}, {.sheets = {SHEET}, .land = {0.f, 0.f, 0.5f}});
    if (!picture) return Check(false, test + ": the scene");
    // Without PICTURE_EVEN_HITS: it gives the picture's outermost pixels a bright base colour, so the metal there had a matte lobe too, whose paths are no
    // mirror's and leave no record (23 pixels, 12-30).
    picture->more_defines = {"PICTURE_FLAT", "PICTURE_WATER=0"};
    picture->shared_defines = {"UNIFIED_PT", "PATH_REGIR"};
    picture->bounce_range = SHEET / 2.f;
    picture->fault = fault;
    std::map<std::string, ComPtr<ID3D12Resource>> planes;  // rt_pt_psr.hlsli's
    for (const auto& [name, format] : {std::pair{"pt_psr_motion", DXGI_FORMAT_R32G32B32A32_FLOAT}, std::pair{"pt_psr_normal", DXGI_FORMAT_R32G32B32A32_FLOAT}, std::pair{"pt_psr_albedo", DXGI_FORMAT_R32_UINT},
                                       std::pair{"pt_psr_specular", DXGI_FORMAT_R32_UINT}, std::pair{"pt_psr_depth", DXGI_FORMAT_R32_FLOAT}, std::pair{"pt_psr_picture", DXGI_FORMAT_R16G16B16A16_FLOAT}}) {
      planes[name] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, format);
      picture->added[name] = {.resource = planes[name].Get(), .format = format};
    }
    Chain chain(&*picture);
    chain.frame.lobes = true;
    chain.frame.shine_whole = true;
    chain.frame.sky_first = true;
    chain.frame.psr = true;
    twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &chain.frame);
    chain.frame.water_bent = bent;
    chain.frame.reach = SHEET / 2.f;  // V-5's
    chain.Restart(800'000);
    for (uint32_t number = 0; number < 3; ++number) {
      if (!chain.WholeFrame(camera)) return Check(false, test + ": the kernels");
    }
    const std::vector<Row4> positions = picture->Positions();
    const std::vector<float> distances = picture->HitDistance();
    const std::vector<Row4> motions = gpu_->ReadTexture<Row4>(planes.at("pt_psr_motion").Get(), 16);
    const std::vector<Row4> normals = gpu_->ReadTexture<Row4>(planes.at("pt_psr_normal").Get(), 16);
    const auto stamp = static_cast<float>((chain.frame.index & 0x7FFFFFu) + 1u);
    size_t mirrors = 0;
    size_t wrong = 0;
    std::string first;
    for (size_t pixel = 0; pixel < positions.size(); ++pixel) {
      const Row4& place = positions[pixel];
      if (!(place[3] > 0.f) || std::abs(place[1]) > 0.001f || std::abs(place[0]) > 3.2f || place[2] < 0.35f || place[2] > 5.4f) continue;
      ++mirrors;
      const double expected = SHEET * std::hypot(place[0] - eye[0], eye[1], place[2] - eye[2]) / eye[1];
      if (motions[pixel][3] == stamp && std::abs((distances[pixel] / expected) - 1.) < 0.002 && std::abs(normals[pixel][1]) > 0.999f) continue;
      if (!fault && wrong < 40) std::printf("     wrong at x %zu, y %zu: %.3f m for %.3f, normal y %.4f\n", pixel % PICTURE_WIDTH, pixel / PICTURE_WIDTH, distances[pixel], expected, normals[pixel][1]);
      if (++wrong == 1) first = std::format("; pixel {}: {:.3f} m for {:.3f}, normal y {:.4f}, stamp {} for {}", pixel, distances[pixel], expected, normals[pixel][1], motions[pixel][3], stamp);
    }
    Check(mirrors >= PICTURE_PIXELS / 20 && (fault ? wrong > mirrors * 9 / 10 : wrong == 0), std::format("{}: {} of {} pixels wrong{}", test, wrong, mirrors, first));
  }

  void OwnPixel(const std::optional<Fault>& fault) {
    constexpr uint32_t PATH_REFLECTIONS = 2;
    constexpr uint32_t PATH_REFLECT_WHOLE = 2048;
    constexpr uint32_t PATH_REFLECT_ENVIRONMENT = 65536;
    const std::string test = std::format("W-6 the mirror's ray of the water's own pixel, the sheet 2 cm over it{}", fault ? ", PLANTED it meets the sheet" : "");
    const PictureCamera camera = PictureCameraAt({0., 1.2, -3.}, 0., -0.3);
    std::array<std::vector<Row4>, 2> seen;
    std::vector<std::array<uint8_t, 4>> f0;
    for (const bool sheet : {true, false}) {
      std::optional<Picture> picture = Make(RIVER, {.sheets = sheet ? std::vector<float>{0.02f} : std::vector<float>{}});
      if (!picture || !picture->Run("", {"PICTURE_GBUFFER", "PICTURE_WATER=1"}, ConstantsAt(1, camera), camera, camera)) return Check(false, test + ": the scene");
      picture->more_path_flags = PATH_REFLECTIONS | PATH_REFLECT_WHOLE | PATH_REFLECT_ENVIRONMENT;
      picture->fault = fault;
      if (!picture->Run("rt_path.cs_6_5.hlsl", {"REFLECT", "REFLECT_WHOLE_FORM"}, ConstantsAt(1, camera), camera, camera)) return Check(false, test + ": the kernel");
      seen[sheet ? 0 : 1] = picture->Reflection();
      f0 = picture->SpecularF0();
    }
    size_t water = 0;
    size_t darker = 0;
    double light = 0.;
    for (size_t pixel = 0; pixel < f0.size(); ++pixel) {
      if (f0[pixel][3] < 128) continue;
      ++water;
      light += seen[1][pixel][1];
      darker += seen[0][pixel][1] < seen[1][pixel][1] * 0.999f ? 1 : 0;
    }
    const std::string text = std::format("{}: {} of {} pixels darker than without it (mean {:.3f})", test, darker, water, light / std::max<double>(static_cast<double>(water), 1.));
    Check(water > 1000 && light > 0. && (fault ? darker > water / 2 : darker == 0), text);
  }

  void WithoutWater() {
    for (const By by : {By::PATHS, By::EXACT, By::MODULE}) {
      const std::string test = std::format("W-7 no water in the frame's words, {}", Name(by));
      const PictureCamera camera = PictureCameraAt({0., 6., 0.}, 0.3, -0.9);
      std::optional<Picture> untold = Make(RIVER, {.sheets = {1.f}, .told = false});
      std::optional<Picture> none = Make(RIVER, {});
      if (!untold || !none) return Check(false, test + ": the scenes");
      const std::optional<std::vector<Row4>> there = Light(&*untold, camera, by, std::nullopt);
      const std::optional<std::vector<Row4>> bare = Light(&*none, camera, by, std::nullopt);
      if (!there || !bare) return Check(false, test + ": the kernels");
      Check(std::memcmp(there->data(), bare->data(), bare->size() * sizeof(Row4)) == 0, test + ": every byte as without a sheet");
    }
  }

  bool bent_ = false;           // the frame's word: water is a surface
  bool unified_hits_ = false;   // REF_UNIFIED_HITS
  uint32_t bounces_ = 1;
  Gpu* gpu_;
  std::string repository_;
  std::string include_;
  ComPtr<ID3D12Resource> environment_;
  std::optional<SkyMap> even_sky_;
  std::vector<ComPtr<ID3D12Resource>> kept_;
};

}  // namespace tw_rt_pt
