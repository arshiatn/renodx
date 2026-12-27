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
// matte sky at the second mirror, the normal not bent (black), the record made before the material is read, the first mirror asked alone.
// And a path drawn again to the sky it ended at, which meets a surface there (EndsAtItsLastHit).
#pragma once

#include "../tw_hit_value.hpp"
#include "./shine.hpp"

namespace tw_rt_pt {

class HitsTest : private ShineTest {
 public:
  HitsTest(Gpu* gpu, const std::string& repository, const std::string& include) : ShineTest(gpu, repository, include, 1) {}

  void Run() {
    if (!Tables()) return Check(false, "Hits: the cube");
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
    Judge(stone, "MUTANT_SLOT_FIRST_MIRROR", true);
    Record(gilded);
    Record(gilded, "MUTANT_SLOT_RECORD_BARE");
    EndsAtItsLastHit();
  }

 private:
  struct Wall {
    std::string name;
    float base = 0.f;  // whole
    float diffuse = 0.f;
    float f0 = 0.f;
    float roughness = 0.f;
    double turned = 0.;  // degrees its shading normal looks up from the triangle's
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
    if (!mutant.empty()) picture->module_defines.push_back(mutant);
    const std::array<float, 3> normal = wall.Normal();
    picture->hits_room = BytesOf(std::array<float, 7>{normal[0], normal[1], normal[2], wall.base, wall.diffuse, wall.f0, wall.roughness});
    picture->added = {{"environment", {.resource = environment_.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}, {"reflect_lobe_weight", {.resource = lobe_weight_.Get(), .format = DXGI_FORMAT_R16_UNORM}}};
    return picture->CreateWallAhead();
  }
  // The mirrors' planes, with what stands at a mirror's pixel (pt_psr_picture).
  std::map<std::string, ComPtr<ID3D12Resource>> BindPlanes(Picture* picture) const {
    std::map<std::string, ComPtr<ID3D12Resource>> planes = BindMirrorPlanes(picture);
    planes["pt_psr_picture"] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    picture->added["pt_psr_picture"] = {.resource = planes["pt_psr_picture"].Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
    return planes;
  }
  static bool RunFrames(const Case& at, uint32_t index, Chain* chain) {
    Set(at, chain);
    chain->Restart(index);
    for (uint32_t number = 0; number < FRAMES; ++number) {
      if (!chain->WholeFrame(CameraAt(number))) return false;
    }
    return true;
  }

  // What the wall sends back along the mirrored view, `way` from the eye's mirror up to the wall.
  static double Sent(const Wall& wall, const Vector& way) {
    tw_hit::Hit hit = {.base = {wall.diffuse, wall.diffuse, wall.diffuse}, .with_shine = true, .roughness = wall.roughness, .f0 = {wall.f0, wall.f0, wall.f0}};
    hit.view = tw_hit::Scaled(tw_hit::Unit(way), -1.);
    hit.face = {0., 0., -1.};
    const std::array<float, 3> drawn = wall.Normal();
    // Where the view's mirror goes into the wall: the normal between the drawn one and the wall's whose mirror just clears it (LobeNormalOf's rule).
    const auto between = [&](double share) { return tw_hit::Unit({share * drawn[0], share * drawn[1], -1. + (share * (drawn[2] + 1.))}); };
    const double height = tw_hit::Dot(hit.view, hit.face);
    const auto clears = [&](const Vector& normal) { return (2. * tw_hit::Dot(normal, hit.view) * tw_hit::Dot(normal, hit.face)) - height >= std::min(0.98 * height, 0.01); };
    double low = 0.;
    double high = clears(between(1.)) ? 0. : 1.;
    for (int halving = 0; halving < 40 && high > 0.; ++halving) ((clears(between((low + high) / 2.))) ? low : high) = (low + high) / 2.;
    hit.normal = between(high == 0. ? 1. : low);
    const tw_hit::Around frame(hit.normal);
    // The sky above the horizon alone: 1 for the matte part, 2 for the shine.
    constexpr int STEPS = 160;
    double light = 0.;
    for (int row = 0; row < STEPS; ++row) {
      const double cosine = (row + 0.5) / STEPS;
      const double sine = std::sqrt(1. - (cosine * cosine));
      for (int column = 0; column < 2 * STEPS; ++column) {
        const double angle = (column + 0.5) * tw_hit::PI / STEPS;
        const Vector direction = tw_hit::Sum(tw_hit::Sum(tw_hit::Scaled(frame.tangent, sine * std::cos(angle)), tw_hit::Scaled(frame.bitangent, sine * std::sin(angle))), tw_hit::Scaled(frame.axis, cosine));
        if (direction[1] > 0.) light += (2. * hit.Value(direction)) - hit.Matte(direction);
      }
    }
    light *= 2. * tw_hit::PI / (2. * STEPS * STEPS);
    if (hit.Mirror()) {
      const Vector mirrored = tw_hit::Sum(tw_hit::Scaled(hit.normal, 2. * tw_hit::Dot(hit.normal, hit.view)), tw_hit::Scaled(hit.view, -1.));
      if (mirrored[1] > 0.) light += 2. * tw_hit::Hit::Luminance(hit.Fresnel(tw_hit::Dot(hit.normal, hit.view)));
    }
    return light;
  }

  // The way of the eye's mirror from a pixel of the tile.
  static Vector WayUp(const Row4& position, const Row4& eye) { return {double{position[0]} - eye[0], double{eye[1]} - position[1], double{position[2]} - eye[2]}; }

  void Judge(const Wall& wall, const std::string& mutant = "", bool matched = false) const {
    const std::string title = std::format("Hits, {}{}", wall.name, matched ? ", matched neighbours, the mirrors' records on" : "");
    Picture picture(gpu_, repository_, include_);
    if (!Fill(&picture, wall, mutant)) return Check(false, title + ": the scene");
    const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindPlanes(&picture);
    double expected = 0.;
    std::vector<size_t> pixels;
    std::vector<double> lights;
    const uint32_t most = mutant.empty() ? 640 : 48;
    for (uint32_t seed = 0; seed < most; ++seed) {
      Chain chain(&picture);
      if (!RunFrames({.name = wall.name, .psr = matched, .matched = matched}, first_index_ + (seed * 8), &chain)) return Check(false, title + ": the passes");
      if (seed == 0) {
        const std::vector<Row4> positions = picture.Positions();
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (RegionOf(positions[pixel]) != MIRROR) continue;
          pixels.push_back(pixel);
          expected += Sent(wall, WayUp(positions[pixel], chain.Now().eye));
        }
        if (pixels.size() < 200) return Check(false, std::format("{}: {} mirror pixels", title, pixels.size()));
      }
      const std::vector<Row4> reflection = picture.Reflection();
      double light = 0.;
      for (const size_t pixel : pixels) light += reflection[pixel][1];
      lights.push_back(light / expected);
      if (lights.size() >= 16 && lights.size() % 16 == 0 && MeanOf(lights).error <= LIMIT / 3.) break;
    }
    const Mean mean = MeanOf(lights);
    const std::string text = std::format("{}: {:.4f} of the right light {:.4f} +- {:.4f} (limit {}; {} pixels, {} times)", title, mean.value, expected / static_cast<double>(pixels.size()), mean.error, LIMIT, pixels.size(), lights.size());
    if (mutant.empty()) return Check(std::abs(mean.value - 1.) <= LIMIT && mean.error * 3. <= LIMIT, text);
    Check(std::abs(mean.value - 1.) > LIMIT + (3. * mean.error), std::format("{} is seen: {}", mutant, text));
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
    const auto red = static_cast<uint32_t>((wall.diffuse * 2047.f) + 0.5f);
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
    Check(mirrors >= 200 && off[2] * 10 >= mirrors, std::format("{} is seen: {}", mutant, text));
  }

