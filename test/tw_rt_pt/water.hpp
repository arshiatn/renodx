/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The unified mode's water (rt_pt_water.hlsl) on the small picture: a strip of the ground has the water's mark over a bed with colours of
// its own, F0 0.02 on its left half and 0.15 on its right. What it mirrors is judged against
//  - the same pixels as polished metal through the module's own first and last pass (shine.hpp proved those), three lamps in a closed room;
//  - open ground's one sky, 2 from everywhere, a pixel at a time, with the four planes: the game's share of the mirrored light and the
//    water's own specular albedo in doubles, under waves' normals, down to 3 degrees, and the sky's light on its way to the matte guide
//    (RTXPT's stable radiance: the share on it, squeezed by the brightest channel, its root) with its mark;
//  - the game's fog in doubles, the same paths with and without it;
//  - a sky of three strengths with grass over the left half: each channel its own, none for the one below 0, and the grass hides nothing;
//  - part water_smoke: a card of smoke or a flame on the mirrored ray in doubles, before a wall, the open sky (the guide: the sky behind it alone)
//    and in the fog, by the word that the helper's own lines give the pass (run.ps1 cuts them out of rt_d3d12.hpp), with the wiring's and the
//    formula's planted faults; without the smoke's boxes every byte is the pass's without its lines.
// A Range of 3 m, nearer than every wall, takes nothing out of the water (MUTANT_MIRROR_PLAYER_RANGE: the mirrored ray ends there too).
// The land keeps every byte of the passes before. Planted faults: Schlick's share and no fog (the formulas), the sky with a layer's
// colours, without any, and with the share left out (the wiring), the land lit too, no guard against what is no light, and the paths' torches missing in the words the pass runs with or the land's word for
// grass left in them (the wiring).
// The part `forms` (BothForms): the pass as the helper runs it, NVIDIA's ray generation shader, against the same file as a compute shader (forms.hpp).

#pragma once

#include <algorithm>
#include <array>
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
#include "../tw_smoke_scene.hpp"
#include "./check.hpp"
#include "./forms.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./temporal.hpp"
#include "helper_water_words.hpp"  // run.ps1's

namespace tw_rt_pt {

class WaterTest {
 public:
  WaterTest(Gpu* gpu, std::string repository, std::string include) : gpu_(gpu), repository_(std::move(repository)), include_(std::move(include)) {}

  // `part`: water, water_smoke or forms.
  void Run(const std::string& part) {
    environment_ = gpu_->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    three_strengths_ = gpu_->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    const std::vector<std::array<uint16_t, 4>> twos(16, {0x4000, 0x4000, 0x4000, 0x3C00});
    const std::vector<std::array<uint16_t, 4>> strengths(16, {0x4000, 0xB400, 0x4400, 0x3C00});  // 2, -0.25, 4
    for (uint32_t side = 0; side < 6; ++side) {
      gpu_->Fill(environment_.Get(), side, twos.data(), 8);
      gpu_->Fill(three_strengths_.Get(), side, strengths.data(), 8);
    }
    namespace table = twattila::dlaa_helper::lobe_weight;
    lobe_weight_ = gpu_->Texture(table::SIZE, table::SIZE, DXGI_FORMAT_R16_UNORM);
    gpu_->Fill(lobe_weight_.Get(), 0, table::TEXELS.data(), 2);
    if (!gpu_->Execute()) return Check(false, "Water: the cube");
    if (part == "water_smoke") return ThroughTheSmoke();
    if (part == "forms") return BothForms();
    KnownShares();
    AsPolishedMetal("");
    AsPolishedMetal("no torches");
    for (const std::string mutant : {"", "MUTANT_WATER_SCHLICK", "MUTANT_WATER_SKY_COLOURED", "MUTANT_WATER_SKY_BARE", "MUTANT_WATER_SKY_WHOLE"}) UnderTheSky(mutant);
    InTheRoom("");
    InTheRoom("MUTANT_WATER_EVERYWHERE");
    InTheRoom("MUTANT_PSR_OWN_COLOUR");
    InTheRoom("", SHORT_RANGE);
    InTheRoom(PLAYER_RANGE, SHORT_RANGE);
    ThroughTheFog("");
    ThroughTheFog("MUTANT_WATER_NO_FOG");
    for (const std::string fault : {"", "MUTANT_WATER_NO_GUARD", GRASS_ASKED}) UnderGrass(fault);
  }

 private:
  using Vector = std::array<double, 3>;
  using Planes = std::map<std::string, ComPtr<ID3D12Resource>>;
  static constexpr double LIMIT = 0.01;
  static constexpr double WATER_ROUGHNESS = 0.0300061;
  static constexpr uint32_t FIRST_INDEX = 700'000;
  static constexpr const char* GRASS_ASKED = "the land's word for grass";
  static constexpr const char* PLAYER_RANGE = "MUTANT_MIRROR_PLAYER_RANGE";
  static constexpr float SHORT_RANGE = 3.f;  // the nearest wall is 4.5 m from the strip

  static double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
  static Vector Of(const Row4& row) { return {row[0], row[1], row[2]}; }
  static Vector ViewFrom(const Row4& position, const Row4& eye) {
    Vector view;
    for (size_t axis = 0; axis < 3; ++axis) view[axis] = double{eye[axis]} - position[axis];
    const double length = std::sqrt(Dot(view, view));
    for (double& part : view) part /= length;
    return view;
  }

  // The game's share of the mirrored light: its water shaders' own Fresnel, at the gloss and colour they write.
  static double ShareOf(double f0, double n_dot_v) { return f0 + ((1. - f0) * std::sqrt(std::cos(1.53938 * 0.88)) * std::pow(std::max(1. - (2. * n_dot_v * n_dot_v), 0.), 10.)); }
  // Ray Reconstruction's specular albedo: EnvBRDFApprox2 (Ray Tracing Gems, chapter 32), written again.
  static double SpecularAlbedoOf(double f0, double roughness, double n_dot_v) {
    const double a = roughness * roughness;
    const double c = std::abs(n_dot_v);
    const auto row = [&](double x, double y, double z) { return x + (y * a) + (z * a * a * a); };
    const double c3 = c * c * c;
    const double bias = ((0.99044 + (1.29678 * a)) - (c * (1.28514 + (0.755907 * a)))) / (row(1., 20.3225, 121.563) + (c * row(2.92338, -27.0302, 626.13)) + (c3 * row(59.4188, 222.592, 316.627)));
    const double scale = ((0.0365463 + (9.0632 * a)) + (c * (3.32707 - (9.04756 * a)))) / (row(1., 9.04401, 5.56589) + (c * c * row(3.59685, -16.3174, 19.7886)) + (c3 * row(-1.36772, 9.22949, -20.2123)));
    return std::clamp((f0 * std::max(scale, 0.)) + std::max(bias * std::clamp(f0 * 50., 0., 1.), 0.), 0., 1.);
  }

