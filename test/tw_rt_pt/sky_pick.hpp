/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sky as the third kind of light a path picks at a surface, and its share of a ray that leaves (R-2580; rt_rtxdi_pt_bridge.hlsli
// PtPickLight, RAB_GetMISWeightForNEE, PtLeavingSky), under a map of the sky (sky_map.hpp), without a sun and without lamps but where they are
// named. Known: the same paths whose leaving rays alone bring the whole sky (CONTROL_SKY_BY_RAYS). No path is cut short (minimum throughput 0)
// but in K5 and K6.
// K1 (part sky_pick), the mean: the initial pass's light past the first surface, with 0 and 1 bounce more, under both maps. Both builds walk
//     the same rays, so their difference has the pick's noise alone. Planted faults: the pick's share 1; its shadow ray 1 m long, or left out. And with 1
//     bounce more beside the sun and the lamps, where one ray serves all three kinds. Planted fault: a kept sky weighed as if the other two
//     had not been asked.
// K2 (part sky_kept), all reuse on at Medium, the first surface's sky in the paths, at the foot of a wall: there the second surface lies too
//     near to be joined, so the sky itself is the kept point, asked again for every pixel that takes it. Against the initial pass alone by
//     rays. NVIDIA's footprint rule keeps a second surface from being joined within a few pixels of the edge alone (there the fault was
//     +4 %, over the whole foot +0.06 % +- 0.13), so the fault is asked with a rule that reaches ten times as far, and the right code with it;
//     under the bright map as in K1, for under the game's even sky the ray's share is near 1 there and the whole fault +1.25 % +- 0.13 (told).
//     Planted fault: that sky without its share, which the initial pass alone must not see.
//     Then the ground at the corner of two walls, the first surface's sky from elsewhere (sky_first off) and no second surface joined, so
//     that every picked sky goes to its neighbours by their own rays, under Game's Look. Planted fault: a neighbour whose ray meets nothing
//     asks the empty surface for the game's scale, which is no number there, and the pixel loses the path it had.
// K3 (part sky_same), identity: a path that ends at a picked sky, and one whose own ray left to it past its second surface, moved onto the
//     surface it came from. Planted faults: the pick's point forgotten; K2's. And the second with the first surface's sky from elsewhere and
//     the light stored with the path doubled, which no shift may take: planted fault, the kept sky worked out anew only with sky_first.
//     A wrong build has to miss its own kind of path and no path of the other kind; the first two at once miss both.
// K4 (part sky_same), path by path beside sun and lamps: without a map the picture is the one without the pick, and another tree's where one is
//     told (one from before the pick). Under both maps CONTROL_SKY_BY_RAYS, the known value of K1 and K2, is that tree's too, whose leaving rays
//     bring the whole sky, with the first ray's sky in the paths and without it. Planted faults without it: the sky looked up along x the wrong
//     way round; the receiver's scale of its other side. Where the other tree has the pick too: LikeAPickingTree, matte and with the shine's
//     tiles. Planted fault: the first ray's sky with a later ray's share.
// K5 (part sky_same): at Fast a dark surface keeps its first ray's sky, and where that sky is not the path's, own_sky all the same. Planted
//     faults: Fast's own cut there; a cut path that ends before its ray.
// K6 (part sky_same): a map asked for that the card does not have (its record's form 0): Medium's paths past dark second surfaces are those of
//     a frame that asked for none, bit by bit. Planted fault: the host's cut as it is.
// Parts sky_slots (K1, K4), sky_slots_kept (K2) and sky_slots_same (K3): the same again where the hits have real materials
// (RT_HIT_MATERIALS, R-2386: slots_room.hlsli's one a picture), with another sky in the cube of the shine than in the map. Planted faults, the
// five that git's own join of the two features had: a picked sky without the point its angle is taken by (K1); its angle twice (K1); the map
// where the shine has its own sky (K1); a kept leaving sky without its share (K2, K3); the share by the lobe that the library is told of (M). And
// one more, a kept leaving sky's share by that lobe (M).
// M (part sky_slots), a direction a pixel 0.04 to 0.1 radians beside a polished surface's mirror: the pick's part, the leaving ray's and
//     that of a kept path that left there, each by the chance of the draws that the surface makes, and the first two together the whole sky: 1 %.
// Part sky_tiles, K1 again where the pick takes an entry of the frame's sky tiles (CONTROL_SKY_TILES, rt_sky_tiles.hlsl): planted faults, the
//     density of a map of 512 texels a side, the torches' tiles in place of the sky's. And their noise beside the walk's down the map
//     (GroupsOfOneTile): a pixel's the same, the mean of 16 x 16 pixels, which share a tile, at most 1.30 times (1 + 255 / 1,024 by theory).
//     Planted fault: the entry too by the group's number. That two frames' tiles differ, and a black map's, tw_rt_di asks.
// NVIDIA room: none. K1 to K6 and M ask how this module's own shares, flags and cuts are joined. Looked at: RTXPT's convergence-test, RTXDI
// FullSample's Cornell box and Khronos' MetalRoughSpheresNoTextures: they are drawn by their own programs, never by these passes, so none of the
// planted faults here could show in them.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./sky_map.hpp"
#include "./slots.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class SkyPickTest {
 public:
  SkyPickTest(Gpu* gpu, std::string repository, std::string include) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)), look_(gpu, SkyMap::Form::GAME_LOOK), bright_(gpu, SkyMap::Form::NVIDIA) {
    cube_ = gpu->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    for (uint32_t side = 0; side < 6; ++side) {
      const std::vector<uint16_t> light(size_t{4} * 4 * 4, DirectX::PackedVector::XMConvertFloatToHalf(std::array<float, 6>{12.f, 0.5f, 3.f, 1.f, 8.f, 0.25f}[side]));
      gpu->Fill(cube_.Get(), side, light.data(), 8);
    }
  }

  void RunMean() {
    for (const bool bright : {false, true}) {
      for (const uint32_t bounces : {0u, 1u}) MeanOfThePick(bright, bounces, false);
      MeanOfThePick(bright, 1, true);
    }
  }
  // K1 and the noise where the paths take the sky from the frame's tiles.
  void RunTiles() {
    tiles_ = gpu_->Writable(uint64_t{TILES_PICKS} * 8);
    for (const bool bright : {false, true}) MeanOfThePick(bright, 1, false, nullptr, true);
    MeanOfThePick(true, 1, true, nullptr, true);
    GroupsOfOneTile();
  }
  void RunKept() {
    for (const bool bright : {false, true}) AtTheFootOfAWall(bright);
    AtTheCorner();
  }
  // `other_tree`: a repository whose paths are the same where there is no map and whose leaving rays bring the whole sky where there is one, or
  // empty.
  void RunSame(const std::string& other_tree) {
    OntoItself();
    LikeAnotherTree(other_tree);
    DarkGround();
    AskedWithoutColours();
  }
  void RunMaterials(const std::string& other_tree) const {
    const Material shiny = Shiny();
    // The normals look away from the triangles', so the light that comes from between the two planes, or through, is asked too.
    const Material leaf = Leaf();
    const Material cloth = {.name = "cloth with a shine", .room = {.base = 0.8f, .bent = 0.35f, .diffuse = 0.6f, .f0 = 0.2f, .roughness = 0.3f}, .thin = true};
    const Material plain_leaf = {.name = "the same leaf in the builds without the shine's code", .room = leaf.room, .plain = true};
    const Material polished = {.name = "polished stone", .room = {.base = 0.6f, .diffuse = 0.4f, .f0 = 0.2f, .roughness = 0.f}};
    const Material metal = {.name = "metal", .room = {.base = 0.7f, .diffuse = 0.f, .f0 = 0.7f, .roughness = 0.5f}, .faults = {{"the dome for the pick of a shine", {{BRIDGE, SLOT_LIGHT, "light_sample.radiance = (density > 0.f) ? PtDome(surface.normal, direction) * (1.f / 3.14159265f) : 0.f;"}}}}};
    MeanOfThePick(true, 1, false, &shiny);
    MeanOfThePick(false, 1, true, &shiny);
    MeanOfThePick(false, 0, false, &leaf);
    MeanOfThePick(true, 0, false, &plain_leaf);
    MeanOfThePick(false, 1, false, &cloth);
    MeanOfThePick(true, 1, false, &polished);
    MeanOfThePick(false, 0, false, &metal);
    BesideTheMirror();
    for (const Material* material : {&shiny, &leaf, &cloth, &polished}) LikeAnotherTree(other_tree, material);
  }
  void RunMaterialsKept() const {
    const Material shiny = Shiny();
    AtTheFootOfAWall(true, &shiny);
    AtTheCorner(&shiny);
  }
  void RunMaterialsSame() const {
    // K3's limit is a matte cosine's: the sky's vertex turns a direction by up to 1e-6 radians, and a lobe of roughness 0.45 falls about five
    // times its light a radian. So a wide one is judged, and that one told.
    Material wide = Shiny();
    wide.name = "stone with a wide shine";
    wide.room.roughness = 1.f;
    OntoItself(&wide);
    const Material leaf = Leaf();
    OntoItself(&leaf);
    const Material cloth = {.name = "cloth with a wide shine", .room = {.base = 0.8f, .bent = 0.35f, .diffuse = 0.6f, .f0 = 0.2f, .roughness = 1.f}, .thin = true};
    OntoItself(&cloth);
    const Material shiny = Shiny();
    OntoItself(&shiny, false);
  }

 private:
  static constexpr double BAR = 0.005;
  static constexpr const char* BY_RAYS = "CONTROL_SKY_BY_RAYS";
  static constexpr const char* BY_TILES = "CONTROL_SKY_TILES";
  static constexpr uint32_t TILES_PICKS = 2 * 1024 * 128;  // the torches' powers' tiles, here empty, then the sky's (rt_rtxdi_bridge.hlsli SkyTiles)
  static constexpr std::array<float, 6> UNEVEN = {4.f, 1.f, 1.f, 0.25f, 2.f, 0.5f};
  static constexpr const char* BRIDGE = "rt_rtxdi_pt_bridge.hlsli";

  struct Fault {
    std::string name;
    std::vector<TextChange> changes;
  };
  // What every surface that a ray meets is made of.
  struct Material {
    std::string name;
    SlotsRoom room;
    bool thin = false;
    bool plain = false;              // the builds without the shine's code (PT_MATTE)
    std::vector<Fault> faults = {};  // K1's
  };
  static constexpr const char* SLOT_LIGHT = "light_sample.radiance = (density > 0.f) ? PtSkyToward(surface, direction) * (1.f / 3.14159265f) : 0.f;";
  static Material Leaf() { return {.name = "a half-open leaf", .room = {.base = 0.3f, .opacity = 0.5f, .kind = MATERIAL_KIND_LEAF, .bent = 0.87f, .diffuse = 0.3f}}; }
  static Material Shiny() {
    return {.name = "stone with a shine",
            .room = {.bent = 0.35f, .f0 = 0.3f, .roughness = 0.45f},
            .faults = {{"a picked sky without its point", {{BRIDGE, "    light_sample.shown = light_sample.position;\n    // Without its angle", "    // Without its angle"}}},
                       {"the picked sky's angle twice", {{BRIDGE, SLOT_LIGHT, "light_sample.radiance = (density > 0.f) ? PtSkyToward(surface, direction) * density : 0.f;"}}}}};
  }
  // `picture`, still to be made, of `material`; the buffer has to live as long. No material: as it is.
  ComPtr<ID3D12Resource> Wear(const Material* material, Picture* picture) const {
    if (material == nullptr) return nullptr;
    picture->thin = material->thin;
    picture->added["environment"] = {.resource = cube_.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
    ComPtr<ID3D12Resource> frame = GiveMaterial(gpu_, repository_, material->room, picture);
    if (material->plain) {
      picture->module_defines.emplace_back("PT_MATTE");
    }
    return frame;
  }
  static std::string On(const Material* material) { return (material == nullptr) ? "" : ", " + material->name; }
  static Fault SlotSkyWhole() { return {"a kept leaving sky without its share", {{BRIDGE, "radiance = PtLeavingSky(surface, direction, SlotDensity(slot, surface.view_direction, direction));", "radiance = PtSkyToward(surface, direction);"}}}; }
  static Fault SkyWhole() { return {"a kept leaving sky without its share", {{BRIDGE, "if (to_sky) radiance = RAB_IsSurfaceValid(surface) ? sky : PtLeavingPart(sky, sky_direction, lobe);", "if (to_sky) radiance = sky;"}}}; }

  // The least footprint of a joined surface a hundred times NVIDIA's (minConnectionFootprint 0.02): about ten times the distance. Any rule is
  // unbiased, a path it refuses is moved by its random numbers.
  // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/PathReconnectibility.hlsli:44-56 RTXDI_CalculateFootprintParameters.
  static TextChange JoinedFromFarther(const std::string& footprints = "100.f") {
    constexpr const char* RULE = "primaryRayFootprint * localMinConnectionFootprint * localMinConnectionFootprint;";
    return {"PathReconnectibility.hlsli", std::string("footprintThreshold = ") + RULE, "footprintThreshold = " + footprints + " * " + RULE};
  }

  static double Brightness(const Row4& light) { return (0.2126 * light[0]) + (0.7152 * light[1]) + (0.0722 * light[2]); }

  Picture Under(const SkyMap* map) const {
    Picture picture(gpu_, repository_, include_);
    picture.lamps_lit = false;
    picture.sun_up = false;
    picture.sky_cube = UNEVEN;
    if (map != nullptr) {
      map->HangOver(&picture);
    }
    return picture;
  }

  // What the initial pass stores for a frame, a pixel's brightness; nothing if a pass fails. The G-buffer is there.
  static std::vector<double> Stored(Picture* picture, const PictureCamera& camera, const PtFrame& frame, const std::vector<std::string>& defines) {
    const PtConstants constants = MakePtConstants(frame);
    if (std::ranges::find(defines, BY_TILES) != defines.end() && !picture->Run("rt_sky_tiles.hlsl", {}, constants, camera, camera)) return {};
    if (!picture->Run("rt_pt_initial.hlsl", defines, constants, camera, camera) || !picture->Run("", {"PICTURE_STORED"}, constants, camera, camera)) return {};
    std::vector<double> light;
    light.reserve(PICTURE_PIXELS);
    for (const Row4& row : picture->Rows(PICTURE_PIXELS)) light.push_back(Brightness(row));
    return light;
  }
  static PtFrame FrameAt(const PictureCamera& camera, uint32_t index) {
    return {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = index, .reconstructed = true, .eye = camera.eye, .previous_eye = camera.eye, .second_previous_eye = camera.eye, .arm = PtArm::INITIAL_ONLY, .minimum_throughput = 0.f};
  }

  // More frames until three standard errors are under the bar; never another bar.
  void MeanOfThePick(bool bright, uint32_t bounces, bool three_kinds, const Material* material = nullptr, bool by_tiles = false) const {
    const size_t LEAST = (material == nullptr) ? 256 : 1024;
    constexpr size_t MOST = 8192;
    const std::string test = std::format("K1{}, {}, Bounces {}{}{}", On(material), bright ? "a bright side" : "Game's Look", bounces + 1, three_kinds ? ", sun and lamps too" : "", by_tiles ? ", from tiles" : "");
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    Picture picture = Under(bright ? &bright_ : &look_);
    picture.lamps_lit = three_kinds;
    picture.sun_up = three_kinds;
    if (by_tiles) {
      HangTiles(&picture);
    }
    const ComPtr<ID3D12Resource> worn = Wear(material, &picture);
    if (!picture.Create() || !picture.Run("", {"PICTURE_GBUFFER"}, MakePtConstants(FrameAt(camera, 1)), camera, camera)) return Check(false, test + ": the scene");
    std::vector<Fault> builds = {Fault{}};
    if (by_tiles) {
      if (bright && !three_kinds) {
        builds.push_back({"the density of a map of 512", {{BRIDGE, "inverse_chance / SKY_TEXEL_DENSITY)", "inverse_chance / (0.25f * SKY_TEXEL_DENSITY))"}}});
        builds.push_back({"the torches' tiles", {{BRIDGE, "RTXDI_RandomlySelectRISTile(coherent_rng, SkyTiles())", "RTXDI_RandomlySelectRISTile(coherent_rng, RegirLightTiles())"}}});
      }
    } else if (material != nullptr) {
      if (!three_kinds) builds.insert(builds.end(), material->faults.begin(), material->faults.end());
    } else if (three_kinds) {
      builds.push_back({"a kept sky weighed as if the other kinds had not been asked", {{BRIDGE, "  joined.M = 1.f;", "  joined.M = 1.f; if (sky_kept) joined.weightSum = sky_pick.weightSum;"}}});
    } else if (bright && bounces == 1) {
      builds.push_back({"the pick's share 1", {{BRIDGE, "  return light_sample.share;", "  return 1.f;"}}});
      builds.push_back({"the pick's ray 1 m long", {{BRIDGE, "    range = PT_REACH;", "    range = 1.f;"}}});
      builds.push_back({"the pick's ray left out", {{BRIDGE, "    range = PT_REACH;", "    return true;"}}});
    }
    for (const Fault& fault : builds) {
      const bool good = fault.changes.empty();
      std::vector<double> apart;
      std::array<double, 2> light = {};  // the pick's build, the rays'
      std::array<double, 2> squares = {};
      Mean off;
      while (apart.size() < (good ? MOST : LEAST)) {
        PtFrame frame = FrameAt(camera, static_cast<uint32_t>(apart.size()) + 1);
        frame.bounces = bounces;
        picture.changes = fault.changes;
        const std::vector<double> picked = Stored(&picture, camera, frame, by_tiles ? std::vector<std::string>{BY_TILES} : std::vector<std::string>{});
        picture.changes.clear();
        const std::vector<double> by_rays = Stored(&picture, camera, frame, {BY_RAYS});
        if (picked.empty() || by_rays.empty()) return Check(false, test + ": the pass");
        double difference = 0.;
        for (size_t pixel = 0; pixel < picked.size(); ++pixel) {
          difference += picked[pixel] - by_rays[pixel];
          light[0] += picked[pixel];
          light[1] += by_rays[pixel];
          squares[0] += picked[pixel] * picked[pixel];
          squares[1] += by_rays[pixel] * by_rays[pixel];
        }
        apart.push_back(difference);
        if (apart.size() % LEAST != 0) continue;
        off = MeanOf(apart);
        const double whole = std::max(light[1] / static_cast<double>(apart.size()), 1e-9);
        off.value /= whole;
        off.error /= whole;
        if (3. * off.error <= BAR) break;
      }
      const std::string text = std::format("{}{}: the pick against rays alone {:+.3f} % +- {:.3f} ({} frames)", good ? "" : fault.name + " is seen: ", test, 100. * off.value, 100. * off.error, apart.size());
      if (good) {
        Check(light[1] > 0. && std::abs(off.value) <= BAR && 3. * off.error <= BAR, text);
        // Told, no bar: one path's light squared, over the picture, against the mean's square.
        const auto spread = [&](size_t build) { return squares[build] * static_cast<double>(apart.size() * PICTURE_PIXELS) / (light[build] * light[build]); };
        std::printf("     %s: a path's mean square over its squared mean: %.2f by the pick, %.2f by rays alone\n", test.c_str(), spread(0), spread(1));
      } else {
        Check(std::abs(off.value) - (3. * off.error) > 3. * BAR, text);
      }
    }
  }

  void HangTiles(Picture* picture) const { picture->added["regir_cells"] = {.resource = tiles_.Get(), .format = DXGI_FORMAT_R32G32_UINT, .elements = TILES_PICKS}; }

  // The new paths' noise from frame to frame, of a pixel and of the mean of 16 x 16 of them, from the tiles over that by the walk.
  void GroupsOfOneTile() const {
    constexpr uint32_t FRAMES = 256;
    constexpr uint32_t GROUP = 16;
    constexpr uint32_t COLUMNS = PICTURE_WIDTH / GROUP;
    constexpr uint32_t ROWS = PICTURE_HEIGHT / GROUP;
    const std::string test = "K1, the noise of pixels that share a tile";
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    Picture picture = Under(&bright_);
    HangTiles(&picture);
    if (!picture.Create() || !picture.Run("", {"PICTURE_GBUFFER"}, MakePtConstants(FrameAt(camera, 1)), camera, camera)) return Check(false, test + ": the scene");
    // The variance over the frames, summed over the pixels and over the groups; empty: a pass failed.
    const auto variances_of = [&](uint32_t first, const std::vector<std::string>& defines) {
      std::array<std::vector<double>, 2> sums = {std::vector<double>(PICTURE_PIXELS), std::vector<double>(size_t{COLUMNS} * ROWS)};
      std::array<std::vector<double>, 2> squares = sums;
      std::vector<double> variances;
      for (uint32_t number = 0; number < FRAMES; ++number) {
        const std::vector<double> light = Stored(&picture, camera, FrameAt(camera, first + number), defines);
        if (light.empty()) return variances;
        std::vector<double> groups(sums[1].size());
        for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          const uint32_t column = pixel % PICTURE_WIDTH / GROUP;
          const uint32_t row = pixel / PICTURE_WIDTH / GROUP;
          if (column < COLUMNS && row < ROWS) groups[(row * COLUMNS) + column] += light[pixel] / (GROUP * GROUP);
        }
        for (size_t kind = 0; kind < sums.size(); ++kind) {
          const std::vector<double>& values = (kind == 0 ? light : groups);
          for (size_t place = 0; place < values.size(); ++place) {
            sums[kind][place] += values[place];
            squares[kind][place] += values[place] * values[place];
          }
        }
      }
      for (size_t kind = 0; kind < sums.size(); ++kind) {
        double whole = 0.;
        for (size_t place = 0; place < sums[kind].size(); ++place) whole += (squares[kind][place] / FRAMES) - std::pow(sums[kind][place] / FRAMES, 2.);
        variances.push_back(whole);
      }
      return variances;
    };
    const std::vector<double> walk = variances_of(1, {});
    const std::vector<double> walk_again = variances_of(1 + FRAMES, {});
    const std::vector<double> tiles = variances_of(1, {BY_TILES});
    picture.changes = {{BRIDGE, "RTXDI_RandomlySelectEnvironmentLightUVFromRISTile(rng, tile,", "RTXDI_RandomlySelectEnvironmentLightUVFromRISTile(coherent_rng, tile,"}};
    const std::vector<double> one_entry = variances_of(1, {BY_TILES});
    if (walk.empty() || walk_again.empty() || tiles.empty() || one_entry.empty()) return Check(false, test + ": the pass");
    std::printf("     %s: the walk's other %u frames: a pixel %.3f, a group %.3f of the first's\n", test.c_str(), FRAMES, walk_again[0] / walk[0], walk_again[1] / walk[1]);
    Check(std::abs((tiles[0] / walk[0]) - 1.) <= 0.03 && tiles[1] / walk[1] <= 1.30, std::format("{}: a pixel's {:.3f} of the walk's (0.97 to 1.03), a group's {:.3f} (at most 1.30)", test, tiles[0] / walk[0], tiles[1] / walk[1]));
    Check(one_entry[1] / walk[1] > 3., std::format("one entry a group is seen: {}: a group's {:.1f}", test, one_entry[1] / walk[1]));
  }

  void AtTheFootOfAWall(bool bright, const Material* material = nullptr) const {
    constexpr size_t LEAST = 128;
    constexpr size_t MOST = 4096;
    constexpr uint32_t FRAMES = 4;
    constexpr std::array<const char*, 2> REGIONS = {"wall and ground within 0.6 m of the edge", "ground 0.6 to 4 m from it"};
    const std::string test = std::format("K2{}, {}", On(material), bright ? "a bright side" : "Game's Look");
    const PictureCamera camera = PictureCameraAt({4., 2.5, 0.}, -1.5707963, -0.6);
    Picture picture = Under(bright ? &bright_ : &look_);
    picture.more_defines = {"PICTURE_FLAT", "PICTURE_EVEN_HITS", "PICTURE_ONE_COLOUR"};
    const ComPtr<ID3D12Resource> worn = Wear(material, &picture);
    const std::vector<std::string> own_defines = picture.module_defines;
    if (!picture.CreateUnderSky(SkyScene::WALL)) return Check(false, test + ": the scene");
    // The regions' light in the last of FRAMES frames with all reuse, or in that frame's new paths alone; below 0: a pass failed.
    std::array<std::vector<size_t>, 2> pixels;
    const auto light_of = [&](size_t start, bool reused, const std::vector<std::string>& defines) {
      std::array<double, 2> light = {-1., -1.};
      Chain chain(&picture);
      chain.frame.sky_first = true;
      twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &chain.frame);
      chain.frame.arm = reused ? PtArm::UNBIASED : PtArm::INITIAL_ONLY;
      chain.frame.minimum_throughput = 0.f;
      const uint32_t frames = (reused ? FRAMES : 1);
      chain.Restart(3'000'000 + (static_cast<uint32_t>(start) * 8) + FRAMES - frames);
      picture.module_defines.insert(picture.module_defines.end(), defines.begin(), defines.end());
      bool ran = true;
      for (uint32_t number = 0; ran && number < frames; ++number) ran = chain.WholeFrame(camera);
      picture.module_defines = own_defines;
      if (!ran) return light;
      if (pixels[0].empty()) {
        const std::vector<Row4> positions = picture.Positions();
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          const Row4& at = positions[pixel];
          if (!(at[3] > 0.f) || at[0] < -0.001f) continue;
          const float from_edge = std::max(at[0], at[1]);
          if (from_edge > 0.02f && from_edge < 0.6f) {
            pixels[0].push_back(pixel);
          } else if (at[1] < 0.001f && at[0] >= 0.6f && at[0] < 4.f) {
            pixels[1].push_back(pixel);
          }
        }
        if (pixels[0].size() < 1000 || pixels[1].size() < 1000) return light;
      }
      const std::vector<Row4> bounce = picture.Bounce();
      for (size_t region = 0; region < pixels.size(); ++region) {
        light[region] = 0.;
        for (const size_t pixel : pixels[region]) light[region] += Brightness(bounce[pixel]);
      }
      return light;
    };
    struct Build {
      std::string name;
      Fault fault;
      std::vector<std::string> defines;
      bool reused = true;
      bool wrong = false;  // has to miss the bar at the foot of the wall
    };
    Fault farther = (material == nullptr) ? SkyWhole() : SlotSkyWhole();
    farther.changes.push_back(JoinedFromFarther());
    std::vector<Build> builds = {{.name = "the pick, reused"},
                                       {.name = "rays alone, reused", .defines = {BY_RAYS}},
                                       {.name = "the pick, reused, joined from ten times as far", .fault = {.changes = {JoinedFromFarther()}}},
                                       {.name = "a kept leaving sky without its share, reused, joined from ten times as far", .fault = farther, .wrong = true},
                                       {.name = "the same without reuse", .fault = SkyWhole(), .reused = false}};
    if (material != nullptr) {
      builds = {builds[2], builds[3]};
    }
    for (const Build& build : builds) {
      std::array<std::vector<double>, 2> apart;
      std::array<double, 2> known = {};
      std::array<Mean, 2> off;
      bool settled = false;
      while (!settled && apart[0].size() < (build.wrong ? LEAST : MOST)) {
        const size_t start = apart[0].size();
        picture.changes = build.fault.changes;
        const std::array<double, 2> asked = light_of(start, build.reused, build.defines);
        picture.changes.clear();
        const std::array<double, 2> by_rays = light_of(start, false, {BY_RAYS});
        if (asked[0] < 0. || by_rays[0] < 0.) return Check(false, std::format("{}: the passes ({} and {} pixels)", test, pixels[0].size(), pixels[1].size()));
        for (size_t region = 0; region < apart.size(); ++region) {
          apart[region].push_back(asked[region] - by_rays[region]);
          known[region] += by_rays[region];
        }
        if (apart[0].size() % LEAST != 0) continue;
        settled = true;
        for (size_t region = 0; region < apart.size(); ++region) {
          off[region] = MeanOf(apart[region]);
          const double whole = std::max(known[region] / static_cast<double>(apart[region].size()), 1e-9);
          off[region].value /= whole;
          off[region].error /= whole;
          settled = settled && 3. * off[region].error <= BAR;
        }
      }
      for (size_t region = 0; region < apart.size(); ++region) {
        const std::string text = std::format("{}{}, {}, {}: against new paths by rays alone {:+.3f} % +- {:.3f} ({} pixels, {} starts)", build.wrong ? "seen: " : "", test, build.name, REGIONS[region], 100. * off[region].value, 100. * off[region].error, pixels[region].size(), apart[region].size());
        if (!build.wrong) {
          Check(known[region] > 0. && std::abs(off[region].value) <= BAR && 3. * off[region].error <= BAR, text);
        } else if (region == 0 && bright) {
          Check(off[region].value - (3. * off[region].error) > 3. * BAR, text);
        } else {
          std::printf("     %s\n", text.c_str());
        }
      }
    }
  }

  void AtTheCorner(const Material* material = nullptr) const {
    constexpr size_t STEP = 128;
    constexpr size_t MOST = 4096;
    constexpr uint32_t FRAMES = 4;
    const std::string test = std::format("K2{}, Game's Look, at a corner, no second surface joined", On(material));
    const PictureCamera camera = PictureCameraAt({1.1, 1.2, -1.1}, -0.78539816, -0.657);
    Picture picture = Under(&look_);
    picture.more_defines = {"PICTURE_FLAT", "PICTURE_EVEN_HITS", "PICTURE_ONE_COLOUR"};
    const ComPtr<ID3D12Resource> worn = Wear(material, &picture);
    const std::vector<std::string> own_defines = picture.module_defines;
    if (!picture.CreateUnderSky(SkyScene::HOUSE)) return Check(false, test + ": the scene");
    std::vector<size_t> ground;  // within 2 m of the corner
    const auto light_of = [&](size_t start, bool reused) {
      Chain chain(&picture);
      twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &chain.frame);
      chain.frame.arm = reused ? PtArm::UNBIASED : PtArm::INITIAL_ONLY;
      chain.frame.minimum_throughput = 0.f;
      const uint32_t frames = (reused ? FRAMES : 1);
      chain.Restart(5'000'000 + (static_cast<uint32_t>(start) * 8) + FRAMES - frames);
      if (!reused) {
        picture.module_defines.emplace_back(BY_RAYS);
      }
      bool ran = true;
      for (uint32_t number = 0; ran && number < frames; ++number) ran = chain.WholeFrame(camera);
      picture.module_defines = own_defines;
      if (!ran) return -1.;
      if (ground.empty()) {
        const std::vector<Row4> positions = picture.Positions();
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          const Row4& at = positions[pixel];
          if (at[3] > 0.f && at[1] < 0.001f && std::hypot(at[0], at[2]) < 2.f) {
            ground.push_back(pixel);
          }
        }
        if (ground.size() < 1000) return -1.;
      }
      const std::vector<Row4> bounce = picture.Bounce();
      double light = 0.;
      for (const size_t pixel : ground) light += Brightness(bounce[pixel]);
      return light;
    };
    const TextChange empty_asked = (material == nullptr) ? TextChange{BRIDGE, "(density > 0.f) ? PtSkyToward(surface, direction) * density : 0.f;", "PtSkyToward(surface, direction) * density;"}
                                                         : TextChange{BRIDGE, "(density > 0.f) ? PtSkyToward(surface, direction) * (1.f / 3.14159265f) : 0.f;", "PtSkyToward(surface, direction) * (1.f / 3.14159265f);"};
    const std::vector<Fault> builds = {{"", {JoinedFromFarther("1e6f")}}, {"an empty surface asked for the sky", {empty_asked, JoinedFromFarther("1e6f")}}};
    for (const Fault& build : builds) {
      const bool good = build.name.empty();
      std::vector<double> apart;
      double known = 0.;
      Mean off;
      while (apart.size() < MOST) {
        picture.changes = build.changes;
        const double asked = light_of(apart.size(), true);
        picture.changes.clear();
        const double by_rays = light_of(apart.size(), false);
        if (asked < 0. || by_rays < 0.) return Check(false, std::format("{}: the passes ({} pixels)", test, ground.size()));
        apart.push_back(asked - by_rays);
        known += by_rays;
        if (apart.size() % STEP != 0) continue;
        off = MeanOf(apart);
        const double whole = std::max(known / static_cast<double>(apart.size()), 1e-9);
        off.value /= whole;
        off.error /= whole;
        if (3. * off.error <= BAR) break;
      }
      const std::string text = std::format("{}{}, the pick, reused: against new paths by rays alone {:+.3f} % +- {:.3f} ({} pixels, {} starts)", good ? "" : build.name + " is seen: ", test, 100. * off.value, 100. * off.error, ground.size(), apart.size());
      Check(good ? (known > 0. && std::abs(off.value) <= BAR && 3. * off.error <= BAR) : (-off.value - (3. * off.error) > 3. * BAR), text);
    }
  }

  // The identity kernel (rt_pt_bridge_lab.hlsl) at the foot of the box, where a second surface is too near to be joined.
  void OntoItself(const Material* material = nullptr, bool judged = true) const {
    const PictureCamera camera = PictureCameraAt({0.6, 0.7, 3.5}, 1.5707963, -0.4);
    Picture picture = Under(&bright_);
    const ComPtr<ID3D12Resource> worn = Wear(material, &picture);
    if (!picture.Create()) return Check(false, "K3: the scene");
    struct Build {
      Fault fault;
      std::vector<std::string> defines;
      std::array<bool, 2> wrong = {};  // the kinds it has to miss: the pick's, the leaving ray's
    };
    const TextChange doubled = {BRIDGE, "  const float3 vertex = position;", "  const float3 vertex = position; radiance *= 2.f;"};
    std::vector<Build> builds = {Build{}, {.fault = {.name = "the pick's point forgotten"}, .defines = {"MUTANT_RECORD_POINT_LOST"}, .wrong = {true, false}}, {.fault = SkyWhole(), .wrong = {false, true}},
                                       {.fault = {.name = "both of these at once", .changes = SkyWhole().changes}, .defines = {"MUTANT_RECORD_POINT_LOST"}, .wrong = {true, true}},
                                       {.fault = {.name = "the first surface's sky from elsewhere, the stored light doubled", .changes = {doubled}}, .defines = {"PT_LAB_SKY_ELSEWHERE"}},
                                       {.fault = {.name = "the same, the kept sky worked out anew only with sky_first", .changes = {doubled, {BRIDGE, "  if (to_sky) radiance = RAB_IsSurfaceValid(surface) ?", "  if (to_sky && PT_FIRST_SKY) radiance = RAB_IsSurfaceValid(surface) ?"}}}, .defines = {"PT_LAB_SKY_ELSEWHERE"}, .wrong = {false, true}}};
    if (material != nullptr) {
      builds = {builds[0], builds[1], {.fault = SlotSkyWhole(), .wrong = {false, true}}};
    }
    if (!judged) builds.resize(1);
    for (const Build& build : builds) {
      std::array<size_t, 2> paths = {};  // the picked sky's, the leaving ray's
      std::array<size_t, 2> over = {};
      std::array<double, 2> largest = {};  // over its limit
      size_t beside = 0;                   // a leaving ray's sky whose direction came back in the map's texel beside
      std::vector<std::string> defines = {"PATH_PROBE", "PT_LAB_IDENTITY", "PT_LAB_IDENTITY_RAW"};
      defines.insert(defines.end(), build.defines.begin(), build.defines.end());
      picture.changes = build.fault.changes;
      for (uint32_t number = 1; number <= 64; ++number) {
        const PtConstants constants = MakePtConstants(FrameAt(camera, number));
        if (!picture.Run("", {"PICTURE_GBUFFER"}, constants, camera, camera) || !picture.Run("rt_pt_bridge_lab.hlsl", defines, constants, camera, camera)) return Check(false, "K3: the kernel");
        for (const Row4& path : picture.Bounce()) {
          const auto bits = static_cast<uint32_t>(path[0]);  // rt_pt_bridge_lab.hlsl IDENTITY_*
          const bool picked = (bits & 3u) == 3u && (bits & 4u) != 0;
          const bool left = (bits & 3u) == 2u && (bits & 8u) != 0;
          if (!picked && !left) continue;
          if (left && (bits & 4u) != 0) {
            ++beside;
            continue;
          }
          const size_t kind = (picked ? 0 : 1);
          const double limit = (picked ? 1e-5 : std::max(1e-5, 1e-6 / path[3]));
          const double error = std::max(path[1] / limit, path[2] / 1e-5);
          ++paths[kind];
          largest[kind] = std::max(largest[kind], error);
          over[kind] += (error <= 1.) ? 0 : 1;
        }
      }
      picture.changes.clear();
      const std::string text = std::format("K3{}{}{}: moved onto its own surface, a path that picked the sky: {} of {} over the limit, by at most {:.3g} times; one that left to it further on: {} of {}, {:.3g} times; {} more in the texel beside",
                                           On(material), (build.wrong[0] || build.wrong[1]) ? " seen: " : build.fault.name.empty() ? "" : ", ", build.fault.name, over[0], paths[0], largest[0], over[1], paths[1], largest[1], beside);
      if (!judged) {
        std::printf("     %s\n", text.c_str());
        continue;
      }
      bool holds = beside * 10'000 <= paths[1] + beside;
      for (size_t kind = 0; kind < paths.size(); ++kind) {
        // The leaving ray's share is under 0.99 nearly everywhere.
        holds = holds && paths[kind] >= 1000 && (build.wrong[kind] ? over[kind] * 10 >= paths[kind] * 9 : over[kind] == 0);
      }
      Check(holds, text);
    }
  }

  // A tree that has the pick has the same paths. What a new path stores: the same number. What all reuse shows: with every sum as written
  // the same bits, too; as it ships the replay's sums are the driver's to fuse, so no pixel in a thousand by more than 0.1 % (forms.hpp's bar),
  // and the mean within 1e-4 or three standard errors of the pixels' differences.
  void LikeAPickingTree(const std::string& other_tree, const Material* material) const {
    constexpr uint32_t FRAMES = 4;
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    const Fault shared = {"the first ray's sky with a later ray's share", {{BRIDGE, "      } else if (!primary) {\n#if defined(MUTANT_WATER_LEAVING_PART)", "      } else {\n#if defined(MUTANT_WATER_LEAVING_PART)"}}};
    const ComPtr<ID3D12Resource> lobe_weight = gpu_->Texture(1, 1, DXGI_FORMAT_R16_UNORM);
    for (const bool shines : {false, true}) {
      if (shines && material != nullptr) continue;
      for (const SkyMap* map : {static_cast<const SkyMap*>(nullptr), &look_, &bright_}) {
        std::array<Picture, 2> pictures = {Under(map), Picture(gpu_, other_tree, include_)};
        std::array<ComPtr<ID3D12Resource>, 2> worn;
        for (size_t tree = 0; tree < pictures.size(); ++tree) {
          Picture& picture = pictures[tree];
          picture.sky_cube = UNEVEN;
          picture.lamps_lit = true;
          picture.sun_up = true;
          if (tree == 1 && map != nullptr) {
            map->HangOver(&picture);
          }
          if (shines) {
            picture.more_defines = {"PICTURE_SHINE"};
            picture.added["environment"] = {.resource = cube_.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
            picture.added["reflect_lobe_weight"] = {.resource = lobe_weight.Get(), .format = DXGI_FORMAT_R16_UNORM};
          }
          worn[tree] = Wear(material, &picture);
          if (!picture.Create()) return Check(false, "K4: the scene");
        }
        struct Parting {
          size_t lit = 0;
          size_t shiny = 0;
          size_t other = 0;  // not the same bits
          size_t apart = 0;  // by more than 1e-3 of the light
          double most = 0.;  // of its light, among those that are not apart
          std::array<double, 2> light = {};
          double squares = 0.;
        };
        const auto part = [](const std::vector<Row4>& own, const std::vector<Row4>& its, bool shine, Parting* parting) {
          for (size_t pixel = 0; pixel < own.size(); ++pixel) {
            const std::array<double, 2> light = {Brightness(own[pixel]), Brightness(its[pixel])};
            const bool same = own[pixel] == its[pixel];
            parting->other += same ? 0 : 1;
            if (!same || light[1] > 0.) {
              ++(shine ? parting->shiny : parting->lit);
            }
            const double change = std::abs(light[0] - light[1]);
            if (!(change <= 1e-3 * light[1])) {
              ++parting->apart;
            } else if (light[1] > 0.) {
              parting->most = std::max(parting->most, change / light[1]);
            }
            for (size_t tree = 0; tree < light.size(); ++tree) parting->light[tree] += light[tree];
            parting->squares += change * change;
          }
        };
        const std::string test = std::format("{}{}, {}", On(material), shines ? ", tiles with a shine" : "", (map == nullptr) ? "no map" : (map == &look_) ? "Game's Look" : "a bright side");
        const auto told = [](const Parting& parting) {
          return std::format("{} of {} pixels ({} of the shine) have other bits, {} are more than 1e-3 apart, the rest by at most {:.1e}; the mean light is {:.7f} of the other's", parting.other, parting.lit + parting.shiny, parting.shiny, parting.apart,
                             parting.most, parting.light[0] / std::max(parting.light[1], 1e-9));
        };
        for (const bool good : {true, false}) {
          if (!good && map == nullptr) continue;  // no pick, so a share of 1
          pictures[0].changes = good ? std::vector<TextChange>{} : shared.changes;
          const std::string name = good ? "" : " seen, " + shared.name;
          Parting fresh;
          for (uint32_t index = 1; index <= FRAMES; ++index) {
            PtFrame frame = FrameAt(camera, index);
            frame.sky_first = true;
            frame.lobes = shines;
            frame.shine_whole = shines;
            std::array<std::vector<Row4>, 2> stored;
            for (size_t tree = 0; tree < pictures.size(); ++tree) {
              const PtConstants constants = MakePtConstants(frame);
              if (!pictures[tree].Run("", {"PICTURE_GBUFFER"}, constants, camera, camera) || !pictures[tree].Run("rt_pt_initial.hlsl", {}, constants, camera, camera)
                  || !pictures[tree].Run("", {"PICTURE_STORED"}, constants, camera, camera)) {
                return Check(false, "K4: the passes");
              }
              stored[tree] = pictures[tree].Rows(PICTURE_PIXELS);
            }
            part(stored[0], stored[1], false, &fresh);
          }
          Check(fresh.lit >= 10'000 && (good ? fresh.other == 0 : fresh.apart * 10 >= fresh.lit), std::format("K4{}{}: the new paths off the other tree's, both with the pick: {}", name, test, told(fresh)));
          for (const bool strict : {true, false}) {
            if (!good && strict) continue;
            std::array<std::unique_ptr<Chain>, 2> chains;
            const std::vector<std::string> own_defines = pictures[0].module_defines;
            for (size_t tree = 0; tree < pictures.size(); ++tree) {
              if (strict) {
                pictures[tree].module_defines.emplace_back(STRICT_DEFINE);
              }
              chains[tree] = std::make_unique<Chain>(&pictures[tree]);
              PtFrame& frame = chains[tree]->frame;
              frame.sky_first = true;
              frame.lobes = shines;
              frame.shine_whole = shines;
              twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &frame);
              frame.arm = PtArm::SHIPPED;
              chains[tree]->Restart(7'000'000);
            }
            Parting shown;
            for (uint32_t number = 0; number < FRAMES; ++number) {
              if (!chains[0]->WholeFrame(camera) || !chains[1]->WholeFrame(camera)) return Check(false, "K4: the passes with reuse");
              part(pictures[0].Bounce(), pictures[1].Bounce(), false, &shown);
              if (shines) {
                part(pictures[0].Reflection(), pictures[1].Reflection(), true, &shown);
              }
            }
            for (Picture& picture : pictures) picture.module_defines = own_defines;
            const double error = std::max(1e-4 * shown.light[1], 3. * std::sqrt(shown.squares));
            const bool alike = strict ? shown.other == 0 : (shown.apart * 1000 <= shown.lit + shown.shiny && std::abs(shown.light[0] - shown.light[1]) <= error);
            Check(shown.lit >= 10'000 && (!shines || shown.shiny >= 1'000) && (good ? alike : !alike), std::format("K4{}{}: all reuse off the other tree's, {}: {}", name, test, strict ? "every sum as written" : "as it ships", told(shown)));
          }
        }
      }
    }
  }

  // Sun, lamps and the six colours. Without a map nothing picks the sky and no number is drawn for it; nor in the known value's build.
  void LikeAnotherTree(const std::string& other_tree, const Material* material = nullptr) const {
    if (!other_tree.empty()) {
      std::ifstream bridge(other_tree + "\\src\\games\\twattila\\dlaa_helper\\" + BRIDGE);
      if (std::string(std::istreambuf_iterator<char>(bridge), {}).find("PT_PICKED_SKY") != std::string::npos) return LikeAPickingTree(other_tree, material);
    }
    constexpr uint32_t FRAMES = 32;
    constexpr const char* TOWARD = "return SkyLight(PT_SKY_DIRECTION(direction), shade, 0.f) * SkyCalibration((dot(direction, normal) < 0.f) ? -normal : normal);";
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    struct Pair {
      std::string name;
      std::vector<std::string> defines;  // this tree's build
      bool other_tree = true;            // else this tree's without the pick
      std::vector<TextChange> changes = {};
      bool sky_first = true;
    };
    const Fault turned = {"the sky looked up the wrong way round", {{BRIDGE, TOWARD, "return SkyLight(PT_SKY_DIRECTION(direction * float3(-1.f, 1.f, 1.f)), shade, 0.f) * SkyCalibration((dot(direction, normal) < 0.f) ? -normal : normal);"}}};
    const Fault other_side = {"the receiver's scale of its other side", {{BRIDGE, TOWARD, "return SkyLight(PT_SKY_DIRECTION(direction), shade, 0.f) * SkyCalibration((dot(direction, normal) < 0.f) ? normal : -normal);"}}};
    for (const SkyMap* map : {static_cast<const SkyMap*>(nullptr), &look_, &bright_}) {
      const std::string sky = (map == nullptr) ? "no map" : (map == &look_) ? "Game's Look" : "a bright side";
      std::vector<Pair> pairs;
      if (map == nullptr) {
        pairs = {{"the pick's build off the build without it", {}, false}, {"the pick's build off the other tree's paths", {}}};
      } else {
        pairs = {{"the known value, rays alone, off the other tree's paths", {BY_RAYS}},
                 {"the same without the first ray's sky", {BY_RAYS}, true, {}, false},
                 {turned.name, {BY_RAYS}, true, turned.changes, false}};
        if (map == &look_) {
          pairs.push_back({other_side.name, {BY_RAYS}, true, other_side.changes, false});  // the bright map is the same for every receiver
        }
      }
      if (material != nullptr) {
        pairs = {pairs[(map == nullptr) ? 1 : 0]};
      }
      Picture picture = Under(map);
      Picture its_picture(gpu_, other_tree, include_);
      its_picture.sky_cube = UNEVEN;
      if (map != nullptr) {
        map->HangOver(&its_picture);
      }
      std::array<ComPtr<ID3D12Resource>, 2> worn;
      for (Picture* made : {&picture, &its_picture}) {
        made->lamps_lit = true;
        made->sun_up = true;
        worn[(made == &picture) ? 0 : 1] = Wear(material, made);
        if ((made == &picture || !other_tree.empty()) && !made->Create()) return Check(false, "K4: the scene");
      }
      for (const Pair& pair : pairs) {
        if (pair.other_tree && other_tree.empty()) {
          std::printf("     K4%s, %s: NOT ASKED (%s): no other tree was told\n", On(material).c_str(), sky.c_str(), pair.name.c_str());
          continue;
        }
        size_t lit = 0;
        size_t apart = 0;
        size_t bits = 0;
        for (uint32_t index = 1; index <= FRAMES; ++index) {
          PtFrame frame = FrameAt(camera, index);
          frame.sky_first = pair.sky_first;
          const auto stored = [&](Picture* of, const std::vector<std::string>& defines) {
            return of->Run("", {"PICTURE_GBUFFER"}, MakePtConstants(frame), camera, camera) ? Stored(of, camera, frame, defines) : std::vector<double>{};
          };
          picture.changes = pair.changes;
          const std::vector<double> own = stored(&picture, pair.defines);
          picture.changes.clear();
          const std::vector<double> its = pair.other_tree ? stored(&its_picture, {}) : stored(&picture, {BY_RAYS});
          if (own.empty() || its.empty()) return Check(false, "K4: the passes");
          for (size_t pixel = 0; pixel < own.size(); ++pixel) {
            if (!(own[pixel] > 0.) && !(its[pixel] > 0.)) continue;
            ++lit;
            bits += (own[pixel] == its[pixel]) ? 1 : 0;
            apart += (std::abs(own[pixel] - its[pixel]) <= 1e-3 * its[pixel]) ? 0 : 1;
          }
        }
        const std::string text = std::format("K4{}{}, {}: {}: {} of {} paths are more than 1e-3 apart; {} are the same number", On(material), pair.changes.empty() ? "" : " seen", sky, pair.name, apart, lit, bits);
        Check(lit >= 100'000 && (pair.changes.empty() ? apart * 10'000 <= lit : apart * 10 >= lit), text);
      }
    }
  }

  void BesideTheMirror() const {
    const Material material = {.name = "polished stone", .room = {.base = 0.8f, .diffuse = 0.3f, .f0 = 0.5f, .roughness = 0.f, .unified = 1}};
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 3.3, -0.12);
    const tw_hit::Hit hit = {.f0 = {material.room.f0, material.room.f0, material.room.f0}};
    const std::array<double, 3> view = tw_hit::Unit({1., 0.6, 0.});  // the surface's normal is x
    const double matte = material.room.diffuse / (material.room.diffuse + tw_hit::Hit::Luminance(hit.Fresnel(view[0])));
    struct Build {
      Fault fault;
      size_t part = 3;  // the one it has to miss: the pick's, the leaving ray's, the kept path's; 3: none
    };
    const std::array<Build, 3> builds = {{{},
                                          {{"the share by the lobe that the library is told of", {{BRIDGE, "const float density = SlotDensity(PtSlotOf(surface), surface.view_direction, direction);", "const float density = RAB_SurfaceEvaluateBrdfPdf(surface, direction);"}}}, 0},
                                          {{"a kept leaving sky's share by that lobe", {{BRIDGE, "radiance = PtLeavingSky(surface, direction, SlotDensity(slot, surface.view_direction, direction));", "radiance = PtLeavingSky(surface, direction, RAB_SurfaceEvaluateBrdfPdf(surface, direction));"}}}, 2}}};
    for (const Build& build : builds) {
      Picture picture = Under(&bright_);
      const ComPtr<ID3D12Resource> worn = Wear(&material, &picture);
      picture.changes = build.fault.changes;
      const PtConstants constants = MakePtConstants(FrameAt(camera, 1));
      if (!picture.CreateLoneSheet() || !picture.Run("../../../../test/tw_rt_pt/slots.hlsl", {"SLOTS_DENSITY", "SLOTS_SKY"}, constants, camera, camera)) return Check(false, "M: the pass");
      const std::vector<Row4> rows = picture.Rows(PICTURE_PIXELS * 4);
      std::array<double, 3> worst = {};  // of the whole sky
      std::array<double, 3> least = {1e9, 1e9, 1e9};
      size_t points = 0;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const Row4& along = rows[(pixel * 4) + 1];
        const Row4& sky = rows[(pixel * 4) + 2];  // the pick's part, the leaving ray's, the map's own light, its chance
        const Row4& kept = rows[(pixel * 4) + 3];  // its ray's part, the map's own light, its chance
        if (!(sky[2] > 0.f) || !(sky[3] > 0.f) || !(kept[1] > 0.f) || !(kept[2] > 0.f)) continue;
        ++points;
        const double drawn = matte * along[0] / tw_hit::PI;
        const std::array<double, 3> off = {std::abs((sky[0] / sky[2]) - (sky[3] / (sky[3] + drawn))), std::abs((sky[1] / sky[2]) - (drawn / (sky[3] + drawn))), std::abs((kept[0] / kept[1]) - (drawn / (kept[2] + drawn)))};
        for (size_t part = 0; part < off.size(); ++part) {
          worst[part] = std::max(worst[part], off[part]);
          least[part] = std::min(least[part], off[part]);
        }
      }
      const std::string text = std::format("M, beside a polished surface's mirror: the pick's part {:.4f} to {:.4f} of the whole sky off, the leaving ray's {:.4f} to {:.4f}, a kept path's {:.4f} to {:.4f} ({} directions, limit 0.01)", least[0], worst[0], least[1], worst[1], least[2], worst[2], points);
      bool holds = points == PICTURE_PIXELS;
      for (size_t part = 0; part < worst.size(); ++part) holds = holds && (part == build.part ? least[part] > 0.01 : worst[part] <= 0.01);
      Check(holds, (build.part == 3 ? "" : build.fault.name + " is seen: ") + text);
    }
  }

  // Open ground of base colour 1 / 255, which counts as 0.04 (PtBaseColour): Fast's 0.1 is above its path's throughput. Without
  // PICTURE_EVEN_HITS, which gives the picture's 796 edge pixels a bright colour: no ray meets anything here that would ask them.
  void DarkGround() const {
    const PictureCamera camera = PictureCameraAt({0., 3., 0.}, 0.3, -0.7);
    Picture picture = Under(&bright_);
    picture.more_defines = {"PICTURE_FLAT", "PICTURE_ONE_COLOUR", "PICTURE_DARK_GROUND"};
    if (!picture.CreateUnderSky(SkyScene::OPEN)) return Check(false, "K5: the scene");
    // The shown light and own_sky of a frame, the picture's sums; below 0: a pass failed.
    const auto light_of = [&](bool sky_first, std::optional<float> cut) {
      std::array<double, 2> light = {-1., -1.};
      Chain chain(&picture);
      chain.frame.sky_first = sky_first;
      chain.frame.sky_picked = true;
      twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::FAST, 1, &chain.frame);
      chain.frame.arm = PtArm::INITIAL_ONLY;
      chain.frame.minimum_throughput = cut.value_or(chain.frame.minimum_throughput);
      chain.Restart(4'000'000);
      if (!chain.WholeFrame(camera)) return light;
      light = {};
      for (const Row4& row : picture.Bounce()) light[0] += Brightness(row);
      for (const Row4& row : picture.OwnSky()) light[1] += Brightness(row);
      return light;
    };
    const auto told = [](double of, double whole) { return std::format("{:.5f} of what it is without a cut", of / std::max(whole, 1e-9)); };
    const std::array<double, 2> whole = light_of(true, 0.f);
    const std::array<double, 2> fast = light_of(true, std::nullopt);
    const std::array<double, 2> own_cut = light_of(true, 0.1f);
    Check(whole[0] > 0. && std::abs(fast[0] - whole[0]) <= BAR * whole[0], "K5, dark ground at Fast: the sky its first rays bring is " + told(fast[0], whole[0]));
    Check(whole[0] > 0. && own_cut[0] == 0., "K5 seen: Fast's own cut there: " + told(own_cut[0], whole[0]));
    // Another thing brings the first surface's sky: Fast has its own cut, and own_sky is asked for all the same.
    const std::array<double, 2> open = light_of(false, 0.f);
    const std::array<double, 2> cut = light_of(false, std::nullopt);
    picture.changes = {{BRIDGE, "        if (!primary) break;", "        break;"}};
    const std::array<double, 2> dark = light_of(false, std::nullopt);
    Check(open[1] > 0. && std::abs(cut[1] - open[1]) <= BAR * open[1], "K5, dark ground at Fast, its sky not the paths': own_sky is " + told(cut[1], open[1]));
    Check(open[1] > 0. && dark[1] == 0., "K5 seen: a cut path that ends before its ray: own_sky is " + told(dark[1], open[1]));
  }

  // The foot of the wall, first surfaces of 0.5, the hits' colour 3 / 64: a second surface's throughput is 0.0406, over 0.01 and under Medium's
  // 0.05. No sun, no lamps, and the game's colours unknown, so the sky is the learned shade.
  void AskedWithoutColours() const {
    constexpr uint32_t FRAMES = 8;
    const PictureCamera camera = PictureCameraAt({4., 2.5, 0.}, -1.5707963, -0.6);
    const SkyMap none(gpu_, SkyMap::Form::NONE);
    Picture picture = Under(&none);
    picture.sky_cube.reset();
    picture.hit_colour = {3.f / 64.f, 3.f / 64.f, 3.f / 64.f, 1.f};
    picture.more_defines = {"PICTURE_FLAT", "PICTURE_EVEN_HITS", "PICTURE_ONE_COLOUR"};
    if (!picture.CreateUnderSky(SkyScene::WALL)) return Check(false, "K6: the scene");
    for (const bool sky_first : {true, false}) {
      std::array<float, 2> cuts = {};
      const auto light_of = [&](bool asked) {
        std::vector<Row4> light;
        Chain chain(&picture);
        chain.frame.sky_first = sky_first;
        chain.frame.sky_picked = asked;
        twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &chain.frame);
        cuts[asked ? 0 : 1] = chain.frame.minimum_throughput;
        chain.frame.arm = PtArm::INITIAL_ONLY;
        chain.Restart(6'000'000);
        for (uint32_t number = 0; number < FRAMES; ++number) {
          if (!chain.WholeFrame(camera)) return std::vector<Row4>{};
          const std::vector<Row4> frame = picture.Bounce();
          light.insert(light.end(), frame.begin(), frame.end());
        }
        return light;
      };
      const std::vector<Row4> known = light_of(false);
      for (const bool good : {true, false}) {
        if (!good) {
          picture.changes = {{BRIDGE, "const float least = PT_SKY_PICKED ? PT_MINIMUM_THROUGHPUT : min(PT_MINIMUM_THROUGHPUT, 0.01f);", "const float least = PT_MINIMUM_THROUGHPUT;"}};
        }
        const std::vector<Row4> asked = light_of(true);
        picture.changes.clear();
        if (known.empty() || asked.empty()) return Check(false, "K6: the passes");
        size_t lit = 0;
        size_t apart = 0;
        std::array<double, 2> light = {};
        for (size_t pixel = 0; pixel < known.size(); ++pixel) {
          lit += (Brightness(known[pixel]) > 0.) ? 1 : 0;
          apart += (known[pixel] != asked[pixel]) ? 1 : 0;
          light[0] += Brightness(asked[pixel]);
          light[1] += Brightness(known[pixel]);
        }
        const std::string text = std::format("K6{}, a map asked for, no colours, {}: cut {} against {} of a frame without: {} of {} lit pixels have other light, all of it {:.4f} of the known", good ? "" : " seen: the host's cut as it is",
                                             sky_first ? "the first ray's sky in the paths" : "that sky from elsewhere", cuts[0], cuts[1], apart, lit, light[0] / std::max(light[1], 1e-9));
        Check(cuts[0] == 0.05f && cuts[1] == 0.01f && lit >= 1'000 && (good ? apart == 0 : apart >= 1'000), text);
      }
    }
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
  ComPtr<ID3D12Resource> cube_;  // the sky of the shine
  ComPtr<ID3D12Resource> tiles_;
  SkyMap look_;
  SkyMap bright_;
};

}  // namespace tw_rt_pt