  // A path that is drawn again to the sky it ended at and meets a surface there ends at that hit, unread: all that the frames leave (the
  // light, the distances, the stored paths, the mirrors' records) are the bytes of the kernels that read it and went on
  // (CONTROL_LAST_HIT_READ), both in strict order. The wall leans over the ground by 20 degrees: a mirrored view that climbs by more than 40
  // leaves it into the sky, a flatter one into the ground, and both lie in one tile. Its last frame has no history and four neighbours, so
  // that a record may come from another neighbour than the path. In the closed room every surface shines: no last hit may be left out there.
  // Planted faults: the last hit's light counted (without such hits in the test nothing would change), the replays that are joined from
  // their last hit ended too, the mirror's record made of a material that was not read, the furnace's light left out.
  void EndsAtItsLastHit() const {
    const Wall glossy = {.name = "a glossy wall that leans over the ground", .base = 0.8f, .diffuse = 0.3f, .f0 = 0.5f, .roughness = 0.05f, .turned = -20.};
    const Wall polished = {.name = "a polished wall that leans over the ground", .base = 0.8f, .diffuse = 0.3f, .f0 = 0.5f, .turned = -20.};
    const auto left_by = [&](const Wall* wall, const std::string& define) {
      std::vector<uint8_t> bytes;
      const auto keep = [&](const auto& values) {
        const auto* first = reinterpret_cast<const uint8_t*>(values.data());
        bytes.insert(bytes.end(), first, first + (values.size() * sizeof(values[0])));
      };
      const Case at = {.name = "the last hit", .room = wall == nullptr, .mutant = define, .psr = true};
      Picture picture(gpu_, repository_, include_);
      if (!((wall != nullptr) ? Fill(&picture, *wall, define) : ShineTest::Fill(&picture, at))) return std::vector<uint8_t>{};
      picture.module_defines.emplace_back(STRICT_DEFINE);
      const std::map<std::string, ComPtr<ID3D12Resource>> planes = BindPlanes(&picture);
      for (const PtArm arm : {PtArm::UNBIASED, PtArm::SHIPPED}) {
        Chain chain(&picture);
        Set(at, &chain);
        chain.frame.arm = arm;
        chain.Restart(first_index_);
        for (uint32_t number = 0; number < 2 * FRAMES; ++number) {
          if (number + 1 == 2 * FRAMES) {
            chain.frame.history = false;
            chain.change = [](PtConstants* constants) { constants->restirPT.spatialResampling.numSpatialSamples = 4; };
          }
          if (!chain.WholeFrame(CameraAt(number % FRAMES))) return std::vector<uint8_t>{};
          keep(picture.Bounce());
          keep(picture.Reflection());
          keep(picture.HitDistance());
          for (const uint32_t slot : {0u, 1u, 2u}) keep(picture.Reservoirs(slot));
          for (const auto& [name, plane] : planes) keep(gpu_->ReadTexture<uint8_t>(plane.Get(), (name == "pt_psr_albedo" || name == "pt_psr_specular" || name == "pt_psr_depth") ? 4 : (name == "pt_psr_picture") ? 8 : 16));
        }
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
