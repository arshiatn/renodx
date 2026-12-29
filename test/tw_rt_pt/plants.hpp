/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Grass, leaves and cloth that shine, in the module's paths: their matte light stands about the normal the game drew and knows no plane
// ([OURS OP-256]), their shine about the reflections' own, ruled by the plane of the card they are drawn on, and every ray starts on the
// plane's side it goes to (rt_rtxdi_pt_bridge.hlsli RAB_GetGBufferSurface, PtSideNormal). A leaf's normal is one of three (picture.hlsl
// LeafNormal): its front's while its back is seen, upright on a standing card, and the same 20 degrees past the card. The part `plants`:
// P-1 what the bridge makes of those, this frame and read back as the last one's: the shine's normal is a solid's own (the first), or the
//   test's own bend in doubles; the matte light's is the G-buffer's, without a face rule. A normal is turned round only where the depth's
//   plane lies 120 degrees or more from it (rt_nrd_normal.hlsli GUIDE_BEHIND): a pixel in a thousand may have another plane.
// P-2 the light of a card with four materials for each of the three, every reuse on: alone under two skies (1 for the matte part, 2 for the
//   shine), where a ray that starts on the wrong side meets the card, and in the closed room; under the skies with Game's Look too, whose
//   strength must come out about the shine's own normal. Matte and shine apart, against ShineTest's sums with the card laid down as their
//   ground.
// P-3 a path moved onto the surface it came from (ShineTest::OntoItself), for the two normals whose rays may start behind the card. A shift
//   whose ray starts on the wrong side is lost here; P-2 can not show it, for its light stays right in the mean (no shift, either way).
// The planted faults stand in Run.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./shine.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class PlantTest : private ShineTest {
 public:
  PlantTest(Gpu* gpu, std::string repository, std::string include) : ShineTest(gpu, std::move(repository), std::move(include), 0) {}

  void Run() {
    if (!Tables()) return Check(false, "Plants: the cube");
    for (const uint32_t leaf : {FROM_BEHIND, UPRIGHT, PAST}) HoldsTwoNormals(leaf);
    HoldsTwoNormals(FROM_BEHIND, "MUTANT_REFLECT_NO_TURN", SHINE);
    HoldsTwoNormals(UPRIGHT, "MUTANT_STRAND_SHINE_PULLED", SHINE);
    HoldsTwoNormals(UPRIGHT, "MUTANT_STRAND_ONE_NORMAL", MATTE);
    HoldsTwoNormals(UPRIGHT, "MUTANT_STRAND_FACE", RULE);
    HoldsTwoNormals(UPRIGHT, "MUTANT_STRAND_SHINE_KEPT", MATTE_BEFORE);

    const Case sky = {.name = "a card alone under two skies"};
    SendsTheRightLight(sky);
    SendsTheRightLight({.name = "a card in the closed room", .room = true});
    const Case look = {.name = "a card alone under two skies, Game's Look", .whole = false};
    SendsTheRightLight(look);
    const std::string bridge = "rt_rtxdi_pt_bridge.hlsli";
    const auto faulty = [&](const std::string& name, const std::vector<TextChange>& changes, const std::function<bool(size_t, uint32_t, bool)>& shown_in, const Case& scene) {
      Case at = scene;
      at.mutant = name;
      at.changes = changes;
      SendsTheRightLight(at, shown_in);
    };
    const auto matte_past = [](size_t, uint32_t leaf, bool shine) { return !shine && leaf != FROM_BEHIND; };
    faulty("MUTANT_STRAND_SHINE_PULLED", {}, [](size_t, uint32_t leaf, bool shine) { return shine && leaf != FROM_BEHIND; }, sky);
    faulty("MUTANT_START_BY_NORMAL", {}, matte_past, sky);
    faulty("FAULT_SHINE_UNDER_ITS_HORIZON", {{bridge, "if (!sends) ray_sample.brdfTimesNoL = 0.f;", ""}}, [](size_t material, uint32_t, bool shine) { return !shine && material == ROUGH; }, sky);
    faulty("FAULT_SHINE_RULED_AS_MATTE", {{bridge, "PtShineClearOfFace(surface, direction)) ? MaterialShineSplit(", "PtClearOfFace(surface, direction)) ? MaterialShineSplit("}},
           [](size_t material, uint32_t leaf, bool shine) { return shine && material != MIRROR && leaf != FROM_BEHIND; }, sky);
    faulty("FAULT_MATTE_ABOUT_THE_SHINES", {{bridge, "shares.density = lobes.matte * PtMatteShare(surface, cosine)", "shares.density = lobes.matte * PtMatteShare(surface, light.z)"}, {bridge, "PtMatteValue(surface, lobes, direction, cosine)", "PtMatteValue(surface, lobes, direction, light.z)"}},
           [](size_t, uint32_t, bool shine) { return !shine; }, sky);
    faulty("FAULT_MIRROR_ABOUT_THE_MATTES", {{bridge, "direction = reflect(-surface.view_direction, surface.shine_normal);", "direction = reflect(-surface.view_direction, surface.normal);"}},
           [](size_t material, uint32_t leaf, bool shine) { return shine && material == MIRROR && leaf != FROM_BEHIND; }, sky);
    faulty("FAULT_LOOK_ABOUT_THE_MATTES", {{bridge, "const float n_dot_v = saturate(lobes.view.z);", "const float n_dot_v = saturate(dot(surface.normal, surface.view_direction));"}},
           [](size_t material, uint32_t leaf, bool shine) { return shine && material != MIRROR && leaf != FROM_BEHIND; }, look);

    for (const uint32_t leaf : {UPRIGHT, PAST}) {
      const std::vector<std::string> leaves = {"PICTURE_STRAND=1", std::format("PICTURE_LEAF={}", leaf)};
      OntoItself(leaves);
      OntoItself(leaves, "FAULT_VERTEX_START_BY_NORMAL", {{bridge, "(dot(position - PT_LEAVING_PLACE(surface), PT_SIDE_NORMAL(surface)) >= 0.f)", "(dot(position - PT_LEAVING_PLACE(surface), surface.normal) >= 0.f)"}});
    }
  }

 private:
  // picture.hlsl LeafNormal's kinds.
  static constexpr uint32_t FROM_BEHIND = 0;
  static constexpr uint32_t UPRIGHT = 1;
  static constexpr uint32_t PAST = 2;
  static constexpr std::array<const char*, 3> LEAVES_AS = {"seen from behind", "upright", "past its card"};
  // picture.hlsl PICTURE_LEAVES' materials.
  static constexpr std::array<const char*, 4> MATERIALS = {"F0 0.5, roughness 0", "F0 0.04, roughness 0.3", "F0 0.0127, roughness 0.4", "F0 0.5, roughness 0.88"};
  static constexpr size_t MIRROR = 0;
  static constexpr size_t ROUGH = 3;
  static constexpr size_t TILES = MATERIALS.size() * LEAVES_AS.size();
  // What HoldsTwoNormals judges.
  static constexpr size_t SHINE = 0;
  static constexpr size_t MATTE = 1;
  static constexpr size_t RULE = 2;
  static constexpr size_t SHINE_BEFORE = 3;
  static constexpr size_t MATTE_BEFORE = 4;
  static constexpr size_t RULE_BEFORE = 5;
  static constexpr std::array<const char*, 6> JUDGED = {"the shine's normal", "the matte light's", "the face rule", "the shine's read back", "the matte light's read back", "the face rule read back"};

  static Vector Of(const Row4& row) { return {row[0], row[1], row[2]}; }
  static double Apart(const Vector& a, const Vector& b) { return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])}); }
  // `way` with a standing plane laid down: its normal is (0, 1, 0), up is z.
  static Vector Laid(const Vector& plane, const Vector& way) { return {(plane[0] * way[2]) - (plane[2] * way[0]), Dot(plane, way), way[1]}; }
  // A leaf's drawn normal as its shine takes it before the bend, both laid: turned round where it is its other side's, brought just onto the
  // plane's side where it is past it.
  static Vector Taken(Vector drawn, const Vector& view) {
    if (drawn[1] < -0.5 && Dot(drawn, view) < 0.) {
      drawn = {-drawn[0], -drawn[1], -drawn[2]};
    }
    if (drawn[1] < 0.) {
      drawn[1] = 0.001;
      const double length = std::sqrt(Dot(drawn, drawn));
      for (double& part : drawn) part /= length;
    }
    return drawn;
  }

  // Each pixel's normal of the shine and its plane (picture.hlsl PICTURE_SHINE_FRAME).
  static std::vector<Row4> ShineFrames(Picture* picture, const Chain& chain, bool previous) {
    PtConstants constants = chain.Constants();
    constants.flags = twattila::dlaa_helper::PT_LOBES | (previous ? twattila::dlaa_helper::PT_HISTORY : 0u);
    constexpr size_t ROWS = size_t{PICTURE_PIXELS} * 2;
    return picture->Run("", {"PICTURE_SHINE_FRAME"}, constants, chain.Now(), chain.Before()) ? picture->Rows(ROWS) : std::vector<Row4>(ROWS);
  }

  // `seen_in`: which of JUDGED must show `mutant`.
  void HoldsTwoNormals(uint32_t leaf, const std::string& mutant = "", size_t seen_in = 0) const {
    const std::string title = std::format("Plants, a leaf's normal {}: ", LEAVES_AS[leaf]);
    const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
    Picture picture(gpu_, repository_, include_);
    if (!picture.Create()) return Check(false, title + "the scene");
    // The same picture of solids tells the planes, which of them are trusted, and what the turned normal must give.
    picture.more_defines = {"PICTURE_F0=0.2314f"};
    Chain solids(&picture);
    solids.frame.lobes = true;
    if (!solids.Paths(camera)) return Check(false, title + "the solids");
    const Seen solid = Surfaces(&picture, solids, false, true);
    const std::vector<Row4> drawn = picture.Normals();
    const std::vector<Row4> planes = ShineFrames(&picture, solids, false);
    picture.more_defines.insert(picture.more_defines.end(), {"PICTURE_STRAND=1", std::format("PICTURE_LEAF={}", leaf)});
    if (!mutant.empty()) {
      picture.more_defines.push_back(mutant);
    }
    Chain chain(&picture);
    chain.frame.lobes = true;
    if (!chain.Frame(camera) || !chain.Paths(camera)) return Check(false, title + "the passes");
    const std::vector<Row4> held = picture.Normals();
    const std::array<Seen, 2> seen = {Surfaces(&picture, chain, false, true), Surfaces(&picture, chain, true, true)};
    const std::array<std::vector<Row4>, 2> shine = {ShineFrames(&picture, chain, false), ShineFrames(&picture, chain, true)};
    size_t judged = 0;
    size_t other_plane = 0;  // not turned: the depth's plane is another than the drawn surface's
    std::array<size_t, JUDGED.size()> off = {};
    double worst = 0.;  // of the shine's normal, how far off
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (!solid.Valid(pixel) || !solid.HasFaceRule(pixel)) continue;
      const Vector plane = Of(planes[(pixel * 2) + 1]);
      const Vector view = Of(solid.rows[(pixel * 6) + 4]);
      const Vector normal = Of(shine[0][pixel * 2]);
      double apart = 0.;
      bool faces = true;
      if (leaf == FROM_BEHIND) {
        if (Dot(Of(drawn[pixel]), view) <= 0.01) continue;
        if (Dot(Of(drawn[pixel]), plane) <= 0.5) {
          ++other_plane;
          continue;
        }
        apart = Apart(normal, Of(solid.Normal(pixel)));
      } else {
        // The standing faces above the eye, which look down on an upright normal's back.
        if (std::abs(plane[1]) > 0.01 || solid.Position(pixel)[1] <= camera.eye[1]) continue;
        const Vector laid_view = Laid(plane, view);
        apart = Apart(Laid(plane, normal), LobeNormalOf(Taken(Laid(plane, Of(held[pixel])), laid_view), laid_view));
        const double toward_eye = Dot(normal, view);
        faces = toward_eye >= 0.98 * laid_view[1] / 2. && (2. * toward_eye * Dot(normal, plane)) - laid_view[1] >= 0.;
      }
      ++judged;
      worst = std::max(worst, apart);
      off[SHINE] += (apart <= 1e-3 && faces) ? 0 : 1;
      off[SHINE_BEFORE] += (Apart(Of(shine[1][pixel * 2]), normal) <= 1e-3) ? 0 : 1;
      for (size_t frame = 0; frame < 2; ++frame) {
        off[MATTE + (frame * 3)] += (Apart(Of(seen[frame].Normal(pixel)), Of(held[pixel])) <= 1e-4) ? 0 : 1;
        off[RULE + (frame * 3)] += seen[frame].HasFaceRule(pixel) ? 1 : 0;
      }
    }
    std::string text = std::format("{}of {} pixels wrong:", title, judged);
    for (size_t kind = 0; kind < off.size(); ++kind) text += std::format(" {} {}{}", JUDGED[kind], off[kind], (kind + 1 < off.size()) ? "," : "");
    text += std::format("; the shine's normal is off by at most {:.1e}; {} pixels with another plane left out", worst, other_plane);
    if (mutant.empty()) {
      Check(judged >= 1000 && other_plane * 1000 <= judged && std::ranges::all_of(off, [](size_t count) { return count == 0; }), text);
    } else {
      Check(judged >= 1000 && off[seen_in] * 2 >= judged, std::format("{} is seen in {}: {}", mutant, JUDGED[seen_in], text));
    }
  }

  // `shown_in`: the material, the leaf and whether the shine of the places where a fault must be seen, in half of them at least.
  void SendsTheRightLight(const Case& at, const std::function<bool(size_t, uint32_t, bool)>& shown_in = nullptr) const {
    const std::string title = std::format("{}Plants, {}", at.mutant.empty() ? "" : at.mutant + ": ", at.name);
    const auto camera_at = [](uint32_t frame) { return PictureCameraAt({0., 1., 0.}, 4.096 / PICTURE_WIDTH * (static_cast<double>(frame) - (FRAMES - 1)), 0.35); };
    Picture picture(gpu_, repository_, include_);
    picture.leaf_card = true;
    if (!Fill(&picture, at)) return Check(false, title + ": the scene");
    picture.more_defines = {"PICTURE_FLAT", "PICTURE_LEAVES"};
    struct Tile {
      size_t pixels = 0;
      double expected_matte = 0.;
      double expected_shine = 0.;
      std::vector<double> matte;
      std::vector<double> shine;
    };
    std::array<Tile, TILES> tiles;
    std::vector<size_t> tile_of(PICTURE_PIXELS, TILES);
    // The faint tiles' shine needs more than ShineTest's 640 for NOISE. A shine drawn under its own horizon brings the rough tiles 4.9, 3.0
    // and 2.4 % too much matte light (the lobe's own draws, summed): 16 times do not tell that from their noise.
    const uint32_t most = at.mutant.empty() ? 2048 : (at.mutant == "FAULT_SHINE_UNDER_ITS_HORIZON") ? 128 : 16;
    uint32_t seeds = 0;
    while (seeds < most) {
      Chain chain(&picture);
      Set(at, &chain);
      chain.Restart(first_index_ + (seeds * 8));
      for (uint32_t number = 0; number < FRAMES; ++number) {
        if (!chain.WholeFrame(camera_at(number))) return Check(false, title + ": the passes");
      }
      if (seeds == 0) {
        const std::vector<Row4> positions = picture.Positions();
        const std::vector<Row4> normals = picture.Normals();
        const std::vector<uint8_t> roughness = picture.Roughness();
        const std::vector<std::array<uint8_t, 4>> strength = picture.SpecularF0();
        const std::vector<std::array<uint8_t, 4>> albedo = picture.Albedo();
        const Vector plane = {0., 0., -1.};
        const auto tile_at = [&](size_t pixel) {
          if (positions[pixel][3] <= 0.f || normals[pixel][3] != 2.f) return TILES;
          return (static_cast<size_t>((positions[pixel][1] - 0.4f) / 1.6f) * MATERIALS.size()) + static_cast<size_t>((positions[pixel][0] + 3.6f) / 1.8f);
        };
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          const size_t tile = tile_at(pixel);
          if (tile == TILES) continue;
          // The plane cuts these lobes in half: 100 x 100 steps give 0.25 % too little shine, 400 x 400 are within 0.08 % of 2400 x 2400.
          // A block of 3 x 3 pixels of one tile takes its middle one's sums.
          constexpr size_t BLOCK = 3;
          const size_t middle = (((pixel / PICTURE_WIDTH / BLOCK * BLOCK) + 1) * PICTURE_WIDTH) + std::min<size_t>((pixel % PICTURE_WIDTH / BLOCK * BLOCK) + 1, PICTURE_WIDTH - 1);
          const size_t summed = (tile_at(middle) == tile) ? middle : pixel;
          const auto [known, fresh] = sums_.try_emplace({summed, tile});
          if (fresh) {
            Vector view;
            for (size_t axis = 0; axis < 3; ++axis) view[axis] = double{chain.Now().eye[axis]} - positions[summed][axis];
            const double length = std::sqrt(Dot(view, view));
            for (double& part : view) part /= length;
            view = Laid(plane, view);
            known->second = SentBy(Taken(Laid(plane, Of(normals[summed])), view), view, roughness[summed] / 255., std::pow(strength[summed][0] / 255., 2.2), albedo[summed][1] / 255., 400, [](const Vector&) { return 1.; });
          }
          tile_of[pixel] = tile;
          ++tiles[tile].pixels;
          // Its sky and room are 1, all round the leaf's own normal: the view's half of what the shine leaves is all that stays.
          tiles[tile].expected_matte += known->second.left;
          // A mirror's path goes on for one bounce more.
          tiles[tile].expected_shine += (at.whole ? known->second.shine : known->second.look) * (at.room ? at.Light((tile % MATERIALS.size() == MIRROR) ? 2 : 1) : SKY);
        }
      }
      const std::vector<Row4> bounce = picture.Bounce();
      const std::vector<Row4> reflection = picture.Reflection();
      std::array<double, TILES> matte = {};
      std::array<double, TILES> shine = {};
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        if (tile_of[pixel] == TILES) continue;
        matte[tile_of[pixel]] += bounce[pixel][1];
        shine[tile_of[pixel]] += reflection[pixel][1];
      }
      for (size_t tile = 0; tile < TILES; ++tile) {
        tiles[tile].matte.push_back(matte[tile]);
        tiles[tile].shine.push_back(shine[tile]);
      }
      ++seeds;
      if (at.mutant.empty() && seeds % 16 == 0 && std::ranges::all_of(tiles, [](const Tile& tile) { return MeanOf(tile.matte).error <= NOISE * tile.expected_matte && MeanOf(tile.shine).error <= NOISE * tile.expected_shine; })) break;
    }
    size_t places = 0;
    size_t caught = 0;
    for (size_t tile = 0; tile < TILES; ++tile) {
      const size_t material = tile % MATERIALS.size();
      const auto leaf = static_cast<uint32_t>(tile / MATERIALS.size());
      if (tiles[tile].pixels < 1000) {
        Check(false, std::format("{}, {}, {}: {} pixels", title, LEAVES_AS[leaf], MATERIALS[material], tiles[tile].pixels));
        continue;
      }
      for (const bool shine : {false, true}) {
        const double expected = shine ? tiles[tile].expected_shine : tiles[tile].expected_matte;
        const Mean mean = MeanOf(shine ? tiles[tile].shine : tiles[tile].matte);
        const double share = mean.value / expected;
        const double error = mean.error / expected;
        const std::string text = std::format("{}, {}, {}: its {} is {:.4f} of the right light +- {:.4f} (limit {}; {} pixels, {} times)", title, LEAVES_AS[leaf], MATERIALS[material], shine ? "shine" : "matte part", share, error, LIMIT, tiles[tile].pixels, seeds);
        if (at.mutant.empty()) {
          Check(std::abs(share - 1.) <= LIMIT && error * 3. <= LIMIT, text);
          continue;
        }
        std::printf("     %s\n", text.c_str());
        if (!shown_in(material, leaf, shine)) continue;
        ++places;
        caught += (std::abs(share - 1.) > LIMIT + (3. * error)) ? 1 : 0;
      }
    }
    if (!at.mutant.empty()) Check(places > 0 && caught * 2 >= places, std::format("{} is seen in {} of {} places: Plants, {}", at.mutant, caught, places, at.name));
  }
};

}  // namespace tw_rt_pt
