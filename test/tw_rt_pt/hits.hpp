/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Part hits: what a hit sends back by its own material, in the module's whole frames (RT_HIT_MATERIALS, every reuse on, the camera
// turning). The shine's mirror tile (shine.hpp: F0 1, roughness 0) shows a wall 10 m ahead under an open sky: 1 for the matte part of every
// surface, 2 for its shine; the ground is black. Expected: the test's own sum over the wall's half sphere in doubles, 1 %.
// Cases: a gilded wall; polished metal, a mirror in a mirror, whose sky is the cube's; polished metal whose normal is turned so far that its
// mirror would go into the wall; polished stone, whose draws are now a mirror's, now the matte lobe's, with matched neighbours; and what the
// mirrors show, recorded from the wall's own material. Planted faults: the shine without its pi, the base colour whole beside the shine, the
// matte sky at the second mirror, the normal not bent (black), the record made before the material is read. What stands for a mirror's pixel in
// the reuse does not hang on what the wall draws (Stands): planted, the first mirror asked alone.
// Also leaves, lit from both sides, whose paths the reuse moves; polished stone beside plaster; a glossy wall, planted: a neighbour's sky
// joined where the wall's own draw is too sharp for it, which grows with the history (in a copy on paper 1 % in 4 frames, 16 % in 16); and a
// rough stone with a shine, planted: a hit that shines weighed as a shiny first surface. A density of 0 for a mirror's part changes no light
// here, for the paths end in the sky, too far to be refused: part slots asks the density itself. All light is luminance, as the test's own
// values (tw_hit_value.hpp), and each colour by itself, for a wrong one weighs little there (blue 7 %).
// And a path drawn again to the sky it ended at, which meets a surface there (EndsAtItsLastHit).
// Before all of it, for a driver that fails there may lose the card: the passes that walk paths against themselves with one pixel to a group
// (AsLonePixels).
// Without a sky, by the sun or one torch alone (Lit), against a white wall that the same light meets from the front, frame by frame, each
// pixel's light turned by the two walls' own values: a half-open leaf and a banner, from the front and from behind, in the mirror tile and by
// the kernels without the shine's code on the ground; planted: every shadow ray from the front, a leaf's far side in another colour. And walls
// whose normal looks 25 and 45 degrees down from their triangle's, seen by the matte ground with matched neighbours, which take each other's
// paths by where they meet the wall; planted: the library gets the drawn normal for the triangle's. What one neighbour gains by that the other
// loses, so the whole ground's light does not show it: the picture's upper rows, the ground next to the wall, are asked alone, by a wall
// without a shine. A kept point of the wall sends its new pixel the light it sent the old one, as NVIDIA's library has it
// (SpatialResampling.hlsli EvaluateReconnection takes the reservoir's radiance): with a shine on paper 1.4 % less in those rows, 0.1 % on
// the whole ground.
#pragma once

#include <ranges>

#include "../tw_hit_value.hpp"
#include "./shine.hpp"

namespace tw_rt_pt {

class HitsTest : private ShineTest {
 public:
  HitsTest(Gpu* gpu, const std::string& repository, const std::string& include) : ShineTest(gpu, repository, include, 1) {}

  void Run() {
    if (!Tables()) return Check(false, "Hits: the cube");
    if (!AsLonePixels()) return;
    const Wall gilded = {.name = "a gilded wall", .base = 0.7f, .diffuse = 0.1f, .f0 = 0.6f, .roughness = 0.5f};
    const Wall metal = {.name = "polished metal", .base = 0.9f, .f0 = 0.9f};
    const Wall bent = {.name = "polished metal, its mirror under the wall's plane", .base = 0.9f, .f0 = 0.9f, .turned = 32.};
    const Wall stone = {.name = "polished stone", .base = 0.5f, .diffuse = 0.5f, .f0 = 0.04f};
    Judge(gilded);
    Judge(metal);
    Judge(bent);
    Judge(stone);
    Judge(stone, "", true);
    Judge(gilded, "MUTANT_SLOT_SHINE_PI");
    Judge(gilded, "MUTANT_SLOT_BASE_WHOLE");
    Judge(metal, "MUTANT_SLOT_SKY_DOME");
    Judge(bent, "MUTANT_SLOT_NOT_BENT");
    const Wall leaves = {.name = "leaves", .base = 0.3f, .diffuse = 0.3f, .f0 = 0.04f, .roughness = 0.6f, .kind = MATERIAL_KIND_LEAF};
    const Wall rough = {.name = "rough stone with a shine", .base = 0.5f, .diffuse = 0.5f, .f0 = 0.04f, .roughness = 0.9f};
    const Wall glossy = {.name = "a glossy wall", .base = 0.9f, .diffuse = 0.05f, .f0 = 0.9f, .roughness = 0.1f};
    Wall beside = stone;
    beside.name = "polished stone beside plaster";
    beside.split = -7.f;
    Judge(leaves);
    Judge(rough);
    Judge(glossy);
    Judge(glossy, "", false, {}, 4 * FRAMES);
    Judge(beside);
    Judge(beside, "", true);
    Judge(rough, "a hit that shines weighed as a first surface", false, {{"rt_rtxdi_pt_bridge.hlsli", "const bool shiny = primary && PtShines(from);", "const bool shiny = primary ? PtShines(from) : any(from.specular_f0 > 0.f);"}});
    Judge(glossy, "MUTANT_SLOT_SKY_JOINED", false, {}, 4 * FRAMES);
    const Wall leaf = {.name = "a half-open leaf", .base = 0.3f, .diffuse = 0.3f, .f0 = 0.04f, .roughness = 0.6f, .kind = MATERIAL_KIND_LEAF, .opacity = 0.5f};
    const Wall banner = {.name = "a banner", .base = 0.8f, .diffuse = 0.8f, .f0 = 0.04f, .roughness = 0.7f, .thin = true};
    for (const Wall& wall : {leaf, banner}) {
      for (const bool behind : {false, true}) {
        Lit(wall, {.behind = behind});
        Lit(wall, {.torch = true, .behind = behind});
        Lit(wall, {.behind = behind, .matte = true});
      }
      Lit(wall, {.behind = true, .mutant = "MUTANT_SLOT_START_FRONT"});
      Lit(wall, {.torch = true, .behind = true, .mutant = "MUTANT_SLOT_START_FRONT"});
      Lit(wall, {.behind = true, .matte = true, .mutant = "MUTANT_SLOT_START_FRONT"});
    }
    Lit(leaf, {.behind = true, .mutant = "a leaf's far side, each colour as its green", .plant = {{"rt_material_slot.hlsli", "base * float3(0.85f, 1.35f, 0.45f)", "base * 1.35f"}}});
    const Wall drawn = {.name = "a rough wall whose normal looks down", .base = 0.6f, .diffuse = 0.3f, .f0 = 0.3f, .roughness = 0.5f, .turned = -25.};
    const std::vector<Planted> mapped = {{"rt_rtxdi_pt_bridge.hlsli", "return RAB_IsSurfaceValid(surface) ? surface.normal : surface.face_normal;", "return surface.normal;"},
                                         {"rt_rtxdi_pt_bridge.hlsli", "    surface.face_normal = normal;", "    surface.normal = normal;"}};
    const Wall steep = {.name = "a wall without a shine whose normal looks far down", .base = 0.6f, .diffuse = 0.6f, .roughness = 0.5f, .turned = -45.};
    for (const bool matte : {false, true}) {
      Lit(drawn, {.matte = matte, .on_ground = true, .matched = true});
      Lit(steep, {.matte = matte, .on_ground = true, .matched = true, .rows = PICTURE_HEIGHT / 12, .frames = 2 * FRAMES});
      Lit(steep, {.matte = matte, .on_ground = true, .matched = true, .rows = PICTURE_HEIGHT / 12, .frames = 2 * FRAMES, .mutant = "the drawn normal at a joint", .plant = mapped});
    }
    Record(gilded);
    Record(gilded, "MUTANT_SLOT_RECORD_BARE");
    Record(gilded, "MUTANT_SLOT_RECORD_WHOLE");
    const Wall leaning_stone = {.name = "polished stone that leans over the ground", .base = 0.8f, .diffuse = 0.3f, .f0 = 0.5f, .turned = -20.};
    Stands(leaning_stone);
    const Wall leaning_metal = {.name = "polished metal that leans over the ground", .base = 0.9f, .f0 = 0.9f, .turned = -20.};
    Stands(leaning_metal);
    Stands(leaning_stone, "MUTANT_SLOT_FIRST_MIRROR");
    Stands(leaning_metal, "MUTANT_SLOT_FIRST_MIRROR");
    EndsAtItsLastHit();
  }