  // Whether `packed` is what RTXPT makes of a noise-free light on the way to the matte guide (DenoisingGuidesBaker.hlsl:355,
  // Utils.hlsli:97-102): the root of light x share / (1 + the brightest of the three). Within the share's own limit and one step of 10 bits.
  static bool IsStable(uint32_t packed, double share, const Vector& light) {
    const double most = share * std::ranges::max(light);
    const Vector colour = ColourOf(packed);
    for (size_t part = 0; part < 3; ++part) {
      const double right = std::sqrt(share * light[part] / (most + 1.));
      if (std::abs(colour[part] - right) > (LIMIT * right) + (1. / 1023.)) return false;
    }
    return true;
  }

  // The numbers the step was ruled with.
  static void KnownShares() {
    double worst = 0.;
    constexpr std::array<std::array<double, 4>, 2> KNOWN = {{{0.452, 0.391, 0.217, 0.082}, {0.524, 0.472, 0.321, 0.204}}};
    constexpr std::array<double, 4> COSINES = {0.05, 0.1, 0.2, 0.3};
    for (size_t kind = 0; kind < 2; ++kind) {
      for (size_t at = 0; at < 4; ++at) worst = std::max(worst, std::abs(ShareOf(kind == 0 ? 0.02 : 0.15, COSINES[at]) - KNOWN[kind][at]));
    }
    Check(worst <= 0.0006, std::format("Water, the test's own share of the mirrored light: at most {:.4f} off the ruled numbers", worst));
  }

  struct Scene {
    bool room = false;
    bool metal = false;  // the strip a polished metal, for the module's own passes
    bool black_bed = false;  // as the metal, for the paths' second bounce sees either's colour
    bool waves = false;  // the G-buffer's normals tilted by up to 17 degrees
    bool grass = false;  // over the left half, and the sky of three strengths
    std::string mutant;
  };
  bool Fill(Picture* picture, const Scene& at, Planes* planes) const {
    picture->sun_up = false;
    picture->lamps_lit = at.room;
    picture->sky_cube = std::array<float, 6>{1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
    picture->more_defines = {at.metal ? "PICTURE_WATER=0" : (at.black_bed ? "PICTURE_WATER=1" : "PICTURE_WATER=2")};
    if (!at.waves) {
      picture->more_defines.emplace_back("PICTURE_FLAT");
    }
    if (!at.mutant.empty()) {
      picture->module_defines.push_back(at.mutant);
    }
    picture->added = {{"environment", {.resource = (at.grass ? three_strengths_ : environment_).Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}, {"reflect_lobe_weight", {.resource = lobe_weight_.Get(), .format = DXGI_FORMAT_R16_UNORM}}};
    for (const auto& [name, format] : {std::pair{"pt_psr_motion", DXGI_FORMAT_R32G32B32A32_FLOAT}, std::pair{"pt_psr_normal", DXGI_FORMAT_R32G32B32A32_FLOAT},
                                       std::pair{"pt_psr_albedo", DXGI_FORMAT_R32_UINT}, std::pair{"pt_psr_specular", DXGI_FORMAT_R32_UINT}, std::pair{"pt_psr_depth", DXGI_FORMAT_R32_FLOAT},
                                       std::pair{"specular_occlusion", DXGI_FORMAT_R8_UNORM}, std::pair{"specular_open", DXGI_FORMAT_R16_FLOAT}}) {
      (*planes)[name] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, format);
      picture->added[name] = {.resource = planes->at(name).Get(), .format = format};
    }
    return at.room ? picture->CreateRoom() : picture->CreateUnderSky(at.grass ? SkyScene::GRASS : SkyScene::OPEN);
  }
  static void Set(const Scene& at, Chain* chain) {
    twattila::dlaa_helper::SetPtQuality(twattila::dlaa_helper::PtQuality::MEDIUM, 1, &chain->frame);
    chain->frame.lobes = true;
    chain->frame.shine_whole = true;
    chain->frame.psr = true;
    chain->frame.sky_first = !at.room;
    chain->frame.arm = PtArm::INITIAL_ONLY;
    chain->even_hits = true;
  }
  // The water's pass with the host's own constants for it. `grass_asked`, a planted fault: the frame's word for grass left in them.
  static bool Pass(Chain* chain, bool grass_asked = false) {
    using namespace twattila::dlaa_helper;
    chain->change = [grass_asked](PtConstants* constants) {
      const uint32_t kept = grass_asked ? (constants->flags & PT_SKY_FIRST) : 0u;
      *constants = PtWaterConstants(*constants);
      constants->flags |= kept;
    };
    const bool ran = chain->Pass("rt_pt_water.hlsl", {});
    chain->change = nullptr;
    return ran;
  }

  // 0: no water; 1 and 2: the strip's two halves.
  static uint32_t HalfOf(const Row4& position) {
    if (position[3] <= 0.f || std::abs(position[1]) >= 0.001f || std::abs(position[0]) >= 3.25f || position[2] < 0.3f || position[2] >= 5.5f) return 0;
    return position[0] < 0.f ? 1 : 2;
  }

  // `fault`: the paths' torches missing in the words the water runs with.
  void AsPolishedMetal(const std::string& fault) const {
    const PictureCamera camera = PictureCameraAt({0., 3., 0.}, 0., -1.0);
    const uint32_t most = fault.empty() ? 4096 : 16;
    // Four tiles of the strip and the whole of it: an arm's light by its seeds.
    constexpr size_t TILES = 5;
    std::array<std::array<std::vector<double>, TILES>, 2> light;
    std::array<size_t, TILES> pixels = {};
    uint32_t seeds = 0;
    std::array<Planes, 2> planes;
    Picture water(gpu_, repository_, include_);
    Picture metal(gpu_, repository_, include_);
    if (!Fill(&water, {.room = true, .black_bed = true}, &planes[0]) || !Fill(&metal, {.room = true, .metal = true}, &planes[1])) return Check(false, "Water as polished metal: the scene");
    std::vector<uint32_t> tile(PICTURE_PIXELS, TILES);
    while (seeds < most) {
      for (const bool polished : {false, true}) {
        Picture& picture = polished ? metal : water;
        Chain chain(&picture);
        Set({.room = true}, &chain);
        chain.Restart(FIRST_INDEX + (seeds * 2));
        if (!chain.WholeFrame(camera)) return Check(false, "Water as polished metal: the passes");
        if (!polished) {
          water.lamps_lit = fault.empty();
          if (!Pass(&chain)) return Check(false, "Water as polished metal: the pass");
          water.lamps_lit = true;
        }
        if (seeds == 0 && !polished) {
          const std::vector<Row4> positions = picture.Positions();
          for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
            const uint32_t half = HalfOf(positions[pixel]);
            if (half == 0) continue;
            tile[pixel] = ((half - 1) * 2) + (positions[pixel][2] >= 2.5f ? 1 : 0);
            ++pixels[tile[pixel]];
            ++pixels[TILES - 1];
          }
        }
        std::array<double, TILES> sums = {};
        const std::vector<Row4> reflection = picture.Reflection();
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (tile[pixel] == TILES) continue;
          sums[tile[pixel]] += reflection[pixel][1];
          sums[TILES - 1] += reflection[pixel][1];
        }
        for (size_t at = 0; at < TILES; ++at) light[polished ? 1 : 0][at].push_back(sums[at]);
      }
      ++seeds;
      const auto settled = [&](size_t at) { return std::hypot(MeanOf(light[0][at]).error, MeanOf(light[1][at]).error) <= LIMIT / 3. * MeanOf(light[1][at]).value; };
      if (fault.empty() && seeds >= 64 && seeds % 32 == 0 && settled(0) && settled(1) && settled(2) && settled(3)) break;
    }
    size_t seen = 0;
    for (size_t at = 0; at < TILES; ++at) {
      const Mean of_water = MeanOf(light[0][at]);
      const Mean of_metal = MeanOf(light[1][at]);
      const double share = of_water.value / of_metal.value;
      const double error = std::hypot(of_water.error, of_metal.error) / of_metal.value;
      const std::string text = std::format("Water as polished metal, {}: its light is {:.4f} of the metal's +- {:.4f} (limit {}; {} pixels, {} times)", at + 1 == TILES ? "the whole strip" : std::format("tile {}", at), share, error, LIMIT, pixels[at], seeds);
      if (fault.empty()) {
        Check(pixels[at] >= 500 && of_metal.value > 0. && std::abs(share - 1.) <= LIMIT && error * 3. <= LIMIT, text);
      } else {
        std::printf("     %s: %s\n", fault.c_str(), text.c_str());
        seen += (share < 0.97) ? 1 : 0;
      }
    }
    if (!fault.empty()) Check(seen == TILES, std::format("planted fault, {}: seen in {} of {} places", fault, seen, TILES));
  }

