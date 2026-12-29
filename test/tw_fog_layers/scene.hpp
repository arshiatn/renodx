// A fog layer's draw on tw_vanilla_exact's inputs (its generator comes with this file): what tests.cpp draws all rows with and hooks.cpp its rope.
// hooks.cpp takes it into a namespace of its own (tw_draw_dispatch has other things of the same names): every header must be there before.
#pragma once

#include <array>
#include <bit>
#include <initializer_list>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "src/games/twattila/fog_layers.hpp"

#define main VanillaMain
#include "test/tw_vanilla_exact/tests.cpp"
#undef main

// What the fog's buffer says (fog_VS_PS c0 to c2).
using FogValues = std::array<float, 12>;

// The generator's place in the world is about a unit cube: the fog's densest metre .4 m, its clear distance .3 m, the camera in the middle.
constexpr FogValues COLOURED = {.5f, .6f, .8f, .5f, .9996f, .9f, 0.f, 1.f, .2f, .5f, .3f, 0.f};
constexpr std::array<float, 3> IN_THE_MIDDLE = {.5f, .5f, .75f};

struct Scene {
  Setup setup;  // without the fog's buffer
  ComPtr<ID3D11VertexShader> vertex;
  UINT fog_slot = 0;
};

// A picture of the frame's size, its colours between .05 and .95 and its alpha one value: what a cut-out keeps.
static ID3D11ShaderResourceView* Material(float alpha) {
  static std::map<float, ComPtr<ID3D11ShaderResourceView>> made;
  auto& view = made[alpha];
  if (!view) {
    std::vector<Float4> texels(size_t{WIDTH} * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        Float4& texel = texels[size_t{y} * WIDTH + x];
        texel = Texel(Kind::MASK, x, y, 0, WIDTH, HEIGHT);
        texel[3] = alpha;
      }
    }
    view = BindTexture(DXGI_FORMAT_R32G32B32A32_FLOAT, texels.data(), sizeof(Float4));
  }
  return view.Get();
}

// The campaign's planes of unseen land.
constexpr std::array<uint32_t, 3> SHROUD_PLANES = {0x40BF520A, 0xCCDAC449, 0xF5F72EFF};

static Scene MakeScene(const Shader& game, uint32_t game_hash, const std::array<float, 3>& camera) {
  Scene scene = {.setup = MakeSetup(game, game, {}, "", "", false, false)};
  scene.setup.constants.clear();
  bool layered = false;  // eight pictures over each other, cut off outside their own 0 to 1
  for (const auto& bind : Bindings(game.reflection.Get())) {
    const std::string_view name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      if (name == "fog_VS_PS") {
        scene.fog_slot = bind.BindPoint;
        continue;
      }
      std::vector<uint32_t> words = GameConstants(game.reflection.Get(), bind.Name, bind.BindPoint, scene.setup.frame, "");
      const auto set = [&words](size_t first, std::initializer_list<float> values) {
        for (const float value : values) {
          if (first < words.size()) words[first++] = std::bit_cast<uint32_t>(value);
        }
      };
      if (name == "camera_VS_PS") {
        set(0, {camera[0], camera[1], camera[2]});
        set(34 * 4, {-1e9f, -1e9f, 1e9f, 1e9f});  // g_clip_rect
      } else if (name == "lighting_VS_PS" && std::ranges::find(SHROUD_PLANES, game_hash) != SHROUD_PLANES.end()) {
        set(1, {0.3f, -0.8f, 0.5f});  // their colour is the sun's from above alone
      } else if (name == "texture_blend_PS") {
        layered = true;
      } else if (name == "shroud_PS") {
        set(4, {-2.f, -2.f, 2.f, 2.f});  // the campaign's world around the plane
      } else if (name == "cb_vfx_emitter_constants_common") {
        std::ranges::fill(words, 0x01000000u);  // the emitters' fog flag
      }
      scene.setup.constants.emplace_back(bind.BindPoint, ConstantBuffer(words));
    } else if (bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D && bind.ReturnType == D3D_RETURN_TYPE_FLOAT) {
      const Kind kind = KindOf(name, false);
      if (kind != Kind::MASK && kind != Kind::SCENE) continue;
      for (auto& [slot, view] : scene.setup.views) {
        if (slot == bind.BindPoint) view = Material(name == "s_shroud" ? 0.3f : 0.98f);  // eight of them multiplied are still over a half (rigidtextureblend)
      }
    }
  }
  // The place in the world stays the generator's (about a unit cube). Given: the untextured colour (alive), the dissolve (none), the 3D cut (none).
  scene.vertex = VertexShaderFor(game.reflection.Get(), false,
                                 std::string("COLOR2=0.3,0.3,0.3,0.9;TEXCOORD8=1,0.5,0.2,1;TEXCOORD9=0.3,0.3,0,0")
                                     + (layered ? ";COLOR0=0.4,0.4,0.6,0.6;COLOR1=0.4,0.4,0.6,0.6;COLOR3=0.4,0.4,0.6,0.6;TEXCOORD5=0.3,0,0.3,0.3" : ""));
  return scene;
}

// `strength`: what stands at b7 (none: nothing); `values`: the fog's buffer (none: unbound).
static Setup SetupOf(const Scene& scene, const std::optional<FogValues>& values, std::optional<float> strength) {
  Setup setup = scene.setup;
  const auto bind = [&setup](UINT slot, std::span<const float> floats) {
    std::vector<uint32_t> words;
    for (const float value : floats) words.push_back(std::bit_cast<uint32_t>(value));
    setup.constants.emplace_back(slot, ConstantBuffer(words));
  };
  if (values) bind(scene.fog_slot, *values);
  if (strength) bind(twattila::fog_layers::SLOT, std::array{*strength, 1.f, 0.f, 0.f});
  return setup;
}