  // Part caustics (PT_NO_CAUSTICS): behind the matte ground a smooth wall gives the light of its matte part alone, a rough one all it had; in the
  // mirror tile, where no matte lobe came before it, the smooth wall shines as ever. Planted: the row does nothing; the roughness left out;
  // the mirror taken for a matte lobe. That no path is joined at such a wall is the constants' (tests.cpp, settings).
  void RunCaustics() {
    if (!Tables()) return Check(false, "Hits: the cube");
    const Wall smooth = {.name = "a smooth wall", .base = 0.8f, .diffuse = 0.4f, .f0 = 0.5f, .roughness = 0.15f};
    const Wall rough = {.name = "a rougher wall", .base = 0.8f, .diffuse = 0.4f, .f0 = 0.5f, .roughness = 0.4f};
    // Wide enough that the torch's shine in the mirror tile is no spike.
    const Wall smooth_enough = {.name = "a wall just smooth enough", .base = 0.8f, .diffuse = 0.4f, .f0 = 0.5f, .roughness = 0.24f};
    const std::string rule = "shineless = (g_Const.flags & PT_NO_CAUSTICS) != 0u && matte_before && !hit_slot.plain && !met_water && hit_slot.roughness <= PT_CAUSTIC_ROUGHNESS;";
    for (const bool torch : {false, true}) {
      Lit(smooth, {.torch = torch, .on_ground = true, .matched = true, .no_caustics = true});
      Lit(rough, {.torch = torch, .on_ground = true, .matched = true, .no_caustics = true});
    }
    Lit(smooth, {.no_caustics = true});
    Lit(smooth_enough, {.torch = true, .no_caustics = true, .most = 2240});  // 640 times leave 3 x .53 % of noise
    Lit(smooth, {.on_ground = true, .matched = true, .no_caustics = true, .mutant = "the row does nothing", .plant = {{"rt_rtxdi_pt_bridge.hlsli", rule, "shineless = false;"}}});
    Lit(rough, {.on_ground = true, .matched = true, .no_caustics = true, .mutant = "the roughness left out",
                .plant = {{"rt_rtxdi_pt_bridge.hlsli", rule, "shineless = (g_Const.flags & PT_NO_CAUSTICS) != 0u && matte_before;"}}});
    Lit(smooth_enough, {.torch = true, .no_caustics = true, .mutant = "the mirror taken for a matte lobe", .plant = {{"rt_rtxdi_pt_bridge.hlsli", "  bool matte_before = false;", "  bool matte_before = true;"}}});
  }

  // Part mirror_sky: what the mirror tile leaves for Ray Reconstruction where the polished wall in it shows the sky (PT_PSR_SOLID_SKY): the light the
  // pixel gets, to 11 bits, and the same in the next frame, whose draws are others; polished stone, which has a matte lobe too, leaves its own
  // surface's record alone. Planted: the two mirrors' share left out; the stone's sky told as well.
  void RunMirrorSky() {
    if (!Tables()) return Check(false, "Hits: the cube");
    const Wall metal = {.name = "polished metal", .base = 0.9f, .f0 = 0.6f};
    const Wall stone = {.name = "polished stone", .base = 0.5f, .diffuse = 0.5f, .f0 = 0.04f};
    ShowsSky(metal, true);
    ShowsSky(stone, false);
    ShowsSky(metal, true, {{"rt_rtxdi_pt_bridge.hlsli", "user_data.psr.sky = ctx.GetPathThroughput() * sky;", "user_data.psr.sky = sky;"}});
    ShowsSky(stone, false, {{"rt_rtxdi_pt_bridge.hlsli", "if (open && lone && user_data.psr.enabled)", "if (open && mirrored && user_data.psr.enabled)"}});
    ShowsSky(metal, true, {{"rt_rtxdi_pt_bridge.hlsli", "if (all(pt_psr_motion[pixel].yw == float2(PT_PSR_SOLID_SKY, -PT_PSR_STAMP))) return;", ""}}, "the reuse's record over it");
  }

 private:
  struct Wall {
    std::string name;
    float base = 0.f;  // whole
    float diffuse = 0.f;
    float f0 = 0.f;
    float roughness = 0.f;
    double turned = 0.;  // degrees its shading normal looks up from the triangle's
    float split = -1e9f;  // hits_room.hlsli's
    uint32_t kind = MATERIAL_KIND_RIGID;
    float opacity = 1.f;
    bool thin = false;
    std::array<float, 3> Normal() const { return {0.f, static_cast<float>(std::sin(turned * tw_hit::PI / 180.)), -static_cast<float>(std::cos(turned * tw_hit::PI / 180.))}; }
  };

