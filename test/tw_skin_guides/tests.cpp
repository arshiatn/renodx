/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Skin in Pharaoh, Troy, Warhammer and Warhammer II (G-buffer flags 8): channel 3's xy is a second normal there, its z the one specular
// number. Ray Reconstruction's guides (aa_rr_guides) and the Light Bounce's diffuse colour (light_bounce.hlsli), 64 random surfaces
// a row, normals straight up:
// 1. The known answer: diffuse = the colour x (1 - z), specular = NVIDIA's EnvBRDFApprox2 of z grey, both within 0.00005; pixel 0 by hand.
// 2. The game as the judge: other xy alone, and its own torch on skin draws the same bytes: so must our guides and bounce colour.
//    CONTROL: another z changes the torch's picture.
// 3. Every other kind of surface (flags 0, 1, 10, 21, 33, 64, 128, 160): the same bytes as with the line before the cure.
// Planted faults: the line before the cure (1 and 2 must turn red); the wiring, `(flags & 9) != 0`, which takes every solid surface
// for skin (3 must turn red).
// tests.exe <repository> <the folder of the games' shader dumps>

#include "../tw_skin_light.hpp"

#include <random>

namespace {

using namespace tw_skin;

struct Game {
  std::string name;
  std::string guides;
  std::string bounce;
  Texel upright;  // channel 1: the normal straight up, no gloss yet
  Torch torch;
  std::string guides_cure;  // the skin test as it stands in the two files, and what it chooses
  std::string bounce_cure;
};

constexpr size_t HAND = 0;  // colour (0.35, 0.20, 0.13), channel 3 (0.854, 0.5, 0.04), gloss 0.35

struct Outputs {
  std::vector<Picture> guides;  // diffuse, specular, normal, roughness, Ray Reconstruction's own diffuse
  Picture bounce;
};

Outputs Ours(ID3D11ComputeShader* guides, ID3D11ComputeShader* bounce, const Surfaces& surfaces) {
  const auto normal = Input(surfaces.normal);
  const auto colour = Input(surfaces.colour);
  const auto constants = Input(surfaces.constants);
  static const auto CAMERA_CONSTANTS = GuidesCamera();
  constexpr DXGI_FORMAT WIDE = DXGI_FORMAT_R32G32B32A32_FLOAT;
  return {.guides = Run(guides, {{0, normal.Get()}, {1, colour.Get()}, {2, constants.Get()}},
                        {{0, WIDE}, {1, WIDE}, {2, WIDE}, {3, DXGI_FORMAT_R16_UNORM}, {6, WIDE}}, CAMERA_CONSTANTS.Get()),
          .bounce = Run(bounce, {{42, normal.Get()}, {43, colour.Get()}, {44, constants.Get()}}, {{0, WIDE}}).front()};
}

}  // namespace

