/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The shine of the first surface in the module's paths (PT_LOBES, R-2059 step S1), every reuse on, the camera turning by 2 pixels a
// frame, at NVIDIA's Medium preset without its known small errors (PtArm::UNBIASED). Ten tiles on the ground (picture.hlsl
// PICTURE_SHINE): roughness 0, 0.05, 0.3 and 0.88 with F0 0.04 on a base colour of 0.5 and with F0 1 alone, one with its normal turned
// by 30 degrees, a dark one. In a closed room whose walls give a light of 1 (rt_path.hlsli's furnace), and on open ground under two
// skies: 1 for the matte part, 2 for the shine. Expected, matte and shine apart: the test's own sums over the lobe in doubles. The
// planted faults: the matte sky given to both lobes, a sharp draw into the sky left unjoined, a replayed sky counted twice, F0 read without
// its gamma, the preset's cut on a dark tile, a shiny neighbour's sky taken by the matte ground, last frame's surface without its F0,
// the hit distance of a pixel's own draw told for the path it took, four of what the mirrors show (TellsWhatMirrorsShow). The room's light
// also with matched neighbours, and with what the mirrors show recorded: with the preset's neighbours under a moving eye, and with matched
// ones; the planted fault there: a choice of neighbours that hangs on the pixels' own draws. Whom a mirror's pixels choose; planted fault:
// never by what the mirror shows. Where the reuse looks for a mirror's pixel last frame; planted faults: by the pixel's own draw, never by
// what the mirror shows. The kernels without the shine's code (PT_MATTE) give every bit of the whole ones' in a frame without it;
// planted fault: a frame with it runs them.
//
// The part `haze` (R-2673): the same room through the game's battle fog on every part of a path, every reuse on. Paths of three
// surfaces of 0.5 with a light of 0.5 under a fog that leaves half of a later part's light and adds 1.5 (tw_haze_curve.hpp HALF): 1.59375
// from everywhere, a mirror's 1.6484375. Paths of one surface with a light of 1 under MISTY: the test's own sums of the curve over the
// directions, its places from the map's origin and from the camera. Planted faults: the haze's own light or its dimming left out, a part
// past the kept point dimmed with the path's weight, a reuse that forgets the way's haze, the first part taken for a later one.
// And open ground whose sky the paths bring through the haze (R-2417): under FAR_SKY the shine's 2 comes as 2.5, under MISTY by the test's
// own sums, which know what the game's fog draw takes from the eye to the ground; the matte sky, the game's ambient, stays 1. Planted
// faults: the bare cube, the haze's own light left out, the way's start not seen by the camera, that light brought a second time. With NVIDIA's
// Sky Light, whose map holds that hazy sky, the matte light is it too (R-3362); fault: the haze laid on it a second time.
//
// Two programs. At 256 x 144 all of the above; two pixels side by side see their tile from ways far enough apart to show a fault of the
// reuse between them (an unjoined draw: 1.05 there, 1.00 at 1280 x 720). At 1280 x 720 (PICTURE_LARGE) every tile's light, with 25 times
// the paths a frame: the faint tiles' shine is 4 % of the light in a few of the draws, too noisy for LIMIT in 640 times at 256 x 144.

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
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_lobe_weight.h"
#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "../tw_haze_curve.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class ShineTest {
 public:
  // `set`: which seeds its light is judged with; another set asks the same code again.
  ShineTest(Gpu* gpu, std::string repository, std::string include, uint32_t set) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)), first_index_(500'000 + (set * 8 * 65'536)) {}

  void Run() {
    if (!Tables()) return Check(false, "Shine: the cube");
    if (!LARGE_PICTURE) {
      SumsAgree();
    }
    Judge({.name = "a closed room", .room = true});
    Judge({.name = "a closed room, Game's Look", .room = true, .whole = false});
    Judge({.name = "open ground under two skies"});
    if (LARGE_PICTURE) {
      Judge({.name = "a closed room", .room = true, .mutant = "MUTANT_F0_NO_GAMMA"});
      return Judge({.name = "open ground under two skies", .mutant = "MUTANT_SHINE_SKY_REPLAY_2"});
    }
    Judge({.name = "open ground under two skies", .mutant = "MUTANT_SHINE_SKY_MATTE"});
    Judge({.name = "open ground under two skies", .mutant = "MUTANT_SHINE_SKY_APART"});
    Judge({.name = "open ground under two skies", .mutant = "MUTANT_SHINE_SKY_REPLAY_2"});
    Judge({.name = "a closed room", .room = true, .mutant = "MUTANT_F0_NO_GAMMA"});
    Judge({.name = "a closed room", .room = true, .mutant = "MUTANT_SHINE_PRESET_CUT"});
    // The same light with what the mirrors show recorded: the reuse then looks where a lone mirror's picture was. The eye moves too, or a
    // picture's place last frame is its mirror's own (a turn moves near and far alike). First without the records. With a place chosen by
    // the pixel's own draw the stone mirror's shine was 0.957 (LooksInOnePlace has that fault planted).
    Judge({.name = "a closed room, the eye moving", .room = true, .moves = true});
    Judge({.name = "a closed room, the mirrors' records on", .room = true, .psr = true, .moves = true});
    Judge({.name = "a closed room, matched neighbours", .room = true, .matched = true});
    Judge({.name = "a closed room, the records on, matched neighbours", .room = true, .psr = true, .matched = true});
    Judge({.name = "a closed room, the records on, matched neighbours", .room = true, .mutant = "MUTANT_PSR_CHOICE_BY_DRAW", .psr = true, .matched = true});
    Judge({.name = "a closed room, the mirrors' records on", .room = true, .mutant = "MUTANT_F0_NO_GAMMA", .psr = true});
    NothingMet();
    MatteTakesNoShine();
    KeepsItsHistory();
    TellsItsDistance();
    TellsWhatMirrorsShow();
    LooksInOnePlace();
    ChoosesByWhatMirrorsShow();
    OntoItself();
    MatteKernels(std::nullopt);
  }

  // The part `haze`.
  void RunHaze() {
    if (!Tables()) return Check(false, "Haze: the cube");
    const std::string bridge = "rt_rtxdi_pt_bridge.hlsli";
    const TextChange target = {bridge, "left = FogBetween(PT_LEAVING_PLACE(surface), position, RAB_IsSurfaceValid(surface)).left;", "left = 1.f;"};
    const Case three = {.name = "a room through haze, three surfaces", .room = true, .haze = tw_haze::HALF, .surfaces = 3};
    const Case bent = {.name = "a room through haze that bends with the way", .room = true, .haze = tw_haze::MISTY};
    Judge(three);
    Case look = three;
    look.name += ", Game's Look";
    look.whole = false;
    Judge(look);
    Judge(bent);
    Case from_eye = bent;
    from_eye.name += ", places from the camera";
    from_eye.from_eye = true;
    Judge(from_eye);
    const auto faulty = [this](Case at, const std::string& name, const std::vector<TextChange>& changes) {
      at.mutant = name;
      at.changes = changes;
      Judge(at);
    };
    faulty(three, "FAULT_HAZE_NOT_ITS_LIGHT", {{bridge, "const float3 own = ctx.GetPathThroughput() * suffix_left * fog.light;", "const float3 own = 0.f;"}});
    faulty(three, "FAULT_HAZE_NOT_DIMMED", {target, {bridge, "suffix_left *= fog.left;", ""}, {bridge, "ctx.MultiplyPathThroughput(fog.left);", ""}});
    faulty(three, "FAULT_HAZE_SUFFIX_IN_WEIGHT", {{bridge, "if (initial && ctx.GetRcVertexLength() < ctx.GetBounceDepth()) {", "if (false) {"}});
    faulty(bent, "FAULT_HAZE_NOT_IN_TARGET", {target});
    faulty(bent, "FAULT_HAZE_FIRST_PART_LATER", {{target.file, target.from, "left = FogBetween(PT_LEAVING_PLACE(surface), position, false).left;"},
                                                {bridge, "FogBetween(PT_LEAVING_PLACE(from), surface_point.position, primary)", "FogBetween(PT_LEAVING_PLACE(from), surface_point.position, false)"}});
    const Case sky = {.name = "the sky through haze", .haze = tw_haze::FAR_SKY};
    const Case misty_sky = {.name = "the sky through haze that bends with the way", .haze = tw_haze::MISTY};
    Judge(sky);
    Case sky_look = sky;
    sky_look.name += ", Game's Look";
    sky_look.whole = false;
    Judge(sky_look);
    Judge(misty_sky);
    const std::string through = "SkyThroughFog(PT_LEAVING_PLACE(surface), direction, RAB_IsSurfaceValid(surface))";
    faulty(sky, "FAULT_SKY_BARE", {{bridge, through, "environment.SampleLevel(alpha_sampler, direction, 0.f).rgb"}});
    faulty(sky, "FAULT_SKY_HAZE_NOT_ITS_LIGHT", {{"rt_path.hlsli", "BATTLE_SKY_OF(sky, fog.light, ", "BATTLE_SKY_OF(sky, 0.f, "}});
    faulty(misty_sky, "FAULT_SKY_HAZE_NOT_SEEN", {{bridge, through, "SkyThroughFog(PT_LEAVING_PLACE(surface), direction, false)"}});
    faulty(sky, "FAULT_SKY_HAZE_TWICE", {{bridge, "        PtSkies(from, ray.Direction, matte_sky, sky);", R"(        PtSkies(from, ray.Direction, matte_sky, sky);
#if !defined(PT_MATTE)
        if (initial) {
          PtHazeShares(from, ray.Direction, mirrored, haze_matte_share, haze_shine_share);
          user_data.haze_shine += ctx.GetPathThroughput() * haze_shine_share * FogBetween(PT_LEAVING_PLACE(from), PT_LEAVING_PLACE(from) + ray.Direction * SKY_FOG_DISTANCE, primary).light;
        }
#endif)"}});
    // NVIDIA's Sky Light (R-3362): its map holds the hazy sky, so the matte light and the shine have the same.
    Case one_sky = sky;
    one_sky.name = "one hazy sky for the matte light and the shine";
    one_sky.one_sky = true;
    Judge(one_sky);
    faulty(one_sky, "FAULT_SKY_MAP_HAZED_AGAIN", {{"rt_path.hlsli", "sky = SkyLight(direction, shade, mip) * first_calibration;", R"(
    const FogOnWay again = FogBetween(origin, origin + direction * SKY_FOG_DISTANCE, true);
    sky = SkyLight(direction, shade, mip) * first_calibration * again.left + again.light;)"}});
    MatteKernels(tw_haze::MISTY);
  }

 private:
  using Vector = std::array<double, 3>;
  static constexpr double SKY = 2.;
  // The game's reflection cube, SKY from everywhere and no cloud before it (a 1), and the lobes' mean weight.
  bool Tables() {
    environment_ = gpu_->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    const std::vector<std::array<uint16_t, 4>> twos(16, {0x4000, 0x4000, 0x4000, 0x3C00});
    for (uint32_t side = 0; side < 6; ++side) gpu_->Fill(environment_.Get(), side, twos.data(), 8);
    namespace table = twattila::dlaa_helper::lobe_weight;
    lobe_weight_ = gpu_->Texture(table::SIZE, table::SIZE, DXGI_FORMAT_R16_UNORM);
    gpu_->Fill(lobe_weight_.Get(), 0, table::TEXELS.data(), 2);
    // The paths' own map (rt_env.hlsli) in NVIDIA's form, as rt_env_bake.hlsl makes it of that cube under FAR_SKY (test/tw_rt_env F-1).
    const auto light = static_cast<float>(Case{.haze = tw_haze::FAR_SKY}.Sky());
    env_map_ = gpu_->Texture(4, 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 6);
    const std::vector<Row4> lights(16, {light, light, light, 1.f});
    for (uint32_t side = 0; side < 6; ++side) gpu_->Fill(env_map_.Get(), side, lights.data(), 16);
    env_fit_ = gpu_->Upload(ENV_FIT.data(), sizeof(ENV_FIT));
    return gpu_->Execute();
  }
  static constexpr std::array<uint32_t, 72> ENV_FIT = {0, 0, 2, std::bit_cast<uint32_t>(1.f)};  // EnvFit: ENV_FORM_NVIDIA, its scale
  static constexpr uint32_t FRAMES = 4;
  static constexpr double LIMIT = 0.01;
  static constexpr Vector ROOM_LOW = {-8., 0., -4.};  // Picture::CreateRoom
  static constexpr Vector ROOM_HIGH = {8., 6., 10.};
  // The standard error a tile's light is judged with. At 1280 x 720 two sets of seeds then differ by less than a third of LIMIT: that is
  // 2.4 times their difference's own error, 0.0014.
  static constexpr double NOISE = LARGE_PICTURE ? 0.001 : LIMIT / 3.;
  // The regions: the ten tiles, the matte ground round them, and the first row's four where they are seen steeper than 45 degrees.
  static constexpr size_t TILES = 10;
  static constexpr size_t GROUND = TILES;
  static constexpr size_t STEEP = TILES + 1;
  static constexpr size_t REGIONS = STEEP + 4;
  static constexpr size_t DARK = 4;
  static constexpr size_t MIRROR = 5;  // F0 1, roughness 0
  // The shine that LIMIT is asked of at 1280 x 720 alone: F0 0.04 at roughness 0 and 0.05, and the turned tile.
  static constexpr bool Faint(size_t region) { return !LARGE_PICTURE && (region <= 1 || region == TILES - 1 || region == STEEP || region == STEEP + 1); }

  struct Case {
    std::string name;
    bool room = false;
    bool whole = true;  // PT_SHINE_WHOLE
    std::string mutant;
    bool psr = false;      // what the mirrors show recorded
    bool matched = false;  // Matched ReSTIR Neighbours
    bool moves = false;    // the eye moves by 0.1 m a frame as it turns
    std::optional<tw_haze::Fog> haze = std::nullopt;  // Picture::haze
    uint32_t surfaces = 1;                            // of a path in the room: of 0.5 with a light of 0.5 where there are more
    bool from_eye = false;                            // the shaders' places from the camera
    std::vector<TextChange> changes = {};             // `mutant`'s
    bool one_sky = false;                             // the matte light's too: NVIDIA's map

    // The haze's light changes with the direction: summed, but for a mirror, whose path goes on.
    bool Bent() const { return haze && *haze != tw_haze::HALF && *haze != tw_haze::FAR_SKY; }
    // What a ray that meets nothing brings, the same from every direction.
    double Sky() const { return haze ? tw_haze::Arriving(*haze, {}, {}, {tw_haze::SKY_WAY, 0., 0.}, SKY) : SKY; }
    double MatteSky() const { return one_sky ? Sky() : 1.; }
    double Colour() const { return (surfaces > 1) ? 0.5 : 1.; }
    // What arrives from every wall of the room, by a path of `count` surfaces.
    double Light(uint32_t count) const {
      double light = Colour();
      for (uint32_t surface = 1; surface < count; ++surface) light = Colour() * (1. + (haze ? (0.5 * light) + 1.5 : light));
      return light;
    }
  };
  // What a pixel sends of a light of 1 from everywhere above the ground.
  struct Sent {
    double matte = 0.;  // without the base colour
    double shine = 0.;
    double look = 0.;  // the Game's Look: without the lobe's strength
  };

  static double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

  // The normal the lobes stand about: the drawn one, or where the eye's mirror about it would go under the ground, the one between it and
  // the ground's own whose mirror just clears the ground (by 0.01, at most 0.98 of the eye's height), found by halving.
  // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/RaytracedGBuffer.hlsl:79, :99 getBentNormal; arXiv 1705.01263 A.3.
  static Vector LobeNormalOf(const Vector& drawn, const Vector& view) {
    const auto between = [&](double share) {
      Vector normal = {share * drawn[0], 1. + (share * (drawn[1] - 1.)), share * drawn[2]};
      const double length = std::sqrt(Dot(normal, normal));
      for (double& part : normal) part /= length;
      return normal;
    };
    const auto clears = [&](const Vector& normal) { return (2. * Dot(normal, view) * normal[1]) - view[1] >= std::min(0.98 * view[1], 0.01); };
    if (clears(drawn)) return drawn;
    double low = 0.;
    double high = 1.;
    for (int halving = 0; halving < 40; ++halving) {
      const double middle = (low + high) / 2.;
      (clears(between(middle)) ? low : high) = middle;
    }
    return between(low);
  }

  // STEPS x STEPS half vectors spaced by the facets' own density, closer toward the grazing ones, where the lobe bends most (evenly
  // spaced, 100 x 100 were 0.14 % over at F0 1 and roughness 0.3); the matte part as many directions spaced by the cosine. The ground's
  // plane lets nothing through from below. RTXPT's lobe (material_shine.hlsli), written again from its papers.
  // `light`: what arrives from a direction.
  template <typename Light>
  static Sent SentBy(const Vector& drawn, const Vector& view, double roughness, double f0, uint32_t steps, const Light& light) {
    const Vector normal = LobeNormalOf(drawn, view);
    const Vector other = (std::abs(normal[0]) < 0.9) ? Vector{1., 0., 0.} : Vector{0., 0., 1.};
    Vector across = {(normal[1] * other[2]) - (normal[2] * other[1]), (normal[2] * other[0]) - (normal[0] * other[2]), (normal[0] * other[1]) - (normal[1] * other[0])};
    const double length = std::sqrt(Dot(across, across));
    for (double& part : across) part /= length;
    const Vector along = {(normal[1] * across[2]) - (normal[2] * across[1]), (normal[2] * across[0]) - (normal[0] * across[2]), (normal[0] * across[1]) - (normal[1] * across[0])};
    const Vector v = {Dot(view, across), Dot(view, along), Dot(view, normal)};
    const auto in_room = [&](const Vector& l) {
      Vector way;
      for (size_t axis = 0; axis < 3; ++axis) way[axis] = (l[0] * across[axis]) + (l[1] * along[axis]) + (l[2] * normal[axis]);
      return way;
    };
    const auto fresnel = [&](double cosine) { return f0 + ((std::min(50. * f0, 1.) - f0) * std::pow(1. - cosine, 5.)); };
    const double alpha = roughness * roughness;
    const bool mirror = roughness < 0.04;
    const auto masking = [&](double cosine) { return 0.5 * (std::sqrt(1. + (alpha * alpha * (1. - (cosine * cosine)) / (cosine * cosine))) - 1.); };
    const double bounces = 1. + (f0 * std::lerp(0.2 * alpha, (0.32 * alpha) + (1.94 * alpha * alpha), v[2]));
    Sent sent;
    double whole_lobe = 0.;
    for (uint32_t row = 0; row < steps; ++row) {
      const double rest = 1. - ((row + 0.5) / steps);
      const double share = 1. - (rest * rest);
      const double part = 2. * rest;  // of the shares, this row's
      for (uint32_t column = 0; column < steps; ++column) {
        const double angle = (column + 0.5) * 2. * 3.14159265358979 / steps;
        const double matte_sine = std::sqrt(share);
        const Vector matte_way = in_room({matte_sine * std::cos(angle), matte_sine * std::sin(angle), rest});
        sent.matte += (matte_way[1] > 0.) ? part * light(matte_way) : 0.;
        if (mirror) continue;
        const double facet = std::sqrt((1. - share) / (1. + (((alpha * alpha) - 1.) * share)));
        const double sine = std::sqrt(std::max(1. - (facet * facet), 0.));
        const Vector h = {sine * std::cos(angle), sine * std::sin(angle), facet};
        const double v_dot_h = Dot(v, h);
        const Vector l = {(2. * v_dot_h * h[0]) - v[0], (2. * v_dot_h * h[1]) - v[1], (2. * v_dot_h * h[2]) - v[2]};
        if (v_dot_h <= 0. || l[2] < 1e-6) continue;
        const double weight = part * v_dot_h / ((1. + masking(v[2]) + masking(l[2])) * v[2] * facet);
        whole_lobe += weight;
        const Vector way = in_room(l);
        if (way[1] <= 0.) continue;
        const double arriving = light(way);
        sent.shine += weight * bounces * fresnel(v_dot_h) * arriving;
        sent.look += weight * arriving;
      }
    }
    const double count = double{static_cast<double>(steps)} * steps;
    sent.matte /= count;
    sent.shine = mirror ? fresnel(v[2]) : (sent.shine / count);
    sent.look = mirror ? 1. : (sent.look / whole_lobe);
    return sent;
  }

  // The pixels' sums take 100 x 100 steps: the same as 400 x 400.
  static void SumsAgree() {
    double worst = 0.;
    for (const Vector& normal : {Vector{0., 1., 0.}, Vector{0.5, 0.8660254, 0.}}) {
      for (const double roughness : {13. / 255., 77. / 255., 224. / 255.}) {
        for (const double z : {-0.5, -1.2}) {
          const double length = std::sqrt(1.09 + (z * z));
          const Vector view = {0.3 / length, 1. / length, z / length};
          const Sent few = SentBy(normal, view, roughness, 0.04, 100, [](const Vector&) { return 1.; });
          const Sent many = SentBy(normal, view, roughness, 0.04, 400, [](const Vector&) { return 1.; });
          for (const auto& [a, b] : {std::pair{few.matte, many.matte}, std::pair{few.shine, many.shine}, std::pair{few.look, many.look}}) worst = std::max(worst, std::abs((a / b) - 1.));
        }
      }
    }
    Check(worst < 1e-3, std::format("Shine, the test's own sums: 100 x 100 steps differ from 400 x 400 by at most {:.2e}", worst));
  }

  static PictureCamera CameraAt(uint32_t frame, bool moves = false) {
    const double back = static_cast<double>(frame) - (FRAMES - 1);
    return PictureCameraAt({moves ? 0.1 * back : 0., 3., 0.}, 4.096 / PICTURE_WIDTH * back, -1.0);
  }

  // The scene of a case with the module's inputs bound.
  bool Fill(Picture* picture, const Case& at) const {
    picture->lamps_lit = false;
    picture->sun_up = false;
    picture->sky_cube = std::array<float, 6>{1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    picture->more_defines = {"PICTURE_FLAT", "PICTURE_SHINE"};
    if (at.room) {
      picture->module_defines = {"PATH_PROBE", "PT_TEST_FURNACE"};
      picture->probe_mode = 19u | (static_cast<uint32_t>(200. * at.Colour()) << 16);  // rt_path.hlsli PROBE_FURNACE, a light and a colour
    }
    picture->haze = at.haze;
    picture->bare_sky = static_cast<float>(SKY);
    picture->changes = at.changes;
    if (at.from_eye) {
      picture->scene_eye = CameraAt(FRAMES - 1).eye;
    }
    if (!at.mutant.empty()) {
      picture->module_defines.push_back(at.mutant);
    }
    picture->added = {{"environment", {.resource = environment_.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}, {"reflect_lobe_weight", {.resource = lobe_weight_.Get(), .format = DXGI_FORMAT_R16_UNORM}}};
    if (at.one_sky) {
      picture->added["env_map"] = {.resource = env_map_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
      picture->added["env_fit"] = {.resource = env_fit_.Get(), .elements = 1, .stride = sizeof(ENV_FIT)};
    }
    return at.room ? picture->CreateRoom() : picture->CreateUnderSky(SkyScene::OPEN);
  }
  // The planes of what the mirrors show (rt_pt_psr.hlsli), new and bound: `picture` keeps no hold of them.
  std::map<std::string, ComPtr<ID3D12Resource>> BindMirrorPlanes(Picture* picture) const {
    std::map<std::string, ComPtr<ID3D12Resource>> planes;
    for (const auto& [name, format] : {std::pair{"pt_psr_motion", DXGI_FORMAT_R32G32B32A32_FLOAT}, std::pair{"pt_psr_normal", DXGI_FORMAT_R32G32B32A32_FLOAT},
                                       std::pair{"pt_psr_albedo", DXGI_FORMAT_R32_UINT}, std::pair{"pt_psr_specular", DXGI_FORMAT_R32_UINT},
                                       std::pair{"pt_psr_depth", DXGI_FORMAT_R32_FLOAT}}) {
      planes[name] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, format);
      picture->added[name] = {.resource = planes[name].Get(), .format = format};
    }
    return planes;
  }
  static void Set(const Case& at, Chain* chain) {
    chain->frame.lobes = true;
    chain->frame.shine_whole = at.whole;
    chain->frame.sky_first = !at.room;
    twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, at.surfaces, &chain->frame);
    chain->frame.arm = PtArm::UNBIASED;
    chain->frame.psr = at.psr;
    chain->frame.matched = at.matched;
  }

  static size_t RegionOf(const Row4& position) {
    if (position[3] <= 0.f || std::abs(position[1]) >= 0.001f) return REGIONS;
    const auto column = static_cast<int>(std::floor((position[0] + 3.25f) / 1.3f));
    if (column < 0 || column >= 5 || position[2] < 0.3f || position[2] >= 5.5f) return GROUND;
    return static_cast<size_t>(column) + (position[2] >= 2.f ? 5 : 0);
  }
  static std::string NameOf(size_t region) {
    if (region == GROUND) return "the matte ground";
    if (region == DARK) return "the dark tile";
    if (region == TILES - 1) return "the turned tile";
    constexpr std::array<const char*, 4> ROUGH = {"0", "0.05", "0.3", "0.88"};
    if (region >= STEEP) return std::format("F0 0.04, roughness {}, from above", ROUGH[region - STEEP]);
    return std::format("F0 {}, roughness {}", region < 5 ? "0.04" : "1", ROUGH[region % 5]);
  }

  void Judge(const Case& at) const {
    Picture picture(gpu_, repository_, include_);
    if (!Fill(&picture, at)) return Check(false, "Shine, " + at.name + ": the scene");
    std::map<std::string, ComPtr<ID3D12Resource>> planes;
    if (at.psr) {
      planes = BindMirrorPlanes(&picture);
    }
    struct Region {
      size_t pixels = 0;
      Sent expected;
      std::vector<double> matte;
      std::vector<double> shine;
    };
    std::array<Region, REGIONS> regions;
    std::vector<std::vector<size_t>> of(PICTURE_PIXELS);
    const PictureCamera last = CameraAt(FRAMES - 1);
    size_t stray = 0;    // light in the shine of a pixel without one, or a wrong share
    size_t lengths = 0;  // wrong hit distances
    size_t none = 0;     // the distance 0, no light: every draw fell under the ground or the lobe's horizon, no ray left
    std::string first_wrong;
    double farthest = 0.;
    const uint32_t faulty = (at.mutant == "MUTANT_PSR_CHOICE_BY_DRAW") ? 64 : 16;  // a tenth of a faint tile's shine needs more of them
    const uint32_t most = at.mutant.empty() ? (LARGE_PICTURE ? 2048 : 640) : faulty;
    uint32_t seeds = 0;
    std::vector<Row4> positions;  // the last camera's, the same for every seed
    while (seeds < most) {
      Chain chain(&picture);
      Set(at, &chain);
      chain.Restart(first_index_ + (seeds * 8));
      for (uint32_t number = 0; number < FRAMES; ++number) {
        if (!chain.WholeFrame(CameraAt(number, at.moves))) return Check(false, "Shine, " + at.name + ": the passes");
      }
      const std::vector<Row4> bounce = picture.Bounce();
      const std::vector<Row4> reflection = picture.Reflection();
      const std::vector<float> distances = picture.HitDistance();
      if (seeds == 0) {
        positions = picture.Positions();
        if (at.from_eye) {
          for (Row4& position : positions) {
            for (size_t axis = 0; axis < 3; ++axis) position[axis] += last.eye[axis];
          }
        }
        const std::vector<Row4> normals = picture.Normals();
        const std::vector<uint8_t> roughness = picture.Roughness();
        const std::vector<std::array<uint8_t, 4>> strength = picture.SpecularF0();
        const auto view_from = [&](size_t pixel) {
          Vector view;
          for (size_t axis = 0; axis < 3; ++axis) view[axis] = double{last.eye[axis]} - positions[pixel][axis];
          const double length = std::sqrt(Dot(view, view));
          for (double& part : view) part /= length;
          return view;
        };
        // Of the light of 1 a wall of the room sends to a pixel's surface, or of the open sky's, what arrives through haze.
        const auto through_haze = [&](size_t pixel) {
          const Vector from = {positions[pixel][0], positions[pixel][1], positions[pixel][2]};
          return [&at, &last, from](const Vector& way) {
            double leg = at.room ? 1e9 : tw_haze::SKY_WAY;
            for (size_t axis = 0; axis < 3; ++axis) {
              if (at.room && std::abs(way[axis]) > 1e-9) leg = std::min(leg, ((way[axis] > 0. ? ROOM_HIGH : ROOM_LOW)[axis] - from[axis]) / way[axis]);
            }
            return tw_haze::Arriving(*at.haze, {last.eye[0], last.eye[1], last.eye[2]}, from, {from[0] + (leg * way[0]), from[1] + (leg * way[1]), from[2] + (leg * way[2])}, at.room ? 1. : SKY);
          };
        };
        constexpr uint32_t HAZE_STEPS = 50;  // the curve is smooth: as good as 200 (SumsAgree's room)
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          const size_t region = RegionOf(positions[pixel]);
          if (region == REGIONS) continue;
          const Vector view = view_from(pixel);
          Sent sent = {.matte = 1.};
          if (region == GROUND && at.room && at.Bent()) {
            sent = SentBy({0., 1., 0.}, view, 1., 0., HAZE_STEPS, through_haze(pixel));
            sent.shine = 0.;
          } else if (region == GROUND) {
            sent.matte = at.room ? at.Light(at.surfaces) : at.MatteSky();
          }
          if (region != GROUND) {
            // At 1280 x 720 a block of 5 x 5 pixels of one tile takes its middle one's sums: over it they are as good as straight.
            constexpr size_t BLOCK = LARGE_PICTURE ? 5 : 1;
            const size_t middle_x = (pixel % PICTURE_WIDTH / BLOCK * BLOCK) + (BLOCK / 2);
            const size_t middle_y = (pixel / PICTURE_WIDTH / BLOCK * BLOCK) + (BLOCK / 2);
            const size_t middle = (middle_y * PICTURE_WIDTH) + middle_x;
            const size_t summed = (RegionOf(positions[middle]) == region) ? middle : pixel;
            const auto sum = [&](uint32_t steps, const auto& light) {
              return SentBy({normals[summed][0], normals[summed][1], normals[summed][2]}, view_from(summed), roughness[summed] / 255., std::pow(strength[summed][0] / 255., 2.2), steps, light);
            };
            if (at.Bent()) {
              sent = sum(HAZE_STEPS, through_haze(summed));
              if (!at.room) {
                sent.matte = sum(HAZE_STEPS, [](const Vector&) { return 1.; }).matte;  // the game's ambient, which no haze touches
              }
            } else {
              const auto [known, fresh] = sums_.try_emplace({summed, region});
              if (fresh) {
                known->second = sum(100, [](const Vector&) { return 1.; });
              }
              sent = known->second;
              sent.matte *= at.room ? at.Light(at.surfaces) : at.MatteSky();
            }
            // A mirror's path goes on for one bounce more: the wall's light, and what the wall sends of the next one's.
            const double light = at.Bent() ? 1. : !at.room ? at.Sky() : at.Light(at.surfaces + (roughness[pixel] == 0 ? 1 : 0));
            sent.shine = light * (at.whole ? sent.shine : sent.look);
          }
          of[pixel].push_back(region);
          if (region < 4 && view[1] > 0.70710678) {
            of[pixel].push_back(STEEP + region);
          }
          for (const size_t each : of[pixel]) {
            ++regions[each].pixels;
            regions[each].expected.matte += sent.matte;
            regions[each].expected.shine += sent.shine;
          }
        }
      }
      std::array<double, REGIONS> matte = {};
      std::array<double, REGIONS> shine = {};
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const size_t own = RegionOf(positions[pixel]);
        for (const size_t region : of[pixel]) {
          matte[region] += bounce[pixel][1];
          shine[region] += reflection[pixel][1];
        }
        stray += (positions[pixel][3] > 0.f && (reflection[pixel][3] != (at.whole ? 2.f : 1.f) || (own >= GROUND && reflection[pixel][1] != 0.f))) ? 1 : 0;
        const auto wrong = [&] {
          ++lengths;
          if (first_wrong.empty()) first_wrong = std::format(" (the first {}, tile {}, light {} and {})", distances[pixel], own, bounce[pixel][1], reflection[pixel][1]);
        };
        // NVIDIA's distance where no ray left is 0 too: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/PT/PSRUtils.hlsli:296.
        if (distances[pixel] == 0.f && own < TILES && own != MIRROR && bounce[pixel][1] == 0.f && reflection[pixel][1] == 0.f) {
          ++none;
        } else if (!at.room) {
          if (distances[pixel] != 65504.f) wrong();
        } else if (own == MIRROR) {
          // Up from the ground along the eye's mirror: to the ceiling or a wall. The ray leaves millimetres off the ground.
          const Row4& from = positions[pixel];
          const Vector way = {double{from[0]} - last.eye[0], double{last.eye[1]} - from[1], double{from[2]} - last.eye[2]};
          const double expected = std::sqrt(Dot(way, way)) * std::min({6. / way[1], (way[0] > 0. ? 8. - from[0] : -8. - from[0]) / way[0], (10. - from[2]) / way[2]});
          farthest = std::max(farthest, std::abs((distances[pixel] / expected) - 1.));
        } else if (!(distances[pixel] > 0.f && distances[pixel] < 23.f)) {
          wrong();
        }
      }
      for (size_t region = 0; region < REGIONS; ++region) {
        regions[region].matte.push_back(matte[region]);
        regions[region].shine.push_back(shine[region]);
      }
      ++seeds;
      if (at.mutant.empty() && seeds >= 16 && seeds % 16 == 0
          && std::ranges::all_of(regions, [&](const Region& region) {
               const bool faint = Faint(static_cast<size_t>(&region - regions.data()));
               return (!(region.matte[0] > 0.) || MeanOf(region.matte).error <= NOISE * region.expected.matte) && (faint || !(region.expected.shine > 0.) || MeanOf(region.shine).error <= NOISE * region.expected.shine);
             })) {
        break;
      }
    }
    size_t caught = 0;
    size_t looked_at = 0;
    for (size_t region = 0; region < REGIONS; ++region) {
      const Region& seen = regions[region];
      if (seen.pixels < 100) {
        Check(false, std::format("Shine, {}, {}: {} pixels", at.name, NameOf(region), seen.pixels));
        continue;
      }
      const bool alone = region >= MIRROR && region < TILES - 1;  // no base colour, no matte light
      for (const bool shine : {false, true}) {
        if (shine ? region == GROUND : alone) continue;
        if (shine && at.Bent() && (region == 0 || region == MIRROR || region == STEEP)) continue;  // no sum for a mirror's second way
        const double expected = shine ? seen.expected.shine : seen.expected.matte;
        const Mean mean = MeanOf(shine ? seen.shine : seen.matte);
        const double share = mean.value / expected;
        const double error = mean.error / expected;
        const std::string text = std::format("{}Shine, {}, {}: its {} is {:.4f} of the right light +- {:.4f} (limit {}; {} pixels, {} times)", at.mutant.empty() ? "" : at.mutant + ": ", at.name, NameOf(region), shine ? "shine" : "matte part", share, error, LIMIT, seen.pixels, seeds);
        if (at.mutant.empty()) {
          if (shine && Faint(region)) {
            const bool plain = !at.psr && !at.matched && !at.moves;  // the cases of the larger picture
            Check(std::abs(share - 1.) <= LIMIT + (3. * error), text + (plain ? ": within its noise, the limit is asked at 1280 x 720" : ": within its noise, the limit is asked of this case nowhere"));
          } else {
            Check(std::abs(share - 1.) <= LIMIT && error * 3. <= LIMIT, text);
          }
          continue;
        }
        std::printf("     %s\n", text.c_str());
        if (at.mutant == "MUTANT_SHINE_SKY_MATTE" && shine) {
          ++looked_at;
          caught += (std::abs(share - 0.5) <= 0.02 + (3. * error)) ? 1 : 0;
        } else if ((at.mutant == "MUTANT_SHINE_SKY_APART" || at.mutant == "MUTANT_SHINE_SKY_REPLAY_2") && region == MIRROR + 1) {  // F0 1, roughness 0.05: 1.052 before the cure
          ++looked_at;
          caught += (share - (3. * error) > 1. + LIMIT) ? 1 : 0;
        } else if (at.mutant == "MUTANT_F0_NO_GAMMA" && shine && region >= STEEP) {
          ++looked_at;
          caught += (share > 3.) ? 1 : 0;
        } else if (at.mutant == "MUTANT_SHINE_PRESET_CUT" && region == DARK) {
          ++looked_at;
          caught += (share < 0.5) ? 1 : 0;
        } else if (at.mutant == "MUTANT_PSR_CHOICE_BY_DRAW" && shine && (region == 0 || region == STEEP)) {  // 0.903 and 0.908 before the cure
          ++looked_at;
          caught += (share + (3. * error) < 1. - LIMIT) ? 1 : 0;
        } else if (!at.changes.empty() && ((at.room || at.one_sky) ? (region == GROUND) : (shine && region == MIRROR + 1))) {
          ++looked_at;
          caught += (std::abs(share - 1.) > LIMIT + (3. * error)) ? 1 : 0;
        }
      }
    }
    if (!at.mutant.empty()) return Check(caught == looked_at && looked_at > 0, std::format("{} is seen in {} of {} places: Shine, {}", at.mutant, caught, looked_at, at.name));
    Check(stray == 0, std::format("Shine, {}: {} pixels with a wrong mark, or with shine on the matte ground", at.name, stray));
    Check(lengths == 0 && farthest < 0.01, std::format("Shine, {}: {} wrong hit distances{}, {} pixels without a ray; the mirror's off by at most {:.1e} of itself", at.name, lengths, first_wrong, none, farthest));
  }

  // Where the camera sees the sky: no shine, no mark, and Ray Reconstruction's distance for nothing.
  void NothingMet() const {
    Picture picture(gpu_, repository_, include_);
    const Case at = {.name = "the sky itself"};
    if (!Fill(&picture, at)) return Check(false, "Shine, the sky itself: the scene");
    Chain chain(&picture);
    Set(at, &chain);
    chain.Restart(500'000);
    if (!chain.WholeFrame(PictureCameraAt({0., 3., 0.}, 0., 0.))) return Check(false, "Shine, the sky itself: the passes");
    const std::vector<Row4> positions = picture.Positions();
    const std::vector<Row4> reflection = picture.Reflection();
    const std::vector<float> distances = picture.HitDistance();
    size_t sky = 0;
    size_t wrong = 0;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (positions[pixel][3] > 0.f) continue;
      ++sky;
      wrong += (distances[pixel] == 65504.f && reflection[pixel] == Row4{}) ? 0 : 1;
    }
    Check(sky >= 1000 && wrong == 0, std::format("Shine, the sky itself: {} of {} pixels without the distance 65504 or with shine", wrong, sky));
  }

  // The matte sky is not the paths' (PT_SKY_FIRST off: the game's ambient or the direct light's memory brings it), the shine's is. Open
  // ground then sends no matte light at all, and what a shiny neighbour's kept path would bring a matte pixel is that neighbour's shine.
  void MatteTakesNoShine() const {
    for (const std::string mutant : {"", "MUTANT_MATTE_TAKES_SKY"}) {
      Picture picture(gpu_, repository_, include_);
      const Case at = {.name = "the shine's sky alone", .mutant = mutant};
      if (!Fill(&picture, at)) return Check(false, "Shine, the shine's sky alone: the scene");
      size_t ground = 0;
      size_t lit = 0;      // of them, with light
      size_t tiles = 0;    // tiles' pixels with matte light
      size_t shining = 0;  // tiles' pixels that bring their sky
      for (uint32_t seed = 0; seed < 4; ++seed) {
        Chain chain(&picture);
        Set(at, &chain);
        chain.frame.sky_first = false;
        chain.Restart(500'000 + (seed * 8));
        for (uint32_t number = 0; number < FRAMES; ++number) {
          if (!chain.WholeFrame(CameraAt(number))) return Check(false, "Shine, the shine's sky alone: the passes");
        }
        const std::vector<Row4> positions = picture.Positions();
        const std::vector<Row4> bounce = picture.Bounce();
        const std::vector<Row4> reflection = picture.Reflection();
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          const size_t region = RegionOf(positions[pixel]);
          if (region == REGIONS) continue;
          if (region == GROUND) {
            ++ground;
            lit += (bounce[pixel][1] != 0.f) ? 1 : 0;
          } else {
            tiles += (bounce[pixel][1] != 0.f) ? 1 : 0;
            shining += (reflection[pixel][1] > 0.f) ? 1 : 0;
          }
        }
      }
      const std::string text = std::format("Shine, the shine's sky alone: {} of {} pixels of the matte ground and {} of the tiles have matte light; {} of the tiles' shine", lit, ground, tiles, shining);
      Check(mutant.empty() ? (ground >= 10000 && shining >= 10000 && lit == 0 && tiles == 0) : lit >= 100, mutant + (mutant.empty() ? "" : " is seen: ") + text);
    }
  }

  // Every tile finds its own path of the frame before, seen from the same place (T-1's count: 2 in the second frame). Without last frame's
  // F0 a metal is no longer like itself (RAB_AreMaterialsSimilar: 0.25), so it starts again every frame: no light goes missing, only noise.
  void KeepsItsHistory() const {
    for (const std::string mutant : {"", "MUTANT_LAST_F0_LOST"}) {
      Picture picture(gpu_, repository_, include_);
      const Case at = {.name = "last frame's F0", .mutant = mutant};
      if (!Fill(&picture, at)) return Check(false, "Shine, last frame's F0: the scene");
      Chain chain(&picture);  // the temporal pass is its only reuse
      chain.frame.lobes = true;
      chain.frame.shine_whole = true;
      chain.frame.sky_first = true;
      chain.Restart(500'000);
      if (!chain.Frame(CameraAt(0)) || !chain.Frame(CameraAt(0))) return Check(false, "Shine, last frame's F0: the passes");
      const std::vector<Row4> positions = picture.Positions();
      const std::vector<Stored> stored = picture.Reservoirs(chain.Slot());
      std::array<size_t, TILES> pixels = {};
      std::array<size_t, TILES> kept = {};
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const size_t region = RegionOf(positions[pixel]);
        if (region >= TILES) continue;
        ++pixels[region];
        kept[region] += (stored[pixel].M() == 2.f) ? 1 : 0;
      }
      size_t right = 0;
      size_t lost = 0;  // of the four with F0 1
      std::string text;
      for (size_t region = 0; region < TILES; ++region) {
        right += (pixels[region] >= 100 && kept[region] * 100 >= pixels[region] * 99) ? 1 : 0;
        lost += (region >= MIRROR && region < TILES - 1 && pixels[region] >= 100 && kept[region] * 100 <= pixels[region]) ? 1 : 0;
        text += std::format(" {}/{}", kept[region], pixels[region]);
      }
      if (mutant.empty()) {
        Check(right == TILES, std::format("Shine, last frame's F0: {} of {} tiles keep their paths (pixels with one:{})", right, TILES, text));
      } else {
        Check(lost == 4, std::format("{} is seen in {} of 4 places: Shine, last frame's F0 (pixels with a kept path:{})", mutant, lost, text));
      }
    }
  }

  // Ray Reconstruction's distance is the shown path's, not the pixel's own draw's: where that path joins at its first hit, as far as the
  // hit lies from the surface. In the room, where every length differs; its shown path is the stored one, for nothing is decorrelated.
  void TellsItsDistance() const {
    for (const std::string mutant : {"", "MUTANT_DISTANCE_OF_THE_DRAW"}) {
      Picture picture(gpu_, repository_, include_);
      const Case at = {.name = "the distance told", .room = true, .mutant = mutant};
      if (!Fill(&picture, at)) return Check(false, "Shine, the distance told: the scene");
      size_t paths = 0;
      size_t wrong = 0;
      for (uint32_t seed = 0; seed < 4; ++seed) {
        Chain chain(&picture);
        Set(at, &chain);
        chain.Restart(500'000 + (seed * 8));
        for (uint32_t number = 0; number < FRAMES; ++number) {
          if (!chain.WholeFrame(CameraAt(number))) return Check(false, "Shine, the distance told: the passes");
        }
        const std::vector<Row4> positions = picture.Positions();
        const std::vector<float> distances = picture.HitDistance();
        const std::vector<Stored> shown = picture.Reservoirs(chain.Constants().restirPT.bufferIndices.finalShadingInputBufferIndex);
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (RegionOf(positions[pixel]) >= TILES || !(shown[pixel].Weight() > 0.f) || shown[pixel].ReconnectionLength() != 2) continue;
          Vector way;
          for (size_t axis = 0; axis < 3; ++axis) way[axis] = double{std::bit_cast<float>(shown[pixel].words[axis])} - positions[pixel][axis];
          ++paths;
          wrong += (std::abs((distances[pixel] / std::sqrt(Dot(way, way))) - 1.) <= 0.01) ? 0 : 1;
        }
      }
      const std::string text = std::format("Shine, the distance told: {} of {} paths more than 1 % off their first hit's", wrong, paths);
      Check(paths >= 10000 && (mutant.empty() ? wrong * 1000 <= paths : wrong * 10 >= paths), mutant + (mutant.empty() ? "" : " is seen: ") + text);
    }
  }

  // What Ray Reconstruction is told behind a mirror (rt_pt_psr.hlsli), in the room, the eye moving by 0.1 m and 2 pixels a frame: the place
  // the mirror's picture seems to be at stands as far behind the ground as the eye's mirrored way is long, so its motion, depth and hit
  // distance, the wall's normal as the mirror shows it and its colours are known. The last frame with a neighbour, and with four of them and
  // no history. Under the open sky no mirror has a record, and Ray Reconstruction's distance is the one for nothing. Planted faults: the
  // record not emptied before the next neighbour's walk (the formula); FullSample's zeros for the pixel's own place in the temporal pass,
  // whose record then has a motion made of them, the mirror's own colour in place of the seen one, and a record of the sky (the wiring).
  void TellsWhatMirrorsShow() const {
    struct Frames {
      std::string name;
      bool spatial = true;  // or the temporal pass alone
      bool alone = false;   // the last frame without history, with four neighbours
      bool open = false;    // under the open sky, not in the room
      bool jittered = false;  // each picture drawn beside its camera's rows, as Attila's are
      std::vector<std::string> mutants;
      size_t seen_in = 0;  // the planted fault's place in `off`
    };
    for (const Frames& at : {Frames{.name = "all passes"}, Frames{.name = "four neighbours", .alone = true}, Frames{.name = "the temporal pass", .spatial = false},
                             Frames{.name = "the open sky", .open = true}, Frames{.name = "the jitter beside the rows", .jittered = true},
                             Frames{.name = "the jitter beside the rows", .jittered = true, .mutants = {"MUTANT_MOTION_JITTER_KEPT"}, .seen_in = 0},
                             Frames{.name = "four neighbours", .alone = true, .mutants = {"MUTANT_PSR_NOT_EMPTIED"}, .seen_in = 2},
                             Frames{.name = "the temporal pass", .spatial = false, .mutants = {"MUTANT_PSR_NO_PLACE", "MUTANT_PSR_STANDS_NEVER"}, .seen_in = 0},
                             Frames{.name = "all passes", .mutants = {"MUTANT_PSR_OWN_COLOUR"}, .seen_in = 4},
                             Frames{.name = "the open sky", .open = true, .mutants = {"MUTANT_PSR_SKY_RECORD"}}}) {
      const std::string title = std::format("Shine, what the mirrors show, {}: ", at.name);
      Picture picture(gpu_, repository_, include_);
      picture.hit_colour = EVEN_MEAN;
      const Case scene = {.room = !at.open};
      if (!Fill(&picture, scene)) return Check(false, title + "the scene");
      picture.module_defines.insert(picture.module_defines.end(), at.mutants.begin(), at.mutants.end());
      const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindMirrorPlanes(&picture);
      Chain chain(&picture);  // the temporal pass alone: with the slots of a chain without the others, as in KeepsItsHistory
      if (at.spatial) {
        Set(scene, &chain);
      }
      chain.frame.lobes = true;
      chain.frame.shine_whole = true;
      chain.frame.psr = true;
      chain.even_hits = true;  // a hit off the picture has the mean's colour, one on it the walls' grey
      chain.Restart(500'000);
      for (uint32_t number = 0; number < FRAMES; ++number) {
        const double back = static_cast<double>(number) - (FRAMES - 1);
        const PictureCamera camera = PictureCameraAt({0.1 * back, 3., 0.}, 4.096 / PICTURE_WIDTH * back, -1.0);
        if (at.jittered) {
          const std::array<float, 2> now = ((number % 2) == 0) ? std::array{0.31f, -0.42f} : std::array{-0.27f, 0.36f};
          picture.jitter_beside = {now[0], now[1], picture.jitter_beside[0], picture.jitter_beside[1]};
        }
        if (number == FRAMES - 1 && at.alone) {
          chain.frame.history = false;
          chain.change = [](PtConstants* constants) { constants->restirPT.spatialResampling.numSpatialSamples = 4; };
        }
        if (at.spatial ? !chain.WholeFrame(camera) : !chain.Frame(camera)) return Check(false, title + "the passes");
      }
      const std::vector<Row4> positions = picture.Positions();
      const std::vector<float> distances = picture.HitDistance();
      const std::vector<Row4> motions = gpu_->ReadTexture<Row4>(planes.at("pt_psr_motion").Get(), 16);
      const std::vector<Row4> normals = gpu_->ReadTexture<Row4>(planes.at("pt_psr_normal").Get(), 16);
      const std::vector<uint32_t> albedos = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_albedo").Get(), 4);
      const std::vector<uint32_t> speculars = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_specular").Get(), 4);
      const std::vector<float> depths = gpu_->ReadTexture<float>(planes.at("pt_psr_depth").Get(), 4);
      const auto stamp = static_cast<float>((chain.frame.index & 0x7FFFFFu) + 1u);
      if (at.open) {
        size_t mirrors = 0;
        size_t wrong = 0;
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (RegionOf(positions[pixel]) != MIRROR) continue;
          ++mirrors;
          wrong += (motions[pixel][3] != stamp && distances[pixel] == 65504.f) ? 0 : 1;
        }
        const std::string text = std::format("{}{} of {} mirror pixels with a record or without the distance 65504", title, wrong, mirrors);
        Check(mirrors >= 200 && (at.mutants.empty() ? wrong * 1000 <= mirrors : wrong * 10 >= mirrors), at.mutants.empty() ? text : std::format("{} is seen: {}", at.mutants[0], text));
        continue;
      }
      size_t mirrors = 0;  // of the tile whose every draw is a mirror's
      size_t missed = 0;   // of them, without a record
      size_t stones = 0;   // of the tile with F0 0.04 and roughness 0: some draws are a mirror's
      size_t shown_by_stones = 0;
      size_t stray = 0;    // records of a surface that is no mirror
      size_t records = 0;
      std::array<size_t, 5> off = {};  // motion, depth, hit distance, normal and roughness, colours
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const size_t region = RegionOf(positions[pixel]);
        const bool recorded = motions[pixel][3] == stamp;
        if (region == MIRROR) {
          ++mirrors;
          missed += recorded ? 0 : 1;
        }
        if (region == 0) {
          ++stones;
          shown_by_stones += recorded ? 1 : 0;
        }
        if (!recorded) continue;
        if (region != MIRROR && region != 0) {
          ++stray;
          continue;
        }
        ++records;
        const Row4& from = positions[pixel];
        const Row4& eye = chain.Now().eye;
        const Vector way = {double{from[0]} - eye[0], double{eye[1]} - from[1], double{from[2]} - eye[2]};  // behind the mirror, y turned
        const std::array<double, 3> walls = {6. / way[1], ((way[0] > 0. ? 8. : -8.) - from[0]) / way[0], (10. - from[2]) / way[2]};
        const auto wall = static_cast<size_t>(std::ranges::min_element(walls) - walls.begin());
        std::array<double, 3> sorted = walls;
        std::ranges::sort(sorted);
        const double length = std::sqrt(Dot(way, way)) * sorted[0];
        const std::array<double, 3> shown = {from[0] + (way[0] * sorted[0]), from[1] - (way[1] * sorted[0]), from[2] + (way[2] * sorted[0])};
        const std::array<double, 3> before = PixelOf(chain.Before(), shown);
        const double depth = PixelOf(chain.Now(), shown)[2];
        // Without either picture's jitter: the pixel's middle shows what the rows put `jitter_beside` before it.
        const std::array<double, 2> motion = {before[0] - (static_cast<double>(pixel % PICTURE_WIDTH) - picture.jitter_beside[0]),
                                              before[1] - (static_cast<double>(pixel / PICTURE_WIDTH) - picture.jitter_beside[1])};
        off[0] += (std::hypot(motions[pixel][0] - motion[0], motions[pixel][1] - motion[1]) <= 0.05 && std::abs(motions[pixel][2] - (before[2] - depth)) <= 0.01) ? 0 : 1;
        off[1] += (std::abs((depths[pixel] / depth) - 1.) <= 0.01) ? 0 : 1;
        off[2] += (std::abs((distances[pixel] / length) - 1.) <= 0.01) ? 0 : 1;
        // Turned to the ray, then as the ground shows it: the ceiling's looks up.
        const std::array<Row4, 3> facing = {{{0.f, 1.f, 0.f, 1.f}, {way[0] > 0. ? -1.f : 1.f, 0.f, 0.f, 1.f}, {0.f, 0.f, -1.f, 1.f}}};
        double turned = 0.;
        for (size_t part = 0; part < 4; ++part) turned = std::max(turned, std::abs(double{normals[pixel][part]} - facing[wall][part]));
        off[3] += (turned <= 1e-3 || sorted[1] < sorted[0] * 1.01) ? 0 : 1;  // within 1 % of an edge: either wall's
        // A hit off the picture has the colour at the picture's edge or the kept mean's (rt_path.hlsli HitAlbedo), here the same.
        off[4] += (IsRoomColour(albedos[pixel]) && speculars[pixel] == 0u) ? 0 : 1;
      }
      const std::string text = std::format("{}{} records, {} of {} mirror pixels without one, {} elsewhere; more than the limit off: motion {}, depth {}, hit distance {}, normal {}, colours {}", title, records, missed, mirrors, stray, off[0], off[1], off[2], off[3], off[4]);
      if (at.mutants.empty()) {
        Check(mirrors >= 200 && missed * 100 <= mirrors && stray == 0 && std::ranges::all_of(off, [&](size_t count) { return count * 1000 <= records; }), text);
        std::printf("     %s%zu of %zu pixels of the stone mirror with a record\n", title.c_str(), shown_by_stones, stones);
      } else {
        constexpr std::array<const char*, 5> PLACES = {"motion", "depth", "hit distance", "normal", "colours"};
        Check(records >= 200 && off[at.seen_in] * 10 >= records, std::format("{} is seen in the {}: {}", at.mutants[0], PLACES[at.seen_in], text));
      }
    }
  }

  // Where the temporal pass looks for a pixel last frame, the eye moving by 0.1 m: told by whose path the pixel took over (every path of
  // the first frame has its pixel's seed). The metal mirror takes them from where its picture was; polished stone, whose mirror has a matte
  // lobe beside it, from where the surface was, whatever the pixel itself drew. Planted faults: every record counts (RTXDI FullSample's
  // form; about 1 in 19 of the stone's then come from the picture's place), and none.
  void LooksInOnePlace() const {
    for (const std::string mutant : {"", "MUTANT_PSR_SEARCH_BY_DRAW", "MUTANT_PSR_SEARCH_NEVER"}) {
      const std::string title = "Shine, where the reuse looks last frame: ";
      Picture picture(gpu_, repository_, include_);
      const Case at = {.name = "the places", .room = true, .mutant = mutant};
      if (!Fill(&picture, at)) return Check(false, title + "the scene");
      const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindMirrorPlanes(&picture);
      Chain chain(&picture);  // the temporal pass is its only reuse
      chain.frame.lobes = true;
      chain.frame.shine_whole = true;
      chain.frame.psr = true;
      chain.Restart(500'000);
      if (!chain.Frame(CameraAt(FRAMES - 2, true))) return Check(false, title + "the first frame");
      const std::vector<Row4> positions_before = picture.Positions();
      if (!chain.Paths(CameraAt(FRAMES - 1, true))) return Check(false, title + "the new paths");
      const std::vector<Stored> kept = picture.Reservoirs(chain.LastSlot());
      if (!chain.Reuse()) return Check(false, title + "the temporal pass");
      const std::vector<Stored> after = picture.Reservoirs(chain.Slot());
      const std::vector<Row4> positions = picture.Positions();
      const Row4& eye = chain.Now().eye;
      const auto pixel_before = [&](const Vector& place) -> size_t {
        const std::array<double, 3> seen = PixelOf(chain.Before(), place);
        const auto x = static_cast<int>(std::lround(seen[0]));
        const auto y = static_cast<int>(std::lround(seen[1]));
        if (x < 0 || y < 0 || x >= static_cast<int>(PICTURE_WIDTH) || y >= static_cast<int>(PICTURE_HEIGHT)) return PICTURE_PIXELS;
        return (static_cast<size_t>(y) * PICTURE_WIDTH) + static_cast<size_t>(x);
      };
      struct Taken {
        size_t by_picture = 0;
        size_t by_surface = 0;
      };
      Taken metal;
      Taken stone;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const size_t region = RegionOf(positions[pixel]);
        if ((region != MIRROR && region != 0) || !(after[pixel].Weight() > 0.f)) continue;
        const Row4& from = positions[pixel];
        const Vector way = {double{from[0]} - eye[0], double{eye[1]} - from[1], double{from[2]} - eye[2]};  // behind the mirror, y turned
        const double wall = std::min({6. / way[1], ((way[0] > 0. ? 8. : -8.) - from[0]) / way[0], (10. - from[2]) / way[2]});
        const size_t picture_was = pixel_before({from[0] + (way[0] * wall), from[1] - (way[1] * wall), from[2] + (way[2] * wall)});
        const size_t surface_was = pixel_before({from[0], from[1], from[2]});
        if (picture_was == surface_was || picture_was == PICTURE_PIXELS || surface_was == PICTURE_PIXELS) continue;
        // Past the tile's edge the pass goes on to the places round it.
        if (RegionOf(positions_before[picture_was]) != region || RegionOf(positions_before[surface_was]) != region) continue;
        Taken& taken = (region == MIRROR) ? metal : stone;
        taken.by_picture += (after[pixel].Seed() == kept[picture_was].Seed()) ? 1 : 0;
        taken.by_surface += (after[pixel].Seed() == kept[surface_was].Seed()) ? 1 : 0;
      }
      const std::string text = std::format("{}the metal mirror's paths from the picture's place {}, from the surface's {}; polished stone's {} and {}", title, metal.by_picture, metal.by_surface, stone.by_picture, stone.by_surface);
      const size_t metals = metal.by_picture + metal.by_surface;
      const size_t stones = stone.by_picture + stone.by_surface;
      if (mutant.empty()) {
        Check(metals >= 500 && stones >= 500 && metal.by_surface * 100 <= metals && stone.by_picture * 100 <= stones, text);
      } else {
        const bool seen = (mutant == "MUTANT_PSR_SEARCH_NEVER") ? metal.by_surface * 2 >= metals : stone.by_picture * 50 >= stones;
        Check(metals >= 500 && stones >= 500 && seen, std::format("{} is seen: {}", mutant, text));
      }
    }
  }

  // Matched ReSTIR Neighbours at the metal mirror (F0 1, roughness 0: no matte lobe): chosen by what it shows. Two of the room's walls
  // stand square to each other, their likeness is 0: no pick inside the tile shows another wall than its pixel does. By the ground alone
  // about 3 in 10 do (planted fault). The light can't tell: it is right with either choice.
  void ChoosesByWhatMirrorsShow() const {
    for (const std::string mutant : {"", "MUTANT_PSR_CHOICE_NEVER"}) {
      const std::string title = "Shine, neighbours by what the mirror shows: ";
      Picture picture(gpu_, repository_, include_);
      const Case at = {.name = "the picks", .room = true, .mutant = mutant, .psr = true, .matched = true};
      if (!Fill(&picture, at)) return Check(false, title + "the scene");
      const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindMirrorPlanes(&picture);
      Chain chain(&picture);
      Set(at, &chain);
      chain.Restart(500'000);
      for (uint32_t number = 0; number < FRAMES; ++number) {
        if (!chain.WholeFrame(CameraAt(number))) return Check(false, title + "the passes");
      }
      const std::vector<Row4> positions = picture.Positions();
      const std::vector<uint32_t> picks = picture.Picks();
      const Row4& eye = chain.Now().eye;
      // Which wall a pixel's mirror shows: 0 the ceiling, 1 a side, 2 the far one; 3 within 2 % of an edge.
      const auto wall_of = [&](size_t pixel) -> size_t {
        const Row4& from = positions[pixel];
        const Vector way = {double{from[0]} - eye[0], double{eye[1]} - from[1], double{from[2]} - eye[2]};
        const std::array<double, 3> walls = {6. / way[1], ((way[0] > 0. ? 8. : -8.) - from[0]) / way[0], (10. - from[2]) / way[2]};
        std::array<double, 3> sorted = walls;
        std::ranges::sort(sorted);
        return (sorted[1] < sorted[0] * 1.02) ? 3 : static_cast<size_t>(std::ranges::min_element(walls) - walls.begin());
      };
      size_t inside = 0;
      size_t others = 0;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const uint32_t pick = picks[pixel * 4];
        if (RegionOf(positions[pixel]) != MIRROR || pick == 0xFFFFFFFFu) continue;
        const size_t other = (size_t{pick >> 16} * PICTURE_WIDTH) + (pick & 0xFFFFu);
        if (other >= PICTURE_PIXELS || RegionOf(positions[other]) != MIRROR || wall_of(pixel) == 3 || wall_of(other) == 3) continue;
        ++inside;
        others += (wall_of(pixel) != wall_of(other)) ? 1 : 0;
      }
      const std::string text = std::format("{}{} of {} picks inside the tile show another wall", title, others, inside);
      Check(inside >= 500 && (mutant.empty() ? others * 1000 <= inside : others * 10 >= inside), mutant.empty() ? text : std::format("{} is seen: {}", mutant, text));
    }
  }

  // The identity kernel over the first scene, its bumps, lamps and sun on, every surface with F0 0.04 at its tile's roughness (0.06 to
  // 1): a path moved onto the surface it came from. A narrow lobe makes much of a rounding of its direction, so the limit is a wide one:
  // 1 path in 1000 may be more than 1 % off. The planted fault moves them all by 0.1 %, over the median's own limit.
  void OntoItself() const {
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    for (const std::string mutant : {"", "MUTANT_IDENT_1E3"}) {
      Picture picture(gpu_, repository_, include_);
      if (!picture.Create()) return Check(false, "Shine, a path onto its own surface: the scene");
      std::vector<std::string> defines = {"PATH_PROBE", "PT_LAB_IDENTITY", "PT_LAB_IDENTITY_RAW", "PT_LAB_SHINE"};
      if (!mutant.empty()) {
        defines.push_back(mutant);
      }
      std::array<std::vector<float>, 3> errors;  // joined at the second vertex, further on, at a light
      std::array<size_t, 3> over = {};
      std::array<size_t, 3> lost = {};
      for (uint32_t number = 1; number <= 16; ++number) {
        const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = number, .eye = camera.eye});
        if (!picture.Run("", {"PICTURE_GBUFFER"}, constants, camera, camera) || !picture.Run("rt_pt_bridge_lab.hlsl", defines, constants, camera, camera)) return Check(false, "Shine, a path onto its own surface: the kernel");
        for (const Row4& path : picture.Bounce()) {
          const auto bits = static_cast<uint32_t>(path[0]);
          if ((bits & 3u) == 0) continue;
          const size_t kind = (bits & 3u) - 1u;
          const float error = std::max(path[1], path[2]);
          errors[kind].push_back(error);
          over[kind] += (error <= 0.01f) ? 0 : 1;
          lost[kind] += ((bits & (32u | 64u)) != 0) ? 1 : 0;
        }
      }
      for (size_t kind = 0; kind < errors.size(); ++kind) {
        std::vector<float>& all = errors[kind];
        constexpr std::array<const char*, 3> KINDS = {"joined at the second vertex", "joined further on", "ending at a light"};
        if (all.size() < 1000) {
          Check(false, std::format("Shine, a path onto its own surface: {} paths {}", all.size(), KINDS[kind]));
          continue;
        }
        std::ranges::sort(all);
        const float median = all[all.size() / 2];
        const std::string text = std::format("Shine, a path onto its own surface, {}: {} of {} more than 1 % off ({} of them without light or Jacobian), the median {:.1e}, 99 % within {:.1e}", KINDS[kind], over[kind], all.size(), lost[kind], median, all[all.size() * 99 / 100]);
        Check(mutant.empty() ? (over[kind] * 1000 <= all.size() && median < 1e-4f) : median > 5e-4f, mutant + (mutant.empty() ? "" : ": ") + text);
      }
    }
  }

  // A frame without the shine runs kernels without its code (rt_pt_common.hlsli PT_MATTE). The tiles keep their F0, the lamps, the sun and
  // the sky are lit, all presets, the shipped decorrelation: all that a frame leaves must be the whole kernels', bit for bit.
  // With `haze`, in the room and with three surfaces: its sums stand in another order there, so the lights may part by the last bits, and a
  // reuse's choice by them: no pixel in a thousand by more than 0.1 %.
  void MatteKernels(const std::optional<tw_haze::Fog>& haze) const {
    using twattila::dlaa_helper::PtQuality;
    const Case at = {.name = "the kernels without its code", .room = haze.has_value(), .haze = haze, .surfaces = haze ? 3u : 1u};
    for (const bool shines : {false, true}) {  // true: the planted fault, a frame with the shine runs them too
      for (const auto& [quality, preset] : {std::pair{PtQuality::MEDIUM, "Medium"}, std::pair{PtQuality::FAST, "Fast"}, std::pair{PtQuality::ULTRA, "Ultra"}}) {
        struct Left {
          std::vector<Row4> bounce;
          std::vector<Row4> reflection;
          std::vector<float> distances;
          std::vector<Stored> stored;
        };
        std::array<Left, 2> left;
        for (const bool matte : {false, true}) {
          Picture picture(gpu_, repository_, include_);
          if (!Fill(&picture, at)) return Check(false, "Shine, the kernels without its code: the scene");
          picture.lamps_lit = true;
          picture.sun_up = true;
          if (matte) {
            picture.module_defines.emplace_back("PT_MATTE");
          }
          Chain chain(&picture);
          Set(at, &chain);
          chain.frame.lobes = shines;
          chain.frame.shine_whole = shines;
          twattila::dlaa_helper::SetPtQuality(quality, at.surfaces, &chain.frame);
          chain.frame.arm = PtArm::SHIPPED;
          chain.Restart(500'000);
          for (uint32_t number = 0; number < 2 * FRAMES; ++number) {
            if (!chain.WholeFrame(CameraAt(number))) return Check(false, "Shine, the kernels without its code: the passes");
          }
          left[matte ? 1 : 0] = {.bounce = picture.Bounce(),
                                 .reflection = picture.Reflection(),
                                 .distances = picture.HitDistance(),
                                 .stored = picture.Reservoirs(chain.Constants().restirPT.bufferIndices.finalShadingInputBufferIndex)};
        }
        const auto& [whole, without] = left;
        size_t lit = 0;
        size_t other = 0;
        size_t apart = 0;  // by more than 0.1 % of the light
        std::array<size_t, 4> differ = {};  // the light, the shine, the distance, the kept path
        double most = 0.;                   // of the light, the largest change
        double whole_light = 0.;
        double light_without = 0.;
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          lit += (whole.bounce[pixel][1] > 0.f) ? 1 : 0;
          whole_light += whole.bounce[pixel][1];
          light_without += without.bounce[pixel][1];
          const std::array<bool, 4> same = {std::memcmp(&whole.bounce[pixel], &without.bounce[pixel], sizeof(Row4)) == 0,
                                            std::memcmp(&whole.reflection[pixel], &without.reflection[pixel], sizeof(Row4)) == 0,
                                            std::memcmp(&whole.distances[pixel], &without.distances[pixel], sizeof(float)) == 0,
                                            std::memcmp(&whole.stored[pixel], &without.stored[pixel], sizeof(Stored)) == 0};
          for (size_t kind = 0; kind < same.size(); ++kind) differ[kind] += same[kind] ? 0 : 1;
          if (same[0] && same[1] && same[2] && same[3]) continue;
          ++other;
          const double change = std::abs(double{whole.bounce[pixel][1]} - without.bounce[pixel][1]);
          apart += (change > 1e-3 * whole.bounce[pixel][1]) ? 1 : 0;
          most = std::max(most, change);
        }
        const std::string text = std::format("{}, the kernels without the shine's code, {}: {} of {} pixels differ from the whole kernels' (the light in {}, the shine in {}, the distance in {}, the kept path in {}; {} lit, the light by at most {:.2e}; the mean light is {:.5f} of theirs, more than 0.01 off = light lost or won, not last bits)", haze ? "Haze" : "Shine", preset, other, size_t{PICTURE_PIXELS}, differ[0], differ[1], differ[2], differ[3], lit, most, light_without / whole_light);
        Check(shines ? (haze ? apart * 1000 > lit : other >= 10000) : (lit >= 10000 && (haze ? apart * 1000 <= lit : other == 0)), (shines ? "planted fault, they run with the shine on: " : "") + text);
      }
    }
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
  uint32_t first_index_;
  mutable std::map<std::pair<size_t, size_t>, Sent> sums_;  // SentBy's by pixel and region, the same in every case
  ComPtr<ID3D12Resource> environment_, lobe_weight_, env_map_, env_fit_;
};

}  // namespace tw_rt_pt