  bool Fill(Picture* picture, const Wall& wall, const std::string& mutant) const {
    picture->lamps_lit = false;
    picture->sun_up = false;
    picture->sky_cube = std::array<float, 6>{1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    picture->more_defines = {"PICTURE_FLAT", "PICTURE_SHINE"};
    std::string room = repository_ + "/test/tw_rt_pt/hits_room.hlsli";
    std::ranges::replace(room, '\\', '/');
    picture->module_defines = {"RT_HIT_MATERIALS", "HIT_MATERIAL_ROOM=\"" + room + "\""};
    if (mutant.starts_with("MUTANT_") || mutant.starts_with("CONTROL_")) picture->module_defines.push_back(mutant);
    const std::array<float, 3> normal = wall.Normal();
    picture->hits_room = BytesOf(std::array<float, 10>{normal[0], normal[1], normal[2], wall.base, wall.diffuse, wall.f0, wall.roughness, wall.split, std::bit_cast<float>(wall.kind), wall.opacity});
    picture->thin = wall.thin;
    std::array<float, 16> frame = {};  // rt_hit_materials.hlsli HitFrame
    frame[12] = LEAF_LIGHT;
    hit_frame_ = gpu_->Upload(frame.data(), sizeof(frame));
    picture->added = {{"hit_frame", {.resource = hit_frame_.Get(), .elements = 1, .stride = sizeof(frame)}}, {"environment", {.resource = environment_.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}};
    return picture->CreateWallAhead();
  }
  // `matte`: the kernels are those without the shine's code (PT_MATTE).
  static bool RunFrames(const Case& at, uint32_t index, Chain* chain, bool matte = false, uint32_t frames = FRAMES, bool no_caustics = false) {
    Set(at, chain);
    chain->frame.no_caustics = no_caustics;
    chain->frame.lobes = !matte;
    chain->frame.shine_whole = !matte;
    chain->Restart(index);
    for (uint32_t number = 0; number < frames; ++number) {
      if (!chain->WholeFrame(CameraAt(number % FRAMES))) return false;
    }
    return true;
  }

  // The wall met along `way`; `matte`: as the kernels without the shine's code take it.
  static tw_hit::Hit Met(const Wall& wall, const Vector& way, bool matte = false) {
    const double colour = matte ? wall.base : wall.diffuse;
    tw_hit::Hit hit = {.base = {colour, colour, colour}, .opacity = wall.opacity, .with_shine = !matte, .roughness = wall.roughness, .f0 = {wall.f0, wall.f0, wall.f0}};
    hit.kind = wall.thin ? tw_hit::Hit::SHEET : (wall.kind == MATERIAL_KIND_LEAF) ? tw_hit::Hit::LEAF : tw_hit::Hit::SOLID;
    hit.leaf_light = LEAF_LIGHT;
    hit.view = tw_hit::Scaled(tw_hit::Unit(way), -1.);
    hit.face = {0., 0., -1.};
    const std::array<float, 3> drawn = wall.Normal();
    // Where the view's mirror goes into the wall: the normal between the drawn one and the wall's whose mirror just clears it (LobeNormalOf's rule).
    const auto between = [&](double share) { return tw_hit::Unit({share * drawn[0], share * drawn[1], -1. + (share * (drawn[2] + 1.))}); };
    const double height = tw_hit::Dot(hit.view, hit.face);
    const auto clears = [&](const Vector& normal) { return (2. * tw_hit::Dot(normal, hit.view) * tw_hit::Dot(normal, hit.face)) - height >= std::min(0.98 * height, 0.01); };
    double low = 0.;
    double high = (matte || clears(between(1.))) ? 0. : 1.;
    for (int halving = 0; halving < 40 && high > 0.; ++halving) ((clears(between((low + high) / 2.))) ? low : high) = (low + high) / 2.;
    hit.normal = between(high == 0. ? 1. : low);
    return hit;
  }
  // What the wall makes of white light from `light`, its luminance 1: a leaf's far side has its own tint [NV: dx12_forest_ray_tracing 86e32b7
  // shaders\renderer\raytrace_beauty_gi.rgen.hlsl:705-714], which no bound cuts at the base colour asked here. All else is grey.
  static Vector ColoursOf(const tw_hit::Hit& hit, const Vector& light) {
    if (hit.kind != tw_hit::Hit::LEAF || tw_hit::Dot(hit.normal, light) > 0.) return {1., 1., 1.};
    constexpr Vector TINT = {0.85, 1.35, 0.45};
    return tw_hit::Scaled(TINT, 1. / tw_hit::Hit::Luminance(TINT));
  }
  // What the wall sends back along the mirrored view, `way` from the eye's mirror up to the wall.
  static Vector Sent(const Wall& wall, const Vector& way) {
    const tw_hit::Hit hit = Met(wall, way);
    const tw_hit::Around frame(hit.normal);
    // The sky above the horizon alone, before the wall and behind it: 1 for the matte part, 2 for the shine.
    const int steps = (!hit.Mirror() && wall.roughness < 0.3f) ? 320 : 160;  // at roughness 0.1 160 are up to 0.5 % off at a pixel, though right over the tile
    Vector light = {};
    for (int row = (hit.kind == tw_hit::Hit::LEAF) ? -steps : 0; row < steps; ++row) {
      const double cosine = (row + 0.5) / steps;
      const double sine = std::sqrt(1. - (cosine * cosine));
      for (int column = 0; column < 2 * steps; ++column) {
        const double angle = (column + 0.5) * tw_hit::PI / steps;
        const Vector direction = tw_hit::Sum(tw_hit::Sum(tw_hit::Scaled(frame.tangent, sine * std::cos(angle)), tw_hit::Scaled(frame.bitangent, sine * std::sin(angle))), tw_hit::Scaled(frame.axis, cosine));
        if (direction[1] > 0.) light = tw_hit::Sum(light, tw_hit::Scaled(ColoursOf(hit, direction), (2. * hit.Value(direction)) - hit.Matte(direction)));
      }
    }
    light = tw_hit::Scaled(light, 2. * tw_hit::PI / (2. * steps * steps));
    if (hit.Mirror()) {
      const Vector mirrored = tw_hit::Sum(tw_hit::Scaled(hit.normal, 2. * tw_hit::Dot(hit.normal, hit.view)), tw_hit::Scaled(hit.view, -1.));
      if (mirrored[1] > 0.) light = tw_hit::Sum(light, tw_hit::Scaled(hit.Fresnel(tw_hit::Dot(hit.normal, hit.view)), 2.));
    }
    return light;
  }

  static constexpr size_t LUMINANCE = 3;  // behind the three colours
  static std::array<double, 4> WithLuminance(const Vector& light) { return {light[0], light[1], light[2], tw_hit::Hit::Luminance(light)}; }
  static Vector ColourOf(const Row4& light) { return {light[0], light[1], light[2]}; }
  // The colour that is the farthest from `right`.
  static double WorstOf(const std::array<Mean, 4>& means, double right) {
    double worst = 0.;
    for (size_t colour = 0; colour < LUMINANCE; ++colour) worst = std::max(worst, std::abs(means[colour].value - right));
    return worst;
  }
  static double NoiseOf(const std::array<Mean, 4>& means) { return std::ranges::max(means, {}, &Mean::error).error; }

  // The way of the eye's mirror from a pixel of the tile.
  static Vector WayUp(const Row4& position, const Row4& eye) { return {double{position[0]} - eye[0], double{eye[1]} - position[1], double{position[2]} - eye[2]}; }

  // `plant`: what `mutant` names, where that is no define.
  void Judge(const Wall& wall, const std::string& mutant = "", bool matched = false, const std::vector<Planted>& plant = {}, uint32_t frames = FRAMES) const {
    const Wall plaster = {.name = "plaster", .base = 0.5f, .diffuse = 0.5f, .roughness = 1.f};
    const std::string title = std::format("Hits, {}, {} frames{}", wall.name, frames, matched ? ", matched neighbours, the mirrors' records on" : "");
    Picture picture(gpu_, repository_, include_);
    if (!Fill(&picture, wall, mutant)) return Check(false, title + ": the scene");
    const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindPlanes(&picture);
    std::array<double, 4> expected = {};
    size_t on_plaster = 0;
    gpu_->planted = plant;
    std::vector<size_t> pixels;
    std::array<std::vector<double>, 4> lights;
    std::array<Mean, 4> means;
    const uint32_t most = mutant.empty() ? 640 : 48;
    // The rows have one set of seeds, so a lean of all of them is told from noise only by more starts of each.
    const double noise = LIMIT / ((mutant.empty() && frames == FRAMES) ? 6. : 3.);
    for (uint32_t seed = 0; seed < most; ++seed) {
      Chain chain(&picture);
      if (!RunFrames({.name = wall.name, .psr = matched, .matched = matched}, first_index_ + (seed * 2 * frames), &chain, false, frames)) {
        gpu_->planted.clear();
        return Check(false, title + ": the passes");
      }
      if (seed == 0) {
        const std::vector<Row4> positions = picture.Positions();
        const auto [sum, first] = sums_.try_emplace(wall.name, Vector{});
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (RegionOf(positions[pixel]) != MIRROR) continue;
          pixels.push_back(pixel);
          const Vector way = WayUp(positions[pixel], chain.Now().eye);
          const bool split = positions[pixel][0] + (way[0] / way[2] * (10. - positions[pixel][2])) < wall.split;
          on_plaster += split ? 1 : 0;
          if (first) {
            sum->second = tw_hit::Sum(sum->second, Sent(split ? plaster : wall, way));
          }
        }
        expected = WithLuminance(sum->second);
        if (wall.split > -1e9f && (on_plaster < 50 || pixels.size() - on_plaster < 50)) return Check(false, std::format("{}: {} of {} pixels show plaster", title, on_plaster, pixels.size()));
        const bool planted = std::ranges::all_of(gpu_->planted, [](const Planted& one) { return one.found == 1; });
        gpu_->planted.clear();  // the picture has all its kernels now
        if (!planted) return Check(false, title + ": the planted text is not there once");
        if (pixels.size() < 200) return Check(false, std::format("{}: {} mirror pixels", title, pixels.size()));
      }
      const std::vector<Row4> reflection = picture.Reflection();
      Vector light = {};
      for (const size_t pixel : pixels) light = tw_hit::Sum(light, ColourOf(reflection[pixel]));
      const std::array<double, 4> parts = WithLuminance(light);
      for (size_t part = 0; part < parts.size(); ++part) lights[part].push_back(parts[part] / expected[part]);
      if (lights[LUMINANCE].size() % 16 != 0) continue;
      std::ranges::transform(lights, means.begin(), MeanOf);
      if (NoiseOf(means) <= noise) break;
    }
    const Mean& mean = means[LUMINANCE];
    const double colour = WorstOf(means, 1.);
    const std::string text = std::format("{}: {:.4f} of the right light {:.4f} +- {:.4f}, each colour at most {:.4f} off (limit {}; {} pixels, {} times)", title, mean.value, expected[LUMINANCE] / static_cast<double>(pixels.size()), mean.error, colour, LIMIT, pixels.size(), lights[LUMINANCE].size());
    if (mutant.empty()) return Check(std::max(std::abs(mean.value - 1.), colour) <= LIMIT && NoiseOf(means) * 3. <= LIMIT, text);
    Check(std::abs(mean.value - 1.) > LIMIT + (3. * mean.error), std::format("{} is seen: {}", mutant, text));
  }

  struct Lamp {
    bool torch = false;  // else the sun
    bool behind = false;
    bool matte = false;      // the kernels without the shine's code, the light on the whole ground
    bool on_ground = false;  // the matte ground round the tiles, else the mirror tile
    bool matched = false;
    uint32_t rows = PICTURE_HEIGHT;  // the picture's upper rows that are asked
    uint32_t frames = FRAMES;
    bool no_caustics = false;
    uint32_t most = 640;  // times at the most
    std::string mutant;   // a define, or what `plant` does
    std::vector<Planted> plant;
  };
  static constexpr double WALL_AT = 10.;  // CreateWallAhead's
  // Toward the light from `place` on the wall. The torch stands 3 m off it.
  static Vector Toward(const Lamp& lamp, const Vector& place) {
    if (!lamp.torch) return tw_hit::Unit({0.2, 0.4, lamp.behind ? 0.9 : -0.9});
    return tw_hit::Unit({-9. - place[0], 8. - place[1], lamp.behind ? 3. : -3.});
  }
  static void Light(Picture* picture, const Lamp& lamp) {
    picture->sky_cube = std::array<float, 6>{};
    picture->sun_up = !lamp.torch;
    picture->lamps_lit = lamp.torch;
    const Vector sun = Toward(lamp, {});
    if (!lamp.torch) picture->sun_direction = {static_cast<float>(sun[0]), static_cast<float>(sun[1]), static_cast<float>(sun[2])};
    picture->lamp_shift = {-3.f, 5.5f, lamp.behind ? 7.f : 1.f};  // the first at (-9, 8, 13 or 7)
    picture->lamp_power = {1.f, 0.f, 0.f};
    if (lamp.matte) picture->module_defines.emplace_back("PT_MATTE");
  }
  // How many times the white wall's light, lit from the front, the pixel at `position` gets from `wall`.
  static double TimesWhite(const Wall& wall, const Wall& white, const Lamp& lamp, const Row4& position, const Row4& eye) {
    Lamp front = lamp;
    front.behind = false;
    const auto value = [&](const Wall& which, const Lamp& by, const Vector& way) {
      const double reach = (WALL_AT - position[2]) / way[2];
      const tw_hit::Hit hit = Met(which, way, lamp.matte);
      const Vector toward = Toward(by, {position[0] + (way[0] * reach), position[1] + (way[1] * reach), WALL_AT});
      return (lamp.no_caustics && lamp.on_ground && which.roughness <= twattila::dlaa_helper::PT_CAUSTIC_ROUGHNESS) ? hit.Matte(toward) : hit.Value(toward);
    };
    // One value in every direction.
    if (lamp.matte && !lamp.torch) return value(wall, lamp, {0., 0.5, 1.}) / value(white, front, {0., 0.5, 1.});
    if (!lamp.on_ground) return value(wall, lamp, WayUp(position, eye)) / value(white, front, WayUp(position, eye));
    // The ground's directions, as many for each share of its cosine, those that meet the wall.
    constexpr int STEPS = 96;  // 48 are up to 0.5 % too little beside a steep shine
    double sum = 0.;
    double whole = 0.;
    for (int row = 0; row < STEPS; ++row) {
      const double share = (row + 0.5) / STEPS;
      for (int column = 0; column < 2 * STEPS; ++column) {
        const double angle = (column + 0.5) * tw_hit::PI / STEPS;
        const Vector way = {std::sqrt(share) * std::cos(angle), std::sqrt(1. - share), std::sqrt(share) * std::sin(angle)};
        const double reach = (WALL_AT - position[2]) / way[2];
        if (way[2] <= 0. || way[1] * reach > 40. || std::abs(position[0] + (way[0] * reach)) > 60.) continue;
        // A torch lights the wall's places by their distance (tw_point_light.hlsli TwPointLightFalloff), up to its reach (LampPlaces).
        const double away = std::hypot(-9. - (position[0] + (way[0] * reach)), 8. - (position[1] + (way[1] * reach)), 3.);
        const double lit = lamp.torch ? std::pow(std::max(1. - (away / 14.), 0.), 2.) : 1.;
        sum += lit * value(wall, lamp, way);
        whole += lit * value(white, front, way);
      }
    }
    return sum / whole;
  }
  // `wall` by one light, against a white wall without a shine that the light meets from the front: the same seeds, so that the picks' and
  // the paths' noise is nearly one.
  void Lit(const Wall& wall, const Lamp& lamp) const {
    const Wall white = {.name = "a white wall", .base = 0.8f, .diffuse = 0.8f, .roughness = 1.f};
    const std::string title = std::format("Hits, {}, {} {}{}{}{}", wall.name, lamp.torch ? "a torch" : "the sun", lamp.behind ? "behind it" : "before it",
                                          lamp.matte ? ", without the shine's code" : "", lamp.on_ground ? ", on the matte ground, matched neighbours" : "",
                                          lamp.rows < PICTURE_HEIGHT ? std::format(", the upper {} rows after {} frames", lamp.rows, lamp.frames) : "")
                              + (lamp.no_caustics ? ", without caustics" : "");
    const ComPtr<ID3D12Resource> dark = gpu_->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    const std::vector<std::array<uint16_t, 4>> nothing(16, {0, 0, 0, 0x3C00});
    for (uint32_t side = 0; side < 6; ++side) gpu_->Fill(dark.Get(), side, nothing.data(), 8);
    if (!gpu_->Execute()) return Check(false, title + ": the dark sky");
    Lamp front = lamp;
    front.behind = false;
    std::array<Picture, 2> pictures = {Picture(gpu_, repository_, include_), Picture(gpu_, repository_, include_)};  // the wall's, the white one's
    std::array<std::map<std::string, ComPtr<ID3D12Resource>>, 2> planes;
    std::array<ComPtr<ID3D12Resource>, 2> frames;
    for (size_t which = 0; which < 2; ++which) {
      // Grey, or a leaf's colours would weigh the light's.
      pictures[which].sun_light = {3.f, 3.f, 3.f, 1.f};
      pictures[which].lamp_colours.fill({6.f, 6.f, 6.f, 0.f});
      if (!Fill(&pictures[which], which == 0 ? wall : white, which == 0 ? lamp.mutant : "")) return Check(false, title + ": the scene");
      frames[which] = hit_frame_;
      Light(&pictures[which], which == 0 ? lamp : front);
      pictures[which].added["environment"] = {.resource = dark.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
      planes[which] = BindPlanes(&pictures[which]);
    }
    std::vector<std::pair<size_t, double>> pixels;  // and TimesWhite
    const Vector colours = ColoursOf(Met(wall, {0., 0.5, 1.}), Toward(lamp, {-9., 8., WALL_AT}));
    std::array<std::vector<double>, 4> apart;
    Vector known = {};
    std::array<Mean, 4> off;
    const uint32_t most = (lamp.mutant.empty() || lamp.on_ground) ? lamp.most : 48;
    for (uint32_t seed = 0; seed < most; ++seed) {
      std::array<std::vector<Row4>, 2> light;
      for (size_t which = 0; which < 2; ++which) {
        gpu_->planted = (which == 0 && seed == 0) ? lamp.plant : std::vector<Planted>{};
        Chain chain(&pictures[which]);
        const bool ran = RunFrames({.name = wall.name, .matched = lamp.matched}, first_index_ + (seed * 2 * lamp.frames), &chain, lamp.matte, lamp.frames, lamp.no_caustics);
        const bool planted = std::ranges::all_of(gpu_->planted, [](const Planted& one) { return one.found == 1; });
        gpu_->planted.clear();
        if (!ran || !planted) return Check(false, title + (ran ? ": the planted text is not there once" : ": the passes"));
        light[which] = (lamp.matte || lamp.on_ground) ? pictures[which].Bounce() : pictures[which].Reflection();
        if (which != 0 || seed != 0) continue;
        const std::vector<Row4> positions = pictures[which].Positions();
        for (size_t pixel = 0; pixel < size_t{lamp.rows} * PICTURE_WIDTH; ++pixel) {
          const size_t region = RegionOf(positions[pixel]);
          const bool asked = lamp.on_ground ? region == GROUND : lamp.matte ? region < REGIONS : region == MIRROR;
          if (asked && positions[pixel][2] < WALL_AT) pixels.emplace_back(pixel, TimesWhite(wall, white, lamp, positions[pixel], chain.Now().eye));
        }
      }
      Vector sent = {};
      Vector expected = {};
      for (const auto& [pixel, times] : pixels) {
        const Vector on_white = ColourOf(light[1][pixel]);
        sent = tw_hit::Sum(sent, ColourOf(light[0][pixel]));
        expected = tw_hit::Sum(expected, {times * colours[0] * on_white[0], times * colours[1] * on_white[1], times * colours[2] * on_white[2]});
      }
      known = tw_hit::Sum(known, expected);
      const std::array<double, 4> parts = WithLuminance(tw_hit::Sum(sent, tw_hit::Scaled(expected, -1.)));
      for (size_t part = 0; part < parts.size(); ++part) apart[part].push_back(parts[part]);
      const size_t times = apart[LUMINANCE].size();
      if (times % 16 != 0) continue;
      const std::array<double, 4> all = WithLuminance(known);
      for (size_t part = 0; part < parts.size(); ++part) {
        off[part] = MeanOf(apart[part]);
        off[part].value /= std::max(all[part] / static_cast<double>(times), 1e-9);
        off[part].error /= std::max(all[part] / static_cast<double>(times), 1e-9);
      }
      if (3. * NoiseOf(off) <= LIMIT) break;
    }
    const Mean& whole = off[LUMINANCE];
    const double colour = WorstOf(off, 0.);
    const size_t times = apart[LUMINANCE].size();
    const double lit_by = tw_hit::Hit::Luminance(known);
    const std::string text = std::format("{}: {:+.4f} of the right light {:.4f} +- {:.4f}, each colour at most {:.4f} off (limit {}; {} pixels, {} times)", title, whole.value, lit_by / static_cast<double>(std::max<size_t>(pixels.size() * times, 1)), whole.error, colour, LIMIT, pixels.size(), times);
    const bool lit = pixels.size() >= 200 && lit_by > 0.;
    if (lamp.mutant.empty()) return Check(lit && std::max(std::abs(whole.value), colour) <= LIMIT && 3. * NoiseOf(off) <= LIMIT, text);
    Check(lit && std::abs(whole.value) > LIMIT + (3. * whole.error), std::format("{} is seen: {}", lamp.mutant, text));
  }

  mutable ComPtr<ID3D12Resource> hit_frame_;    // the newest picture's
  mutable std::map<std::string, Vector> sums_;  // Judge's right light by the wall's name: every row sees the same pixels

  // `sky`: every pixel of the mirror tile has the sky's mark and the wall's light; else none has. `plant`: a fault, which must be seen.
  void ShowsSky(const Wall& wall, bool sky, const std::vector<Planted>& plant = {}, const std::string& fault = "") const {
    const std::string title = std::format("Hits, the sky in {}", wall.name);
    Picture picture(gpu_, repository_, include_);
    if (!Fill(&picture, wall, "")) return Check(false, title + ": the scene");
    const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindPlanes(&picture);
    size_t mirrors = 0;
    size_t wrong = 0;
    double worst = 0.;
    std::array<std::vector<uint32_t>, 2> frames;
    for (uint32_t frame = 0; frame < 2; ++frame) {
      gpu_->planted = plant;
      Chain chain(&picture);
      const bool ran = RunFrames({.name = wall.name, .psr = true}, first_index_ + (frame * 100), &chain, false, 1);  // one camera
      const bool planted = frame != 0 || std::ranges::all_of(gpu_->planted, [](const Planted& one) { return one.found == 1; });
      gpu_->planted.clear();
      if (!ran || !planted) return Check(false, title + (ran ? ": the planted text is not there once" : ": the passes"));
      const std::vector<Row4> positions = picture.Positions();
      const std::vector<Row4> motions = gpu_->ReadTexture<Row4>(planes.at("pt_psr_motion").Get(), 16);
      frames[frame] = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_albedo").Get(), 4);
      const auto stamp = static_cast<float>((chain.frame.index & 0x7FFFFFu) + 1u);
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        if (RegionOf(positions[pixel]) != MIRROR) {
          frames[frame][pixel] = 0;
          continue;
        }
        ++mirrors;
        const bool marked = motions[pixel][3] == -stamp && motions[pixel][1] == 2.f;
        if (!sky || !marked) {
          wrong += (marked == sky) ? 0 : 1;
          continue;
        }
        const double light = tw_hit::Hit::Luminance(Sent(wall, WayUp(positions[pixel], chain.Now().eye)));
        const double off = std::abs((frames[frame][pixel] & 0x7FFu) - (2047. * std::sqrt(light / (light + 1.))));
        worst = std::max(worst, off);
        wrong += (off <= 2.) ? 0 : 1;
      }
    }
    const size_t apart = static_cast<size_t>(std::ranges::count(std::views::transform(std::views::iota(size_t{0}, frames[0].size()), [&](size_t pixel) { return !sky || frames[0][pixel] == frames[1][pixel]; }), false));
    const std::string text = std::format("{}: {} of {} mirror pixels {} (the worst by {:.2f} of 11 bits' steps, limit 2), {} other in the next frame", title, wrong, mirrors,
                                         sky ? "without that light in the guide" : "with a mark for it", worst, apart);
    if (plant.empty()) return Check(mirrors >= 400 && wrong == 0 && apart == 0, text);
    // A polished stone's mirror is drawn in 7 of 100 paths.
    Check(mirrors >= 400 && wrong * 50 > mirrors, std::format("{} is seen: {}", !fault.empty() ? fault : sky ? "the mirrors' share left out" : "a stone's sky told", text));
  }

  // What the mirror shows (rt_pt_psr.hlsli): the wall's own normal turned by the ground, its roughness, its matte colour, a shine.
  void Record(const Wall& wall, const std::string& mutant = "") const {
    const std::string title = std::format("Hits, what the mirror shows of {}", wall.name);
    Picture picture(gpu_, repository_, include_);
    if (!Fill(&picture, wall, mutant)) return Check(false, title + ": the scene");
    const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindPlanes(&picture);
    Chain chain(&picture);
    if (!RunFrames({.name = wall.name, .psr = true}, first_index_, &chain)) return Check(false, title + ": the passes");
    const std::vector<Row4> positions = picture.Positions();
    const std::vector<Row4> motions = gpu_->ReadTexture<Row4>(planes.at("pt_psr_motion").Get(), 16);
    const std::vector<Row4> normals = gpu_->ReadTexture<Row4>(planes.at("pt_psr_normal").Get(), 16);
    const std::vector<uint32_t> albedos = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_albedo").Get(), 4);
    const std::vector<uint32_t> speculars = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_specular").Get(), 4);
    const auto stamp = static_cast<float>((chain.frame.index & 0x7FFFFFu) + 1u);
    const std::array<float, 3> normal = wall.Normal();
    // As a first surface's guide: the matte colour without the 1 / (1 - F0) that a hit's holds (rt_material.hlsli MaterialConvert).
    const auto red = static_cast<uint32_t>((wall.diffuse * (1.f - std::min(wall.f0, 0.04f)) * 2047.f) + 0.5f);
    size_t mirrors = 0;
    size_t missed = 0;
    std::array<size_t, 4> off = {};  // normal, roughness, colour, shine
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (RegionOf(positions[pixel]) != MIRROR) continue;
      ++mirrors;
      if (motions[pixel][3] != stamp) {
        ++missed;
        continue;
      }
      const Row4& found = normals[pixel];
      off[0] += (std::abs(found[0] - normal[0]) + std::abs(found[1] + normal[1]) + std::abs(found[2] - normal[2]) <= 2e-3f) ? 0 : 1;
      off[1] += (std::abs(found[3] - wall.roughness) <= 2e-3f) ? 0 : 1;
      off[2] += ((albedos[pixel] & 0x7FFu) == red) ? 0 : 1;
      off[3] += ((speculars[pixel] & 0x7FFu) > 0u) ? 0 : 1;
    }
    const std::string text = std::format("{}: {} of {} pixels without a record; wrong normals {}, roughnesses {}, colours {}, without a shine {}", title, missed, mirrors, off[0], off[1], off[2], off[3]);
    if (mutant.empty()) return Check(mirrors >= 200 && missed == 0 && off == std::array<size_t, 4>{}, text);
    const bool its_own = (mutant == "MUTANT_SLOT_RECORD_WHOLE") ? (missed == 0 && off == std::array<size_t, 4>{0, 0, mirrors, 0}) : (off[2] * 10 >= mirrors);
    Check(mirrors >= 200 && its_own, std::format("{} is seen: {}", mutant, text));
  }

