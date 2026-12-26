/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Skin in Rome II and Thrones of Britannia (stencil & 15 = 3): channel 2 is its colour as it is and its highlight's scale, channel 3 its
// mask, no specular colour. Ray Reconstruction's guides (aa_rr_guides) and the Light Bounce's prepare (its diffuse colour, for
// Multi-Bounce), 64 random surfaces a row, normals straight up, the stencil out of a depth-stencil texture of the games' format:
// 1. The known answer: diffuse = the colour, specular = NVIDIA's EnvBRDFApprox2 of the scale grey; pixel 0 a skin texture of Thrones'.
// 2. The game as the judge: another x and z of the mask, and its own torch on skin draws the same bytes: so must our guides.
//    CONTROL: another y (the light through the skin) changes the torch's picture.
// 3. Stencil 0, 1 and 129: the same bytes as without the skin.
// 4. Skin whose mask z is 4 / 255 (water's flag in Thrones' other surfaces) is skin.
// 5. The marks in the normals' fourth channel, skin (GUIDE_SKIN, 32) and lit by the sun (GUIDE_LIT_BEHIND, 4): both turned to the sun, and a
//    little past the edge with a mask y of 0.7; skin alone away from it; lit alone with a mask y of 0; none on stencil 1.
// 6. The bounce's colour: skin's as it is, every other surface's squared x (1 - its reflectance).
// 7. The add-on defines RENODX_TW_SKIN_STENCIL before its first include: later, no header would bind the stencil.
// Planted faults: the wiring, a stencil that is not bound (1, 5 and 6 must turn red); the test `(stencil & 1) == 1` (3 must turn red);
// the prepare without its rule (6 must turn red); the define behind the includes (7 must turn red).
// tests.exe <repository> <the folder of the games' shader dumps>

#include "../tw_skin_light.hpp"

#include <random>

namespace {

using namespace tw_skin;

constexpr size_t HAND = 0;  // Thrones' vik_hands_balled_01, the mean of its textures
constexpr DXGI_FORMAT WIDE = DXGI_FORMAT_R32G32B32A32_FLOAT;

// The stencil (in g) of a depth-stencil texture, column by column `values`, as material_id.hpp Stencil views it.
ComPtr<ID3D11ShaderResourceView> Stencil(const std::array<UINT, EDGE>& values) {
  const auto texture = Target(DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
  constexpr D3D11_DEPTH_STENCIL_VIEW_DESC WRITTEN = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  constexpr D3D11_SHADER_RESOURCE_VIEW_DESC READ = {.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11DepthStencilView> target;
  ComPtr<ID3D11ShaderResourceView> view;
  Need(SUCCEEDED(device->CreateDepthStencilView(texture.Get(), &WRITTEN, &target)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), &READ, &view)), "the stencil");
  constexpr D3D11_DEPTH_STENCILOP_DESC REPLACE = {D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS};
  constexpr D3D11_DEPTH_STENCIL_DESC WRITES = {.DepthFunc = D3D11_COMPARISON_ALWAYS, .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF,
                                               .FrontFace = REPLACE, .BackFace = REPLACE};
  ComPtr<ID3D11DepthStencilState> state;
  Need(SUCCEEDED(device->CreateDepthStencilState(&WRITES, &state)), "the stencil's state");
  static const ComPtr<ID3D11VertexShader> WHOLE = [] {
    const auto code = Compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f); }",
                              "skin stencil vertices", {}, "main", "vs_5_0");
    ComPtr<ID3D11VertexShader> made;
    Need(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &made)), "the stencil's vertices");
    return made;
  }();
  context->ClearState();
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(WHOLE.Get(), nullptr, 0);
  context->OMSetRenderTargets(0, nullptr, target.Get());
  context->ClearDepthStencilView(target.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  for (UINT column = 0; column < EDGE; ++column) {
    const D3D11_VIEWPORT viewport = {.TopLeftX = static_cast<float>(column), .Width = 1.f, .Height = float{EDGE}, .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetDepthStencilState(state.Get(), values[column]);
    context->Draw(3, 0);
  }
  context->ClearState();
  return view;
}

constexpr std::array<UINT, EDGE> Everywhere(UINT value) {
  std::array<UINT, EDGE> values = {};
  values.fill(value);
  return values;
}

// The guides (diffuse, specular, normal, roughness). `toward_sun`: rt_sun's first texel.
std::vector<Picture> Guides(ID3D11ComputeShader* shader, const Surfaces& surfaces, ID3D11ShaderResourceView* stencil, const Texel& toward_sun = {}) {
  const auto normal = Input(surfaces.normal);
  const auto colour = Input(surfaces.colour);
  const auto mask = Input(surfaces.constants);
  const auto sun = Input(Picture(PIXELS, toward_sun));
  static const auto CAMERA_CONSTANTS = GuidesCamera();
  return Run(shader, {{0, normal.Get()}, {1, colour.Get()}, {2, mask.Get()}, {11, stencil}, {12, sun.Get()}},
             {{0, WIDE}, {1, WIDE}, {2, WIDE}, {3, DXGI_FORMAT_R16_UNORM}}, CAMERA_CONSTANTS.Get());
}

bool MarkedAll(const std::vector<Picture>& guides, float mark) {
  bool all = true;
  for (const Texel& normal : guides[2]) all = all && normal[3] == mark;
  return all;
}

// The first three guides' colours and the roughness, without the mark.
bool SameSurface(std::vector<Picture> first, std::vector<Picture> second) {
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) first[2][pixel][3] = second[2][pixel][3] = 0.f;
  return first == second;
}

}  // namespace

