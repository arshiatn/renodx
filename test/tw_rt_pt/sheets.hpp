/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Cloth and sails the camera sees pass the share of the light that they pass where a path meets them (rt_path.hlsli SeenSheet,
// rt_rtxdi_pt_bridge.hlsli PtMatteShare, PtDraw). The part `sheets`: a card, thin on its left half and solid on its right (picture.hlsl PICTURE_SHEETS), alone under
// Attila's open sky: 1 on what faces up, 0.15 on what faces down, 0.575 to the sides. The paths' sky is calibrated to it, so the right light
// is t x the far side's + (1 - t) x the near side's, without a sum.
// C-1 the light, every reuse on: level from below and from above, standing, in the closed room (1 all round), with the shine and without its
//   code's draw; the shine beside it as a solid's own (ShineTest's sums); the sky kept for the next frame's paths (own_sky); and the wall,
//   whose paths the reuse mixes with the cloth's, as it is. In the room with smoke on every way behind the card, by paths that all join after
//   their first hit: the last pass has to walk the way behind it for its length (rt_pt_final.hlsl SmokeOnShownWay). And level between a sky of
//   1 and a ground that shines, from both sides: with the paths' sky the share of each; with the game's own ambient, whose sky lights the
//   side seen, that light and the bounce are what they are on the solid half. From below and from above by the card's drawn triangles too
//   (rt_scene.hlsli DrawnFace): what comes from under a solid's gives it nothing, the light behind a sheet comes from there.
// C-2 the light with the reuse is the light without it; also where the card has slid by half its cloth's width since the last frame, with the
//   game's motion of it and without: there last frame's pixel was the solid half's, whose paths never went through.
// C-3 the draws: the mean of cosine^2 / density in front and behind, each 2 pi / 3.
// C-4 the share this frame and read back as the last one's: THIN_TRANSMITTANCE on cloth, 0 elsewhere; also while the direct light's memory brings
//   the sky, from both sides (tw_rt_di 41); none while the game's own ambient does, but for last frame's surface, whose own bit alone counts.
// C-5 without a sheet in the picture every stored number is that of the kernels without the share (and of another tree's, where one is given).
// C-6 the exact picture (REF_SHEET_SEEN) against the same light, over the ground and by the drawn triangles too; without its switch every sum is as it was. Its sun and
//   its lamps, each on the side seen and behind the card, at every pixel: that side's share of the light that the picture without the switch has
//   with the light on the side seen; with the game's own ambient too, whose sky is no part of that light.
// C-7 which of the 256 stencil bytes are a sheet's.
// C-8 the sky from the direct light's memory, 1 at every pixel, on shiny cloth seen flat: what the shine leaves of the front's share and of the
//   one from behind, each by its own rule, at every pixel.
// The planted faults stand beside what they must miss, by three times its limit.
//
// NVIDIA room: none for C-8. Khronos' DiffuseTransmissionTest against NVIDIA's vk_gltf_renderer asks for the paths' light through cloth; the sum
// that the light memory hands to the last pass is this module's own joint.

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "../tw_drawn_normal.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./shine.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class SheetTest : protected ShineTest {
 public:
  // `other_tree`: a repository whose passes know no sheet, or empty.
  SheetTest(Gpu* gpu, std::string repository, std::string include, std::string other_tree) : ShineTest(gpu, std::move(repository), std::move(include), 0), other_tree_(std::move(other_tree)) {}

  void Run() {
    if (!ReadsTheShare() || !Tables()) return Check(false, "Sheets: the share, the cube");
    StencilBytes();
    for (const Fault& fault : {Fault{}, COIN_TURNED, FRONT_WHOLE, NEVER_THROUGH}) DrawsBothSides(fault, true);
    DrawsBothSides({}, false);
    for (const Fault& fault : {Fault{}, NOT_KEPT, WITH_THE_MEMORY, WITH_THE_GAMES_AMBIENT, LAST_SHARE_BY_THIS_SKY}) KnowsItsShare(fault);
    const auto cloth = [](size_t tile, size_t kind) { return tile == CLOTH_TILE && kind == MATTE; };
    for (const View view : {View::BELOW, View::ABOVE}) {
      const Setup game = {.view = view, .ground = 1., .paths_sky = false};
      Setup faulty = game;
      faulty.fault = WITH_THE_GAMES_AMBIENT;
      SendsTheRightLight(faulty, cloth);
      SendsTheRightLight(game);
      IsTheExactPictures(game, EXACT_WITH_THE_GAMES_AMBIENT);
      const Setup paths = {.view = view, .ground = 0.5};
      SendsTheRightLight(paths);
      IsTheExactPictures(paths, EXACT_WITHOUT_ITS_SHARE);
    }
    for (const View view : {View::BELOW, View::ABOVE}) KeepsTheOthers(view);
    for (const View view : {View::BELOW, View::ABOVE, View::STANDING}) {
      IsTheExactPictures({.view = view}, EXACT_STARTS_IN_FRONT);
      KeepsTheExactSums(view);
      for (const Fault& fault : {Fault{}, EXACT_NOT_WHOLE_AGAIN}) SharesTheExactLight(view, fault);
    }
    for (const View view : {View::BELOW, View::ABOVE}) {
      const Setup drawn = {.view = view, .drawn = true};
      Setup faulty = drawn;
      faulty.fault = RULE_OF_THE_FRONT;
      SendsTheRightLight(faulty, cloth);
      SendsTheRightLight(drawn);
      IsTheExactPictures(drawn, EXACT_RULE_OF_THE_FRONT);
    }
    for (const Fault& fault : {Fault{}, EXACT_SHARES_THE_FURNACE}) LeavesTheFurnace(fault);
    for (const Fault& fault : {Fault{}, MEMORYS_SKY_OF_THE_FRONT}) SharesTheMemorysSky(fault);
    for (const View view : {View::BELOW, View::ABOVE}) {
      for (const uint32_t variant : {REF_SUN, REF_TORCHES}) {
        for (const bool behind : {false, true}) SplitsTheDirectLight(view, variant, behind);
      }
      for (const bool real : {true, false}) {
        for (const bool behind : {false, true}) SharesTheExactLamp(view, real, behind);
      }
    }

    for (const View view : {View::BELOW, View::ABOVE}) {
      const std::vector<Tile> alone = SendsTheRightLight({.view = view, .reuse = false});
      for (const Slide slide : {Slide::NONE, Slide::TOLD, Slide::UNTOLD}) {
        if (slide != Slide::NONE && view != View::BELOW) continue;  // the light behind is four fifths of the cloth's there, an eighteenth from above
        const std::vector<Tile> reused = SendsTheRightLight({.view = view, .slide = slide});
        if (reused.empty() || alone.empty()) continue;
        for (const size_t tile : {CLOTH_TILE, WALL_TILE}) {
          const Mean with = MeanOf(reused[tile].light[MATTE]);
          const Mean without = MeanOf(alone[tile].light[MATTE]);
          const double error = std::hypot(with.error, without.error) / without.value;
          const double off = (with.value / without.value) - 1.;
          Check(std::abs(off) <= LIMIT / 2. && error * 3. <= LIMIT / 2., std::format("C-2 {}{}, {}: with the reuse {:+.3f} % +- {:.3f} of the light without it (limit {})", NameOf(view), NameOf(slide), TILES_AS[tile], 100. * off, 100. * error, 100. * LIMIT / 2.));
        }
      }
      SendsTheRightLight({.view = view, .shine = false});
    }
    SendsTheRightLight({.view = View::STANDING});
    SendsTheRightLight({.view = View::BELOW, .room = true});
    SendsTheRightLight({.view = View::BELOW, .room = true, .smoke = true});
    const auto shiny = [](size_t tile, size_t kind) { return tile < CLOTH_TILE && kind == MATTE; };
    for (const View view : {View::BELOW, View::ABOVE}) {
      SendsTheRightLight({.view = view, .fault = COIN_TURNED}, cloth);
      SendsTheRightLight({.view = view, .fault = NEVER_THROUGH}, cloth);
      SendsTheRightLight({.view = view, .fault = SKY_OF_THE_FRONT}, cloth);
      SendsTheRightLight({.view = view, .fault = SHINYS_SKY_OF_THE_FRONT}, shiny);
      SendsTheRightLight({.view = view, .fault = KEPT_SKY_OF_THE_FRONT}, [](size_t tile, size_t kind) { return tile <= CLOTH_TILE && kind == KEPT_SKY; });
    }
    SendsTheRightLight({.view = View::ABOVE, .fault = FRONT_WHOLE}, shiny);
    SendsTheRightLight({.view = View::BELOW, .fault = BEHIND_BY_THE_MIXED_F0}, [](size_t tile, size_t kind) { return tile == 1 && kind == MATTE; });
    SendsTheRightLight({.view = View::BELOW, .room = true, .smoke = true, .fault = SMOKE_FROM_THE_FRONT}, cloth);
    // Untold: with the motion last frame's pixel is the same cloth's, and a wrong share there makes its light noisier, not another.
    SendsTheRightLight({.view = View::BELOW, .slide = Slide::UNTOLD, .fault = LAST_SHARE_OF_TODAY}, cloth);
    SendsTheRightLight({.view = View::BELOW, .fault = NOT_KEPT});  // reported: C-4 judges it
  }

 protected:
  enum class View : uint8_t { BELOW,
                              ABOVE,
                              STANDING };
  static const char* NameOf(View view) { return (view == View::BELOW) ? "seen from below" : ((view == View::ABOVE) ? "seen from above" : "standing"); }
  // The card in the frames before the last: where it is, or SLIDE metres to the left. TOLD: the game's motion says so.
  enum class Slide : uint8_t { NONE,
                               TOLD,
                               UNTOLD };
  static const char* NameOf(Slide slide) { return (slide == Slide::NONE) ? "" : ((slide == Slide::TOLD) ? ", the card slides" : ", the card slides untold"); }
  static constexpr double SLIDE = 1.35;      // half of what the picture shows of the cloth
  inline static double through_share_ = 0.;  // rt_scene.hlsli THIN_TRANSMITTANCE: the bars hold for any
  bool ReadsTheShare() const {
    std::ifstream file(repository_ + "\\src\\games\\twattila\\dlaa_helper\\rt_scene.hlsli", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::string line = "static const float THIN_TRANSMITTANCE = ";
    const size_t at = text.find(line);
    if (at == std::string::npos) return false;
    through_share_ = double{std::strtof(text.c_str() + at + line.size(), nullptr)};
    std::printf("     cloth lets %.3f through\n", through_share_);
    return through_share_ > 0. && through_share_ < 1.;
  }
  // The game's ambient cube, +x, -x, +y, -y, +z, -z.
  static constexpr std::array<float, 6> OPEN_SKY = {0.575f, 0.575f, 1.f, 0.15f, 0.575f, 0.575f};

  // picture.hlsl PICTURE_SHEETS' tiles along x.
  static constexpr std::array<const char*, 6> TILES_AS = {"cloth of F0 0.04, roughness 0.3", "cloth of F0 0.5, roughness 0.88", "matte cloth", "the wall beside it", "a leaf", "a branch"};
  static constexpr size_t CLOTH_TILE = 2;
  static constexpr size_t WALL_TILE = 3;
  static constexpr size_t LEAF_TILE = 4;  // its normal is not the card's: C-5 alone
  static constexpr size_t NO_TILE = TILES_AS.size();
  static bool IsCloth(size_t tile) { return tile <= CLOTH_TILE; }
  static std::vector<size_t> TilesOf(const std::vector<Row4>& positions) {
    std::vector<size_t> tiles(positions.size(), NO_TILE);
    for (size_t pixel = 0; pixel < tiles.size(); ++pixel) {
      const Row4& at = positions[pixel];
      const double column = std::floor((at[0] + 2.7) / 0.9);
      if (at[3] > 0.f && (std::abs(at[1] - 3.f) < 1e-3f || std::abs(at[2] - 4.f) < 1e-3f) && column >= 0. && column < static_cast<double>(NO_TILE)) {
        tiles[pixel] = static_cast<size_t>(column);
      }
    }
    return tiles;
  }

  static constexpr size_t MATTE = 0;
  static constexpr size_t SHINE_LIGHT = 1;
  static constexpr size_t KEPT_SKY = 2;
  static constexpr std::array<const char*, 3> KINDS = {"matte light", "shine", "sky kept for the next frame"};
  struct Tile {
    size_t pixels = 0;
    std::array<double, 3> expected = {};           // a pixel's
    std::array<std::vector<double>, 3> light = {};  // a seed's
  };

  struct Fault {
    std::string name;
    std::vector<TextChange> changes;
  };
  inline static const std::string BRIDGE = "rt_rtxdi_pt_bridge.hlsli";
  inline static const Fault COIN_TURNED = {"FAULT_SHEET_COIN_TURNED", {{BRIDGE, "pick < matte_odds * surface.transmittance;", "pick < matte_odds * (1.f - surface.transmittance);"}}};
  inline static const Fault FRONT_WHOLE = {"FAULT_SHEET_FRONT_WHOLE", {{BRIDGE, "(1.f - surface.transmittance) * cosine", "cosine"}}};
  inline static const Fault NEVER_THROUGH = {"FAULT_SHEET_NEVER_THROUGH", {{BRIDGE, "const bool through = pick < matte_odds * surface.transmittance;", "const bool through = false;"}}};
  inline static const Fault SKY_OF_THE_FRONT = {"FAULT_SHEET_SKY_OF_THE_FRONT", {{BRIDGE, "        sky = PtSkyToward(from, direction);", "        sky = (primary && !shiny) ? SkyLight(PT_SKY_DIRECTION(direction), KeptShade(), 0.f) * SkyCalibration(from.normal) : PtSkyToward(from, direction);"}}};
  inline static const Fault SHINYS_SKY_OF_THE_FRONT = {"FAULT_SHINY_SHEET_SKY_OF_THE_FRONT", {{BRIDGE, "  matte = dome;", "  matte = PT_FIRST_SKY ? SkyLight(PT_SKY_DIRECTION(direction), KeptShade(), 0.f) * SkyCalibration(surface.normal) : 0.f;"}}};
  inline static const Fault KEPT_SKY_OF_THE_FRONT = {"FAULT_SHEET_KEPT_SKY_OF_THE_FRONT", {{BRIDGE, "FirstRange(), ray.TMin, SkyCalibration(leaving_normal), leaving_normal", "FirstRange(), ray.TMin, SkyCalibration(from.normal), leaving_normal"}}};
  inline static const Fault MEMORYS_SKY_OF_THE_FRONT = {"FAULT_SHEET_MEMORYS_SKY_OF_THE_FRONT", {{"rt_pt_final.hlsl", "MaterialMatteBehind(lobes.split, saturate(lobes.view.z)), surface.transmittance);", "MaterialMatteBehind(lobes.split, saturate(lobes.view.z)), 0.f);"}}};
  inline static const Fault NOT_KEPT = {"FAULT_SHEET_NOT_KEPT", {{"rt_pt_final.hlsl", "| ((surface.transmittance > 0.f) ? PT_SHEET : 0u)", ""}}};
  inline static const Fault WITH_THE_MEMORY = {"FAULT_SHEET_WITHOUT_THE_MEMORYS_SKY", {{BRIDGE, "(previous || PT_AMBIENT_SKY)", "(previous || PT_FIRST_SKY)"}}};
  inline static const Fault LAST_SHARE_BY_THIS_SKY = {"FAULT_SHEET_LAST_SHARE_BY_THIS_SKY", {{BRIDGE, "(previous || PT_AMBIENT_SKY)", "PT_AMBIENT_SKY"}}};
  // Before: the share beside the game's own ambient too.
  inline static const Fault WITH_THE_GAMES_AMBIENT = {"FAULT_SHEET_WITH_THE_GAMES_AMBIENT", {{BRIDGE, "(sheet && (previous || PT_AMBIENT_SKY))", "sheet"}}};
  inline static const Fault EXACT_WITH_THE_GAMES_AMBIENT = {"FAULT_REF_SHEET_WITH_THE_GAMES_AMBIENT", {{"rt_reference.cs_6_5.hlsl", "(!furnace && (path_flags & PATH_AMBIENT) != 0u) ? ref_seen_share", "!furnace ? ref_seen_share"}}};
  inline static const Fault EXACT_WITHOUT_ITS_SHARE = {"FAULT_REF_SHEET_WITHOUT_ITS_SHARE", {{"rt_reference.cs_6_5.hlsl", "(!furnace && (path_flags & PATH_AMBIENT) != 0u) ? ref_seen_share", "(!furnace && (path_flags & PATH_AMBIENT) == 0u) ? ref_seen_share"}}};
  inline static const Fault EXACT_STARTS_IN_FRONT = {"FAULT_REF_SHEET_STARTS_IN_FRONT", {{"rt_reference.cs_6_5.hlsl", "through ? origin_behind : origin", "origin"}}};
  // The shine takes nothing from behind but by the part without metal: not by the whole F0 of a half metal, cloth of F0 0.5.
  inline static const Fault BEHIND_BY_THE_MIXED_F0 = {"FAULT_SHEET_BEHIND_BY_THE_MIXED_F0", {{BRIDGE, "float3 left = MaterialMatteBehind(lobes.split, saturate(lobes.view.z));", "float3 left = 1.f - MaterialShineFresnel(surface.specular_f0, saturate(lobes.view.z));"}}};
  inline static const Fault EXACT_NOT_WHOLE_AGAIN = {"FAULT_REF_MATTE_NOT_WHOLE_AGAIN", {{"rt_reference.hlsli", "return left * MaterialMatteWhole(shares.split);", "return left;"}}};
  inline static const Fault EXACT_LAMP_WHOLE = {"FAULT_REF_DIRECT_WITHOUT_SHARES", {{"rt_reference.cs_6_5.hlsl", "0.f, primary, first_shares, overflow) : 0.f;", "0.f, primary, REF_NO_SHARES, overflow) : 0.f;"}}};
  inline static const Fault EXACT_LAMP_BEHIND_AS_BEFORE = {"FAULT_REF_DIRECT_BEHIND_AS_BEFORE", {{"rt_reference.hlsli", "const float cosine = dot(direction, shares.normal);", "const float cosine = abs(dot(direction, shares.normal));"}}};
  inline static const Fault EXACT_GAMES_LAMP_SHARED = {"FAULT_REF_DIRECT_GAMES_LAMP_SHARED", {{"rt_reference.hlsli", "if (shares.on && RefReal(whole, index)) arriving", "if (shares.on) arriving"}}};
  inline static const Fault EXACT_SHARES_THE_FURNACE = {"FAULT_REF_FURNACE_SHARED", {{"rt_reference.cs_6_5.hlsl", "(ref_word & REF_UNIFIED_HITS) != 0u && !furnace && any(first_f0 > 0.f)", "(ref_word & REF_UNIFIED_HITS) != 0u && any(first_f0 > 0.f)"}}};
  // The exact picture's sun and lamps.
  inline static const Fault EXACT_FRONT_WHOLE = {"FAULT_REF_SHEET_SUN_FRONT_WHOLE", {{"rt_scene.hlsli", "(1.f - through) * max(cosine, 0.f)", "max(cosine, 0.f)"}}};
  inline static const Fault EXACT_SHARES_TURNED = {"FAULT_REF_SHEET_SUN_SHARES_TURNED", {{"rt_scene.hlsli", "return (through > 0.f && cosine < 0.f) ? -through * cosine : (1.f - through) * max(cosine, 0.f);", "return (through > 0.f) ? abs(cosine) * ((cosine < 0.f) ? 1.f - through : through) : max(cosine, 0.f);"}}};
  inline static const Fault EXACT_SUN_NOT_BEHIND = {"FAULT_REF_SHEET_SUN_NOT_BEHIND", {{"rt_reference.hlsli", "(ref_seen_share > 0.f && dot(sun_normal, toward_sun) < 0.f) ? -sun_normal : sun_normal;", "sun_normal;"}}};
  inline static const Fault EXACT_LAMPS_FRONT_WHOLE = {"FAULT_REF_SHEET_LAMPS_FRONT_WHOLE", {{"rt_reference.hlsli", "(1.f - ref_seen_share) * before", "before"}}};
  inline static const Fault EXACT_LAMPS_SHARES_TURNED = {"FAULT_REF_SHEET_LAMPS_SHARES_TURNED", {{"rt_reference.hlsli", "(1.f - ref_seen_share) * before + ref_seen_share * RefLights", "ref_seen_share * before + (1.f - ref_seen_share) * RefLights"}}};
  inline static const Fault EXACT_LAMPS_NOT_BEHIND = {"FAULT_REF_SHEET_LAMPS_NOT_BEHIND", {{"rt_reference.hlsli", "if (ref_seen_share <= 0.f) return before;", "return before;"}}};
  inline static const Fault EXACT_RAYS_FROM_THE_FRONT = {"FAULT_REF_SHEET_RAYS_FROM_THE_FRONT", {{"rt_reference.hlsli", "  return dot(face, direction) < 0.f;", "  return false;"}}};
  // Before: no share of the sun and the lamps beside the game's own ambient either.
  inline static const Fault EXACT_DIRECT_WITH_THE_SKY = {"FAULT_REF_SHEET_DIRECT_WITH_THE_SKY", {{"rt_reference.hlsli", "(ref_word & REF_SHEET_SEEN) != 0u && sheet", "(ref_word & REF_SHEET_SEEN) != 0u && (path_flags & PATH_AMBIENT) != 0u && sheet"}}};
  inline static const Fault SMOKE_FROM_THE_FRONT = {"FAULT_SHEET_SMOKE_FROM_THE_FRONT", {{"rt_pt_final.hlsl", "RayStart((dot(direction, PtSideNormal(surface)) < 0.f) ? surface.behind : surface.origin, surface.face, direction)", "start"}}};
  // A solid's rule on a sheet: nothing from under its drawn triangle.
  inline static const Fault RULE_OF_THE_FRONT = {"FAULT_SHEET_RULE_OF_THE_FRONT", {{BRIDGE, "dot(direction, surface.normal) * dot(direction, surface.face_normal) > 0.f", "dot(direction, surface.face_normal) > 0.f"}}};
  inline static const Fault EXACT_RULE_OF_THE_FRONT = {"FAULT_REF_SHEET_RULE_OF_THE_FRONT", {{"rt_reference.cs_6_5.hlsl", "if (through) side.normal = -side.normal;", ""}}};
  inline static const Fault LAST_SHARE_OF_TODAY = {"FAULT_SHEET_LAST_SHARE_OF_TODAY", {{BRIDGE, "sheet = (words.x & PT_SHEET) != 0u;", "sheet = SeenSheet(at);"}}};

  struct Setup {
    View view = View::BELOW;
    bool room = false;   // closed, 1 all round
    bool smoke = false;  // in the room, seen from below: a wall or a lid of it on every way from behind the card, and no path that joins at its first hit
    Slide slide = Slide::NONE;  // not in the room
    bool shine = true;   // PT_LOBES: the draw and the shares of the shine's code
    bool reuse = true;
    uint32_t sheets = 1;  // PICTURE_SHEETS
    double ground = 0.;   // the level card over open ground that sends this much light, the sky 1 everywhere; 0: no ground
    bool drawn = false;     // the draw gave the level card's triangles
    bool paths_sky = true;  // PT_SKY_FIRST and PATH_AMBIENT; else the game's own ambient is the first surface's sky (over the ground)
    Fault fault = {};
  };

  static std::string OverGround(const Setup& at) {
    if (at.drawn) return ", by its drawn triangles";
    return (at.ground > 0.) ? std::format(", between the sky and a ground of {:.1f}, {}", at.ground, at.paths_sky ? "with the paths' sky" : "with the game's own ambient") : "";
  }
  static PictureCamera CameraOf(View view, uint32_t frame) {
    const double turn = 4.096 / PICTURE_WIDTH * (static_cast<double>(frame) - (FRAMES - 1));
    if (view == View::STANDING) return PictureCameraAt({0., 3., 1.2}, turn, 0.);
    return (view == View::BELOW) ? PictureCameraAt({0., 0.2, 4.}, turn, 1.5) : PictureCameraAt({0., 5.8, 4.}, turn, -1.5);
  }
  // The light on a tile whose normal is its card's: from the side seen, and through it.
  struct Sides {
    double seen = 0.;
    double through = 0.;
    [[nodiscard]] double Both() const { return seen + through; }
  };
  static Sides LightOn(const Setup& at, bool cloth) {
    const double under = (at.ground > 0.) ? at.ground : OPEN_SKY[3];
    const double near_side = (at.view == View::BELOW) ? under : ((at.view == View::ABOVE) ? OPEN_SKY[2] : OPEN_SKY[4]);
    const double far_side = (at.view == View::BELOW) ? OPEN_SKY[2] : ((at.view == View::ABOVE) ? under : OPEN_SKY[5]);
    return (cloth && at.paths_sky) ? Sides{.seen = (1. - through_share_) * near_side, .through = through_share_ * far_side} : Sides{.seen = near_side};
  }
  // The same in the closed room, and with its smoke.
  static Sides MatteLightOn(const Setup& at, bool cloth) {
    if (!at.room) return LightOn(at, cloth);
    return cloth ? Sides{.seen = 1. - through_share_, .through = through_share_ * CaseOf(at).Smoked(1., 0.)} : Sides{.seen = 1.};
  }
  // What the shine leaves of each side's light, seen at `cosine`: the light's half falls toward the rim, and the paths' sky, the game's
  // ambient cube by the direction's squared parts, is not the same there.
  static Sent LeftBeside(const Setup& at, double cosine, double roughness, double f0, double colour) {
    const double ahead = (at.view == View::BELOW) ? OPEN_SKY[3] : ((at.view == View::ABOVE) ? OPEN_SKY[2] : OPEN_SKY[4]);
    const double beside = (at.room || at.ground > 0.) ? ahead : OPEN_SKY[0];  // standing: 1 above and 0.15 below, 0.575 between them
    return SentBy({0., 1., 0.}, {std::sqrt(1. - (cosine * cosine)), cosine, 0.}, roughness, f0, colour, 100,
                  [&](const Vector& way) { return 2. * ((ahead * way[1] * way[1]) + (beside * (1. - (way[1] * way[1])))) / (ahead + beside); });
  }
  // What of it the game's own ambient draws, beside the passes: the sky's light on a side that faces it.
  static double GamesAmbient(const Setup& at) { return (!at.paths_sky && at.view == View::ABOVE) ? 1. : 0.; }

  // The smoke stands 1.2 m inside the room: the last twentieth of a way, where it fades, is at most 1.1 m there.
  static Case CaseOf(const Setup& at) {
    return {.room = at.room, .mutant = at.fault.name, .changes = at.fault.changes, .cards = at.smoke ? BoxOf({-6.8f, 3.f, -2.8f}, {6.8f, 4.8f, 8.8f}) : std::vector<tw_test::SmokeCard>{}, .everywhere = at.smoke};
  }
  bool Hang(Picture* picture, const Setup& at) const {
    picture->half_thin = (at.view == View::STANDING) ? HalfThin::STANDING : HalfThin::LEVEL;
    picture->ground_below = at.ground > 0.;
    if (!Fill(picture, CaseOf(at))) return false;
    if (at.drawn && !picture->SetDrawnNormals(std::vector<uint32_t>(PICTURE_PIXELS, tw_test::DrawnNormal({0., (at.view == View::BELOW) ? -1. : 1., 0.}, false)))) return false;
    picture->more_defines = {"PICTURE_FLAT", std::format("PICTURE_SHEETS={}", at.sheets)};
    picture->paths_sky = at.paths_sky;
    if (at.ground > 0.) {
      // The first surface a path meets, the ground, sends its light and ends the path, in the module and in the exact picture alike.
      picture->changes.push_back({BRIDGE, "    if (ctx.ShouldSampleNee()) {", std::format("    if (ctx.ShouldSampleEmissiveSurfaces()) ctx.RecordEmissiveLightSample({:.2f}f * suffix_left, from, random.initialRandomSamplerState);\n    break;\n    if (ctx.ShouldSampleNee()) {{", at.ground)});
      for (const char* const sent : {"throughput * RefEmitted(surface_point, left, left_view, furnace, sun_point, overflow);", "throughput * RefEmitted(surface_point, normal, ref_met_flags, albedo, furnace, sun_point, overflow);"}) {
        picture->changes.push_back({"rt_reference.hlsli", sent, std::format("throughput * {:.2f}f;\n    break;", at.ground)});
      }
    } else if (!at.room) {
      picture->sky_cube = OPEN_SKY;
    }
    return true;
  }
  static void SetFrame(const Setup& at, Chain* chain) {
    Set({.room = at.room}, chain);
    chain->frame.lobes = at.shine;
    chain->frame.sky_first = at.paths_sky;  // in the closed room too: the share asks for it
    if (!at.reuse) {
      chain->frame.arm = PtArm::INITIAL_ONLY;
    }
    if (at.smoke) {
      chain->change = [](PtConstants* constants) { constants->restirPT.reconnection.minConnectionFootprint = 1000.f; };
    }
  }

  // Where the last frame showed what each pixel shows of the card (Slide::TOLD).
  static std::vector<Row4> SlidMotion(const std::vector<Row4>& positions, const Chain& chain) {
    std::vector<Row4> motion(positions.size());
    for (size_t pixel = 0; pixel < motion.size(); ++pixel) {
      const Row4& at = positions[pixel];
      if (!(at[3] > 0.f)) continue;
      const std::array<double, 3> here = PixelOf(chain.Now(), {at[0], at[1], at[2]});
      const std::array<double, 3> before = PixelOf(chain.Before(), {at[0] - SLIDE, at[1], at[2]});
      motion[pixel] = {static_cast<float>(before[0] - here[0]), static_cast<float>(before[1] - here[1]), static_cast<float>(before[2] - here[2])};
    }
    return motion;
  }

  // C-1. `shown_in`: the tiles and kinds of light where a fault must be seen, in half of them at least. The seeds' light.
  std::vector<Tile> SendsTheRightLight(const Setup& at, const std::function<bool(size_t, size_t)>& shown_in = nullptr) const {
    const bool faulty = !at.fault.name.empty();
    const std::string title = std::format("{}{} {}{}{}{}{}{}{}", faulty ? at.fault.name + ": " : "", "C-1", NameOf(at.view), NameOf(at.slide), at.room ? ", in the closed room" : "", at.smoke ? " with smoke behind it" : "", OverGround(at), at.shine ? "" : ", without the shine", at.reuse ? "" : ", without the reuse");
    Picture picture(gpu_, repository_, include_);
    if (!Hang(&picture, at)) {
      Check(false, title + ": the scene");
      return {};
    }
    std::vector<Tile> tiles(NO_TILE);
    std::vector<size_t> tile_of;
    std::vector<Row4> motion;
    // To a sixth of LIMIT: of a hundred sums measured to a third of it, one beyond it by chance is likely. C-2 asks half of LIMIT of the
    // matte tiles' light, two of them against each other.
    const auto measured = [&](size_t tile, size_t kind) {
      const Mean mean = MeanOf(tiles[tile].light[kind]);
      const bool compared = kind == MATTE && at.shine && !at.room && at.view != View::STANDING && (tile == CLOTH_TILE || tile == WALL_TILE);
      return mean.error <= (compared ? LIMIT / 9. : LIMIT / 6.) * tiles[tile].expected[kind];
    };
    // Over the ground the matte tiles' light alone: the last pass takes every path of one surface for the sky's (PtEndsInSky), which splits
    // the shiny tiles' light wrongly where the ground shines by itself.
    const auto judged = [&](size_t tile, size_t kind) {
      if (at.ground > 0.) return kind == MATTE && tile >= CLOTH_TILE && tile != LEAF_TILE;
      return tile != LEAF_TILE && (kind == MATTE || (kind == SHINE_LIGHT ? (at.shine && tile < CLOTH_TILE) : !at.room));
    };
    const uint32_t most = faulty ? 16 : 4096;
    uint32_t seeds = 0;
    while (seeds < most) {
      Chain chain(&picture);
      SetFrame(at, &chain);
      chain.Restart(first_index_ + (seeds * 8) + (at.reuse ? 0 : 1'000'000));
      for (uint32_t number = 0; number < FRAMES; ++number) {
        const bool last = number + 1 == FRAMES;
        chain.frame.game_motion = chain.frame.game_depth = last && at.slide == Slide::TOLD;
        bool ran = at.slide == Slide::NONE || (number != 0 && !last) || picture.SlideCard(last ? 0.f : static_cast<float>(-SLIDE));
        ran = ran && chain.Paths(CameraOf(at.view, number));
        if (ran && chain.frame.game_motion) {
          if (motion.empty()) {
            motion = SlidMotion(picture.Positions(), chain);
          }
          ran = picture.SetMotion(motion);
        }
        if (!ran || !chain.AllPasses() || !chain.Show()) {
          Check(false, title + ": the passes");
          return {};
        }
      }
      if (seeds == 0) {
        const std::vector<Row4> positions = picture.Positions();
        const std::vector<uint8_t> roughness = picture.Roughness();
        const std::vector<std::array<uint8_t, 4>> strength = picture.SpecularF0();
        const std::vector<std::array<uint8_t, 4>> albedo = picture.Albedo();
        tile_of = TilesOf(positions);
        std::array<Sent, NO_TILE> sent;
        std::array<Sent, NO_TILE> left;  // of the matte light, shiny cloth's
        std::array<double, NO_TILE> cosines = {};
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          const size_t tile = tile_of[pixel];
          if (tile == NO_TILE) continue;
          ++tiles[tile].pixels;
          if (tile >= CLOTH_TILE) continue;
          const Sides lit = MatteLightOn(at, true);
          Vector view;
          for (size_t axis = 0; axis < 3; ++axis) view[axis] = double{chain.Now().eye[axis]} - positions[pixel][axis];
          const double cosine = std::abs(view[(at.view == View::STANDING) ? 2 : 1]) / std::sqrt(Dot(view, view));
          // Seen from here the lobe's sum hangs on the angle alone; it is made anew where that has changed by a hundredth.
          if (std::abs(cosine - cosines[tile]) > 0.002) {
            sent[tile] = SentBy({0., 1., 0.}, {std::sqrt(1. - (cosine * cosine)), cosine, 0.}, roughness[pixel] / 255., std::pow(strength[pixel][0] / 255., 2.2), albedo[pixel][1] / 255., 100, [](const Vector&) { return 1.; });
            left[tile] = LeftBeside(at, cosine, roughness[pixel] / 255., std::pow(strength[pixel][0] / 255., 2.2), albedo[pixel][1] / 255.);
            cosines[tile] = cosine;
          }
          tiles[tile].expected[MATTE] += (lit.seen * left[tile].matte) + (lit.through * left[tile].behind);
          tiles[tile].expected[SHINE_LIGHT] += sent[tile].shine * (at.room ? 1. : SKY);
        }
        for (size_t tile = 0; tile < NO_TILE; ++tile) {
          // The kept sky is a plain cosine mean: nothing of the shine's is in it.
          const Sides open = LightOn(at, IsCloth(tile));
          tiles[tile].expected[KEPT_SKY] = at.room ? 1. : open.Both();
          const auto pixels = static_cast<double>(std::max<size_t>(tiles[tile].pixels, 1));
          const Sides lit = MatteLightOn(at, IsCloth(tile));
          tiles[tile].expected[MATTE] = (at.shine && tile < CLOTH_TILE) ? tiles[tile].expected[MATTE] / pixels : lit.Both();
          tiles[tile].expected[SHINE_LIGHT] /= pixels;
        }
      }
      const std::array<std::vector<Row4>, 3> shown = {picture.Bounce(), picture.Reflection(), picture.OwnSky()};
      for (size_t kind = 0; kind < KINDS.size(); ++kind) {
        std::array<double, NO_TILE> sums = {};
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (tile_of[pixel] != NO_TILE) {
            sums[tile_of[pixel]] += shown[kind][pixel][1];
          }
        }
        for (size_t tile = 0; tile < NO_TILE; ++tile) tiles[tile].light[kind].push_back((sums[tile] / static_cast<double>(std::max<size_t>(tiles[tile].pixels, 1))) + ((kind == MATTE) ? GamesAmbient(at) : 0.));
      }
      ++seeds;
      if (faulty || seeds % 16 != 0) continue;
      bool enough = true;
      for (size_t tile = 0; tile < NO_TILE; ++tile) {
        for (size_t kind = 0; kind < KINDS.size(); ++kind) enough = enough && (!judged(tile, kind) || measured(tile, kind));
      }
      if (enough) break;
    }
    size_t places = 0;
    size_t caught = 0;
    for (size_t tile = 0; tile < NO_TILE; ++tile) {
      if (tiles[tile].pixels < 2000) {
        Check(false, std::format("{}, {}: {} pixels", title, TILES_AS[tile], tiles[tile].pixels));
        continue;
      }
      for (size_t kind = 0; kind < KINDS.size(); ++kind) {
        if (!judged(tile, kind)) continue;
        const Mean mean = MeanOf(tiles[tile].light[kind]);
        const double off = (mean.value / tiles[tile].expected[kind]) - 1.;
        const double error = mean.error / tiles[tile].expected[kind];
        const std::string text = std::format("{}, {}: its {} is {:.4f} for {:.4f}, {:+.2f} % +- {:.2f} (limit {}; {} pixels, {} times)", title, TILES_AS[tile], KINDS[kind], mean.value, tiles[tile].expected[kind], 100. * off, 100. * error, 100. * LIMIT, tiles[tile].pixels, seeds);
        if (!faulty) {
          Check(std::abs(off) <= LIMIT && error * 3. <= LIMIT, text);
          continue;
        }
        std::printf("     %s\n", text.c_str());
        if (shown_in == nullptr || !shown_in(tile, kind)) continue;
        ++places;
        caught += (std::abs(off) > 3. * (LIMIT + error)) ? 1 : 0;
      }
    }
    if (shown_in != nullptr) Check(places > 0 && caught * 2 >= places, std::format("{} is seen in {} of {} places: {}", at.fault.name, caught, places, NameOf(at.view)));
    return tiles;
  }

  // C-3: over 36,864 pixels' 256 draws each.
  void DrawsBothSides(const Fault& fault, bool shine) const {
    const std::string title = std::format("{}C-3 the draws{}", fault.name.empty() ? "" : fault.name + ": ", shine ? "" : " without the shine");
    Picture picture(gpu_, repository_, include_);
    picture.changed_units = true;
    const Setup at = {.view = View::ABOVE, .shine = shine, .fault = fault};
    if (!Hang(&picture, at)) return Check(false, title + ": the scene");
    Chain chain(&picture);
    SetFrame(at, &chain);
    if (!chain.Paths(CameraOf(at.view, 0)) || !chain.Pass("", {"PICTURE_DRAWS"})) return Check(false, title + ": the pass");
    const std::vector<size_t> tile_of = TilesOf(picture.Positions());
    const std::vector<Row4> rows = picture.Rows(PICTURE_PIXELS);
    constexpr double RIGHT = 2. * 3.14159265358979 / 3.;  // the integral of cosine^2 over half the directions
    constexpr double MOST = 0.005;
    std::array<double, 2> worst = {};  // cloth's and the wall's
    std::string text = title + ":";
    for (const size_t tile : {CLOTH_TILE, WALL_TILE}) {
      const bool cloth = tile == CLOTH_TILE;
      for (size_t side = 0; side < 2; ++side) {
        std::vector<double> means;
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (tile_of[pixel] == tile) means.push_back(rows[pixel][side]);
        }
        const Mean mean = MeanOf(means);
        const double right = (cloth || side == 0) ? RIGHT : 0.;
        const double off = std::abs(mean.value - right) / RIGHT;
        worst[cloth ? 0 : 1] = std::max(worst[cloth ? 0 : 1], off);
        text += std::format(" {} {} {:.4f} +- {:.4f} for {:.4f}{}", TILES_AS[tile], (side == 0) ? "in front" : "behind", mean.value, mean.error, right, (cloth || side == 0) ? "," : "");
        if (fault.name.empty()) Check(mean.error * 3. <= MOST * RIGHT, std::format("{}: {}, side {}: measured to {:.5f}", title, TILES_AS[tile], side, mean.error));
      }
    }
    Check(fault.name.empty() ? std::max(worst[0], worst[1]) <= MOST : worst[0] > 3. * MOST, text);
  }

  // C-4.
  void KnowsItsShare(const Fault& fault) const {
    const std::string title = std::format("{}C-4 the share", fault.name.empty() ? "" : fault.name + ": ");
    Picture picture(gpu_, repository_, include_);
    picture.changed_units = true;
    if (!Hang(&picture, {.fault = fault})) return Check(false, title + ": the scene");
    // The unit reads the bridge alone, so a fault of the last pass is none of its text.
    Chain chain(&picture);
    SetFrame({}, &chain);
    if (!chain.Frame(CameraOf(View::BELOW, 0)) || !chain.Paths(CameraOf(View::BELOW, 0))) return Check(false, title + ": the passes");
    const std::vector<size_t> tile_of = TilesOf(picture.Positions());
    std::array<Seen, 5> seen = {Surfaces(&picture, chain, false, true), Surfaces(&picture, chain, true, true)};
    for (const auto& [which, sky] : {std::pair{size_t{2}, twattila::dlaa_helper::PT_SKY_DIRECT}, std::pair{size_t{3}, 0u}, std::pair{size_t{4}, twattila::dlaa_helper::PT_HISTORY}}) {
      PtConstants others_sky = chain.Constants();
      others_sky.flags = twattila::dlaa_helper::PT_LOBES | sky;
      if (!picture.Run("", {"PICTURE_SURFACE"}, others_sky, chain.Now(), chain.Before())) return Check(false, title + ": without the paths' sky");
      seen[which].rows = picture.Rows(size_t{PICTURE_PIXELS} * 6);
    }
    std::array<size_t, 2> pixels = {};  // cloth's, the others'
    std::array<size_t, 5> off = {};
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (tile_of[pixel] == NO_TILE) continue;
      const bool cloth = IsCloth(tile_of[pixel]);
      ++pixels[cloth ? 0 : 1];
      for (size_t which = 0; which < seen.size(); ++which) off[which] += (seen[which].Transmittance(pixel) == ((cloth && which != 3) ? static_cast<float>(through_share_) : 0.f)) ? 0 : 1;
    }
    const std::string text = std::format("{}: wrong on {} pixels of this frame, {} read back as the last one's, {} with the memory's sky, {} with the game's own ambient, {} of the last one's then, of {} of cloth and {} others", title, off[0], off[1], off[2], off[3], off[4], pixels[0], pixels[1]);
    if (fault.name.empty()) {
      Check(pixels[0] >= 6000 && pixels[1] >= 6000 && off == std::array<size_t, 5>{}, text);
    } else {
      const size_t seen_in = (fault.name == NOT_KEPT.name) ? 1 : ((fault.name == WITH_THE_MEMORY.name) ? 2 : ((fault.name == LAST_SHARE_BY_THIS_SKY.name) ? 4 : 3));
      Check(off[seen_in] == pixels[0], text);
    }
  }

  // How far two sets of numbers are from the same.
  struct Apart {
    size_t numbers = 0;
    size_t bits = 0;   // other ones
    size_t steps = 0;  // more than a step of a 16-bit float apart
    double sum = 0.;
    double known = 0.;
    void Add(const std::vector<Row4>& a, const std::vector<Row4>& b) {
      for (size_t row = 0; row < a.size(); ++row) {
        for (size_t channel = 0; channel < 4; ++channel) {
          const float was = b[row][channel];
          const float is = a[row][channel];
          ++numbers;
          bits += (std::bit_cast<uint32_t>(is) != std::bit_cast<uint32_t>(was)) ? 1 : 0;
          steps += (std::abs(is - was) <= std::max(std::abs(was), 6e-5f) / 1024.f) ? 0 : 1;
          sum += is;
          known += was;
        }
      }
    }
    bool Same() const { return numbers > 0 && (bits == 0 || (steps == 0 && std::abs((sum / known) - 1.) <= 1e-4)); }
    std::string Text() const { return std::format("{} of {} numbers have other bits, {} by more than a step of 16-bit float, their sum {:+.5f} %", bits, numbers, steps, (known != 0.) ? 100. * ((sum / known) - 1.) : 0.); }
  };

  // C-5: leaf, branch, wall and cloth without its mark. Sums done one by one as written (TEST_STRICT_SUMS), so that two texts of the same
  // sums give the same bits. A branch marked as a sheet must be seen.
  void KeepsTheOthers(View view) const {
    const Setup plain = {.view = view, .sheets = 0};
    for (const std::string against : {"the kernels without the share", "the other tree's", "PICTURE_BRANCH_MARKED"}) {
      const bool other = against == "the other tree's";
      const bool marked = against == "PICTURE_BRANCH_MARKED";
      if (other && other_tree_.empty()) {
        std::printf("     C-5 against another tree: none was given\n");
        continue;
      }
      std::array<Picture, 2> pictures = {Picture(gpu_, repository_, include_), Picture(gpu_, repository_, include_)};
      for (Picture& picture : pictures) {
        if (!Hang(&picture, plain)) return Check(false, "C-5: the scene");
        picture.module_defines.emplace_back(STRICT_DEFINE);
      }
      if (marked) {
        pictures[0].more_defines.emplace_back("PICTURE_BRANCH_MARKED");
      }
      if (other) {
        pictures[1].TakePassesOf(other_tree_);
      } else {
        pictures[1].changes = {{"rt_path.hlsli", "return ShowsSheet(pixel, guide_normals[pixel].a);", "return false;"}};
      }
      Apart words;  // the stored paths', a half of one a number
      Apart paths;
      Apart light;
      for (uint32_t seed = 0; seed < 2; ++seed) {
        std::array<std::vector<Row4>, 2> halves;
        std::array<std::vector<Row4>, 2> stored;
        std::array<std::vector<Row4>, 2> shown;
        for (size_t which = 0; which < 2; ++which) {
          Chain chain(&pictures[which]);
          SetFrame(plain, &chain);
          chain.Restart(first_index_ + (seed * 8));
          for (uint32_t number = 0; number < FRAMES; ++number) {
            if (!chain.WholeFrame(CameraOf(view, number))) return Check(false, "C-5: the passes");
            for (uint32_t slot = 0; slot < 3; ++slot) {
              for (const Stored& path : pictures[which].Reservoirs(slot)) {
                stored[which].push_back({path.Weight(), path.Luminance(), path.Target()[0], path.Target()[2]});
                for (size_t word = 0; word < path.words.size(); word += 2) {
                  halves[which].push_back({static_cast<float>(path.words[word] & 0xFFFFu), static_cast<float>(path.words[word] >> 16), static_cast<float>(path.words[word + 1] & 0xFFFFu), static_cast<float>(path.words[word + 1] >> 16)});
                }
              }
            }
            for (const std::vector<Row4>& texels : {pictures[which].Bounce(), pictures[which].Reflection(), pictures[which].OwnSky()}) shown[which].insert(shown[which].end(), texels.begin(), texels.end());
          }
        }
        words.Add(halves[0], halves[1]);
        paths.Add(stored[0], stored[1]);
        light.Add(shown[0], shown[1]);
      }
      const std::string text = std::format("C-5 {}, against {}: {} of the stored paths' {} half words are others, of their light {}; of the light shown {}", NameOf(view), marked ? "a build without the mark on a branch" : against, words.bits, words.numbers, paths.Text(), light.Text());
      Check(marked ? words.bits != 0 && !light.Same() && light.steps >= 2000 : paths.Same() && light.Same(), (marked ? against + ": " : "") + text);
    }
  }

  // rt_reference.hlsli's words.
  static constexpr uint32_t REF_FURNACE = 2;
  static constexpr uint32_t REF_SUN = 11;
  static constexpr uint32_t REF_TORCHES = 12;
  static constexpr uint32_t REF_DIRECT = 1u << 9;
  static constexpr uint32_t REF_NO_END = 1u << 19;
  static constexpr uint32_t REF_UNIFIED_HITS = 1u << 21;
  static constexpr uint32_t REF_DRAWN_NORMAL = 1u << 20;
  static constexpr uint32_t REF_SHEET_SEEN = 1u << 22;
  // The exact picture's sums over 256 paths a pixel, `word` its settings.
  bool Exact(Picture* picture, View view, uint32_t word, std::vector<Row4>* sums) const {
    constexpr uint32_t SAMPLES = 256;
    const PictureCamera camera = CameraOf(view, FRAMES - 1);
    const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 1, .eye = camera.eye});
    const ComPtr<ID3D12Resource> sum = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    picture->added["ref_group_sum"] = {.resource = sum.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
    // rt_reference.hlsli Reference: the word, a slice's samples, its first, the group, the group's samples, the seed, the grid.
    picture->more_constants["Reference"] = BytesOf(std::array<uint32_t, 8>{word, SAMPLES, 0, 0, SAMPLES, 7, PICTURE_WIDTH, PICTURE_HEIGHT});
    picture->more_constants["ReferenceParameters"] = BytesOf(std::array<Row4, 5>{{{0.5f, 1.f, 0.f, 0.f}}});  // the furnace's colour and light
    if (!picture->Run("", {"PICTURE_GBUFFER"}, constants, camera, camera) || !picture->Run("rt_reference.cs_6_5.hlsl", {"REF_PATHS"}, constants, camera, camera)) return false;
    *sums = gpu_->ReadTexture<Row4>(sum.Get(), 16);
    return true;
  }
  // C-6, without a fault and with `planted`.
  void IsTheExactPictures(Setup at, const Fault& planted) const {
    for (const Fault& fault : {planted, Fault{}}) {
      at.fault = fault;
      const std::string title = std::format("{}C-6 the exact picture, {}{}", fault.name.empty() ? "" : fault.name + ": ", NameOf(at.view), OverGround(at));
      Picture picture(gpu_, repository_, include_);
      std::vector<Row4> sums;
      if (!Hang(&picture, at) || !Exact(&picture, at.view, REF_SHEET_SEEN | (at.drawn ? REF_DRAWN_NORMAL : 0u) | ((at.ground > 0.) ? REF_NO_END : 0u), &sums)) return Check(false, title + ": the pass");
      const std::vector<size_t> tile_of = TilesOf(picture.Positions());
      for (const bool cloth : {true, false}) {
        std::vector<double> light;
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (tile_of[pixel] != NO_TILE && IsCloth(tile_of[pixel]) == cloth) light.push_back((sums[pixel][1] / std::max(sums[pixel][3], 1.f)) + GamesAmbient(at));
        }
        const Mean mean = MeanOf(light);
        const double right = LightOn(at, cloth).Both();
        const double off = (mean.value / right) - 1.;
        const double error = mean.error / right;
        const std::string text = std::format("{}, {}: {:.4f} for {:.4f}, {:+.2f} % +- {:.2f} (limit {}; {} pixels)", title, cloth ? "cloth" : "the solid half", mean.value, right, 100. * off, 100. * error, 100. * LIMIT, light.size());
        if (fault.name.empty()) {
          Check(light.size() >= 6000 && std::abs(off) <= LIMIT && error * 3. <= LIMIT, text);
        } else if (cloth) {
          Check(std::abs(off) > 3. * (LIMIT + error), text);
        }
      }
    }
  }
  // C-6, the word of the unified path tracer (REF_UNIFIED_HITS): what the shine leaves of the matte light of shiny cloth, from both sides.
  void SharesTheExactLight(View view, const Fault& fault) const {
    const std::string title = std::format("{}C-6 the exact picture as unified path tracing has it, {}", fault.name.empty() ? "" : fault.name + ": ", NameOf(view));
    const Setup at = {.view = view, .fault = fault};
    Picture picture(gpu_, repository_, include_);
    std::vector<Row4> sums;
    if (!Hang(&picture, at) || !Exact(&picture, view, REF_SHEET_SEEN | REF_UNIFIED_HITS, &sums)) return Check(false, title + ": the pass");
    const std::vector<Row4> positions = picture.Positions();
    const std::vector<uint8_t> roughness = picture.Roughness();
    const std::vector<std::array<uint8_t, 4>> strength = picture.SpecularF0();
    const std::vector<std::array<uint8_t, 4>> albedo = picture.Albedo();
    const std::vector<size_t> tile_of = TilesOf(positions);
    const PictureCamera camera = CameraOf(view, FRAMES - 1);
    const Sides lit = LightOn(at, true);
    for (size_t tile = 0; tile < CLOTH_TILE; ++tile) {
      std::vector<double> light;
      double right = 0.;
      double known = 0.;
      Sent left;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        if (tile_of[pixel] != tile) continue;
        Vector eye;
        for (size_t axis = 0; axis < 3; ++axis) eye[axis] = double{camera.eye[axis]} - positions[pixel][axis];
        const double cosine = std::abs(eye[(view == View::STANDING) ? 2 : 1]) / std::sqrt(Dot(eye, eye));
        if (std::abs(cosine - known) > 0.002) {
          left = LeftBeside(at, cosine, roughness[pixel] / 255., std::pow(strength[pixel][0] / 255., 2.2), albedo[pixel][1] / 255.);
          known = cosine;
        }
        right += (lit.seen * left.matte) + (lit.through * left.behind);
        light.push_back(sums[pixel][1] / std::max(sums[pixel][3], 1.f));
      }
      right /= static_cast<double>(std::max<size_t>(light.size(), 1));
      const Mean mean = MeanOf(light);
      const double off = (mean.value / right) - 1.;
      const double error = mean.error / right;
      const std::string text = std::format("{}, {}: {:.4f} for {:.4f}, {:+.2f} % +- {:.2f} (limit {}; {} pixels)", title, TILES_AS[tile], mean.value, right, 100. * off, 100. * error, 100. * LIMIT, light.size());
      Check(light.size() >= 2000 && error * 3. <= LIMIT && (fault.name.empty() ? std::abs(off) <= LIMIT : std::abs(off) > LIMIT + (3. * error)), text);
    }
  }
  // C-6, that word in the furnace: its light is the geometry's alone, bit for bit without the word's.
  void LeavesTheFurnace(const Fault& fault) const {
    std::array<std::vector<Row4>, 2> sums;
    for (size_t which = 0; which < 2; ++which) {
      Picture picture(gpu_, repository_, include_);
      if (!Hang(&picture, {.view = View::BELOW, .ground = 0.5, .fault = fault})) return Check(false, "C-6, the furnace: the scene");
      picture.module_defines.emplace_back(STRICT_DEFINE);
      if (!Exact(&picture, View::BELOW, REF_FURNACE | ((which == 0) ? 0u : REF_UNIFIED_HITS), &sums[which])) return Check(false, "C-6, the furnace: the pass");
    }
    const auto lit = static_cast<size_t>(std::ranges::count_if(sums[0], [](const Row4& sum) { return sum[1] > 0.f; }));
    Apart apart;
    apart.Add(sums[0], sums[1]);
    Check(lit >= 6000 && apart.numbers > 0 && (apart.bits == 0) == fault.name.empty(),
          std::format("{}C-6 the furnace with the word of unified path tracing against without it: {}; {} pixels with light", fault.name.empty() ? "" : fault.name + ": ", apart.Text(), lit));
  }
  // C-6, its switch off: the sums of the same kernel without the line that sets the share, and of the other tree's.
  void KeepsTheExactSums(View view) const {
    for (const bool other : {false, true}) {
      if (other && other_tree_.empty()) continue;
      std::array<std::vector<Row4>, 2> sums;
      for (size_t which = 0; which < 2; ++which) {
        Picture picture(gpu_, repository_, include_);
        if (!Hang(&picture, {.view = view})) return Check(false, "C-6: the scene");
        picture.module_defines.emplace_back(STRICT_DEFINE);
        if (which == 1 && other) {
          picture.TakePassesOf(other_tree_);
        } else if (which == 1) {
          picture.changes = {{"rt_reference.hlsli", "if ((ref_word & REF_SHEET_SEEN) != 0u && sheet) ref_seen_share = THIN_TRANSMITTANCE;", ""}};
        }
        if (!Exact(&picture, view, 0, &sums[which])) return Check(false, "C-6: the pass");
      }
      Apart apart;
      apart.Add(sums[0], sums[1]);
      Check(apart.numbers > 0 && apart.bits == 0, std::format("C-6 without its switch, {}, against {}: {}", NameOf(view), other ? "the other tree's" : "the kernel without the share", apart.Text()));
    }
  }

  // C-6, the sun or a lamp (`variant`) on the side seen or, `behind`, on the other one: both lie as far from the card.
  void SplitsTheDirectLight(View view, uint32_t variant, bool behind) const {
    const bool sun = variant == REF_SUN;
    std::vector<Fault> faults = {{}, EXACT_DIRECT_WITH_THE_SKY, sun ? EXACT_SHARES_TURNED : EXACT_LAMPS_SHARES_TURNED};
    if (behind) {
      faults.push_back(sun ? EXACT_SUN_NOT_BEHIND : EXACT_LAMPS_NOT_BEHIND);
      faults.push_back(EXACT_RAYS_FROM_THE_FRONT);
    } else {
      faults.push_back(sun ? EXACT_FRONT_WHOLE : EXACT_LAMPS_FRONT_WHOLE);
    }
    // `above`: the light over the card, else under it.
    const auto light = [&](const Fault& fault, bool above, uint32_t word, std::vector<size_t>* tile_of, std::vector<Row4>* sums) {
      Picture picture(gpu_, repository_, include_);
      if (!Hang(&picture, {.view = view, .paths_sky = false, .fault = fault})) return false;
      picture.sun_up = sun;
      picture.sun_direction = {0.36f, above ? 0.8f : -0.8f, 0.48f};
      picture.lamps_lit = !sun;
      picture.lamp_power = {0.f, 1.f, 0.f};
      picture.lamp_shift = {-3.f, above ? 2.f : -4.f, 6.f};  // the second lamp over or under the card's middle, 3 m from it
      if (!Exact(&picture, view, variant | word, sums)) return false;
      *tile_of = TilesOf(picture.Positions());
      return true;
    };
    std::vector<size_t> tile_of;
    std::vector<Row4> whole;
    const bool seen_above = view == View::ABOVE;
    const std::string where = std::format("C-6 the exact picture's {} {}, {}", sun ? "sun" : "lamp", behind ? "behind the card" : "on the side seen", NameOf(view));
    if (!light({}, seen_above, 0, &tile_of, &whole)) return Check(false, where + ": the light");
    for (const Fault& fault : faults) {
      const bool faulty = !fault.name.empty();
      const std::string title = (faulty ? fault.name + ": " : "") + where;
      std::vector<Row4> sums;
      if (!light(fault, seen_above != behind, REF_SHEET_SEEN, &tile_of, &sums)) return Check(false, title + ": the pass");
      std::array<size_t, 2> pixels = {};  // cloth's, the solid half's
      std::array<size_t, 2> off = {};
      std::array<double, 2> sum = {};
      std::array<double, 2> all = {};
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        if (tile_of[pixel] == NO_TILE) continue;
        const size_t half = IsCloth(tile_of[pixel]) ? 0 : 1;
        const double most = double{whole[pixel][1]} / std::max(whole[pixel][3], 1.f);
        const double share = (half == 0) ? (behind ? through_share_ : 1. - through_share_) : (behind ? 0. : 1.);
        const double is = double{sums[pixel][1]} / std::max(sums[pixel][3], 1.f);
        ++pixels[half];
        sum[half] += is;
        all[half] += most;
        off[half] += (most > 0. && std::abs(is - (share * most)) <= LIMIT * most) ? 0 : 1;
      }
      const std::string text = std::format("{}: cloth has {:.4f} and the solid half {:.4f} of the light of the side seen; off by more than {} % on {} of {} and {} of {} pixels", title, sum[0] / all[0], sum[1] / all[1], 100. * LIMIT, off[0], pixels[0], off[1], pixels[1]);
      const bool enough = pixels[0] >= 6000 && pixels[1] >= 6000;
      Check(enough && (faulty ? off[0] == pixels[0] : off == std::array<size_t, 2>{}), text);
    }
  }

  // C-6, REF_DIRECT with the word of the unified path tracer: what the shine of cloth leaves of a real torch's light, from the side seen or,
  // `behind`, through it; a lamp of the game's look (not `real`) stays whole. The term is the sums with it less those without: the same paths.
  void SharesTheExactLamp(View view, bool real, bool behind) const {
    const bool seen_above = view == View::ABOVE;
    const std::string where = std::format("C-6 REF_DIRECT with the word of unified path tracing, a {} {}, {}", real ? "real torch" : "lamp of the game's look", behind ? "behind the card" : "on the side seen", NameOf(view));
    std::vector<Row4> positions;
    std::vector<uint8_t> roughness;
    std::vector<std::array<uint8_t, 4>> strength;
    const auto lamp_of = [&](bool above) { return Vector{0., above ? 6. : 0., 4.}; };  // the second one, 3 m from the card's middle
    const auto term = [&](const Fault& fault, bool above, uint32_t word, std::vector<double>* light) {
      std::array<std::vector<Row4>, 2> sums;
      for (size_t which = 0; which < 2; ++which) {
        Picture picture(gpu_, repository_, include_);
        if (!Hang(&picture, {.view = view, .paths_sky = false, .fault = fault})) return false;
        picture.sun_up = false;
        picture.lamps_lit = true;
        picture.lamp_power = {0.f, 1.f, 0.f};
        picture.lamp_shift = {-3.f, above ? 2.f : -4.f, 6.f};
        picture.LightWithRealTorches(real);
        if (!Exact(&picture, view, word | ((which == 0) ? REF_DIRECT : 0u), &sums[which])) return false;
        const Row4 place = picture.LampPlaces()[1];
        const Vector lamp = lamp_of(above);
        for (size_t axis = 0; axis < 3; ++axis) {
          if (std::abs(place[axis] - lamp[axis]) > 1e-3) return false;
        }
        positions = picture.Positions();
        roughness = picture.Roughness();
        strength = picture.SpecularF0();
      }
      light->clear();
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        light->push_back((double{sums[0][pixel][1]} / std::max(sums[0][pixel][3], 1.f)) - (double{sums[1][pixel][1]} / std::max(sums[1][pixel][3], 1.f)));
      }
      return true;
    };
    std::vector<double> whole;
    if (!term({}, seen_above, 0, &whole)) return Check(false, where + ": the light");
    std::vector<Fault> faults = {{}};
    // Behind the card a real torch keeps all but .53 % of the cloth's share (6bb1494144), so a fault of the shine's share shows on the side seen alone.
    if (!behind) faults.push_back(real ? EXACT_LAMP_WHOLE : EXACT_GAMES_LAMP_SHARED);
    if (real && behind) faults.push_back(EXACT_LAMP_BEHIND_AS_BEFORE);
    for (const Fault& fault : faults) {
      const bool faulty = !fault.name.empty();
      const std::string title = (faulty ? fault.name + ": " : "") + where;
      std::vector<double> is;
      if (!term(fault, seen_above != behind, REF_SHEET_SEEN | REF_UNIFIED_HITS, &is)) return Check(false, title + ": the pass");
      const std::vector<size_t> tile_of = TilesOf(positions);
      const PictureCamera camera = CameraOf(view, FRAMES - 1);
      const Vector lamp = lamp_of(seen_above != behind);
      for (size_t tile = 0; tile <= CLOTH_TILE; ++tile) {
        if (faulty && tile == CLOTH_TILE) continue;  // matte cloth: no share to lose
        size_t pixels = 0;
        size_t off = 0;
        double worst = 0.;
        double sum = 0.;
        double all = 0.;
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (tile_of[pixel] != tile) continue;
          Vector eye;
          Vector way;
          for (size_t axis = 0; axis < 3; ++axis) {
            eye[axis] = double{camera.eye[axis]} - positions[pixel][axis];
            way[axis] = lamp[axis] - positions[pixel][axis];
          }
          double share = behind ? through_share_ : 1. - through_share_;
          if (real && tile != CLOTH_TILE) {
            const double f0 = std::pow(strength[pixel][0] / 255., 2.2);
            const tw_lobe::Split split(roughness[pixel] / 255., f0, f0);
            const double cosine = std::abs(eye[1]) / std::sqrt(Dot(eye, eye));
            share *= (behind ? split.Behind(cosine) : split.Front(cosine, std::abs(way[1]) / std::sqrt(Dot(way, way)))) * split.GameColour();
          }
          const double error = (whole[pixel] > 0.) ? std::abs((is[pixel] / (share * whole[pixel])) - 1.) : 1.;
          ++pixels;
          sum += is[pixel];
          all += whole[pixel];
          worst = std::max(worst, error);
          off += (error <= LIMIT) ? 0 : 1;
        }
        Check(pixels >= 2000 && (faulty ? off * 10 >= pixels * 9 : off == 0),
              std::format("{}, {}: {:.4f} of the light of the side seen; off by more than {} % on {} of {} pixels, at most {:.2f} %", title, TILES_AS[tile], sum / all, 100. * LIMIT, off, pixels, 100. * worst));
      }
    }
  }

  // C-7: cloth's mark (0x70) with any of the game's lowest two bits and with or without its decal bit. The ships' inside, 255, has every bit.
  void StencilBytes() const {
    for (const Fault& fault : {Fault{}, Fault{"FAULT_SHEET_OF_THREE_BITS", {{"material_id.hlsli", "(stencil & 0x7Fu) == 0x71u", "(stencil & 0x70u) == 0x70u"}}}}) {
      Picture picture(gpu_, repository_, include_);
      picture.changed_units = true;
      if (!Hang(&picture, {.fault = fault}) || !picture.Run("", {"PICTURE_STENCIL"}, MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 1}), CameraOf(View::BELOW, 0), CameraOf(View::BELOW, 0))) {
        return Check(false, "C-7: the pass");
      }
      const std::vector<Row4> rows = picture.Rows(256);
      size_t off = 0;
      size_t sheets = 0;
      for (uint32_t byte = 0; byte < 256; ++byte) {
        const bool right = byte == 0x71 || byte == 0xF1;
        sheets += (rows[byte][0] != 0.f) ? 1 : 0;
        off += ((rows[byte][0] != 0.f) == right) ? 0 : 1;
      }
      Check(fault.name.empty() ? off == 0 : off == 30, std::format("{}C-7 {} of the 256 stencil bytes are a sheet's, {} wrong", fault.name.empty() ? "" : fault.name + ": ", sheets, off));
    }
  }

  // C-8. The level card from 0.7 m above its plane, 2 to 8 m ahead.
  void SharesTheMemorysSky(const Fault& fault) const {
    const bool faulty = !fault.name.empty();
    const std::string title = std::format("{}C-8 the memory's sky on cloth seen flat", faulty ? fault.name + ": " : "");
    const Setup at = {.view = View::ABOVE, .fault = fault};
    Picture picture(gpu_, repository_, include_);
    if (!Hang(&picture, at)) return Check(false, title + ": the scene");
    const ComPtr<ID3D12Resource> memory = GiveMemorysSky(&picture);
    Chain chain(&picture);
    SetFrame(at, &chain);
    chain.frame.sky_first = false;
    chain.frame.sky_direct = true;
    chain.Restart(first_index_);
    const PictureCamera camera = PictureCameraAt({-1.8, 3.7, -1.}, 0., -0.2);
    if (!chain.WholeFrame(camera)) return Check(false, title + ": the passes");
    const std::vector<Row4> positions = picture.Positions();
    const std::vector<uint8_t> roughness = picture.Roughness();
    const std::vector<std::array<uint8_t, 4>> strength = picture.SpecularF0();
    const std::vector<Row4> bounce = picture.Bounce();
    const std::vector<size_t> tile_of = TilesOf(positions);
    std::array<size_t, 2> pixels = {};  // the shiny cloth's seen at a cosine of 0.1 to 0.3, the matte tiles'
    std::array<size_t, 2> off = {};
    size_t must = 0;  // of that cloth, where the front's rule for all of it is plainly wrong
    double most = 0.;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const size_t tile = tile_of[pixel];
      if (tile == NO_TILE) continue;
      double right = 1.;
      if (tile < CLOTH_TILE) {
        Vector eye;
        for (size_t axis = 0; axis < 3; ++axis) eye[axis] = double{camera.eye[axis]} - positions[pixel][axis];
        const double cosine = eye[1] / std::sqrt(Dot(eye, eye));
        if (cosine < 0.1 || cosine > 0.3) continue;
        const double f0 = std::pow(strength[pixel][0] / 255., 2.2);
        const tw_lobe::Split split(roughness[pixel] / 255., f0, f0);
        const double front = split.FrontWhole(cosine) * split.GameColour();
        right = std::lerp(front, split.Behind(cosine) * split.GameColour(), through_share_);
        must += (std::abs(front - right) > 0.004) ? 1 : 0;
      }
      const size_t kind = (tile < CLOTH_TILE) ? 0 : 1;
      const double apart = std::abs(bounce[pixel][1] - right);
      ++pixels[kind];
      off[kind] += (apart <= 0.003) ? 0 : 1;
      most = std::max(most, apart);
    }
    Check(pixels[0] >= 1000 && pixels[1] >= 1000 && off[1] == 0 && must * 2 >= pixels[0] && (faulty ? off[0] >= must : off[0] == 0),
          std::format("{}: off by more than 0.003 at {} of {} pixels of shiny cloth ({} must be with the front's rule alone) and {} of {} of the matte tiles, by at most {:.4f}", title, off[0], pixels[0], must, off[1], pixels[1], most));
  }

  std::string other_tree_;
};

}  // namespace tw_rt_pt