  // What stands for a mirror's pixel in the reuse (pt_psr_picture): the wall, where that has a matte lobe beside its mirror; the ground in the
  // wall's mirror or nothing (the sky), where the wall is a mirror alone. A mean of light does not show the fault: the stone's two lobes only
  // change places with each other.
  void Stands(const Wall& wall, const std::string& mutant = "") const {
    const std::string title = std::format("Hits, what stands for a mirror's pixel, {}", wall.name);
    Picture picture(gpu_, repository_, include_);
    if (!Fill(&picture, wall, mutant)) return Check(false, title + ": the scene");
    const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindPlanes(&picture);
    Chain chain(&picture);
    if (!RunFrames({.name = wall.name, .psr = true, .matched = true}, first_index_, &chain)) return Check(false, title + ": the passes");
    const std::vector<Row4> positions = picture.Positions();
    const auto pictures = gpu_->ReadTexture<std::array<uint16_t, 4>>(planes.at("pt_psr_picture").Get(), 8);
    size_t mirrors = 0;
    size_t with_ground = 0;  // the wall's mirror shows the ground
    size_t off = 0;
    double worst = 0.;  // of the lengths that are asked for, their share
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (RegionOf(positions[pixel]) != MIRROR) continue;
      const Vector way = tw_hit::Unit(WayUp(positions[pixel], chain.Now().eye));
      Vector normal = Met(wall, way).normal;
      const Vector onward = tw_hit::Sum(way, tw_hit::Scaled(normal, -2. * tw_hit::Dot(way, normal)));
      if (std::abs(onward[1]) < 0.02) continue;  // along the ground
      ++mirrors;
      with_ground += (onward[1] < 0.) ? 1 : 0;
      double length = (10. - positions[pixel][2]) / way[2];
      if (wall.diffuse == 0.f) {
        // The eye's mirror leaves the ground this far above it (rt_scene.hlsli SurfaceOffset), and so high does it meet the wall.
        const double start = positions[pixel][1] + 0.0029994224 + (0.001 * positions[pixel][3]);
        length = (onward[1] < 0.) ? length + ((start + (way[1] * length)) / -onward[1]) : 0.;
        normal = tw_hit::Sum({0., 1., 0.}, tw_hit::Scaled(normal, -2. * normal[1]));
      }
      std::array<double, 4> found = {};
      for (size_t word = 0; word < found.size(); ++word) found[word] = DirectX::PackedVector::XMConvertHalfToFloat(pictures[pixel][word]);
      const bool same = std::abs(found[3] - length) <= 2e-3 * length
                        && (length == 0. || (std::abs(found[0] - normal[0]) <= 2e-3 && std::abs(found[1] + normal[1]) <= 2e-3 && std::abs(found[2] - normal[2]) <= 2e-3));
      off += same ? 0 : 1;
      if (length > 0.) {
        worst = std::max(worst, std::abs(found[3] - length) / length);
      }
    }
    const std::string text = std::format("{}: another at {} of {} pixels ({} of them with the ground in the wall's mirror), the length at most {:.5f} of it off (limit 0.002)", title, off, mirrors, with_ground, worst);
    const bool both = mirrors >= 200 && with_ground * 20 >= mirrors && (mirrors - with_ground) * 20 >= mirrors;
    if (mutant.empty()) return Check(both && off == 0, text);
    Check(both && off * 20 >= mirrors, std::format("{} is seen: {}", mutant, text));
  }