int main(int argc, char** argv) {
  Need(argc == 3, "tests.exe <repository> <the folder of the games' shader dumps>");
  const std::string games = std::string(argv[1]) + "\\src\\games\\";
  const std::string dumps = std::string(argv[2]) + "\\dump_shader_";
  MakeDevice();

  const std::string pharaoh_cure = "(flags == 8u) ? constants.zzz : float3(constants.xy,";
  const std::string warhammer_cure = "(flags == 8u) ? constants.zzz : constants.rgb";
  const std::string warhammer_bounce_cure = "(uint(constants.w * 255.f + 0.5f) == 8u) ? constants.zzz : constants.rgb";
  constexpr Texel PARABOLOID_UP = {0.5f, 0.5f, 0.f, 0.f};
  constexpr Texel ANGLES_UP = {1.f, 0.5f, 0.f, 0.f};
  const std::array<Game, 4> all = {{
      {"pharaoh", games + "twpharaohdynasties\\aa_rr_guides.cs_5_0.hlsl", games + "twpharaohdynasties\\light_bounce.hlsli", PARABOLOID_UP,
       {.path = dumps + "twpharaohdynasties_pack\\cso\\0xE6468FBB.ps_5_0.cso"}, pharaoh_cure, pharaoh_cure},
      {"troy", games + "twtroy\\aa_rr_guides.cs_5_0.hlsl", games + "twpharaohdynasties\\light_bounce.hlsli", PARABOLOID_UP,
       {.path = dumps + "twtroy_pack\\cso\\0x027D250D.ps_5_0.cso"}, pharaoh_cure, pharaoh_cure},
      {"warhammer", games + "twwarhammer2\\aa_rr_guides.cs_5_0.hlsl", games + "twwarhammer2\\light_bounce.hlsli", ANGLES_UP,
       {.path = dumps + "twwarhammer_pack\\cso\\0x3FEC7C41.ps_5_0.cso", .viewport_slot = 3}, warhammer_cure, warhammer_bounce_cure},
      {"warhammer2", games + "twwarhammer2\\aa_rr_guides.cs_5_0.hlsl", games + "twwarhammer2\\light_bounce.hlsli", ANGLES_UP,
       {.path = dumps + "twwarhammer2_pack\\cso\\0x6DA25AC3.ps_5_0.cso", .viewport_slot = 1}, warhammer_cure, warhammer_bounce_cure},
  }};

  std::mt19937 random(1225);
  std::uniform_real_distribution<float> share(0.02f, 0.98f);
  for (const Game& game : all) {
    Surfaces skin;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      skin.normal[pixel] = {game.upright[0], game.upright[1], share(random), 0.f};
      skin.colour[pixel] = {share(random), share(random), share(random), 1.f};
      skin.constants[pixel] = {share(random), share(random), share(random), 8.f / 255.f};
    }
    skin.normal[HAND][2] = 0.35f;
    skin.colour[HAND] = {0.35f, 0.20f, 0.13f, 1.f};
    skin.constants[HAND] = {0.854f, 0.5f, 0.04f, 8.f / 255.f};
    Surfaces other_normal = skin;
    Surfaces other_shine = skin;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      other_normal.constants[pixel][0] = share(random);
      other_normal.constants[pixel][1] = share(random);
      other_shine.constants[pixel][2] = 1.f - (skin.constants[pixel][2] * 0.5f);
    }
    const Picture torch = TorchLight(game.torch, skin);
    Row(game.name + " 2: the game's torch on skin is lit, xy changes no byte of it", Lit(torch) && TorchLight(game.torch, other_normal) == torch);
    Row(game.name + " 2 CONTROL: another z changes it", TorchLight(game.torch, other_shine) != torch);

    // As it is, as it was before the cure, and with every solid surface taken for skin.
    const std::string test = "== 8u) ? constants.zzz";
    enum { CURED, BEFORE, EVERY_SOLID, KINDS };
    std::array<std::pair<ComPtr<ID3D11ComputeShader>, ComPtr<ID3D11ComputeShader>>, KINDS> shaders;
    for (size_t kind = 0; kind < KINDS; ++kind) {
      const auto planted = [&](const std::string& cure) {
        std::string becomes = cure;
        if (kind == BEFORE) becomes.replace(becomes.find(test), test.size(), "== 8u && false) ? constants.zzz");
        if (kind == EVERY_SOLID) becomes.replace(becomes.find(test), test.size(), "& 9u) != 0u ? constants.zzz");
        return (kind == CURED) ? Fault{} : Fault{.text = cure, .becomes = becomes};
      };
      shaders[kind] = {Compute(game.guides, planted(game.guides_cure)), BounceColour(game.bounce, planted(game.bounce_cure))};
    }

    for (const size_t kind : {CURED, BEFORE}) {
      const auto& [guides, bounce] = shaders[kind];
      const Outputs ours = Ours(guides.Get(), bounce.Get(), skin);
      const bool with_glow = game.name == "pharaoh";
      bool guides_known = true;
      bool bounce_known = true;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const double shine = skin.constants[pixel][2];
        std::array<double, 3> diffuse = {};
        for (size_t channel = 0; channel < diffuse.size(); ++channel) diffuse[channel] = skin.colour[pixel][channel] * (1. - shine);
        if (pixel == HAND) diffuse = {0.336, 0.192, 0.1248};
        const double specular = EnvBrdf(shine, 1. - skin.normal[pixel][2], UprightCosine(pixel));
        guides_known = guides_known && Near(ours.guides[0][pixel], diffuse) && Near(ours.guides[1][pixel], {specular, specular, specular})
                       && (!with_glow || Near(ours.guides[4][pixel], diffuse));
        bounce_known = bounce_known && Near(ours.bounce[pixel], diffuse);
      }
      std::printf("  %s pixel 0: diffuse %.4f %.4f %.4f, specular %.4f %.4f %.4f, bounce %.4f %.4f %.4f\n", game.name.c_str(), ours.guides[0][HAND][0],
                  ours.guides[0][HAND][1], ours.guides[0][HAND][2], ours.guides[1][HAND][0], ours.guides[1][HAND][1], ours.guides[1][HAND][2],
                  ours.bounce[HAND][0], ours.bounce[HAND][1], ours.bounce[HAND][2]);
      const Outputs turned = Ours(guides.Get(), bounce.Get(), other_normal);
      const bool planted = kind != CURED;
      Row(game.name + " 1: the guides are the known answer", guides_known, planted);
      Row(game.name + " 1: the bounce's colour is the known answer", bounce_known, planted);
      Row(game.name + " 2: xy changes no byte of the guides", turned.guides == ours.guides, planted);
      Row(game.name + " 2: xy changes no byte of the bounce's colour", turned.bounce == ours.bounce, planted);
    }

    Surfaces others = skin;
    constexpr std::array<float, 8> FLAGS = {0.f, 1.f, 10.f, 21.f, 33.f, 64.f, 128.f, 160.f};
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) others.constants[pixel][3] = FLAGS[pixel % FLAGS.size()] / 255.f;
    const Outputs before = Ours(shaders[BEFORE].first.Get(), shaders[BEFORE].second.Get(), others);
    for (const size_t kind : {CURED, EVERY_SOLID}) {
      const Outputs now = Ours(shaders[kind].first.Get(), shaders[kind].second.Get(), others);
      Row(game.name + " 3: every other surface's guides as before", now.guides == before.guides, kind != CURED);
      Row(game.name + " 3: every other surface's bounce colour as before", now.bounce == before.bounce, kind != CURED);
    }
  }
  std::printf("%s\n", failed ? "FAIL" : "PASS");
  return failed ? 1 : 0;
}