int main(int argc, char** argv) {
  Need(argc == 3, "tests.exe <repository> <the folder of the games' shader dumps>");
  const std::string games = std::string(argv[1]) + "\\src\\games\\";
  const std::string dumps = std::string(argv[2]) + "\\dump_shader_";
  // The compiler looks for the includes of twattila's files (./rr_specular.hlsli) beside the first file, a game's own, or in the current folder.
  Need(SetCurrentDirectoryA((games + "twattila").c_str()) != 0, "the folder of twattila");
  MakeDevice();
  const auto skin_stencil = Stencil(Everywhere(3));

  struct Game {
    std::string name;
    Torch torch;
  };
  const std::array<Game, 2> all = {{
      {"twrome2", {.path = dumps + "twrome2_pack\\cso\\0x7CB7BB8A.ps_5_0.cso", .own_light = true}},
      {"twthronesofbritannia", {.path = dumps + "twthronesofbritannia_pack\\cso\\0x90981DA1.ps_4_0.cso"}},
  }};
  std::mt19937 random(1225);
  std::uniform_real_distribution<float> share(0.02f, 0.98f);
  for (const auto& [name, torch] : all) {
    Surfaces skin;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      skin.normal[pixel] = {0.5f, 1.f, 0.5f, share(random)};
      skin.colour[pixel] = {share(random), share(random), share(random), share(random)};
      skin.constants[pixel] = {share(random), share(random), share(random), 0.f};
    }
    skin.colour[HAND] = {0.225f, 0.125f, 0.087f, 0.042f};
    skin.constants[HAND] = {0.356f, 0.110f, 0.f, 0.f};
    Surfaces other_edges = skin;
    Surfaces other_depth = skin;
    Surfaces water_flag = skin;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      other_edges.constants[pixel][0] = share(random);
      other_edges.constants[pixel][2] = other_edges.constants[pixel][3] = share(random);
      other_depth.constants[pixel][1] = 1.f - (skin.constants[pixel][1] * 0.5f);
      water_flag.constants[pixel][2] = water_flag.constants[pixel][3] = 4.f / 255.f;
    }
    const Picture lit = TorchLight(torch, skin);
    Row(name + " 2: the game's torch on skin is lit, the mask's x and z change no byte of it", Lit(lit) && TorchLight(torch, other_edges) == lit);
    Row(name + " 2 CONTROL: another y changes it", TorchLight(torch, other_depth) != lit);

    const std::string file = games + name + "\\aa_rr_guides.cs_5_0.hlsl";
    const std::string shared = games + "twattila\\aa_rr_guides.cs_5_0.hlsl";
    const std::string water = (name == "twrome2") ? "#define TW_RR_WATER_FLAG 0u\n" : "";
    const auto ours = Compute(file);
    const auto known = [&](const std::vector<Picture>& guides) {
      bool holds = true;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const Texel& colour = skin.colour[pixel];
        const double gloss = skin.normal[pixel][3];
        // The traced lobe's alpha, 0.0064 / gloss^2 (gloss at least 0.25), a mirror's 0 under a roughness of 0.05.
        const double linear_roughness = (1. - gloss < 0.05) ? 0. : std::sqrt(0.0064 / std::fmax(gloss * gloss, 0.0625));
        const double specular = EnvBrdf(colour[3], linear_roughness, UprightCosine(pixel));
        holds = holds && Near(guides[0][pixel], {colour[0], colour[1], colour[2]}) && Near(guides[1][pixel], {specular, specular, specular});
      }
      return holds;
    };
    const auto guides = Guides(ours.Get(), skin, skin_stencil.Get());
    std::printf("  %s pixel 0: diffuse %.4f %.4f %.4f, specular %.4f %.4f %.4f\n", name.c_str(), guides[0][HAND][0], guides[0][HAND][1], guides[0][HAND][2],
                guides[1][HAND][0], guides[1][HAND][1], guides[1][HAND][2]);
    Row(name + " 1: the guides are the known answer", known(guides));
    Row(name + " 1: the stencil not bound", known(Guides(ours.Get(), skin, nullptr)), true);
    Row(name + " 2: the mask's x and z change no byte of the guides", SameSurface(Guides(ours.Get(), other_edges, skin_stencil.Get()), guides));
    Row(name + " 4: a mask with water's flag is skin", SameSurface(Guides(ours.Get(), water_flag, skin_stencil.Get()), guides));

    // What the games' guides were: the shared shader without the skin.
    const auto without = Compute(shared, {}, water);
    const auto any_solid = Compute(shared, {.text = "const bool skin = model == 3u;", .becomes = "const bool skin = (model & 1u) == 1u;"}, water + "#define TW_RR_MODELS\n");
    const auto others_stencil = Stencil({0, 1, 129, 0, 1, 129, 1, 129});
    const auto before = Guides(without.Get(), other_edges, others_stencil.Get());
    const auto others = Guides(ours.Get(), other_edges, others_stencil.Get());
    float colours_apart = 0.f;  // the two albedos, the roughness; two compiles' own rounding is one step of 65535
    float normals_apart = 0.f;
    for (size_t guide = 0; guide < others.size(); ++guide) {
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        for (size_t channel = 0; channel < 4; ++channel) {
          float& apart = (guide == 2) ? normals_apart : colours_apart;
          apart = std::fmax(apart, std::fabs(others[guide][pixel][channel] - before[guide][pixel][channel]));
        }
      }
    }
    std::printf("  %s every other surface, at most apart: %.3f steps of 65535, normals %.2e (report)\n", name.c_str(), colours_apart * 65535.f, normals_apart);
    Row(name + " 3: every other surface's guides as before", others == before);
    Row(name + " 3: stencil 1 and 129 taken for skin", Guides(any_solid.Get(), other_edges, others_stencil.Get()) == before, true);

    Surfaces plain = skin;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      plain.normal[pixel][3] = 0.9f;  // a narrow highlight, not seen from here
      plain.constants[pixel] = {0.3f, 0.7f, 0.f, 0.f};
    }
    Surfaces closed = plain;
    for (Texel& mask : closed.constants) mask[1] = 0.f;
    constexpr Texel UP = {0.f, 1.f, 0.f, 0.f};
    constexpr Texel DOWN = {0.f, -1.f, 0.f, 0.f};
    constexpr Texel PAST_THE_EDGE = {0.994987f, -0.1f, 0.f, 0.f};
    Row(name + " 5: skin turned to the sun has both marks", MarkedAll(Guides(ours.Get(), plain, skin_stencil.Get(), UP), 36.f));
    Row(name + " 5: skin a little past the edge has both marks", MarkedAll(Guides(ours.Get(), plain, skin_stencil.Get(), PAST_THE_EDGE), 36.f));
    Row(name + " 5: skin away from the sun is marked as skin alone", MarkedAll(Guides(ours.Get(), plain, skin_stencil.Get(), DOWN), 32.f));
    Row(name + " 5: skin whose mask is 0 is marked as lit alone", MarkedAll(Guides(ours.Get(), closed, skin_stencil.Get(), UP), 4.f));
    Row(name + " 5: stencil 1 is not", MarkedAll(Guides(ours.Get(), plain, Stencil(Everywhere(1)).Get(), UP), 0.f));
    Row(name + " 5: the stencil not bound", MarkedAll(Guides(ours.Get(), plain, nullptr, UP), 36.f), true);

    const std::string prepare = games + name + "\\light_bounce_prepare.ps_5_0.hlsl";
    const auto mixed_stencil = Stencil({3, 1, 129, 0, 3, 1, 129, 3});
    const auto colour = Input(skin.colour);
    const auto bounce_known = [&](ID3D11ComputeShader* shader, ID3D11ShaderResourceView* stencil) {
      const Picture bounce = Run(shader, {{43, colour.Get()}, {48, stencil}}, {{0, WIDE}}).front();
      constexpr std::array<bool, EDGE> SKIN = {true, false, false, false, true, false, false, true};
      bool holds = true;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const Texel& texel = skin.colour[pixel];
        std::array<double, 3> expected = {texel[0], texel[1], texel[2]};
        if (!SKIN[pixel % EDGE]) {
          for (double& channel : expected) channel *= channel * (1. - texel[3]);
        }
        holds = holds && Near(bounce[pixel], expected);
      }
      return holds;
    };
    const auto bounce = BounceColour(prepare);
    Row(name + " 6: the bounce's colour is the known answer", bounce_known(bounce.Get(), mixed_stencil.Get()));
    Row(name + " 6: the stencil not bound", bounce_known(bounce.Get(), nullptr), true);
    Row(name + " 6: the prepare without its rule",
        bounce_known(BounceColour(prepare, {.text = "#define BOUNCE_DIFFUSE_RULE(texel)", .becomes = "#define NO_RULE(texel)"}).Get(), mixed_stencil.Get()), true);

    const std::string addon = Bytes(games + name + "\\addon.cpp");
    const auto defined_first = [](const std::string& text) { return text.find("#define RENODX_TW_SKIN_STENCIL") < text.find("#include"); };
    Row(name + " 7: the add-on binds the stencil", defined_first(addon));
    Row(name + " 7: the define behind the includes", defined_first(addon.substr(addon.find("#include"))), true);
  }
  std::printf("%s\n", failed ? "FAIL" : "PASS");
  return failed ? 1 : 0;
}