  // `frames` of eight frames from `index` on, and behind `bytes` all that each one leaves: the light, the distances, the stored paths, `planes`. The
  // eighth has no history and four neighbours, so that a record may come from another neighbour than the path.
  bool KeepFrames(uint32_t index, uint32_t frames, const std::map<std::string, ComPtr<ID3D12Resource>>& planes, Picture* picture, Chain* chain, std::vector<uint8_t>* bytes,
                  std::vector<std::pair<std::string, size_t>>* parts = nullptr) const {  // `parts`: what each piece of `bytes` is, and its end
    const auto keep = [&](const std::string& name, const auto& values) {
      const auto* first = reinterpret_cast<const uint8_t*>(values.data());
      bytes->insert(bytes->end(), first, first + (values.size() * sizeof(values[0])));
      if (parts != nullptr) parts->emplace_back(name, bytes->size());
    };
    chain->Restart(index);
    for (uint32_t number = 0; number < frames; ++number) {
      if (number + 1 == 2 * FRAMES) {
        chain->frame.history = false;
        chain->change = [](PtConstants* constants) { constants->restirPT.spatialResampling.numSpatialSamples = 4; };
      }
      if (!chain->WholeFrame(CameraAt(number % FRAMES))) return false;
      const std::string at = std::format("index {} frame {} ", index, number);
      keep(at + "light", picture->Bounce());
      keep(at + "mirrored light", picture->Reflection());
      keep(at + "distance", picture->HitDistance());
      for (const uint32_t slot : {0u, 1u, 2u}) keep(at + std::format("paths {}", slot), picture->Reservoirs(slot));
      for (const auto& [name, plane] : planes) keep(at + name, gpu_->ReadTexture<uint8_t>(plane.Get(), (name == "pt_psr_albedo" || name == "pt_psr_specular" || name == "pt_psr_depth") ? 4 : (name == "pt_psr_picture") ? 8 : 16));
    }
    return true;
  }