  // Steeply and at 3 to 20 degrees.
  void UnderTheSky(const std::string& mutant) const {
    for (const bool low : {false, true}) {
      Picture picture(gpu_, repository_, include_);
      Planes planes;
      const std::string title = std::format("{}Water under the sky, {}: ", mutant.empty() ? "" : mutant + ": ", low ? "flat angles" : "from above");
      if (!Fill(&picture, {.waves = true, .mutant = mutant}, &planes)) return Check(false, title + "the scene");
      Chain chain(&picture);
      Set({}, &chain);
      chain.Restart(FIRST_INDEX);
      if (!chain.WholeFrame(low ? PictureCameraAt({0., 0.4, 0.}, 0., -0.1) : PictureCameraAt({0., 3., 0.}, 0., -1.0)) || !Pass(&chain)) return Check(false, title + "the passes");
      const std::vector<Row4> positions = picture.Positions();
      const std::vector<Row4> normals = picture.Normals();
      const std::vector<std::array<uint8_t, 4>> strength = picture.SpecularF0();
      const std::vector<Row4> reflection = picture.Reflection();
      const std::vector<float> distances = picture.HitDistance();
      const std::vector<Row4> motions = gpu_->ReadTexture<Row4>(planes.at("pt_psr_motion").Get(), 16);
      const std::vector<Row4> waters = gpu_->ReadTexture<Row4>(planes.at("pt_psr_normal").Get(), 16);
      const std::vector<uint32_t> albedos = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_albedo").Get(), 4);
      const std::vector<uint32_t> speculars = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_specular").Get(), 4);
      const auto stamp = static_cast<float>((chain.frame.index & 0x7FFFFFu) + 1u);
      size_t pixels = 0;
      std::array<size_t, 5> off = {};  // light, distance, share, the water's own colour, what is seen
      std::array<double, 2> worst = {};
      double least = 1.;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        if (HalfOf(positions[pixel]) == 0) continue;
        ++pixels;
        const double n_dot_v = Dot(Of(normals[pixel]), ViewFrom(positions[pixel], chain.Now().eye));
        least = std::min(least, std::abs(n_dot_v));
        const double f0 = std::pow(strength[pixel][0] / 255., 2.2);
        off[0] += (std::abs(reflection[pixel][1] - 2.f) <= 0.005f && reflection[pixel][3] == 1.f) ? 0 : 1;
        off[1] += (distances[pixel] == 65504.f) ? 0 : 1;
        const double share = std::abs((motions[pixel][0] / ShareOf(f0, n_dot_v)) - 1.);
        worst[0] = std::max(worst[0], share);
        off[2] += (share <= LIMIT && motions[pixel][1] == 1.f && motions[pixel][2] == 0.f && motions[pixel][3] == -stamp) ? 0 : 1;
        const double own = std::abs(waters[pixel][1] - SpecularAlbedoOf(f0, WATER_ROUGHNESS, n_dot_v));
        worst[1] = std::max(worst[1], own);
        off[3] += (own <= LIMIT * SpecularAlbedoOf(f0, WATER_ROUGHNESS, n_dot_v) && waters[pixel][0] == waters[pixel][1] && waters[pixel][2] == waters[pixel][1]) ? 0 : 1;
        off[4] += (waters[pixel][3] == 0.f && IsStable(albedos[pixel], ShareOf(f0, n_dot_v), {2., 2., 2.}) && speculars[pixel] == 0u) ? 0 : 1;
      }
      const std::string text = std::format("{}{} pixels, n.v from {:.3f}; off: light {}, distance {}, the share {} (at most {:.1e} of itself), the water's own colour {} (at most {:.1e}), the sky's colours {}", title, pixels, least, off[0], off[1], off[2], worst[0], off[3], worst[1], off[4]);
      if (mutant.empty()) {
        Check(pixels >= 1000 && std::ranges::all_of(off, [](size_t count) { return count == 0; }), text);
      } else {
        const size_t place = (mutant == "MUTANT_WATER_SCHLICK") ? 2 : 4;
        Check(off[place] * 2 >= pixels && pixels >= 1000, text + (place == 2 ? ": seen in the share" : ": seen in the colours"));
      }
    }
  }

  // What the pass leaves a pixel: the light, the hit's distance and the planes for rr_psr.hlsl.
  struct Shown {
    std::vector<Row4> reflection, motion, normal;
    std::vector<float> distance;
    std::vector<uint32_t> albedo, specular;
  };
  Shown Look(Picture* picture, const Planes& planes) const {
    return {.reflection = picture->Reflection(), .motion = gpu_->ReadTexture<Row4>(planes.at("pt_psr_motion").Get(), 16), .normal = gpu_->ReadTexture<Row4>(planes.at("pt_psr_normal").Get(), 16),
            .distance = picture->HitDistance(), .albedo = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_albedo").Get(), 4), .specular = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_specular").Get(), 4)};
  }
  static bool SameBytes(const Shown& one, const Shown& other) {
    const auto same = [](const auto& a, const auto& b) { return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0; };
    return same(one.reflection, other.reflection) && same(one.motion, other.motion) && same(one.normal, other.normal) && same(one.distance, other.distance) && same(one.albedo, other.albedo) && same(one.specular, other.specular);
  }

  // The compute shader's pictures and the ray generation shader's in a room under waves: bit for bit with every sum as written; as they ship no
  // pixel in a thousand of the water by more than 0.1 % of its light. Planted fault: the ray generation entry one pixel off.
  void BothForms() const {
    for (const bool strict : {true, false}) {
      std::optional<Shown> compute;
      for (const std::string form : {"the compute shader", "the ray generation shader", "planted fault, the ray generation shader at its neighbour's pixel"}) {
        const std::string title = std::format("Both forms of the water's pass{}, {}: ", strict ? ", every sum as written" : "", form);
        Picture picture(gpu_, repository_, include_);
        Planes planes;
        picture.hit_colour = EVEN_MEAN;
        picture.compute_form = !compute;
        const bool planted = form.starts_with("planted");
        if (planted) {
          picture.changes = {NextPixel("rt_pt_water.hlsl")};
        }
        if (!Fill(&picture, {.room = true, .waves = true, .mutant = strict ? STRICT_DEFINE : ""}, &planes)) return Check(false, title + "the scene");
        Chain chain(&picture);
        Set({.room = true}, &chain);
        chain.Restart(FIRST_INDEX);
        if (!chain.WholeFrame(PictureCameraAt({0., 3., 0.}, 0., -1.0)) || !Pass(&chain)) return Check(false, title + "the passes");
        const Shown now = Look(&picture, planes);
        if (!compute) {
          compute = now;
          continue;
        }
        const std::vector<Row4> positions = picture.Positions();
        size_t water = 0;
        size_t apart = 0;
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (HalfOf(positions[pixel]) == 0) continue;
          ++water;
          apart += (std::abs(double{compute->reflection[pixel][1]} - now.reflection[pixel][1]) > 1e-3 * compute->reflection[pixel][1]) ? 1 : 0;
        }
        const bool same = strict ? SameBytes(*compute, now) : (apart * 1000 <= water);
        Check(water >= 1000 && same != planted, std::format("{}{} of {} pixels of the water part from the compute shader's by more than 0.1 % of their light; every byte the same: {}", title, apart, water, SameBytes(*compute, now) ? "yes" : "no"));
      }
    }
  }

  // What a flat water shows of the room: the wall's place, its colour, no shine of its own; and the land beside it, byte by byte.
  // `range`: the player's, how far the paths' light travels.
  void InTheRoom(const std::string& mutant, float range = RTXDI_MAX_FLOAT32) const {
    Picture picture(gpu_, repository_, include_);
    Planes planes;
    picture.hit_colour = EVEN_MEAN;
    const std::string title = std::format("{}Water in a room{}: ", mutant.empty() ? "" : mutant + ": ", range == SHORT_RANGE ? ", Range 3 m" : "");
    if (!Fill(&picture, {.room = true, .mutant = mutant}, &planes)) return Check(false, title + "the scene");
    Chain chain(&picture);
    Set({.room = true}, &chain);
    chain.frame.reach = range;
    chain.Restart(FIRST_INDEX);
    if (!chain.WholeFrame(PictureCameraAt({0., 3., 0.}, 0., -1.0))) return Check(false, title + "the passes");
    std::array<Shown, 2> left;
    for (const bool after : {false, true}) {
      if (after && !Pass(&chain)) return Check(false, title + "the pass");
      left[after ? 1 : 0] = Look(&picture, planes);
    }
    const std::vector<Row4> positions = picture.Positions();
    const auto stamp = static_cast<float>((chain.frame.index & 0x7FFFFFu) + 1u);
    size_t land = 0;
    size_t changed = 0;
    size_t water = 0;
    std::array<size_t, 3> off = {};  // the way, the colour, the rest
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const auto& [before, now] = left;
      if (HalfOf(positions[pixel]) == 0) {
        ++land;
        changed += (std::memcmp(&before.reflection[pixel], &now.reflection[pixel], sizeof(Row4)) == 0 && std::memcmp(&before.motion[pixel], &now.motion[pixel], sizeof(Row4)) == 0
                    && std::memcmp(&before.normal[pixel], &now.normal[pixel], sizeof(Row4)) == 0 && before.distance[pixel] == now.distance[pixel] && before.albedo[pixel] == now.albedo[pixel]
                    && before.specular[pixel] == now.specular[pixel])
                       ? 0
                       : 1;
        continue;
      }
      ++water;
      const double way = WayOf(positions[pixel], chain.Now().eye);
      off[0] += (std::abs((now.distance[pixel] / way) - 1.) <= LIMIT) ? 0 : 1;
      off[1] += IsRoomColour(now.albedo[pixel]) ? 0 : 1;
      off[2] += (now.motion[pixel][3] == -stamp && now.motion[pixel][1] == 0.f && now.normal[pixel][3] == 1.f && now.specular[pixel] == 0u) ? 0 : 1;
    }
    Check(mutant != "MUTANT_WATER_EVERYWHERE" ? (land >= 5000 && changed == 0) : changed >= 5000, std::format("{}{} of {} pixels of the land changed", title, changed, land));
    if (mutant == PLAYER_RANGE) {
      Check(water >= 1000 && off[0] == water, std::format("{}{} of {} pixels do not show the wall: seen", title, off[0], water));
    } else if (mutant == "MUTANT_PSR_OWN_COLOUR") {  // the water's, none
      Check(water >= 1000 && off[1] == water, std::format("{}{} of {} pixels without the wall's colour: seen", title, off[1], water));
    } else if (mutant.empty()) {
      Check(water >= 1000 && off[0] == 0 && off[1] * 1000 <= water && off[2] == 0, std::format("{}{} pixels; off: the way to the wall {}, its colour {}, the stamp or the wall's roughness {}", title, water, off[0], off[1], off[2]));
    }
  }
  // From a level mirror on the room's floor up along the eye's mirrored way to the ceiling or a wall (Picture::CreateRoom).
  static double WayOf(const Row4& from, const Row4& eye) {
    const Vector way = {double{from[0]} - eye[0], double{eye[1]} - from[1], double{from[2]} - eye[2]};
    return std::sqrt(Dot(way, way)) * std::min({6. / way[1], (way[0] > 0. ? 8. - from[0] : -8. - from[0]) / way[0], (10. - from[2]) / way[2]});
  }

  // The game's fog (EVEN_FOG) on the way to the wall: of the same paths without it, by the way's length.
  // The sky's light has none.
  void ThroughTheFog(const std::string& mutant) const {
    const std::string title = std::format("{}Water through the fog", mutant.empty() ? "" : mutant + ": ");
    for (const bool room : {true, false}) {
      Picture picture(gpu_, repository_, include_);
      Planes planes;
      if (!Fill(&picture, {.room = room, .mutant = mutant}, &planes)) return Check(false, title + ": the scene");
      std::array<std::vector<Row4>, 2> light;
      std::vector<Row4> positions;
      Row4 eye = {};
      for (const bool fog : {false, true}) {
        Chain chain(&picture);
        Set({.room = room}, &chain);
        chain.Restart(FIRST_INDEX);
        if (!chain.WholeFrame(PictureCameraAt({0., 3., 0.}, 0., -1.0))) return Check(false, title + ": the passes");
        if (fog) picture.leg_fog = EVEN_FOG;
        if (!Pass(&chain)) return Check(false, title + ": the pass");
        light[fog ? 1 : 0] = picture.Reflection();
        positions = picture.Positions();
        eye = chain.Now().eye;
      }
      size_t pixels = 0;
      size_t off = 0;
      double worst = 0.;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        if (HalfOf(positions[pixel]) == 0) continue;
        ++pixels;
        const double left = room ? std::exp(-FOG_DENSITY * WayOf(positions[pixel], eye)) : 1.;
        const double expected = (light[0][pixel][1] * left) + (FOG_SOURCE * (1. - left));
        const double wrong = std::abs((light[1][pixel][1] / expected) - 1.);
        worst = std::max(worst, wrong);
        off += (wrong <= LIMIT) ? 0 : 1;
      }
      const std::string text = std::format("{}, {}: {} of {} pixels more than 1 % off (the worst {:.1e})", title, room ? "a wall in it" : "the open sky", off, pixels, worst);
      if (mutant.empty()) {
        Check(pixels >= 1000 && off == 0, text);
      } else if (room) {
        Check(off * 2 >= pixels, text + ": seen");
      }
    }
  }

  // The smoke and the fires on the mirrored ray, by cards in one place each: what stands behind one, `light`, comes out as
  // light x (1 - its opacity) + its own light, both through the fog as far as the card (rt_smoke_rays.hlsli SmokeAlong, in doubles).
  struct SmokeCell {
    std::string name;
    bool room = false;  // else the open sky, over waves
    bool fog = false;
    tw_test::SmokeCard card;
  };
  // A planted fault: its lines, the cell that shows it, and whether in the sky's colours for the guide instead of the light.
  struct SmokeFault {
    std::string name;
    size_t cell = 0;
    std::vector<TextChange> changes;
    std::string define;
    bool words = false;  // in the helper's own lines
    bool guide = false;
  };
  enum SmokeCellIndex : size_t { WALL,
                                 SKY,
                                 IN_FOG,
                                 FLAME,
                                 TURNED };
  static constexpr uint32_t SMOKE_STORE_BOXES = 32;  // rt_camera.hlsli
  // rt_leg_fog.hlsli LegFogOf: the light and "known"; no height fog, the density; no clear way; no air; the scale and the strength.
  static constexpr double FOG_DENSITY = 0.05;
  static constexpr double FOG_SOURCE = 0.7;
  static constexpr std::array<Row4, 5> EVEN_FOG = {{{FOG_SOURCE, FOG_SOURCE, FOG_SOURCE, 1.f}, {0.f, 0.f, 0.f, FOG_DENSITY}, {0.f, 0.f, 0.f, 1.f}, {}, {0.f, 0.f, 1.f, 1.f}}};

  static Vector Cross(const Vector& a, const Vector& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
  static Vector Normalized(const Vector& a) {
    const double length = std::sqrt(Dot(a, a));
    return {a[0] / length, a[1] / length, a[2] / length};
  }
  // ../smoke_words.hlsli SmokeRight, for what is not straight above or below.
  static Vector RightOf(const Vector& toward) { return Normalized(Cross(toward, {0., 1., 0.})); }

  // Where the ray mirrored at a pixel meets the card's plane, metres, and how far across the card (1: its edge); a card that turns faces the camera
  // unfolded behind the water, by its square of `card.side`'s length.
  struct Met {
    double along = 0.;
    double across = 2.;
  };
  static Met MeetsCard(const tw_test::SmokeCard& card, const Row4& position, const Row4& normal, const Row4& eye) {
    const auto wide = [](const tw_test::Place& place) { return Vector{place[0], place[1], place[2]}; };
    const auto stepped = [](const Vector& from, const Vector& way, double steps) { return Vector{from[0] + (way[0] * steps), from[1] + (way[1] * steps), from[2] + (way[2] * steps)}; };
    const Vector view = ViewFrom(position, eye);
    const Vector direction = stepped({-view[0], -view[1], -view[2]}, Of(normal), 2. * Dot(view, Of(normal)));
    Vector side = wide(card.side);
    Vector up = wide(card.up);
    if (card.kind == 0) {
      const Vector to_eye = {eye[0] - position[0], eye[1] - position[1], eye[2] - position[2]};
      const Vector viewer = stepped(Of(position), direction, -std::sqrt(Dot(to_eye, to_eye)));
      const Vector toward = Normalized(stepped(viewer, wide(card.middle), -1.));  // from the card
      const double half = std::sqrt(Dot(side, side));
      side = stepped({}, RightOf(toward), half);
      up = stepped({}, Cross(RightOf(toward), toward), half);
    }
    const Vector face = Cross(side, up);
    const Vector to_card = stepped(wide(card.middle), Of(position), -1.);
    const double along = Dot(to_card, face) / Dot(direction, face);
    if (along <= 0.) return {};
    const Vector offset = stepped({-to_card[0], -to_card[1], -to_card[2]}, direction, along);
    return {.along = along, .across = std::max(std::abs(Dot(offset, side) / Dot(side, side)), std::abs(Dot(offset, up) / Dot(up, up)))};
  }

  // The smoke's word as the helper hands it to the water's pass, by its own lines (run.ps1 cuts them out of rt_d3d12.hpp). `left_out`, a planted fault: the
  // line that takes it from the reflections' request, for the paths' own words ask no smoke.
  static uint32_t HostsSmokeStore(bool left_out) {
    static_assert(offsetof(host::PathConstants, smoke_store) == offsetof(PathConstants, smoke_store) && offsetof(host::PathConstants, flags) == offsetof(PathConstants, path_flags));
    constexpr uint32_t PATHS_OWN = 1;
    constexpr uint32_t REFLECTIONS_OWN = 512;
    const host::PathConstants paths = {.flags = PATHS_OWN | host::PATH_LOCAL_LIGHTS, .lights_in_bounce = host::LIGHTS_IN_PATHS | host::LIGHTS_REGIR};
    const host::PathConstants reflections = {.flags = REFLECTIONS_OWN | host::PATH_REFLECT_FOG, .smoke_store = SMOKE_STORE_BOXES};
    const host::PathConstants words = host::WaterWords(paths, reflections, true, true, true, left_out);
    if (!left_out) {
      Check(words.smoke_store == SMOKE_STORE_BOXES && words.flags == (paths.flags | host::PATH_REFLECT_FOG) && words.lights_in_bounce == paths.lights_in_bounce,
            std::format("Water in the smoke, the helper's own words: smoke {} (the reflections' {}), flags {:#x} (the paths' {:#x} and the fog)", words.smoke_store, reflections.smoke_store, words.flags, paths.flags));
    }
    return words.smoke_store;
  }

  void ThroughTheSmoke() const {
    const uint32_t store = HostsSmokeStore(false);
    // Halfway up over the whole strip; and one that turns, a square beside the view's axis, given as it faces the sun.
    const tw_test::SmokeCard over = {.middle = {0.f, 1.5f, 3.f}, .side = {60.f, 0.f, 0.f}, .up = {0.f, 0.f, 60.f}, .opacity = 0.6f, .own_light = 1.f};
    const Vector toward_sun = {0.36, 0.8, 0.48};
    constexpr double HALF = 1.5;
    const Vector right = RightOf(toward_sun);
    const Vector top = Cross(right, toward_sun);
    const auto scaled = [](const Vector& a) { return tw_test::Place{static_cast<float>(a[0] * HALF), static_cast<float>(a[1] * HALF), static_cast<float>(a[2] * HALF)}; };
    tw_test::SmokeCard flame = over;
    flame.opacity = 0.125f;
    flame.own_light = 16.f;
    const tw_test::SmokeCard turned = {.middle = {2.f, 2.5f, 5.f}, .side = scaled(right), .up = scaled(top), .kind = 0, .opacity = 0.6f, .own_light = 1.f};
    const std::array<SmokeCell, 5> cells = {{{.name = "a wall behind it", .room = true, .card = over},
                                             {.name = "the open sky", .card = over},
                                             {.name = "a wall, in the fog", .room = true, .fog = true, .card = over},
                                             {.name = "a flame before a wall", .room = true, .card = flame},
                                             {.name = "a card that turns, under the sky", .card = turned}}};
    constexpr const char* WATER = "rt_pt_water.hlsl";
    const std::string sum = "light = steady + select(isfinite(smoke_light), smoke_light, 0.f);";
    const std::string asked = "if ((smoke_store & SMOKE_STORE_BOXES) != 0u && user_data.first_distance > 0.f) {";
    const std::string viewer = "surface.origin - direction * positions[pixel].w, smoke_light, 1.f);";
    const std::vector<SmokeFault> faults = {
        {.name = "the reflections' smoke word left out of the water's", .cell = WALL, .words = true},
        {.name = "the smoke behind the sky's guide", .cell = SKY, .changes = {{WATER, asked, "const float3 unsmoked = light; " + asked}, {WATER, "const float3 stable = share * steady;", "const float3 stable = share * unsmoked;"}}, .guide = true},
        {.name = "the smoke's own light in the sky's guide", .cell = SKY, .changes = {{WATER, "const float3 stable = share * steady;", "const float3 stable = share * light;"}}, .guide = true},
        {.name = "no smoke where the ray met nothing", .cell = SKY, .changes = {{WATER, asked, "if ((smoke_store & SMOKE_STORE_BOXES) != 0u && user_data.first_distance > 0.f && user_data.first_distance < SKY_HIT_DISTANCE) {"}}},
        {.name = "seen from the camera itself", .cell = TURNED, .changes = {{WATER, viewer, "surface.origin + surface.view_direction * positions[pixel].w, smoke_light, 1.f);"}}},
        {.name = "no smoke at all", .cell = WALL, .define = "MUTANT_WATER_NO_SMOKE"},
        {.name = "its own light left out", .cell = WALL, .changes = {{WATER, sum, "light = steady;"}}},
        {.name = "the haze's light over the smoke", .cell = IN_FOG, .changes = {{WATER, sum, "light = (light - user_data.haze_shine) * smoke + user_data.haze_shine + smoke_light;"}}},
        {.name = "no fires", .cell = FLAME, .changes = {{WATER, viewer, "surface.origin - direction * positions[pixel].w, smoke_light, 0.f);"}}},
        {.name = "a card met twice", .cell = WALL, .define = "CONTROL_SMOKE_TWICE"}};
    for (size_t index = 0; index < cells.size(); ++index) {
      const SmokeCell& cell = cells[index];
      const std::string title = std::format("Water in the smoke, {}: ", cell.name);
      Picture picture(gpu_, repository_, include_);
      Planes planes;
      if (!Fill(&picture, {.room = cell.room, .waves = !cell.room}, &planes)) return Check(false, title + "the scene");
      Chain chain(&picture);
      Set({.room = cell.room}, &chain);
      chain.Restart(FIRST_INDEX);
      if (!chain.WholeFrame(PictureCameraAt({0., 3., 0.}, 0., -1.0))) return Check(false, title + "the passes");
      picture.PutSmoke({cell.card});
      const std::vector<Row4> positions = picture.Positions();
      const std::vector<Row4> normals = picture.Normals();
      const std::vector<std::array<uint8_t, 4>> strength = picture.SpecularF0();
      const Row4 eye = chain.Now().eye;
      // The pass by `word` with the picture's planted faults.
      const auto shown = [&](uint32_t word, bool fog, const std::vector<TextChange>& changes, const std::string& define) -> std::optional<Shown> {
        picture.smoke_store = word;
        picture.leg_fog = fog ? EVEN_FOG : std::array<Row4, 5>{};
        picture.changes = changes;
        picture.module_defines.clear();
        if (!define.empty()) picture.module_defines.push_back(define);
        if (!Pass(&chain)) return std::nullopt;
        return Look(&picture, planes);
      };
      const std::optional<Shown> bare = shown(0, false, {}, "");
      if (!bare) return Check(false, title + "the pass without smoke");
      if (index == WALL || index == SKY) {
        const std::optional<Shown> as_before = shown(0, false, {}, "MUTANT_WATER_NO_SMOKE");
        Check(as_before && SameBytes(*bare, *as_before), title + "without boxes every byte is the pass's without the smoke's lines");
      }

      struct Judged {
        size_t pixels = 0;   // that meet the card
        size_t beside = 0;   // that miss it
        size_t off = 0;      // the light
        size_t colours = 0;  // the sky's for the guide
        double worst = 0.;
      };
      const auto judged = [&](const Shown& smoked) {
        Judged judge;
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (HalfOf(positions[pixel]) == 0) continue;
          const Met met = MeetsCard(cell.card, positions[pixel], normals[pixel], eye);
          if (std::abs(met.across - 1.) < 0.03) continue;  // its edge
          const bool meets = met.across < 1.;
          (meets ? judge.pixels : judge.beside) += 1;
          const auto fogged = [&](double light, double way, double weight) {
            const double left = cell.fog ? std::exp(-FOG_DENSITY * way) : 1.;
            return (light * left) + (FOG_SOURCE * (1. - left) * weight);
          };
          double light = fogged(bare->reflection[pixel][1], cell.room ? WayOf(positions[pixel], eye) : 0., 1.);
          if (meets) light *= 1. - cell.card.opacity;
          const double steady = light;  // the guide's
          if (meets) light += fogged(cell.card.opacity * cell.card.own_light, met.along, cell.card.opacity);
          const double wrong = std::abs((smoked.reflection[pixel][1] / light) - 1.);
          judge.worst = std::max(judge.worst, wrong);
          judge.off += (wrong <= LIMIT) ? 0 : 1;  // not a number: off
          if (!cell.room) {
            const double share = ShareOf(std::pow(strength[pixel][0] / 255., 2.2), Dot(Of(normals[pixel]), ViewFrom(positions[pixel], eye)));
            judge.colours += IsStable(smoked.albedo[pixel], share, {steady, steady, steady}) ? 0 : 1;
          }
        }
        return judge;
      };
      const auto text = [](const Judged& judge) {
        return std::format("{} pixels meet it, {} do not; light off {} (at most {:.1e} of itself), the sky's colour off {}", judge.pixels, judge.beside, judge.off, judge.worst, judge.colours);
      };
      const std::optional<Shown> smoked = shown(store, cell.fog, {}, "");
      if (!smoked) return Check(false, title + "the pass");
      const Judged right_one = judged(*smoked);
      Check(right_one.pixels >= (index == TURNED ? 300u : 1000u) && (index != TURNED || right_one.beside >= 300) && right_one.off == 0 && right_one.colours == 0, title + text(right_one));
      // The land keeps every byte; the water its hit's distance, its motion and the colours of what is no sky.
      size_t changed = 0;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const bool land = HalfOf(positions[pixel]) == 0;
        changed += (std::memcmp(&bare->motion[pixel], &smoked->motion[pixel], sizeof(Row4)) == 0 && std::memcmp(&bare->normal[pixel], &smoked->normal[pixel], sizeof(Row4)) == 0
                    && bare->distance[pixel] == smoked->distance[pixel] && bare->specular[pixel] == smoked->specular[pixel] && ((!land && !cell.room) || bare->albedo[pixel] == smoked->albedo[pixel])
                    && (!land || std::memcmp(&bare->reflection[pixel], &smoked->reflection[pixel], sizeof(Row4)) == 0))
                       ? 0
                       : 1;
      }
      Check(changed == 0, std::format("{}{} of {} pixels changed in what the smoke leaves alone", title, changed, PICTURE_PIXELS));

      for (const SmokeFault& fault : faults) {
        if (fault.cell != index) continue;
        const std::optional<Shown> wrong = shown(fault.words ? HostsSmokeStore(true) : store, cell.fog, fault.changes, fault.define);
        if (!wrong) return Check(false, std::format("planted fault, {}: the pass", fault.name));
        const Judged judge = judged(*wrong);
        // Of the card that turns the edge alone moves: a tenth of its pixels.
        Check((fault.guide ? judge.colours : judge.off) * (index == TURNED ? 10 : 2) >= judge.pixels, std::format("planted fault, {}: {}: seen in the {}", fault.name, text(judge), fault.guide ? "sky's colour" : "light"));
      }
      if (index == WALL) {
        // A light of the smoke's that is none: the picture gets what is left of the light behind, or without the guard no number.
        const TextChange none = {"rt_smoke_lit.hlsli", "+ glowing) * brightness;", "+ glowing) * (brightness / (smoke.own_light * 0.f));"};
        for (const bool guarded : {true, false}) {
          const std::optional<Shown> broken = shown(store, false, guarded ? std::vector<TextChange>{none} : std::vector<TextChange>{none, {WATER, sum, "light = steady + smoke_light;"}}, "");
          if (!broken) return Check(false, title + "the pass with a broken light");
          size_t off = 0;
          std::string first;
          for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
            if (HalfOf(positions[pixel]) == 0) continue;
            // Within 1 % and a half's two smallest steps: a torch's light ends in ever smaller numbers.
            const double behind = bare->reflection[pixel][1];
            if (std::abs(broken->reflection[pixel][1] - (behind * (1. - cell.card.opacity))) <= (LIMIT * behind) + 1.2e-7) continue;
            if (off++ == 0) first = std::format(" (the first: {:.6g}, behind it {:.6g})", broken->reflection[pixel][1], behind);
          }
          Check(guarded ? off == 0 : off * 2 >= right_one.pixels, std::format("{}{}the smoke's light is no number: {} of {} pixels off{}", guarded ? "" : "planted fault, no guard: ", title, off, right_one.pixels, first));
        }
      }
      if (index == SKY) StepsOfTheGuide(&picture, &chain, planes);
    }
  }

  // Smoke that the sun lights through a store with a shadow's edge down its middle, a cell further every other frame, as the random rays behind the real
  // store move it, and read with RTX Remix's random move (rt_smoke_lit.hlsli SmokeShares): the water's light moves from frame to frame, the sky's guide
  // stands still. Planted fault: the smoke's own light in the guide.
  void StepsOfTheGuide(Picture* picture, Chain* chain, const Planes& planes) const {
    constexpr uint32_t WIDE = 64;
    constexpr uint32_t HIGH = 36;
    constexpr uint16_t SLICES = 32;
    constexpr uint32_t SUN = 2;  // rt_smoke_lit.hlsli SMOKE_STORE_*
    constexpr uint32_t SUN_ALONE = 16;
    constexpr uint16_t ONE = 0x3C00;
    std::array<ComPtr<ID3D12Resource>, 2> stores;
    for (uint32_t turn = 0; turn < 2; ++turn) {
      stores[turn] = gpu_->Texture(WIDE, HIGH, DXGI_FORMAT_R16G16B16A16_FLOAT, SLICES);
      std::vector<std::array<uint16_t, 4>> texels(size_t{WIDE} * HIGH);
      for (size_t texel = 0; texel < texels.size(); ++texel) texels[texel] = {(texel % WIDE < (WIDE / 2) + turn) ? ONE : uint16_t{0}, ONE, 0, 0};
      for (uint32_t slice = 0; slice < SLICES; ++slice) gpu_->Fill(stores[turn].Get(), slice, texels.data(), 8);
      if (!gpu_->Execute()) return Check(false, "Water in the smoke: the store");
    }
    picture->PutSmoke({{.middle = {0.f, 1.5f, 3.f}, .side = {60.f, 0.f, 0.f}, .up = {0.f, 0.f, 60.f}, .opacity = 0.6f, .own_light = 0.f, .sun_step = 28}});
    picture->game_sun_given = true;
    picture->leg_fog = {};
    picture->module_defines.clear();
    picture->smoke_store = SMOKE_STORE_BOXES | SUN | SUN_ALONE;
    const std::vector<Row4> positions = picture->Positions();
    for (const bool lit : {false, true}) {
      picture->changes.clear();
      if (lit) picture->changes.push_back({"rt_pt_water.hlsl", "const float3 stable = share * steady;", "const float3 stable = share * light;"});
      std::vector<uint32_t> last;
      std::vector<Row4> light_last;
      size_t pixels = 0;
      size_t moved = 0;
      double largest = 0.;
      double light_step = 0.;  // of itself
      for (uint32_t frame = 0; frame < 16; ++frame) {
        ++chain->frame.index;
        picture->added["smoke_light_read[0]"] = {.resource = stores[frame % 2].Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
        if (!Pass(chain)) return Check(false, "Water in the smoke: the pass with the store");
        const std::vector<uint32_t> now = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_albedo").Get(), 4);
        const std::vector<Row4> light_now = picture->Reflection();
        for (size_t pixel = 0; !last.empty() && pixel < PICTURE_PIXELS; ++pixel) {
          if (HalfOf(positions[pixel]) == 0) continue;
          const Vector before = ColourOf(last[pixel]);
          const Vector after = ColourOf(now[pixel]);
          double step = 0.;
          for (size_t part = 0; part < 3; ++part) step = std::max(step, std::abs(after[part] - before[part]) * 255.);
          ++pixels;
          moved += (step > 1.) ? 1 : 0;
          largest = std::max(largest, step);
          light_step = std::max(light_step, std::abs((light_now[pixel][1] / static_cast<double>(light_last[pixel][1])) - 1.));
        }
        last = now;
        light_last = light_now;
      }
      Check(pixels > 0 && light_step > 0.05 && (lit ? largest > 1. : largest == 0.),
            std::format("{}a shadow's edge that moves in the smoke's store, 16 frames: the water's light steps by up to {:.1f} % of itself, the sky's guide by at most {:.2f} of 255, by over 1 in {:.2f} % of the pixels", lit ? "planted fault, the smoke's own light in the guide: " : "Water in the smoke, ", 100. * light_step, largest, 100. * static_cast<double>(moved) / static_cast<double>(pixels)));
    }
  }

  // Every pixel mirrors the open sky alone: its three channels as they are, none for the one below 0.
  void UnderGrass(const std::string& fault) const {
    const bool grass_asked = fault == GRASS_ASKED;
    const std::string title = std::format("{}Water beside grass under a sky of three strengths: ", fault.empty() ? "" : "planted fault, " + fault + ": ");
    Picture picture(gpu_, repository_, include_);
    Planes planes;
    if (!Fill(&picture, {.grass = true, .mutant = grass_asked ? "" : fault}, &planes)) return Check(false, title + "the scene");
    Chain chain(&picture);
    Set({}, &chain);
    chain.Restart(FIRST_INDEX);
    if (!chain.WholeFrame(PictureCameraAt({0., 3., 0.}, 0., -1.0)) || !Pass(&chain, grass_asked)) return Check(false, title + "the passes");
    const std::vector<Row4> positions = picture.Positions();
    const std::vector<Row4> normals = picture.Normals();
    const std::vector<std::array<uint8_t, 4>> strength = picture.SpecularF0();
    const std::vector<Row4> reflection = picture.Reflection();
    const std::vector<uint32_t> albedos = gpu_->ReadTexture<uint32_t>(planes.at("pt_psr_albedo").Get(), 4);
    constexpr Row4 SKY = {2.f, 0.f, 4.f, 1.f};
    size_t colours = 0;  // the sky's on their way to the matte guide: off
    std::array<size_t, 2> pixels = {};  // under the grass, beside it
    std::array<size_t, 2> off = {};
    std::array<size_t, 2> black = {};
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const uint32_t half = HalfOf(positions[pixel]);
      if (half == 0) continue;
      const Row4& shown = reflection[pixel];
      ++pixels[half - 1];
      off[half - 1] += std::ranges::equal(shown, SKY, [](float is, float right) { return std::abs(is - right) <= 0.005f; }) ? 0 : 1;
      black[half - 1] += (shown[0] == 0.f && shown[1] == 0.f && shown[2] == 0.f) ? 1 : 0;
      const double share = ShareOf(std::pow(strength[pixel][0] / 255., 2.2), Dot(Of(normals[pixel]), ViewFrom(positions[pixel], chain.Now().eye)));
      colours += IsStable(albedos[pixel], share, Of(SKY)) ? 0 : 1;
    }
    const std::string text = std::format("{}{} pixels under the grass, {} of them off, {} black; {} beside it, {} off, {} black; the sky's colour for the guide {} off", title, pixels[0], off[0], black[0], pixels[1], off[1], black[1], colours);
    const bool enough = pixels[0] >= 500 && pixels[1] >= 500;
    if (fault.empty()) {
      Check(enough && off[0] == 0 && off[1] == 0 && colours == 0, text);
    } else if (grass_asked) {
      Check(enough && black[0] == pixels[0] && off[1] == 0, text + ": seen under the grass");
    } else {
      Check(enough && off == pixels && black[0] == 0 && black[1] == 0, text + ": seen in the green");
    }
  }

  Gpu* gpu_;
  std::string repository_;
  std::string include_;
  ComPtr<ID3D12Resource> environment_, three_strengths_, lobe_weight_;
};

}  // namespace tw_rt_pt
