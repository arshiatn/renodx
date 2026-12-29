/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The shine of the first surface in the module's paths (PT_LOBES, R-2059 step S1), every reuse on, the camera turning by 2 pixels a
// frame, at NVIDIA's Medium preset without its known small errors (PtArm::UNBIASED). Twelve tiles on the ground (picture.hlsl
// PICTURE_SHINE): roughness 0, 0.05, 0.3 and 0.88 with F0 0.04 on a base colour of 0.5 and with F0 1 alone, one with its normal turned
// by 30 degrees, a dark one, and two white ones, polished plastic and a rough half metal: in a white room each gives back all of the light. In a closed room whose walls give a light of 1 (rt_path.hlsli's furnace), and on open ground under two
// skies: 1 for the matte part, 2 for the shine. Expected, matte and shine apart: the test's own sums over the lobe in doubles, the matte part
// less what the shine takes from it on its way in and out (../tw_lobe_shares.hpp). The
// planted faults: a sharp draw into the sky left unjoined, a shiny neighbour's sky taken by the matte ground, last frame's
// surface without its F0, a path moved from the surface point instead of its ray's start, F0 read without its gamma beside the mirrors' records,
// the hit distance of the path the reuse took told for the pixel's own draw's, a matte draw's told too, four of what the mirrors show (TellsWhatMirrorsShow). The room's light
// also with matched neighbours, and with what the mirrors show recorded: with the preset's neighbours under a moving eye, and with matched
// ones; planted faults on the half metal: its matte part shared by its mixed F0, its many bounces by that one's square. And the sky that
// the direct light's memory brings (PT_SKY_DIRECT), less the same; planted fault: whole. With matched neighbours also a planted choice of neighbours that hangs on the pixels' own draws. Whom a mirror's pixels choose; planted fault:
// never by what the mirror shows. Where the reuse looks for a mirror's pixel last frame, without the hits' materials and with them; planted
// faults in each: by the pixel's own draw, never by what the mirror shows. The kernels without the shine's code (PT_MATTE) give every bit
// of the whole ones' in a frame without it; planted fault: a frame with it runs them. So do the _omm ones (cs_6_9), which a card with
// DXR 1.2 runs, with their sums done as written (STRICT_DEFINE); as they ship the driver fuses other sums in the one than in the other,
// and the bar is the one with haze. Planted fault in both: 1 % more light in their PT_MATTE form alone.
//
// NVIDIA room: Khronos' MetalRoughSpheresNoTextures against NVIDIA's vk_gltf_renderer (the maintainer's rooms.py) asks for the matte sky given to
// both lobes, a replayed sky counted twice, F0 without its gamma and the preset's cut on a dark metal. What stands here it can not show: the
// unjoined draw is gone in a large picture (1.05 here, 1.00 at 1280 x 720), the lost F0 is noise, a surface point's place too small, the rest is what a denoiser is told.
// Nor can any room's light show where the reuse looks: a mirror that takes a neighbour's path, shifted to its own surface, is noisier, not darker.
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
// The part `smoke`: cards of smoke and a flame on the first way of the paths, every reuse on, by the same judge: light X comes as
// X x (1 - the card's opacity) + its own light. A card close over the whole floor (in the room with HALF, whose own light it dims too, and
// under the open sky); a closed box of cards 1.2 m inside the walls and one at 500 m under the sky: a way asked too short misses them;
// half a card where the light changes with the direction (MISTY, and a sky that is bright on one side); a card that turns to its viewer; a
// flame, which only smooth surfaces mirror; smoke that is gone in the last frame, or that comes in it. Byte by byte: a shell of cards
// 10 cm behind the walls changes nothing (a way asked too long, or another way than the path's, meets it), the reservoirs, the kept sky,
// the hit distances and the mirrors' planes know no smoke, NRD's kernels show what the plain ones do, the kernels without the shine's code
// too, and where every pixel shows its own new path (PtArm::INITIAL_ONLY) the picture hangs on that frame alone. What it can not say: the
// card of light 1 in a light of 1 would change nothing, so the cards here are grey; on the tiles of F0 0.04 at roughness 0 and 0.05 it is
// as blind as the parts above (Faint); half a card and the one that turns are judged on no mirror (Case::Directed). Planted faults: RunSmoke.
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

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "../tw_haze_curve.hpp"
#include "../tw_lobe_shares.hpp"
#include "../tw_smoke_scene.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./slots.hpp"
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
    if (LARGE_PICTURE) return Judge({.name = "a closed room", .room = true, .mutant = "CONTROL_SURFACE_PLACE"});
    Judge({.name = "open ground under two skies", .mutant = "MUTANT_SHINE_SKY_APART"});
    // The same light with what the mirrors show recorded: the reuse then looks where a lone mirror's picture was. The eye moves too, or a
    // picture's place last frame is its mirror's own (a turn moves near and far alike). First without the records. With a place chosen by
    // the pixel's own draw the stone mirror's shine was 0.957 (LooksInOnePlace has that fault planted).
    Judge({.name = "a closed room, the eye moving", .room = true, .moves = true});
    Judge({.name = "a closed room, the mirrors' records on", .room = true, .psr = true, .moves = true});
    Judge({.name = "a closed room, matched neighbours", .room = true, .matched = true});
    Judge({.name = "a closed room, the records on, matched neighbours", .room = true, .psr = true, .matched = true});
    Judge({.name = "a closed room, the records on, matched neighbours", .room = true, .mutant = "MUTANT_PSR_CHOICE_BY_DRAW", .psr = true, .matched = true});
    Judge({.name = "a closed room, the mirrors' records on", .room = true, .mutant = "MUTANT_F0_NO_GAMMA", .psr = true});
    const std::string split = "material_shine.hlsli";
    Judge({.name = "a closed room", .room = true, .mutant = "FAULT_SHARED_BY_THE_MIXED_F0", .changes = {{split, "split.f0 = min(max(f0.r, max(f0.g, f0.b)), MATERIAL_DIELECTRIC);", "split.f0 = max(f0.r, max(f0.g, f0.b));"}, {split, "return 1.f / (1.f - split.f0);", "return 1.f / (1.f - min(split.f0, MATERIAL_DIELECTRIC));"}},
           .shown_in = {{.region = WHITE_HALF_METAL}}});
    Judge({.name = "a closed room", .room = true, .mutant = "FAULT_BOUNCES_BY_THE_MIXED_F0", .changes = {{split, "split.f0_square = MaterialF0Square(bright_matte, f0);", "split.f0_square = f0 * f0;"}},
           .shown_in = {{.region = WHITE_HALF_METAL, .shine = true}}});
    for (const bool marked : {false, true}) {
      for (const bool faulty : {false, true}) TakesTheMemorysSky(marked, faulty);
    }
    NothingMet();
    MatteTakesNoShine();
    KeepsItsHistory();
    TellsItsDistance();
    TellsWhatMirrorsShow();
    LooksInOnePlace();
    ChoosesByWhatMirrorsShow();
    OntoItself();
    MatteKernels(std::nullopt);
    MatteKernels(std::nullopt, {}, LeafForm::MICROMAPS, true);
    MatteKernels(std::nullopt, {}, LeafForm::MICROMAPS);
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
    faulty(three, "FAULT_HAZE_SUFFIX_IN_WEIGHT", {{bridge, "if (initial && ctx.GetRcVertexLength() < ctx.GetBounceDepth()) {\n        suffix_left *= fog.left;", "if (false) {\n        suffix_left *= fog.left;"}});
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
    const std::string through = "PT_SHINE_SKY(PT_LEAVING_PLACE(surface), direction, RAB_IsSurfaceValid(surface))";
    faulty(sky, "FAULT_SKY_BARE", {{bridge, through, "environment.SampleLevel(alpha_sampler, direction, 0.f).rgb"}});
    faulty(sky, "FAULT_SKY_HAZE_NOT_ITS_LIGHT", {{"rt_path.hlsli", "BATTLE_SKY_OF(sky, fog.light, ", "BATTLE_SKY_OF(sky, 0.f, "}});
    faulty(misty_sky, "FAULT_SKY_HAZE_NOT_SEEN", {{bridge, through, "SkyThroughFog(PT_LEAVING_PLACE(surface), direction, false)"}});
    faulty(sky, "FAULT_SKY_HAZE_TWICE", {{bridge, "        PtSkies(from, ray.Direction, sky, matte_sky, sky);", R"(        PtSkies(from, ray.Direction, sky, matte_sky, sky);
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
    faulty(one_sky, "FAULT_SKY_MAP_HAZED_AGAIN", {{bridge, "        sky = PtSkyToward(from, direction);", R"(        sky = PtSkyToward(from, direction);
        if (primary && !shiny) {
          const FogOnWay again = FogBetween(ray.Origin, ray.Origin + direction * SKY_FOG_DISTANCE, true);
          sky = sky * again.left + again.light;
        })"}});
    MatteKernels(tw_haze::MISTY);
  }

  // The part `smoke`.
  void RunSmoke() {
    if (!Tables()) return Check(false, "Smoke: the cube");
    const std::string first_pass = "rt_pt_initial.hlsl";
    const std::string last_pass = "rt_pt_final.hlsl";
    const std::string own_light = "smoke_light = select(isfinite(smoke_light), smoke_light, 0.f);";
    const std::string matte_sum = "bounce[pixel] = StoredHalf(float4(bounce[pixel].rgb * smoke + smoke_light * matte_weight, 0.f));";
    const std::string shown_way = "left.x = mirrored ? 1.f : SmokeLeft(start, direction, range);";
    // The new path's light takes its smoke with it into the reservoir.
    const std::vector<TextChange> kept = {{first_pass, "const RTXDI_PTReservoir reservoir =", "RTXDI_PTReservoir reservoir ="},
                                          {first_pass, "  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerOutputBufferIndex);",
                                           R"(  float3 unused = 0.f;
  reservoir.targetFunction *= SmokeOnWay(surface.origin, normalize(EyePlace(reservoir.translatedWorldPosition) - surface.origin), SMOKE_SKY_WAY, unused);
  RTXDI_StorePTReservoir(reservoir, g_Const.restirPT.reservoirBuffer, pixel, g_Const.restirPT.bufferIndices.initialPathTracerOutputBufferIndex);)"}};
    const auto faulty = [this](Case at, const std::string& name, const std::vector<TextChange>& changes, const std::vector<Part>& shown_in) {
      at.mutant = name;
      at.changes = changes;
      at.shown_in = shown_in;
      Judge(at);
    };
    const Part ground = {.region = GROUND};
    const Part smooth = {.region = MIRROR + 1, .shine = true};
    const Part half_rough = {.region = MIRROR + 2, .shine = true};
    const Part rough = {.region = MIRROR + 3, .shine = true};

    const Case three = {.name = "a room through haze and smoke, three surfaces", .room = true, .haze = tw_haze::HALF, .surfaces = 3, .cards = {OVER_THE_FLOOR}, .everywhere = true};
    Judge(three);
    Case look = three;
    look.name += ", Game's Look";
    look.whole = false;
    Judge(look);
    faulty(three, "FAULT_SMOKE_NOT_ITS_LIGHT", {{first_pass, own_light, "smoke_light = 0.f;"}}, {ground, half_rough});
    faulty(three, "FAULT_SMOKE_UNDER_THE_HAZE", {{first_pass, matte_sum, "bounce[pixel] = StoredHalf(float4(bounce[pixel].rgb + smoke_light * matte_weight, 0.f));"}}, {ground});
    faulty(three, "FAULT_SMOKE_UNDER_THE_SHINES_HAZE",
           {{first_pass, "reflection[pixel].rgb * smoke + select(", "reflection[pixel].rgb + select("},
            {first_pass, "reflection[pixel].rgb * smoke + smoke_light * shine_weight", "reflection[pixel].rgb + smoke_light * shine_weight"}},
           {smooth, half_rough});
    faulty(three, "CONTROL_SMOKE_TWICE", {}, {ground, half_rough});
    Case gone = three;
    gone.name += ", the smoke gone in the last frame";
    gone.smoke_frames = 0b0111;
    Judge(gone);
    faulty(gone, "FAULT_SMOKE_IN_THE_RESERVOIR", kept, {ground});

    const Case open = {.name = "open ground through smoke", .cards = {OVER_THE_FLOOR}, .everywhere = true};
    Judge(open);
    Case comes = open;
    comes.name += ", which comes in the last frame";
    comes.smoke_frames = 0b1000;
    Judge(comes);

    // The boxes whose sides no way from the tiles can miss: 1.2 m inside the room (the last twentieth of a way fades: at most 1.1 m there), and
    // at 500 m.
    const Case inside = {.name = "a box of smoke inside the room", .room = true, .surfaces = 3, .cards = BoxOf({-6.8f, 0.f, -2.8f}, {6.8f, 4.8f, 8.8f}), .everywhere = true};
    Judge(inside);
    faulty(inside, "FAULT_SMOKE_TO_THE_LATER_POINT", {{last_pass, "const bool joined = reservoir.rcVertexLength <= 2u;", "const bool joined = true;"}}, {{.region = MIRROR, .shine = true}});
    const Case distant = {.name = "open ground, smoke at 500 m", .cards = BoxOf({-500.f, 0.f, -500.f}, {500.f, 500.f, 500.f}), .everywhere = true};
    Judge(distant);
    faulty(distant, "FAULT_SMOKE_SHORT_SKY", {{"rt_path.hlsli", "static const float SMOKE_SKY_WAY = 1.0e4f;", "static const float SMOKE_SKY_WAY = 100.f;"}}, {ground, half_rough});

    const Case half = {.name = "a room through haze and half a card", .room = true, .haze = tw_haze::MISTY, .cards = {HALF_THE_WAYS}};
    Judge(half);
    const Case uneven = {.name = "half a card under a sky that is bright behind it", .cards = {HALF_THE_WAYS}, .uneven = true};
    Judge(uneven);
    faulty(uneven, "FAULT_SMOKE_OF_THE_OWN_NEW_WAY",
           {{first_pass, matte_sum, "bounce[pixel] = StoredHalf(float4(bounce[pixel].rgb * smoke + smoke_light * matte_weight, smoke));"},
            {last_pass, "smoke = SmokeOnShownWay(surface, reservoir, direction, mirrored);", "smoke = (bounce[pixel].a > 0.f) ? bounce[pixel].a : 1.f;"}},
           {rough});  // a narrower lobe's ways lie on one side of the card's edge alone: whose smoke it is does not show

    const Case turning = {.name = "a card that turns to its viewer", .room = true, .cards = {TurningCard()}};
    Judge(turning);
    faulty(turning, "FAULT_SMOKE_SEEN_FROM_THE_CAMERA",
           {{"rt_path.hlsli", "return SmokeAlong(origin, direction, range * 1.001f, origin - direction * distance(origin, Camera()), 0.f, 0.f, flames);", "return SmokeAlong(origin, direction, range * 1.001f, Camera(), 0.f, 0.f, flames);"}},
           {half_rough, rough});
    tw_test::SmokeCard lit = TurningCard();
    lit.middle[0] = -1.3f;  // behind the smooth tile, whose shine it fills by two thirds: the rough one still sees it
    lit.colour = OVER_THE_FLOOR.colour;
    lit.own_light = 2.f;
    const Case turning_lit = {.name = "a card with light of its own that turns to its viewer", .room = true, .cards = {lit}};
    Judge(turning_lit);
    faulty(turning_lit, "FAULT_SMOKES_LIGHT_SEEN_FROM_THE_CAMERA",
           {{first_pass, "range * 1.001f, surface.origin - drawn.outDirection * distance(surface.origin, Camera()), smoke_light, flames", "range * 1.001f, Camera(), smoke_light, flames"},
            {"rt_path.hlsli", "return SmokeAlong(origin, direction, range * 1.001f, origin - direction * distance(origin, Camera()), smoke_light);", "return SmokeAlong(origin, direction, range * 1.001f, Camera(), smoke_light);"}},
           {smooth, rough});

    tw_test::SmokeCard burning = OVER_THE_FLOOR;
    burning.opacity = 0.125f;
    burning.own_light = 16.f;
    burning.colour = {1.f, 1.f, 1.f};
    const Case flame = {.name = "a flame in the room", .room = true, .cards = {burning}, .everywhere = true};
    Judge(flame);
    faulty(flame, "FAULT_NO_FLAMES", {{"rt_rtxdi_pt_bridge.hlsli", "return PtShines(surface) ? 1.f - smoothstep(0.16f, 0.2f, surface.roughness) : 0.f;", "return 0.f;"}}, {smooth});
    faulty(flame, "FAULT_FLAMES_ON_THE_MATTE_LIGHT", {{last_pass, shown_way, "left.x = mirrored ? 1.f : SmokeLeft(start, direction, range, flames);"}}, {{.region = 1}});

    // Byte by byte.
    const Case shell = {.name = "a shell of smoke behind the walls", .room = true, .surfaces = 3, .cards = BoxOf({-8.1f, -0.1f, -4.1f}, {8.1f, 6.1f, 10.1f})};
    SmokeLeavesAlone(shell, true, {}, true);
    SmokeLeavesAlone(shell, true, {{first_pass, "random.replayRandomSamplerState.index + 4u", "random.replayRandomSamplerState.index"}}, false);
    SmokeLeavesAlone(shell, true, {{last_pass, "if (joined || into_sky || walk != 0u || all(left == 1.f)) break;", "break;"}}, false);
    SmokeLeavesAlone(shell, true, {{last_pass, "const bool joined = reservoir.rcVertexLength <= 2u;", "const bool joined = true;"}}, false);
    for (const Case& at : {three, open}) SmokeLeavesAlone(at, false, {}, true);
    SmokeLeavesAlone(open, false, kept, false);
    ShowsItsOwnFrame({});
    ShowsItsOwnFrame({{last_pass, "RTXDI_PTApplyDecorrelation(pixel, pixel, reservoir,", "const RTXDI_PTReservoir drawn_before = reservoir; RTXDI_PTApplyDecorrelation(pixel, pixel, reservoir,"},
                      {last_pass, "smoke = SmokeOnShownWay(surface, reservoir, direction, mirrored);",
                       "{ bool mirror_before; const float3 way_before = PtShownWay(surface, drawn_before, mirror_before); smoke = SmokeOnShownWay(surface, drawn_before, way_before, mirror_before); }"}});
    MatteKernels(std::nullopt, {HALF_THE_WAYS});
  }

 protected:
  friend class FaceTest;  // its sums (faces.hpp)
  using Vector = std::array<double, 3>;
  static constexpr double SKY = 2.;
  // The game's reflection cube, SKY from everywhere and no cloud before it (a 1), and the one of Case::uneven.
  bool Tables() {
    environment_ = gpu_->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    const std::vector<std::array<uint16_t, 4>> twos(16, {0x4000, 0x4000, 0x4000, 0x3C00});
    for (uint32_t side = 0; side < 6; ++side) gpu_->Fill(environment_.Get(), side, twos.data(), 8);
    // So many texels that their blending over the sides' edges is no part of a sum over directions.
    constexpr uint32_t WIDE = 64;
    uneven_environment_ = gpu_->Texture(WIDE, WIDE, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    for (uint32_t side = 0; side < 6; ++side) {
      const auto strength = static_cast<uint16_t>((side == 0) ? 0x4400 : (side == 1) ? 0 : 0x4000);  // SkyAlong's 4, 0 and 2
      const std::vector<std::array<uint16_t, 4>> texels(size_t{WIDE} * WIDE, {strength, strength, strength, 0x3C00});
      gpu_->Fill(uneven_environment_.Get(), side, texels.data(), 8);
    }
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
  // The room's light at F0 1, roughness 0.05 (at 1280 x 720; its error there is 0.0001): 0.9944 while a path was moved from the surface
  // point and its ray left millimetres off it, a tenth of this lobe's width (CONTROL_SURFACE_PLACE); 1 from the ray's own start.
  static constexpr double SHARP_LIMIT = 0.002;
  // The regions: the twelve tiles, the matte ground round them, and the first row's four where they are seen steeper than 45 degrees.
  static constexpr size_t TILES = 12;
  static constexpr size_t GROUND = TILES;
  static constexpr size_t STEEP = TILES + 1;
  static constexpr size_t REGIONS = STEEP + 4;
  static constexpr size_t DARK = 4;
  static constexpr size_t MIRROR = 5;  // F0 1, roughness 0
  static constexpr size_t TURNED = 9;  // the last of the second row, the first behind the three without a base colour
  static constexpr size_t WHITE_PLASTIC = 10;
  static constexpr size_t WHITE_HALF_METAL = 11;
  // The shine that LIMIT is asked of at 1280 x 720 alone: F0 0.04 at roughness 0 and 0.05, and the turned tile.
  static constexpr bool Faint(size_t region) { return !LARGE_PICTURE && (region <= 1 || region == TURNED || region == WHITE_PLASTIC || region == STEEP || region == STEEP + 1); }

  // The smoke's cards. White is 1 to the last bit in a card's words, this grey's green 15 / 31, 0.625 a half's own number.
  static constexpr uint32_t SMOKE_STORE_BOXES = 32;  // rt_camera.hlsli
  static constexpr double SMOKE_FLAME = 4.;          // smoke_words.hlsli
  static constexpr tw_test::SmokeCard OVER_THE_FLOOR = {.middle = {0.f, 0.02f, 3.f}, .side = {60.f, 0.f, 0.f}, .up = {0.f, 0.f, 60.f}, .opacity = 0.625f, .radius = 0.005f, .own_light = 1.f, .colour = {7.f / 15.f, 15.f / 31.f, 15.f / 31.f}};
  static constexpr tw_test::SmokeCard HALF_THE_WAYS = {.middle = {60.f, 0.5f, 3.f}, .side = {60.f, 0.f, 0.f}, .up = {0.f, 0.f, 60.f}, .opacity = 0.625f, .radius = 0.005f, .own_light = 1.f, .colour = {7.f / 15.f, 15.f / 31.f, 15.f / 31.f}};
  // Four walls and a lid from corner to corner, no way out of it through two of them.
  static std::vector<tw_test::SmokeCard> BoxOf(const tw_test::Place& low, const tw_test::Place& high) {
    tw_test::Place middle;
    tw_test::Place half;
    for (size_t axis = 0; axis < 3; ++axis) {
      middle[axis] = (low[axis] + high[axis]) / 2.f;
      half[axis] = (high[axis] - low[axis]) / 2.f;
    }
    std::vector<tw_test::SmokeCard> cards(5, OVER_THE_FLOOR);
    cards[0].middle = {middle[0], high[1], middle[2]};
    cards[0].side = {half[0], 0.f, 0.f};
    cards[0].up = {0.f, 0.f, half[2]};
    for (size_t wall = 0; wall < 4; ++wall) {
      const size_t axis = (wall < 2) ? 0 : 2;
      tw_test::SmokeCard& card = cards[wall + 1];
      card.middle = middle;
      card.middle[axis] = (wall % 2 == 0) ? low[axis] : high[axis];
      card.side = {};
      card.side[2 - axis] = half[2 - axis];
      card.up = {0.f, half[1], 0.f};
    }
    return cards;
  }
  // smoke_words.hlsli SmokeRight, for what is not straight above or below.
  static Vector RightOf(const Vector& toward) { return Normalized(Cross(toward, {0., 1., 0.})); }
  // A black square behind the far row of tiles, given as it faces the sun (Picture::sun_direction).
  static tw_test::SmokeCard TurningCard() {
    constexpr double HALF = 1.8;
    const Vector toward_sun = {0.36, 0.8, 0.48};
    const Vector right = RightOf(toward_sun);
    const Vector top = Cross(right, toward_sun);
    const auto scaled = [](const Vector& a) { return tw_test::Place{static_cast<float>(a[0] * HALF), static_cast<float>(a[1] * HALF), static_cast<float>(a[2] * HALF)}; };
    return {.middle = {0.f, 2.2f, 7.5f}, .side = scaled(right), .up = scaled(top), .kind = 0, .opacity = 0.9375f, .radius = 0.005f, .own_light = 1.f, .colour = {0.f, 0.f, 0.f}};
  }
  // A card on the way from `start` along `way` as far as `range`, `from_eye` metres of the path behind it: where, metres, and how much of
  // its opacity the way meets (rt_smoke_rays.hlsli SmokeAlong, written again).
  struct Met {
    double along = 0.;
    double shown = 0.;
  };
  static Met MeetsCard(const tw_test::SmokeCard& card, const Vector& start, const Vector& way, double range, double from_eye) {
    const auto wide = [](const tw_test::Place& place) { return Vector{place[0], place[1], place[2]}; };
    const auto stepped = [](const Vector& from, const Vector& along, double steps) { return Vector{from[0] + (along[0] * steps), from[1] + (along[1] * steps), from[2] + (along[2] * steps)}; };
    Vector side = wide(card.side);
    Vector up = wide(card.up);
    if (card.kind == 0) {
      const Vector toward = Normalized(stepped(stepped(start, way, -from_eye), wide(card.middle), -1.));  // the viewer from the card
      const double half = std::sqrt(Dot(side, side));
      side = stepped({}, RightOf(toward), half);
      up = stepped({}, Cross(RightOf(toward), toward), half);
    }
    const Vector face = Cross(side, up);
    const Vector to_card = stepped(wide(card.middle), start, -1.);
    const double slope = Dot(way, face);
    if (slope == 0.) return {};
    const double along = Dot(to_card, face) / slope;
    const Vector offset = stepped({-to_card[0], -to_card[1], -to_card[2]}, way, along);
    if (along <= card.radius || along >= range || std::abs(Dot(offset, side)) >= Dot(side, side) || std::abs(Dot(offset, up)) >= Dot(up, up)) return {};
    return {.along = along, .shown = std::min((range - along) / (0.05 * range), 1.)};
  }

  // One tile's matte light or its shine.
  struct Part {
    size_t region = 0;
    bool shine = false;
    bool operator==(const Part&) const = default;
  };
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
    std::vector<Part> shown_in = {};                  // where `mutant` has to be seen
    std::vector<tw_test::SmokeCard> cards = {};       // smoke, no way through two of them
    bool everywhere = false;                          // each way meets one of them, whole
    uint32_t smoke_frames = 0b1111;                   // the frames, from bit 0, that have it
    bool uneven = false;                              // the sky that a shine mirrors: SkyAlong
    bool one_sky = false;                             // the matte light's too: NVIDIA's map
    bool lamps = false;                               // the room dark but for the picture's lamps

    bool Smoky() const { return !cards.empty() && (smoke_frames >> (FRAMES - 1)) != 0; }
    // The haze's light changes with the direction: summed, but for a mirror, whose path goes on.
    bool Bent() const { return haze && *haze != tw_haze::HALF && *haze != tw_haze::FAR_SKY; }
    // So does the light through a card that not every way meets.
    bool Directed() const { return Bent() || uneven || (Smoky() && !everywhere); }
    double SkyAlong(const Vector& way) const { return (!uneven || std::abs(way[0]) < std::max(std::abs(way[1]), std::abs(way[2]))) ? SKY : (way[0] > 0.) ? 4. : 0.; }
    // `light` through a card that the way meets as far as `shown`; `flames`: how much a surface shows of a fire. `own`: the card's light on its
    // way, of what a white one of light 1 would send.
    static double Behind(const tw_test::SmokeCard& card, double light, double flames, double shown, double own) {
      const double density = card.opacity * shown * ((card.own_light > SMOKE_FLAME) ? flames : 1.);
      return (light * (1. - density)) + (density * own);
    }
    // The same for `everywhere`: whole, and close enough that no haze is before it.
    double Smoked(double light, double flames) const { return (Smoky() && everywhere) ? Behind(cards[0], light, flames, 1., double{cards[0].own_light} * cards[0].colour[1]) : light; }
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
    double left = 1.;   // of a matte light of 1 all round: what the shine leaves of it, in the game's colour
    double behind = 1.;  // the same of one that comes through from behind
    double shine = 0.;
    double look = 0.;  // the Game's Look: without the lobe's strength
  };

  static double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
  static Vector Cross(const Vector& a, const Vector& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
  static Vector Normalized(const Vector& a) {
    const double length = std::sqrt(Dot(a, a));
    return {a[0] / length, a[1] / length, a[2] / length};
  }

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
  // plane lets nothing through from below. RTXPT's lobe (material_shine.hlsli), written again from its papers; how the two share the light:
  // ../tw_lobe_shares.hpp. `colour`: the game's matte one, a grey; `light`: what arrives from a direction.
  template <typename Light>
  static Sent SentBy(const Vector& drawn, const Vector& view, double roughness, double f0, double colour, uint32_t steps, const Light& light) {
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
    const double metal = tw_lobe::MetalOf(colour, f0);
    const tw_lobe::Split split(roughness, f0, f0);
    const double single = split.lobe->At(v[2]).whole;
    const auto fresnel = [&](double cosine) { return tw_lobe::Fresnel<1>({f0}, f0, metal, single, cosine)[0]; };
    const double alpha = roughness * roughness;
    const bool mirror = roughness < 0.04;
    const auto masking = [&](double cosine) { return 0.5 * (std::sqrt(1. + (alpha * alpha * (1. - (cosine * cosine)) / (cosine * cosine))) - 1.); };
    Sent sent = {.left = split.FrontWhole(v[2]) * split.GameColour(), .behind = split.Behind(v[2]) * split.GameColour()};
    double whole_lobe = 0.;
    for (uint32_t row = 0; row < steps; ++row) {
      const double rest = 1. - ((row + 0.5) / steps);
      const double share = 1. - (rest * rest);
      const double part = 2. * rest;  // of the shares, this row's
      const double left = split.Front(v[2], rest) * split.GameColour();
      for (uint32_t column = 0; column < steps; ++column) {
        const double angle = (column + 0.5) * 2. * 3.14159265358979 / steps;
        const double matte_sine = std::sqrt(share);
        const Vector matte_way = in_room({matte_sine * std::cos(angle), matte_sine * std::sin(angle), rest});
        sent.matte += (matte_way[1] > 0.) ? part * left * light(matte_way) : 0.;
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
        sent.shine += weight * fresnel(v_dot_h) * arriving;
        sent.look += weight * arriving;
      }
    }
    const double count = double{static_cast<double>(steps)} * steps;
    sent.matte /= count;
    sent.shine = mirror ? fresnel(v[2]) : (sent.shine / count);
    sent.look = mirror ? 1. : (sent.look / whole_lobe);
    return sent;
  }

  // The pixels' sums take 100 x 100 steps: the same as 400 x 400. And the white tiles send back all the light there is.
  static void SumsAgree() {
    double worst = 0.;
    for (const Vector& normal : {Vector{0., 1., 0.}, Vector{0.5, 0.8660254, 0.}}) {
      for (const double roughness : {13. / 255., 77. / 255., 224. / 255.}) {
        for (const double z : {-0.5, -1.2}) {
          const double length = std::sqrt(1.09 + (z * z));
          const Vector view = {0.3 / length, 1. / length, z / length};
          const Sent few = SentBy(normal, view, roughness, 0.04, 0.5, 100, [](const Vector&) { return 1.; });
          const Sent many = SentBy(normal, view, roughness, 0.04, 0.5, 400, [](const Vector&) { return 1.; });
          for (const auto& [a, b] : {std::pair{few.matte, many.matte}, std::pair{few.shine, many.shine}, std::pair{few.look, many.look}}) worst = std::max(worst, std::abs((a / b) - 1.));
        }
      }
    }
    Check(worst < 1e-3, std::format("Shine, the test's own sums: 100 x 100 steps differ from 400 x 400 by at most {:.2e}", worst));
    double apart = 0.;
    for (const auto& [colour, code, roughness] : {std::array{245., 59., 13.}, std::array{122., 189., 224.}}) {
      for (const double cosine : {0.3, 0.5, 0.7, 0.9}) {
        const Sent sent = SentBy({0., 1., 0.}, {std::sqrt(1. - (cosine * cosine)), cosine, 0.}, roughness / 255., std::pow(code / 255., 2.2), colour / 255., 400, [](const Vector&) { return 1.; });
        // The base colour that their two 8-bit colours add up to: 1.0007 and 0.9958.
        apart = std::max(apart, std::abs((colour / 255. * sent.matte) + sent.shine - (colour / 255.) - std::pow(code / 255., 2.2)));
      }
    }
    Check(apart <= 0.005, std::format("Shine, the test's own sums: in white light a white plastic and a white half metal are at most {:.4f} off their base colour", apart));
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
    if (at.lamps) {
      picture->lamps_lit = true;
      picture->sky_cube = std::array<float, 6>{};
    } else if (at.room) {
      picture->module_defines = {"PATH_PROBE", "PT_TEST_FURNACE"};
      picture->probe_mode = 19u | (static_cast<uint32_t>(200. * at.Colour()) << 16);  // rt_path.hlsli PROBE_FURNACE, a light and a colour
    }
    picture->haze = at.haze;
    picture->bare_sky = static_cast<float>(SKY);
    picture->changes = at.changes;
    picture->smoke_store = at.cards.empty() ? 0u : SMOKE_STORE_BOXES;
    if (at.from_eye) {
      picture->scene_eye = CameraAt(FRAMES - 1).eye;
    }
    if (!at.mutant.empty()) {
      picture->module_defines.push_back(at.mutant);
    }
    picture->added = {{"environment", {.resource = (at.uneven ? uneven_environment_ : environment_).Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}};
    if (at.one_sky) {
      picture->added["env_map"] = {.resource = env_map_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
      picture->added["env_fit"] = {.resource = env_fit_.Get(), .elements = 1, .stride = sizeof(ENV_FIT)};
    }
    if (!(at.room ? picture->CreateRoom() : picture->CreateUnderSky(SkyScene::OPEN))) return false;
    if (!at.cards.empty()) {
      picture->PutSmoke(at.cards);
    }
    return true;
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
  // The same for the builds with the hits' materials: with what stands at a mirror's pixel (pt_psr_picture).
  std::map<std::string, ComPtr<ID3D12Resource>> BindPlanes(Picture* picture) const {
    std::map<std::string, ComPtr<ID3D12Resource>> planes = BindMirrorPlanes(picture);
    planes["pt_psr_picture"] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    picture->added["pt_psr_picture"] = {.resource = planes["pt_psr_picture"].Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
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
    if ((column == -1 || column == 5) && position[2] >= 2.f && position[2] < 5.5f) return (column == 5) ? WHITE_HALF_METAL : WHITE_PLASTIC;
    if (column < 0 || column >= 5 || position[2] < 0.3f || position[2] >= 5.5f) return GROUND;
    return static_cast<size_t>(column) + (position[2] >= 2.f ? 5 : 0);
  }
  static std::string NameOf(size_t region) {
    if (region == GROUND) return "the matte ground";
    if (region == DARK) return "the dark tile";
    if (region == TURNED) return "the turned tile";
    if (region == WHITE_PLASTIC) return "the white plastic tile";
    if (region == WHITE_HALF_METAL) return "the white half metal tile";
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
    size_t none = 0;     // the distance 0: the matte lobe drew the pixel's own ray, or none left
    size_t metals = 0;   // pixels of the three tiles without a matte lobe that are no mirror
    size_t bare = 0;     // of them, with 0: the draw fell under the ground, 2 % by the lobe's own numbers (0, 1 and 4 % of the three)
    std::string first_wrong;
    double farthest = 0.;
    const uint32_t faulty = (at.mutant == "MUTANT_PSR_CHOICE_BY_DRAW" || at.mutant == "FAULT_BOUNCES_BY_THE_MIXED_F0") ? 64 : 16;  // a tenth of a shine needs more of them
    const uint32_t most = at.mutant.empty() ? (LARGE_PICTURE ? 2048 : 640) : (at.mutant == "CONTROL_SURFACE_PLACE") ? 128 : faulty;
    uint32_t seeds = 0;
    std::vector<Row4> positions;  // the last camera's, the same for every seed
    while (seeds < most) {
      Chain chain(&picture);
      Set(at, &chain);
      chain.Restart(first_index_ + (seeds * 8));
      for (uint32_t number = 0; number < FRAMES; ++number) {
        if (!at.cards.empty()) {
          picture.smoke_store = (((at.smoke_frames >> number) & 1u) != 0u) ? SMOKE_STORE_BOXES : 0u;
        }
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
        const std::vector<std::array<uint8_t, 4>> albedo = picture.Albedo();
        const auto view_from = [&](size_t pixel) {
          Vector view;
          for (size_t axis = 0; axis < 3; ++axis) view[axis] = double{last.eye[axis]} - positions[pixel][axis];
          const double length = std::sqrt(Dot(view, view));
          for (double& part : view) part /= length;
          return view;
        };
        // Of the light of 1 a wall of the room sends to a pixel's surface, or of the open sky's, what arrives through haze and smoke. `ambient`:
        // the game's ambient in the sky's place, which no haze touches; `flames`: Case::Behind's.
        const auto arriving = [&](size_t pixel, bool ambient, double flames) {
          const Vector from = {positions[pixel][0], positions[pixel][1], positions[pixel][2]};
          return [&at, &last, from, ambient, flames](const Vector& way) {
            double leg = at.room ? 1e9 : tw_haze::SKY_WAY;
            for (size_t axis = 0; axis < 3; ++axis) {
              if (at.room && std::abs(way[axis]) > 1e-9) leg = std::min(leg, ((way[axis] > 0. ? ROOM_HIGH : ROOM_LOW)[axis] - from[axis]) / way[axis]);
            }
            const Vector eye = {last.eye[0], last.eye[1], last.eye[2]};
            const auto hazed = [&](double metres, double light) {
              return at.haze ? tw_haze::Arriving(*at.haze, eye, from, {from[0] + (metres * way[0]), from[1] + (metres * way[1]), from[2] + (metres * way[2])}, light) : light;
            };
            double light = (at.room || !ambient) ? hazed(leg, at.room ? 1. : at.SkyAlong(way)) : 1.;
            if (!at.Smoky()) return light;
            const double before = std::hypot(from[0] - eye[0], from[1] - eye[1], from[2] - eye[2]);
            for (const tw_test::SmokeCard& card : at.cards) {
              const Met met = MeetsCard(card, from, way, (at.room ? leg : 1e4) * 1.001, before);  // rt_path.hlsli SMOKE_SKY_WAY
              if (met.shown > 0.) light = Case::Behind(card, light, flames, met.shown, hazed(met.along, double{card.own_light} * card.colour[1]));
            }
            return light;
          };
        };
        constexpr uint32_t HAZE_STEPS = 50;  // the curve is smooth: as good as 200 (SumsAgree's room); a card's edge lies elsewhere in each pixel's steps
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          const size_t region = RegionOf(positions[pixel]);
          if (region == REGIONS) continue;
          const Vector view = view_from(pixel);
          Sent sent = {.matte = 1.};
          if (region == GROUND && at.Directed()) {
            sent = SentBy({0., 1., 0.}, view, 1., 0., 0.5, HAZE_STEPS, arriving(pixel, true, 0.));
            sent.shine = 0.;
          } else if (region == GROUND) {
            sent.matte = at.Smoked(at.room ? at.Light(at.surfaces) : at.MatteSky(), 0.);
          }
          if (region != GROUND) {
            // At 1280 x 720 a block of 5 x 5 pixels of one tile takes its middle one's sums: over it they are as good as straight.
            constexpr size_t BLOCK = LARGE_PICTURE ? 5 : 1;
            const size_t middle_x = (pixel % PICTURE_WIDTH / BLOCK * BLOCK) + (BLOCK / 2);
            const size_t middle_y = (pixel / PICTURE_WIDTH / BLOCK * BLOCK) + (BLOCK / 2);
            const size_t middle = (middle_y * PICTURE_WIDTH) + middle_x;
            const size_t summed = (RegionOf(positions[middle]) == region) ? middle : pixel;
            const auto sum = [&](uint32_t steps, const auto& light) {
              return SentBy({normals[summed][0], normals[summed][1], normals[summed][2]}, view_from(summed), roughness[summed] / 255., std::pow(strength[summed][0] / 255., 2.2), albedo[summed][1] / 255., steps, light);
            };
            const double smooth = std::clamp((0.2 - (roughness[pixel] / 255.)) / 0.04, 0., 1.);
            const double flames = smooth * smooth * (3. - (2. * smooth));  // rt_rtxdi_pt_bridge.hlsli PtFlames
            if (at.Directed()) {
              sent = sum(HAZE_STEPS, arriving(summed, false, flames));
              if (!at.room) {
                sent.matte = sum(HAZE_STEPS, arriving(summed, true, 0.)).matte;
              }
            } else {
              const auto [known, fresh] = sums_.try_emplace({summed, region});
              if (fresh) {
                known->second = sum(100, [](const Vector&) { return 1.; });
              }
              sent = known->second;
              sent.matte *= at.Smoked(at.room ? at.Light(at.surfaces) : at.MatteSky(), 0.);
            }
            // A mirror's path goes on for one bounce more: the wall's light, and what the wall sends of the next one's.
            const double light = at.Directed() ? 1. : at.Smoked(!at.room ? at.Sky() : at.Light(at.surfaces + (roughness[pixel] == 0 ? 1 : 0)), flames);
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
        // The matte rest has no reflection to tell of; a tile has none where its matte lobe drew or no ray left (TellsItsDistance), the mirror always.
        const bool metal = own > MIRROR && own < TURNED;
        metals += metal ? 1 : 0;
        if (positions[pixel][3] > 0.f && own >= GROUND) {
          if (distances[pixel] != 0.f) wrong();
        } else if (distances[pixel] == 0.f && own < TILES && own != MIRROR) {
          ++none;
          bare += metal ? 1 : 0;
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
      const bool alone = region >= MIRROR && region < TURNED;  // no base colour, no matte light
      for (const bool shine : {false, true}) {
        if (shine ? region == GROUND : alone) continue;
        if (shine && at.Directed() && (region == 0 || region == MIRROR || region == STEEP)) continue;  // no sum for a mirror's second way
        const double expected = shine ? seen.expected.shine : seen.expected.matte;
        const Mean mean = MeanOf(shine ? seen.shine : seen.matte);
        const double share = mean.value / expected;
        const double error = mean.error / expected;
        const double limit = (LARGE_PICTURE && at.room && region == MIRROR + 1) ? SHARP_LIMIT : LIMIT;
        const std::string text = std::format("{}Shine, {}, {}: its {} is {:.4f} of the right light +- {:.4f} (limit {}; {} pixels, {} times)", at.mutant.empty() ? "" : at.mutant + ": ", at.name, NameOf(region), shine ? "shine" : "matte part", share, error, limit, seen.pixels, seeds);
        if (at.mutant.empty()) {
          if (shine && Faint(region)) {
            const bool plain = !at.psr && !at.matched && !at.moves;  // the cases of the larger picture
            Check(std::abs(share - 1.) <= LIMIT + (3. * error), text + (plain ? ": within its noise, the limit is asked at 1280 x 720" : ": within its noise, the limit is asked of this case nowhere"));
          } else {
            Check(std::abs(share - 1.) <= limit && error * 3. <= limit, text);
          }
          continue;
        }
        std::printf("     %s\n", text.c_str());
        if (at.mutant == "MUTANT_SHINE_SKY_APART" && region == MIRROR + 1) {  // F0 1, roughness 0.05: 1.052 before the cure
          ++looked_at;
          caught += (share - (3. * error) > 1. + LIMIT) ? 1 : 0;
        } else if (at.mutant == "CONTROL_SURFACE_PLACE" && region == MIRROR + 1) {
          ++looked_at;
          caught += (share + (3. * error) < 1. - SHARP_LIMIT) ? 1 : 0;
        } else if (at.mutant == "MUTANT_F0_NO_GAMMA" && shine && region >= STEEP) {
          ++looked_at;
          caught += (share > 3.) ? 1 : 0;
        } else if (at.mutant == "MUTANT_PSR_CHOICE_BY_DRAW" && shine && (region == 0 || region == STEEP)) {  // 0.903 and 0.908 before the cure
          ++looked_at;
          caught += (share + (3. * error) < 1. - LIMIT) ? 1 : 0;
        } else if (!at.shown_in.empty()) {
          if (std::ranges::find(at.shown_in, Part{.region = region, .shine = shine}) == at.shown_in.end()) continue;
          ++looked_at;
          caught += (std::abs(share - 1.) > LIMIT + (3. * error)) ? 1 : 0;
        } else if (!at.changes.empty() && ((at.room || at.one_sky) ? (region == GROUND) : (shine && region == MIRROR + 1))) {
          ++looked_at;
          caught += (std::abs(share - 1.) > LIMIT + (3. * error)) ? 1 : 0;
        }
      }
    }
    if (!at.mutant.empty()) return Check(caught == looked_at && looked_at > 0, std::format("{} is seen in {} of {} places: Shine, {}", at.mutant, caught, looked_at, at.name));
    Check(stray == 0, std::format("Shine, {}: {} pixels with a wrong mark, or with shine on the matte ground", at.name, stray));
    // One of the three tiles that always told 0 would make it a third and more.
    Check(lengths == 0 && farthest < 0.01 && bare * 5 <= metals, std::format("Shine, {}: {} wrong hit distances{}, {} pixels of the tiles without a reflection's ray, {} of them of {} on metal; the mirror's off by at most {:.1e} of itself", at.name, lengths, first_wrong, none, bare, metals, farthest));
  }

  // The direct light's memory with a sky of 1 at every pixel; it must live as long as the picture draws. `marked`: what the shine leaves is in it.
  ComPtr<ID3D12Resource> GiveMemorysSky(Picture* picture, bool marked = false) const {
    ComPtr<ID3D12Resource> memory = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const std::vector<std::array<uint16_t, 4>> ones(PICTURE_PIXELS, {0x3C00, 0x3C00, 0x3C00, static_cast<uint16_t>(marked ? 0x3C00 : 0)});
    gpu_->Fill(memory.Get(), 0, ones.data(), 8);
    picture->added["di_sky"] = {.resource = memory.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
    return memory;
  }

  // The sky that the direct light's memory brings (PT_SKY_DIRECT, here 1 at every pixel) goes into the matte light past the paths, a sum over
  // all directions: what the shine leaves of it is the view's half alone, no noise in it. Planted fault: it comes whole. `marked`: the memory says that
  // the share is in it already, by the sky's own direction (rt_di_shade.hlsl StoreSky): it comes as it is. Planted fault: the mark not read, the share twice.
  void TakesTheMemorysSky(bool marked, bool faulty) const {
    const char* const fault_name = marked ? "FAULT_MEMORYS_SKY_SHARED_TWICE: " : "FAULT_MEMORYS_SKY_WHOLE: ";
    const std::string title = std::format("{}Shine, the memory's sky{}", faulty ? fault_name : "", marked ? " with its mark" : "");
    const TextChange fault = marked ? TextChange{"rt_pt_final.hlsl", "if (di_sky[pixel].w > 0.f) sky_left = 1.f;", ""} : TextChange{"rt_pt_final.hlsl", "di_sky[pixel].rgb * sky_left", "di_sky[pixel].rgb"};
    Picture picture(gpu_, repository_, include_);
    const Case at = {.name = "the memory's sky", .changes = faulty ? std::vector<TextChange>{fault} : std::vector<TextChange>{}};
    if (!Fill(&picture, at)) return Check(false, title + ": the scene");
    const ComPtr<ID3D12Resource> memory = GiveMemorysSky(&picture, marked);
    Chain chain(&picture);
    Set(at, &chain);
    chain.frame.sky_first = false;
    chain.frame.sky_direct = true;
    chain.Restart(500'000);
    if (!chain.WholeFrame(CameraAt(FRAMES - 1))) return Check(false, title + ": the passes");
    const PictureCamera camera = CameraAt(FRAMES - 1);
    const std::vector<Row4> positions = picture.Positions();
    const std::vector<Row4> normals = picture.Normals();
    const std::vector<uint8_t> roughness = picture.Roughness();
    const std::vector<std::array<uint8_t, 4>> strength = picture.SpecularF0();
    const std::vector<std::array<uint8_t, 4>> albedo = picture.Albedo();
    const std::vector<Row4> bounce = picture.Bounce();
    std::array<size_t, 2> pixels = {};  // the ground's, the tiles'
    std::array<size_t, 2> off = {};
    size_t must = 0;  // of the tiles', where the whole sky is plainly wrong
    double least = 1.;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const size_t region = RegionOf(positions[pixel]);
      if (region >= REGIONS || albedo[pixel][1] == 0) continue;
      const size_t kind = (region == GROUND) ? 0 : 1;
      double right = 1.;
      if (kind == 1) {
        Vector view;
        for (size_t axis = 0; axis < 3; ++axis) view[axis] = double{camera.eye[axis]} - positions[pixel][axis];
        view = Normalized(view);
        const double f0 = std::pow(strength[pixel][0] / 255., 2.2);
        const tw_lobe::Split split(roughness[pixel] / 255., f0, f0);
        right = split.FrontWhole(Dot(LobeNormalOf({normals[pixel][0], normals[pixel][1], normals[pixel][2]}, view), view)) * split.GameColour();
        least = std::min(least, right);
        must += (std::abs(1. - right) > 0.004) ? 1 : 0;
        if (marked) right = 1.;
      }
      ++pixels[kind];
      off[kind] += (std::abs(bounce[pixel][1] - right) <= 0.003) ? 0 : 1;
    }
    // Seen steeply the right share is close to 1: the fault shows in the flatter part of the tiles alone, there at every pixel.
    Check(pixels[0] >= 3000 && pixels[1] >= 5000 && off[0] == 0 && must >= 3000 && (faulty ? off[1] >= must : off[1] == 0),
          std::format("{}: off by more than 0.003 at {} of {} pixels of the matte ground and {} of {} of the tiles ({} must be with the fault; their least share {:.3f})", title, off[0], pixels[0], off[1], pixels[1], must, least));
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
        lost += (region >= MIRROR && region < TURNED && pixels[region] >= 100 && kept[region] * 100 <= pixels[region]) ? 1 : 0;
        text += std::format(" {}/{}", kept[region], pixels[region]);
      }
      if (mutant.empty()) {
        Check(right == TILES, std::format("Shine, last frame's F0: {} of {} tiles keep their paths (pixels with one:{})", right, TILES, text));
      } else {
        Check(lost == 4, std::format("{} is seen in {} of 4 places: Shine, last frame's F0 (pixels with a kept path:{})", mutant, lost, text));
      }
    }
  }

  // Ray Reconstruction's distance is the pixel's own draw's, not the shown path's [NV: dxvk-remix restir_gi_final_shading.comp.slang:406]: the
  // passes of the reuse leave every bit of it. It is as far as that draw's hit lies from the surface, or 0 where the matte lobe drew it:
  // always on the matte ground, never on the tiles without a base colour. In the room, where every length differs. Planted: the shown path's
  // length (the wiring), which the ground's bars alone would pass; the matte lobe's told too (the formula), which no pass changes.
  void TellsItsDistance() const {
    for (const std::string mutant : {"", "MUTANT_DISTANCE_MOVED", "MUTANT_DISTANCE_OF_MATTE"}) {
      Picture picture(gpu_, repository_, include_);
      const Case at = {.name = "the distance told", .room = true, .mutant = mutant};
      if (!Fill(&picture, at)) return Check(false, "Shine, the distance told: the scene");
      size_t reflections = 0;  // pixels that the initial pass tells a length of
      size_t changed = 0;      // pixels whose distance the reuse changed
      size_t paths = 0;        // new paths that join at their first hit
      size_t told = 0;         // of them on the tiles, with a length
      size_t matte = 0;        // of them on the tiles, with 0
      size_t wrong = 0;
      for (uint32_t seed = 0; seed < 4; ++seed) {
        Chain chain(&picture);
        Set(at, &chain);
        chain.Restart(500'000 + (seed * 8));
        for (uint32_t number = 0; number + 1 < FRAMES; ++number) {
          if (!chain.WholeFrame(CameraAt(number))) return Check(false, "Shine, the distance told: the passes");
        }
        if (!chain.Paths(CameraAt(FRAMES - 1))) return Check(false, "Shine, the distance told: the new paths");
        const std::vector<Row4> positions = picture.Positions();
        const std::vector<float> distances = picture.HitDistance();
        const std::vector<Stored> drawn = picture.Reservoirs(chain.Constants().restirPT.bufferIndices.initialPathTracerOutputBufferIndex);
        if (!chain.AllPasses()) return Check(false, "Shine, the distance told: the reuse");
        const std::vector<float> left = picture.HitDistance();
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          const size_t region = RegionOf(positions[pixel]);
          if (region > GROUND) continue;
          reflections += (distances[pixel] > 0.f) ? 1 : 0;
          changed += (std::memcmp(&distances[pixel], &left[pixel], sizeof(float)) == 0) ? 0 : 1;
          if (!(drawn[pixel].Weight() > 0.f) || drawn[pixel].ReconnectionLength() != 2) continue;
          ++paths;
          if (distances[pixel] == 0.f) {
            matte += (region < TILES) ? 1 : 0;
            wrong += (region >= MIRROR && region < TURNED) ? 1 : 0;
            continue;
          }
          told += (region < TILES) ? 1 : 0;
          Vector way;
          for (size_t axis = 0; axis < 3; ++axis) way[axis] = double{std::bit_cast<float>(drawn[pixel].words[axis])} - positions[pixel][axis];
          wrong += (region != GROUND && std::abs((distances[pixel] / std::sqrt(Dot(way, way))) - 1.) <= 0.01) ? 0 : 1;
        }
      }
      const std::string text = std::format("Shine, the distance told: the reuse changed {} (a length at {} pixels); {} of {} new paths tell a wrong one (on the tiles {} a length, {} the matte lobe's 0)", changed, reflections, wrong, paths, told, matte);
      if (mutant == "MUTANT_DISTANCE_MOVED") {
        Check(reflections >= 10000 && changed * 10 >= reflections, mutant + " is seen: " + text);
      } else if (mutant == "MUTANT_DISTANCE_OF_MATTE") {
        Check(paths >= 10000 && wrong * 10 >= paths, mutant + " is seen: " + text);
      } else {
        Check(reflections >= 10000 && changed == 0 && paths >= 10000 && told >= 1000 && matte >= 1000 && wrong * 1000 <= paths, text);
      }
    }
  }

  // What Ray Reconstruction is told behind a mirror (rt_pt_psr.hlsli), in the room, the eye moving by 0.1 m and 2 pixels a frame: the place
  // the mirror's picture seems to be at stands as far behind the ground as the eye's mirrored way is long, so its motion, depth and hit
  // distance, the wall's normal as the mirror shows it and its colours are known. The last frame with a neighbour, and with four of them and
  // no history. Under the open sky no mirror has a record, and Ray Reconstruction's distance is the one for nothing. Planted faults: the
  // record not emptied before the next neighbour's walk (the formula); FullSample's zeros for the pixel's own place in the temporal pass,
  // whose record then has a motion made of them, the mirror's own colour in place of the seen one, and a record of the sky (the wiring).
  // NRD's build of the passes (PT_NRD) must say all that too, and the way from the seen wall to its light: along it as the mirror shows it the
  // path meets the room's next surface after that many metres, or a lamp of a room lit by lamps alone. Without the mirrors' planes it tells the
  // mirror's own ray. Planted faults: the distance of the mirror's ray, the direction not turned by the mirror, a lamp told as the path's next ray,
  // a new path's next ray told as its lamp, and no distance without the planes.
  void TellsWhatMirrorsShow() const {
    struct Frames {
      std::string name;
      bool spatial = true;  // or the temporal pass alone
      bool alone = false;   // the last frame without history, with four neighbours
      bool open = false;    // under the open sky, not in the room
      bool jittered = false;  // each picture drawn beside its camera's rows, as Attila's are
      std::vector<std::string> mutants;
      size_t seen_in = 0;  // the planted fault's place in `off`
      bool nrd = false;
      bool lamps = false;      // the room dark but for its lamps, else every wall shines
      bool unrecorded = false;  // no planes for the mirrors
      std::vector<TextChange> changes;  // a planted fault as text, `mutants` its name
    };
    const std::string bridge = "rt_rtxdi_pt_bridge.hlsli";
    for (const Frames& at : {Frames{.name = "all passes"}, Frames{.name = "four neighbours", .alone = true}, Frames{.name = "the temporal pass", .spatial = false},
                             Frames{.name = "the open sky", .open = true}, Frames{.name = "the jitter beside the rows", .jittered = true},
                             Frames{.name = "the jitter beside the rows", .jittered = true, .mutants = {"MUTANT_MOTION_JITTER_KEPT"}, .seen_in = 0},
                             Frames{.name = "four neighbours", .alone = true, .mutants = {"MUTANT_PSR_NOT_EMPTIED"}, .seen_in = 2},
                             Frames{.name = "the temporal pass", .spatial = false, .mutants = {"MUTANT_PSR_NO_PLACE", "MUTANT_PSR_STANDS_NEVER"}, .seen_in = 0},
                             Frames{.name = "all passes", .mutants = {"MUTANT_PSR_OWN_COLOUR"}, .seen_in = 4},
                             Frames{.name = "NRD, all passes", .nrd = true}, Frames{.name = "NRD, lamps, all passes", .nrd = true, .lamps = true},
                             Frames{.name = "NRD, lamps, four neighbours", .alone = true, .nrd = true, .lamps = true},
                             Frames{.name = "NRD, lamps, the temporal pass", .spatial = false, .nrd = true, .lamps = true},
                             Frames{.name = "NRD, the new paths", .spatial = false, .alone = true, .nrd = true},
                             Frames{.name = "NRD, lamps, the new paths", .spatial = false, .alone = true, .nrd = true, .lamps = true},
                             Frames{.name = "NRD, no planes", .nrd = true, .unrecorded = true},
                             Frames{.name = "NRD, the new paths", .spatial = false, .alone = true, .mutants = {"MUTANT_PSR_LIGHT_UNTURNED"}, .seen_in = 5, .nrd = true},
                             Frames{.name = "NRD, the new paths", .spatial = false, .alone = true, .mutants = {"MUTANT_PSR_FROM_THE_MIRROR"}, .seen_in = 5, .nrd = true},
                             Frames{.name = "NRD, lamps, the new paths", .spatial = false, .alone = true, .mutants = {"a lamp told as the next ray"}, .seen_in = 6, .nrd = true, .lamps = true,
                                    .changes = {{bridge, "const bool shown = user_data.psr.main_distance == 0.f;", "const bool shown = false;"}}},
                             Frames{.name = "NRD, lamps, all passes", .mutants = {"a joint that tells nothing"}, .seen_in = 6, .nrd = true, .lamps = true,
                                    .changes = {{bridge, "if (!psr.enabled || !psr.active || !psr.recorded) return;", "return;"}}},
                             Frames{.name = "NRD, no planes", .mutants = {"nothing told without them"}, .nrd = true, .unrecorded = true,
                                    .changes = {{bridge, "initial && mirrored && !PT_PSR_ON && hit", "false"}}},
                             Frames{.name = "the open sky", .open = true, .mutants = {"MUTANT_PSR_SKY_RECORD"}}}) {
      const std::string title = std::format("Shine, what the mirrors show, {}: ", at.name);
      Picture picture(gpu_, repository_, include_);
      picture.hit_colour = EVEN_MEAN;
      const Case scene = {.room = !at.open, .changes = at.changes, .lamps = at.lamps};
      if (!Fill(&picture, scene)) return Check(false, title + "the scene");
      if (at.changes.empty()) {
        picture.module_defines.insert(picture.module_defines.end(), at.mutants.begin(), at.mutants.end());
      }
      std::map<std::string, ComPtr<ID3D12Resource>> planes = BindMirrorPlanes(&picture);
      if (at.nrd) {
        picture.module_defines.emplace_back("PT_NRD");
        for (const auto& [name, format] : {std::pair{"nrd_hit_distance", DXGI_FORMAT_R32_FLOAT}, std::pair{"pt_psr_light", DXGI_FORMAT_R32_UINT}}) {
          planes[name] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, format);
          picture.added[name] = {.resource = planes[name].Get(), .format = format};
        }
      }
      Chain chain(&picture);  // the temporal pass alone: with the slots of a chain without the others, as in KeepsItsHistory
      if (at.spatial) {
        Set(scene, &chain);
      }
      chain.frame.lobes = true;
      chain.frame.shine_whole = true;
      chain.frame.psr = !at.unrecorded;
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
      const std::vector<float> to_light = at.nrd ? gpu_->ReadTexture<float>(planes.at("nrd_hit_distance").Get(), 4) : std::vector<float>(PICTURE_PIXELS);
      const std::vector<uint32_t> light_ways = at.nrd ? gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_light").Get(), 4) : std::vector<uint32_t>(PICTURE_PIXELS);
      const auto stamp = static_cast<float>((chain.frame.index & 0x7FFFFFu) + 1u);
      if (at.unrecorded) {
        size_t mirrors = 0;
        size_t wrong = 0;
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (RegionOf(positions[pixel]) != MIRROR) continue;
          ++mirrors;
          wrong += (motions[pixel][3] != stamp && distances[pixel] > 1.f && std::abs((to_light[pixel] / distances[pixel]) - 1.f) <= 1e-3f) ? 0 : 1;
        }
        const std::string text = std::format("{}{} of {} mirror pixels without their own ray's length", title, wrong, mirrors);
        Check(mirrors >= 200 && (at.mutants.empty() ? wrong * 1000 <= mirrors : wrong * 10 >= mirrors), at.mutants.empty() ? text : std::format("{} is seen: {}", at.mutants[0], text));
        continue;
      }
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
      std::array<size_t, 7> off = {};  // motion, depth, hit distance, normal and roughness, colours, the way to the light, none told
      size_t to_walls = 0;             // of the records whose light NRD hears of
      size_t to_lamps = 0;
      size_t not_taken = 0;            // ways of a neighbour that was walked last and not taken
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
        if (to_light[pixel] <= 0.f) {
          off[6] += at.lamps ? 1 : 0;  // a new path may end by the roulette before that ray; one lit by a lamp has its way
          continue;
        }
        // From the seen wall itself: above the ground, where the mirror's ray meets it, its way turned back. That ray leaves the ground at
        // rt_scene.hlsli SurfaceOffset's height, 8 mm here
        // [NV: RTXDI FullSample RAB_PathTracer.hlsli:142-158, :216, PSRUtils.hlsli:220-223: a lifted start, the traced ray's own length].
        const double lift = 0.0029994224 + (0.001 * std::sqrt(Dot(way, way)));
        const double reach = std::min({(6. - lift) / way[1], walls[1], walls[2]});
        const std::array<double, 3> wall_place = {from[0] + (way[0] * reach), lift + (way[1] * reach), from[2] + (way[2] * reach)};
        const auto part_of = [&](uint32_t shift) { return static_cast<double>(static_cast<int16_t>(light_ways[pixel] >> shift)) / 32767.; };
        std::array<double, 3> turn = {part_of(0), part_of(16), 0.};
        turn[2] = 1. - std::abs(turn[0]) - std::abs(turn[1]);
        if (turn[2] < 0.) turn = {std::copysign(1. - std::abs(turn[1]), turn[0]), std::copysign(1. - std::abs(turn[0]), turn[1]), turn[2]};
        const double whole = std::sqrt((turn[0] * turn[0]) + (turn[1] * turn[1]) + (turn[2] * turn[2]));
        const std::array<double, 3> to = {turn[0] / whole, -turn[1] / whole, turn[2] / whole};
        double next = 1e9;
        constexpr std::array<std::array<double, 2>, 3> ROOM = {{{-8., 8.}, {0., 6.}, {-4., 10.}}};
        // Along the seen wall itself, to a kept vertex on that wall: no light comes that way. With four neighbours NVIDIA's pass tells the last one walked,
        // not the one taken [NV: RTXDI FullSample PT/SpatialResampling.hlsl:70-73], so there it may stand; nowhere else.
        const size_t own_axis = (reach == walls[1]) ? 0 : (reach == walls[2]) ? 2 : 1;
        const bool along_wall = std::abs(to[own_axis]) <= 1e-4;
        for (size_t axis = 0; axis < 3; ++axis) {
          if (to[axis] == 0. || (axis == own_axis && along_wall)) continue;
          next = std::min(next, std::max((ROOM[axis][to[axis] > 0. ? 1 : 0] - wall_place[axis]) / to[axis], 0.));
        }
        const double told = to_light[pixel];
        const bool a_lamp = at.lamps && std::ranges::any_of(picture.LampPlaces(), [&](const Row4& lamp) {
          return std::hypot(wall_place[0] + (to[0] * told) - lamp[0], wall_place[1] + (to[1] * told) - lamp[1], wall_place[2] + (to[2] * told) - lamp[2]) <= 0.25;
        });
        if (along_wall && light_ways[pixel] != 0u && told <= next && at.alone && at.spatial) {
          ++not_taken;
          continue;
        }
        const bool a_wall = light_ways[pixel] != 0u && !along_wall && std::abs((told / next) - 1.) <= 1e-3;
        to_lamps += a_lamp ? 1 : 0;
        to_walls += (a_wall && !a_lamp) ? 1 : 0;
        off[5] += (a_lamp || a_wall) ? 0 : 1;
      }
      const std::string text = std::format("{}{} records, {} of {} mirror pixels without one, {} elsewhere; more than the limit off: motion {}, depth {}, hit distance {}, normal {}, colours {}{}", title, records, missed, mirrors, stray, off[0], off[1], off[2], off[3], off[4],
                                           at.nrd ? std::format(", way to the light {}, none told {}; it ends at a wall {} times, at a lamp {}, {} of another neighbour", off[5], off[6], to_walls, to_lamps, not_taken) : std::string());
      if (at.mutants.empty()) {
        Check(mirrors >= 200 && missed * 100 <= mirrors && stray == 0 && std::ranges::all_of(off, [&](size_t count) { return count * 1000 <= records; })
                  && (!at.nrd || (not_taken * 50 <= records && to_walls * 10 >= records && (!at.lamps || to_lamps * 10 >= records))),
              text);
        std::printf("     %s%zu of %zu pixels of the stone mirror with a record\n", title.c_str(), shown_by_stones, stones);
      } else {
        constexpr std::array<const char*, 7> PLACES = {"motion", "depth", "hit distance", "normal", "colours", "way to the light", "ways not told"};
        Check(records >= 200 && off[at.seen_in] * 10 >= records, std::format("{} is seen in the {}: {}", at.mutants[0], PLACES[at.seen_in], text));
      }
    }
  }

  // Where the temporal pass looks for a pixel last frame, the eye moving by 0.1 m: told by whose path the pixel took over (every path of
  // the first frame has its pixel's seed). The metal mirror takes them from where its picture was; polished stone, whose mirror has a matte
  // lobe beside it, from where the surface was, whatever the pixel itself drew. Planted faults: every record counts (RTXDI FullSample's
  // form; about 1 in 19 of the stone's then come from the picture's place), and none. The same with the hits' materials (RT_HIT_MATERIALS,
  // walls without one), where the first pass keeps the picture's place (pt_psr_picture) and the search takes it from there (PtPictureOf).
  void LooksInOnePlace() const {
    struct Search {
      std::string fault;  // a define, or what `changes` do
      bool never = false;  // the fault: no picture is asked; else every draw's
      bool materials = false;
      std::vector<TextChange> changes = {};
    };
    const std::string bridge = "rt_rtxdi_pt_bridge.hlsli";
    const std::vector<Search> searches = {
        {},
        {.fault = "MUTANT_PSR_SEARCH_BY_DRAW"},
        {.fault = "MUTANT_PSR_SEARCH_NEVER", .never = true},
        {.materials = true},
        {.fault = "every mirror's draw keeps a picture", .materials = true, .changes = {{bridge, "if (primary) lone = mirrored && PtLobesOf(from).matte <= 1e-5f;", "if (primary) lone = mirrored;"}}},
        {.fault = "the kept picture never asked", .never = true, .materials = true, .changes = {{bridge, "if (PtPictureOf(pixel, surface, normal, place)) {", "if (false) {"}}},
    };
    for (const auto& [fault, never, materials, changes] : searches) {
      const std::string title = std::format("Shine, where the reuse looks last frame{}: ", materials ? ", the hits' materials read" : "");
      Picture picture(gpu_, repository_, include_);
      const Case at = {.name = "the places", .room = true, .mutant = changes.empty() ? fault : "", .changes = changes};
      if (!Fill(&picture, at)) return Check(false, title + "the scene");
      ComPtr<ID3D12Resource> hit_frame;
      if (materials) {
        const std::vector<std::string> furnace = picture.module_defines;
        hit_frame = GiveMaterial(gpu_, repository_, {.there = 0}, &picture);
        picture.module_defines.insert(picture.module_defines.end(), furnace.begin(), furnace.end());
      }
      const std::map<std::string, ComPtr<ID3D12Resource>> planes = materials ? BindPlanes(&picture) : BindMirrorPlanes(&picture);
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
      if (fault.empty()) {
        Check(metals >= 500 && stones >= 500 && metal.by_surface * 100 <= metals && stone.by_picture * 100 <= stones, text);
      } else {
        const bool seen = never ? metal.by_surface * 2 >= metals : stone.by_picture * 50 >= stones;
        Check(metals >= 500 && stones >= 500 && seen, std::format("{} is seen: {}", fault, text));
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
  // 1 path in 1000 may be more than 1 % off. The planted fault moves them all by 0.1 %, over the median's own limit. `leaves`: the picture's
  // defines where its surfaces are a leaf's (plants.hpp). `fault`: a planted text change that loses paths joined at the second vertex, ten
  // times as many as the limit lets pass; it runs alone.
  void OntoItself(const std::vector<std::string>& leaves = {}, const std::string& fault = "", const std::vector<TextChange>& changes = {}) const {
    const std::string title = leaves.empty() ? "Shine, a path onto its own surface" : "Plants, " + leaves.back() + ", a path onto its own surface";
    std::vector<std::string> drawn = leaves;
    drawn.emplace_back("PICTURE_GBUFFER");
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    for (const std::string& mutant : fault.empty() ? std::vector<std::string>{"", "MUTANT_IDENT_1E3"} : std::vector<std::string>{fault}) {
      Picture picture(gpu_, repository_, include_);
      if (!picture.Create()) return Check(false, title + ": the scene");
      picture.changes = changes;
      std::vector<std::string> defines = {"PATH_PROBE", "PT_LAB_IDENTITY", "PT_LAB_IDENTITY_RAW", "PT_LAB_SHINE"};
      if (!mutant.empty()) {
        defines.push_back(mutant);
      }
      std::array<std::vector<float>, 3> errors;  // joined at the second vertex, further on, at a light
      std::array<size_t, 3> over = {};
      std::array<size_t, 3> lost = {};
      for (uint32_t number = 1; number <= 16; ++number) {
        const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = number, .eye = camera.eye});
        if (!picture.Run("", drawn, constants, camera, camera) || !picture.Run("rt_pt_bridge_lab.hlsl", defines, constants, camera, camera)) return Check(false, title + ": the kernel");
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
          Check(false, std::format("{}: {} paths {}", title, all.size(), KINDS[kind]));
          continue;
        }
        std::ranges::sort(all);
        const float median = all[all.size() / 2];
        const std::string text = std::format("{}, {}: {} of {} more than 1 % off ({} of them without light or Jacobian), the median {:.1e}, 99 % within {:.1e}", title, KINDS[kind], over[kind], all.size(), lost[kind], median, all[all.size() * 99 / 100]);
        if (!fault.empty()) {
          if (kind == 0) {
            Check(over[kind] * 100 >= all.size(), std::format("{} is seen in the paths it loses: {}", fault, text));
          }
          continue;
        }
        Check(mutant.empty() ? (over[kind] * 1000 <= all.size() && median < 1e-4f) : median > 5e-4f, mutant + (mutant.empty() ? "" : ": ") + text);
      }
    }
  }

  // What a chain's frames leave with this preset as the helper ships it (PtArm::SHIPPED); nothing where a pass failed.
  struct Left {
    std::vector<Row4> bounce;
    std::vector<Row4> reflection;
    std::vector<float> distances;
    std::vector<Stored> stored;
  };
  static std::optional<Left> LeftBy(Picture* picture, const Case& at, twattila::dlaa_helper::PtQuality quality, bool shines) {
    Chain chain(picture);
    Set(at, &chain);
    chain.frame.lobes = shines;
    chain.frame.shine_whole = shines;
    twattila::dlaa_helper::SetPtQuality(quality, at.surfaces, &chain.frame);
    chain.frame.arm = PtArm::SHIPPED;
    chain.Restart(500'000);
    for (uint32_t number = 0; number < 2 * FRAMES; ++number) {
      if (!chain.WholeFrame(CameraAt(number))) return std::nullopt;
    }
    return Left{.bounce = picture->Bounce(),
                .reflection = picture->Reflection(),
                .distances = picture->HitDistance(),
                .stored = picture->Reservoirs(chain.Constants().restirPT.bufferIndices.finalShadingInputBufferIndex)};
  }
  // How far two of them part, a pixel at a time.
  struct Parting {
    size_t lit = 0;
    size_t other = 0;
    size_t apart = 0;                   // by more than 0.1 % of the light
    std::array<size_t, 4> differ = {};  // the light, the shine, the distance, the kept path
    double most = 0.;                   // of the light, the largest change
    double light = 0.;
    double light_now = 0.;

    // No pixel in a thousand by more than 0.1 %.
    bool LastBits() const { return apart * 1000 <= lit; }
    std::string Told() const {
      return std::format("(the light in {}, the shine in {}, the distance in {}, the kept path in {}; {} lit, the light by at most {:.2e}, in {} by more than 0.1 %; the mean light is {:.5f} of theirs, more than 0.01 off = light lost or won, not last bits)", differ[0], differ[1], differ[2], differ[3], lit, most, apart, light_now / light);
    }
  };
  static Parting PartingOf(const Left& before, const Left& now) {
    Parting parting;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      parting.lit += (before.bounce[pixel][1] > 0.f) ? 1 : 0;
      parting.light += before.bounce[pixel][1];
      parting.light_now += now.bounce[pixel][1];
      const std::array<bool, 4> same = {std::memcmp(&before.bounce[pixel], &now.bounce[pixel], sizeof(Row4)) == 0,
                                        std::memcmp(&before.reflection[pixel], &now.reflection[pixel], sizeof(Row4)) == 0,
                                        std::memcmp(&before.distances[pixel], &now.distances[pixel], sizeof(float)) == 0,
                                        std::memcmp(&before.stored[pixel], &now.stored[pixel], sizeof(Stored)) == 0};
      for (size_t kind = 0; kind < same.size(); ++kind) parting.differ[kind] += same[kind] ? 0 : 1;
      if (same[0] && same[1] && same[2] && same[3]) continue;
      ++parting.other;
      const double change = std::abs(double{before.bounce[pixel][1]} - now.bounce[pixel][1]);
      parting.apart += (change <= 1e-3 * before.bounce[pixel][1]) ? 0 : 1;  // no number is apart
      parting.most = std::max(parting.most, change);
    }
    return parting;
  }

  // A frame without the shine runs kernels without its code (rt_pt_common.hlsli PT_MATTE). The tiles keep their F0, the lamps, the sun and
  // the sky are lit, all presets, the shipped decorrelation: all that a frame leaves must be the whole kernels', bit for bit.
  // With `haze`, in the room and with three surfaces: its sums stand in another order there, so the lights may part by the last bits, and a
  // reuse's choice by them: no pixel in a thousand by more than 0.1 %. The same for the _omm form as it ships: the bits of a
  // ray's sums are promised for identical shader code alone (DirectX-Specs Raytracing.md, Determinism), and the driver fuses what is not precise as
  // it likes (D3D11.3 spec 22.19.2). `strict`: every sum as written, bit for bit again.
  void MatteKernels(const std::optional<tw_haze::Fog>& haze, const std::vector<tw_test::SmokeCard>& cards = {}, LeafForm form = LeafForm::ALPHA_TESTED, bool strict = false) const {
    using twattila::dlaa_helper::PtQuality;
    const bool micromaps = form == LeafForm::MICROMAPS;
    const bool last_bits = haze.has_value() || (micromaps && !strict);  // may part
    if (micromaps && !gpu_->HasMicromaps()) {
      std::printf("     Shine, the kernels without its code: the _omm form not run, no DXR 1.2 here (D3D12\\D3D12Core.dll beside the program?)\n");
      return;
    }
    const Case at = {.name = "the kernels without its code", .room = haze.has_value(), .haze = haze, .surfaces = haze ? 3u : 1u, .cards = cards};
    for (const bool planted : {false, true}) {  // a frame with the shine runs them too; in the _omm form: 1 % more light in them
      const bool shines = planted && !micromaps;
      for (const auto& [quality, preset] : {std::pair{PtQuality::MEDIUM, "Medium"}, std::pair{PtQuality::FAST, "Fast"}, std::pair{PtQuality::ULTRA, "Ultra"}}) {
        std::array<std::optional<Left>, 2> left;
        for (const bool matte : {false, true}) {
          Picture picture(gpu_, repository_, include_);
          if (!Fill(&picture, at) || !picture.TakeForm(form)) return Check(false, "Shine, the kernels without its code: the scene");
          picture.lamps_lit = true;
          picture.sun_up = true;
          if (matte) {
            picture.module_defines.emplace_back("PT_MATTE");
          }
          if (strict) {
            picture.module_defines.emplace_back(STRICT_DEFINE);
          }
          if (planted && micromaps) {
            const std::string draw = "ray_sample.brdfTimesNoL = PtClearOfFace(from, ray_sample.outDirection) ? PtLobeColour(from) * ray_sample.outPdf : 0.f;";
            picture.changes = {{"rt_rtxdi_pt_bridge.hlsli", draw, draw + "\n#if defined(OPACITY_MICROMAPS) && defined(PT_MATTE)\nray_sample.brdfTimesNoL *= 1.01f;\n#endif"}};
          }
          left[matte ? 1 : 0] = LeftBy(&picture, at, quality, shines);
          if (!left[matte ? 1 : 0]) return Check(false, "Shine, the kernels without its code: the passes");
        }
        const Parting parting = PartingOf(*left[0], *left[1]);
        const std::string text = std::format("{}, the kernels without the shine's code{}, {}: {} of {} pixels differ from the whole kernels' {}", haze ? "Haze" : "Shine", micromaps ? (strict ? ", _omm, every sum as written" : ", _omm") : "", preset, parting.other, size_t{PICTURE_PIXELS}, parting.Told());
        const char* const fault = !planted ? "" : (micromaps ? "planted fault, 1 % more light in them: " : "planted fault, they run with the shine on: ");
        Check(planted ? (last_bits ? !parting.LastBits() : parting.other >= 10000) : (parting.lit >= 10000 && (last_bits ? parting.LastBits() : parting.other == 0)), fault + text);
      }
    }
  }

  // What a frame leaves: the picture; what the reuse keeps and the denoisers read, which no smoke may touch.
  struct Bytes {
    std::vector<Row4> bounce, reflection, own_sky;
    std::vector<float> distances;
    std::vector<Stored> stored;
    std::map<std::string, std::vector<uint8_t>> planes;  // the mirrors', and NRD's hit distance
  };
  template <typename Value>
  static size_t Differ(const std::vector<Value>& one, const std::vector<Value>& other) {
    if (one.size() != other.size()) return std::max(one.size(), other.size());
    size_t count = 0;
    for (size_t index = 0; index < one.size(); ++index) count += (std::memcmp(&one[index], &other[index], sizeof(Value)) != 0) ? 1 : 0;
    return count;
  }

  // The same frames with and without the case's cards: the paths and their planes the same to the byte, and with `unseen` the picture too.
  // `changes`: a planted fault, `right` false: seen in at least 100 pixels.
  void SmokeLeavesAlone(const Case& at, bool unseen, const std::vector<TextChange>& changes, bool right) const {
    std::array<Bytes, 2> left;
    size_t denoised = 0;  // pixels in which NRD's kernel shows another light than the plain one
    for (const bool smoke : {false, true}) {
      Picture picture(gpu_, repository_, include_);
      Case with = at;
      with.psr = true;
      with.changes = changes;
      if (!Fill(&picture, with)) return Check(false, "Smoke, " + at.name + ": the scene");
      std::map<std::string, ComPtr<ID3D12Resource>> planes = BindMirrorPlanes(&picture);
      planes["nrd_hit_distance"] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32_FLOAT);
      picture.added["nrd_hit_distance"] = {.resource = planes["nrd_hit_distance"].Get(), .format = DXGI_FORMAT_R32_FLOAT};
      picture.smoke_store = smoke ? SMOKE_STORE_BOXES : 0u;
      Chain chain(&picture);
      Set(with, &chain);
      chain.Restart(first_index_);
      for (uint32_t number = 0; number < FRAMES; ++number) {
        if (!chain.WholeFrame(CameraAt(number))) return Check(false, "Smoke, " + at.name + ": the passes");
      }
      Bytes& bytes = left[smoke ? 1 : 0];
      bytes = {.bounce = picture.Bounce(), .reflection = picture.Reflection(), .own_sky = picture.OwnSky(), .distances = picture.HitDistance(),
               .stored = picture.Reservoirs(chain.Constants().restirPT.bufferIndices.finalShadingInputBufferIndex)};
      // The last frame's new paths once more, by the plain kernel and by NRD's: the light that waits for the last pass is the same.
      std::array<std::vector<Row4>, 2> waiting;
      for (const bool nrd : {false, true}) {
        if (!chain.Pass("rt_pt_initial.hlsl", nrd ? std::vector<std::string>{"PT_NRD"} : std::vector<std::string>{})) return Check(false, "Smoke, " + at.name + ": NRD's pass");
        waiting[nrd ? 1 : 0] = picture.Bounce();
      }
      denoised += Differ(waiting[0], waiting[1]);
      for (const auto& [name, plane] : planes) bytes.planes[name] = gpu_->ReadTexture(plane.Get(), plane->GetDesc().Format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 16 : 4);
    }
    const auto& [without, with] = left;
    const size_t shown = Differ(without.bounce, with.bounce) + Differ(without.reflection, with.reflection);
    size_t kept = Differ(without.own_sky, with.own_sky) + Differ(without.distances, with.distances) + Differ(without.stored, with.stored);
    for (const auto& [name, plane] : without.planes) kept += Differ(plane, with.planes.at(name));
    const std::string text = std::format("Smoke, {}: {} pixels of the light and the shine changed, {} values of what the paths keep and of the planes, {} of the light that NRD's kernel leaves", at.name, shown, kept, denoised);
    if (right) return Check((unseen ? shown == 0 : shown >= 10000) && kept == 0 && denoised == 0, text);
    Check((unseen ? shown : kept) >= 100, std::format("planted fault, {}: {}", changes.back().to.substr(0, 60), text));
  }

  // PtArm::INITIAL_ONLY: every pixel shows its own new path of the frame, whatever frames came before it, and that path's smoke.
  void ShowsItsOwnFrame(const std::vector<TextChange>& changes) const {
    std::array<Bytes, 2> left;
    for (const uint32_t before : {0u, FRAMES - 1}) {
      Picture picture(gpu_, repository_, include_);
      const Case at = {.name = "every pixel its own new path", .room = true, .changes = changes, .cards = {HALF_THE_WAYS}};
      if (!Fill(&picture, at)) return Check(false, "Smoke, " + at.name + ": the scene");
      Chain chain(&picture);
      Set(at, &chain);
      chain.frame.arm = PtArm::INITIAL_ONLY;
      chain.Restart(first_index_ + FRAMES - before);
      for (uint32_t number = 0; number <= before; ++number) {
        if (!chain.WholeFrame(CameraAt(FRAMES - 1))) return Check(false, "Smoke, " + at.name + ": the passes");
      }
      left[(before == 0) ? 0 : 1] = {.bounce = picture.Bounce(), .reflection = picture.Reflection()};
    }
    const size_t light = Differ(left[0].bounce, left[1].bounce);
    const size_t shine = Differ(left[0].reflection, left[1].reflection);
    const std::string text = std::format("Smoke, every pixel its own new path: after {} frames more {} pixels have another light, {} another shine", FRAMES - 1, light, shine);
    if (changes.empty()) return Check(light == 0 && shine == 0, text);
    Check(light >= 1000 && shine >= 100, "planted fault, the smoke of the path before the decorrelation: " + text);
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
  uint32_t first_index_;
  mutable std::map<std::pair<size_t, size_t>, Sent> sums_;  // SentBy's by pixel and region, the same in every case
  ComPtr<ID3D12Resource> environment_, uneven_environment_, env_map_, env_fit_;
};

}  // namespace tw_rt_pt