  // What one pass leaves in the paths' store from one and the same input, at `frames` frames of `sets` sets of random numbers.
  struct OnePass {
    bool ran = false;
    size_t mixed = 0;       // pixels of ONE build that part between all of a group at once and one of each group at a time
    size_t other_path = 0;  // of the shipped build against CONTROL_LONE_PIXELS': the vertex's normal, its words or its seed
    size_t apart = 0;       // the same two: any word
    uint32_t steps = 0;     // the same two: the largest step in last bits
    size_t pixels = 0;
  };
  // Two builds of one text may round apart (with micromaps the driver does so in the temporal pass since the water's share stands in the target), so
  // whether a pixel takes another's numbers is asked of one build alone: 64 dispatches, in each of which all but one pixel of a group leave at the start.
  // `changes`: planted in the asked passes, not in the frames before them.
  OnePass PixelsAlone(const Wall& wall, bool micromaps, const std::string& define, const std::vector<TextChange>& changes, std::optional<float> beside, uint32_t sets, uint32_t frames,
                      const std::vector<std::string>& passes) const {
    OnePass found;
    Picture picture(gpu_, repository_, include_);
    if (!Fill(&picture, wall, define) || (micromaps && !picture.TakeForm(LeafForm::MICROMAPS))) return found;
    picture.module_defines.emplace_back(STRICT_DEFINE);
    picture.compute_form = true;
    picture.corners_beside = beside;
    const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindPlanes(&picture);
    const std::string begin = "  fade_pixel = pixel;\n";
    std::vector<TextChange> one_each = changes;
    for (const std::string& file : passes) {
      one_each.push_back({file, begin, begin + "  if (probe_mode != 0u && ((pixel.x & 7u) | ((pixel.y & 7u) << 3)) + 1u != probe_mode) return;\n"});
    }
    for (uint32_t set = 0; set < sets; ++set) {
      Chain chain(&picture);
      Set({.name = "one pixel at a time", .mutant = define, .psr = true}, &chain);
      chain.Restart(first_index_ + (set * 4 * FRAMES));
      for (uint32_t frame = 0; frame < frames; ++frame) {
        picture.changes.clear();
        if (!chain.WholeFrame(CameraAt(frame % FRAMES))) return found;
        std::array<std::vector<Stored>, 3> before;
        for (uint32_t slot = 0; slot < 3; ++slot) before[slot] = picture.Reservoirs(slot);
        const auto indices = chain.Constants().restirPT.bufferIndices;
        for (const std::string& file : passes) {
          const uint32_t slot = (file == "rt_pt_initial.hlsl") ? indices.initialPathTracerOutputBufferIndex : (file == "rt_pt_temporal.hlsl") ? chain.Slot() : indices.spatialResamplingOutputBufferIndex;
          const auto left_by = [&](const std::vector<std::string>& defines, uint32_t first, uint32_t last) {
            for (uint32_t each = 0; each < 3; ++each) picture.SetReservoirs(each, before[each]);
            if (file == "rt_pt_initial.hlsl") picture.SetReservoirs(slot, std::vector<Stored>(PICTURE_PIXELS));
            bool ran = true;
            for (uint32_t number = first; number <= last && ran; ++number) {
              picture.probe_mode = number;
              ran = chain.Pass(file, defines);
            }
            picture.probe_mode = 0;
            return ran ? picture.Reservoirs(slot) : std::vector<Stored>{};
          };
          picture.changes = one_each;
          const std::vector<Stored> alone = left_by({}, 1, 64);
          const std::vector<Stored> together = left_by({}, 0, 0);
          picture.changes = changes;
          const std::vector<Stored> shipped = left_by({}, 0, 0);
          const std::vector<Stored> lone = left_by({"CONTROL_LONE_PIXELS"}, 0, 0);
          if (together.size() != alone.size() || shipped.size() != alone.size() || lone.size() != alone.size()) return found;
          for (size_t pixel = 0; pixel < alone.size(); ++pixel) {
            ++found.pixels;
            found.mixed += (alone[pixel].words != together[pixel].words) ? 1 : 0;
            if (shipped[pixel].words == lone[pixel].words) continue;
            ++found.apart;
            bool other = false;
            for (size_t word = 0; word < shipped[pixel].words.size(); ++word) {
              const uint32_t a = shipped[pixel].words[word];
              const uint32_t c = lone[pixel].words[word];
              if (word == 4 || word == 5 || word == 11 || word == 15) {
                other = other || a != c;  // no number: the normal, the vertex's words, the path's, its seed
              } else {
                found.steps = std::max(found.steps, std::max(a, c) - std::min(a, c));
              }
            }
            found.other_path += other ? 1 : 0;
          }
        }
        for (uint32_t slot = 0; slot < 3; ++slot) picture.SetReservoirs(slot, before[slot]);
      }
    }
    found.ran = found.pixels == size_t{sets} * frames * passes.size() * PICTURE_PIXELS;  // none where the shaders are translated ahead
    return found;
  }

  // The pixels of a group walk their paths in one bundle, and each leaves the loops at its own place. On 12-26 NVIDIA's driver 595.79 got the
  // spatial pass at a polished wall wrong, whose walk had FullSample's head (CONTROL_WALK_UNCOUNTED): six pixels came out 1.3 to 1.9 times too
  // bright, without any error, and one of them read a hit's corners at a made-up address (the card was lost). One pixel to a group is the same
  // text, and no pixel waits for another: so the first paths, the temporal and the spatial pass must leave the same bytes both ways. The helper's ray
  // generation shaders have no group at all; the driver gives the shine's sums other last bits there (forms.hpp), and now and then a last bit chooses
  // another path, which the next frames keep: 13 of the 884736 pixels on 12-28 by more than a quarter of their light, where two compute builds, with
  // micromaps and without, part in 237. So no pixel in ten thousand. The plain arm alone, for the shipped one's filters sum over the group. Three sets of
  // random numbers, those that the walk with the counter was first played with on 12-27. First with `corners_beside`, where the wrong read of FullSample's head loses no card; bare only when that is right,
  // and the form with micromaps last: there FullSample's head reads at a calculated address, which nothing can catch (lost on 12-27). False:
  // the rest of the part would run on wrong pictures, or lose the card.
  // With micromaps the two builds round apart (12-30), so there PixelsAlone asks it of one build, 0 pixels, and the two builds may part by last bits alone.
  bool AsLonePixels() const {
    const Wall polished = {.name = "a polished wall that leans over the ground", .base = 0.8f, .diffuse = 0.3f, .f0 = 0.5f, .turned = -20.};
    for (const bool micromaps : {false, true}) {
      if (micromaps && !gpu_->HasMicromaps()) continue;
      std::vector<std::pair<std::string, size_t>> parts;  // the last build's
      const auto left_by = [&](bool compute_form, const std::string& define, std::optional<float> beside, uint32_t sets = 3, uint32_t frames = 2 * FRAMES) {
        parts.clear();
        std::vector<uint8_t> bytes;
        Picture picture(gpu_, repository_, include_);
        if (!Fill(&picture, polished, define) || (micromaps && !picture.TakeForm(LeafForm::MICROMAPS))) return bytes;
        picture.module_defines.emplace_back(STRICT_DEFINE);
        picture.compute_form = compute_form;
        picture.corners_beside = beside;
        const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindPlanes(&picture);
        std::map<std::string, ComPtr<ID3D12Resource>> compared = planes;
        compared.erase("pt_psr_motion");  // `corners_beside` changes it by itself
        for (uint32_t set = 0; set < sets; ++set) {
          Chain chain(&picture);
          Set({.name = "one pixel to a group", .mutant = define, .psr = true}, &chain);
          if (!KeepFrames(first_index_ + (set * 4 * FRAMES), frames, compared, &picture, &chain, &bytes, &parts)) return std::vector<uint8_t>{};
        }
        return bytes;
      };
      const std::vector<uint8_t> lone = left_by(true, "CONTROL_LONE_PIXELS", 0.f);
      const auto others = [&](const std::vector<uint8_t>& now) {
        if (now.empty() || now.size() > lone.size()) return lone.size() + 1;
        size_t count = 0;
        for (size_t byte = 0; byte < now.size(); ++byte) count += (lone[byte] != now[byte]) ? 1 : 0;
        return count;
      };
      // Each frame's bytes begin with the light and the mirrored light.
      const auto as_lone = [&](const std::string& title, const std::vector<uint8_t>& now) {
        constexpr size_t PLAYED = size_t{3} * 2 * FRAMES;
        size_t wrong = (now.size() == lone.size()) ? 0 : PICTURE_PIXELS;
        for (size_t frame = 0; frame < PLAYED && wrong < PICTURE_PIXELS; ++frame) {
          std::array<std::vector<Row4>, 2> light;
          for (size_t form = 0; form < light.size(); ++form) {
            light[form].resize(size_t{PICTURE_PIXELS} * 2);
            std::memcpy(light[form].data(), (form == 0 ? lone : now).data() + (lone.size() / PLAYED * frame), light[form].size() * sizeof(Row4));
          }
          for (size_t row = 0; row < light[0].size(); ++row) wrong += (std::abs(light[0][row][1] - light[1][row][1]) * 4.f <= light[0][row][1]) ? 0 : 1;  // no number is wrong
        }
        const bool right = !lone.empty() && wrong * 10'000 <= PLAYED * PICTURE_PIXELS;
        Check(right, std::format("{}: {} of {} pixels by more than a quarter of their light; {} of {} bytes differ", title, wrong, PLAYED * PICTURE_PIXELS, others(now), lone.size()));
        return right;
      };
      const std::string title = std::format("Hits, the paths' passes against themselves with one pixel to a group{}", micromaps ? ", _omm" : "");
      const std::vector<uint8_t> in_groups = left_by(true, "", 1000.f);
      const size_t grouped = others(in_groups);
      bool right = grouped == 0;
      if (micromaps) {
        const OnePass one = PixelsAlone(polished, true, "", {}, 1000.f, 3, 2, {"rt_pt_initial.hlsl", "rt_pt_temporal.hlsl", "rt_pt_spatial.hlsl"});
        right = one.ran && one.mixed == 0 && one.other_path == 0 && one.steps < 16;
        Check(right, std::format("{}: {} of {} pixels of one build take another's numbers; two builds: {} pixels part, {} with another path, by at most {} last bits (under 16); after all frames {} of {} bytes differ", title, one.mixed, one.pixels,
                                 one.apart, one.other_path, one.steps, grouped, lone.size()));
        // Planted: every pixel takes the kept point of the first one that walks beside it.
        const OnePass mixed = PixelsAlone(polished, true, "", {{"rt_rtxdi_pt_bridge.hlsli", "const float3 to_vertex = position - PT_LEAVING_PLACE(surface);", "const float3 to_vertex = WaveReadLaneFirst(position) - PT_LEAVING_PLACE(surface);"}}, 1000.f, 1, 2, {"rt_pt_temporal.hlsl"});
        Check(mixed.ran && mixed.mixed > 0 && mixed.steps >= 16, std::format("planted fault, a neighbour's kept point: {}: {} of {} pixels of one build take another's numbers, two builds part by up to {} last bits", title, mixed.mixed, mixed.pixels, mixed.steps));
      } else {
        Check(right, std::format("{}: {} of {} bytes differ", title, grouped, lone.size()));
      }
      if (!right && in_groups.size() == lone.size()) {
        // Which pictures, and whether it is the groups: the same builds once more, and the groups with the corners where they are.
        size_t from = 0;
        size_t told = 0;
        for (const auto& [name, end] : parts) {
          size_t count = 0;
          size_t first = 0;
          for (size_t byte = from; byte < end; ++byte) {
            if (lone[byte] == in_groups[byte]) continue;
            if (count++ == 0) first = byte - from;
          }
          if (count != 0 && ++told <= 40) std::printf("    %s: %zu of %zu bytes, the first at %zu\n", name.c_str(), count, end - from, first);
          from = end;
        }
        std::printf("    one pixel to a group once more: %zu bytes differ; the groups once more: %zu; the groups with no other corners beside: %zu\n", others(left_by(true, "CONTROL_LONE_PIXELS", 0.f)),
                    others(left_by(true, "", 1000.f)), others(left_by(true, "", 0.f)));
      }
      if (!right || !as_lone(title + ", as ray generation shaders", left_by(false, "", 1000.f)) || !as_lone(title + ", as ray generation shaders, bare", left_by(false, "", std::nullopt))) return false;
      if (micromaps) continue;  // FullSample's head loses the card there with driver 595.79
      // No check: 0 only says that this driver translates FullSample's head rightly too. No more than the first five frames, which were played
      // with it and with `corners_beside` on 12-27 and lost no card: with other random numbers it may read anywhere.
      std::printf("  %s: with FullSample's head (CONTROL_WALK_UNCOUNTED) %zu bytes differ (driver 595.79: more than 0)\n", title.c_str(), others(left_by(true, "CONTROL_WALK_UNCOUNTED", 1000.f, 1, 5)));
      const OnePass head = PixelsAlone(polished, false, "CONTROL_WALK_UNCOUNTED", {}, 1000.f, 1, 5, {"rt_pt_spatial.hlsl"});
      std::printf("  %s: with FullSample's head %zu of %zu pixels of one build take another's numbers, two builds part by up to %u last bits%s\n", title.c_str(), head.mixed, head.pixels, head.steps, head.ran ? "" : " (did not run)");
    }
    return true;
  }

  // A path that is drawn again to the sky it ended at and meets a surface there ends at that hit, unread: all that the frames leave (the
  // light, the distances, the stored paths, the mirrors' records) are the bytes of the kernels that read it and went on
  // (CONTROL_LAST_HIT_READ), both in strict order. The wall leans over the ground by 20 degrees: a mirrored view that climbs by more than 40
  // leaves it into the sky, a flatter one into the ground, and both lie in one tile. In the closed room every surface shines: no last hit may
  // be left out there.
  // Planted faults: the last hit's light counted (without such hits in the test nothing would change), the replays that are joined from
  // their last hit ended too, the mirror's record made of a material that was not read, the furnace's light left out.
  void EndsAtItsLastHit() const {
    const Wall glossy = {.name = "a glossy wall that leans over the ground", .base = 0.8f, .diffuse = 0.3f, .f0 = 0.5f, .roughness = 0.05f, .turned = -20.};
    const Wall polished = {.name = "a polished wall that leans over the ground", .base = 0.8f, .diffuse = 0.3f, .f0 = 0.5f, .turned = -20.};
    const auto left_by = [&](const Wall* wall, const std::string& define) {
      std::vector<uint8_t> bytes;
      const Case at = {.name = "the last hit", .room = wall == nullptr, .mutant = define, .psr = true};
      std::printf("  %s, \"%s\"; %s\n", (wall != nullptr) ? wall->name.c_str() : "a closed room", define.c_str(), gpu_->Memory().c_str());
      Picture picture(gpu_, repository_, include_);
      if (!((wall != nullptr) ? Fill(&picture, *wall, define) : ShineTest::Fill(&picture, at))) return std::vector<uint8_t>{};
      picture.module_defines.emplace_back(STRICT_DEFINE);
      const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindPlanes(&picture);
      for (const PtArm arm : {PtArm::UNBIASED, PtArm::SHIPPED}) {
        Chain chain(&picture);
        Set(at, &chain);
        chain.frame.arm = arm;
        if (!KeepFrames(first_index_, 2 * FRAMES, planes, &picture, &chain, &bytes)) return std::vector<uint8_t>{};
      }
      return bytes;
    };
    struct Scene {
      const Wall* wall;
      std::vector<std::string> mutants;
    };
    for (const Scene& scene : {Scene{&glossy, {"MUTANT_LAST_HIT_LIT", "MUTANT_LAST_HIT_JOINED"}}, Scene{&polished, {"MUTANT_LAST_HIT_NO_RECORD"}}, Scene{nullptr, {"MUTANT_LAST_HIT_FURNACE"}}}) {
      const std::string title = std::format("Hits, a path drawn again ends at its last hit, {}", (scene.wall != nullptr) ? scene.wall->name : "a closed room");
      const std::vector<uint8_t> before = left_by(scene.wall, "CONTROL_LAST_HIT_READ");
      const auto differ = [&](const std::string& define) {
        const std::vector<uint8_t> now = left_by(scene.wall, define);
        if (before.empty() || now.size() != before.size()) return before.size() + 1;
        size_t count = 0;
        for (size_t byte = 0; byte < before.size(); ++byte) count += (before[byte] != now[byte]) ? 1 : 0;
        return count;
      };
      const size_t other = differ("");
      Check(!before.empty() && other == 0, std::format("{}: {} of {} bytes are not the former form's", title, other, before.size()));
      for (const std::string& mutant : scene.mutants) {
        const size_t seen = differ(mutant);
        Check(seen > 0 && seen <= before.size(), std::format("{} is seen: {}: {} of {} bytes", mutant, title, seen, before.size()));
      }
    }
  }
};

}  // namespace tw_rt_pt
