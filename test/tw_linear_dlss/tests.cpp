/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The colour the upscaler gets where it runs after the tone mapper, or below 100 % (R-2745): the add-ons' own hooks with their own
// shaders on the graphics card at 4K, a stand-in for the helper that answers what the test asks. One program a game (GAME_RYSE,
// GAME_ROME, GAME_WH3), each at 100 % and at 50 %. Ryse's place behind the tone mapper (DLSS Input on After Tone Mapping, Linear or
// Square Root); the one before it, where FSR always runs: test/tw_ryse_before_tm. Bars, set before any run:
// L1 DLSS Square Root off: a grey of 0.25 (linear) reaches every preset, Ray Reconstruction and FSR as 0.25, and the bridge says
//    "not a root" (the paths read last frame's colour by it). On: as 0.50 for L and M, for Ray Reconstruction after the tone mapper,
//    and for NVIDIA's own preset where that is M (50 %); all else stays 0.25. Off by 0.002 at most (a half float's rounding).
// L2 The exposure sent does not follow the row: Ryse 1 for K, none for L, M and Ray Reconstruction; the others none.
//    Warhammer III hands K the game's exposure as a texture, before the tone mapper alone.
// L3 The row's frame starts the upscaler's history again, on and off; the frames between go on (Ryse also while the rays' copy of
//    last frame's light clears the bridge's flag every frame). Warhammer III at 100 %: never, the row does nothing there.
// L4 The upscaler's 0.5 comes back as 0.5 with the row off and as 0.25 (its square) with it on.
// L5 Warhammer III's particle layer: layer.rgb + (1 - layer.a) x colour (what NVIDIA blends) is the picture with its particles, in the
//    colour's own encoding: at 50 % what the pass without particle rows writes, at 100 % light + T x colour. No value further off
//    than one step of each half float in that sum (layer, its alpha, colour, picture). Picture Before Particles alone: the colour is
//    that pass's to the bit.
//    (Until 12-22: 0.2 % of the picture + 0.00002, finer than half floats hold: the 100 % shader, not touched here, missed it too.)
// L6 Warhammer III takes the game's upscale over only while the helper answers.
// L7 Warhammer III learns the share anew when the display changes and the render size does not.
// L8 FSR's masks in Warhammer III, at 100 and 50 %, over a scene of 0.1: no particle, smoke (T 0.4, no light), fire (T 0.9, light 0.5).
//    AMD's recipe by hand at the tone mapper's scale of 2: composition 0, 0.6, 0.8, the reactive mask half of it; in the first frame,
//    with no scale known, the cover alone: 0.1 for the fire. In the picture's third quarter a see-through 0.3 between the fog and the
//    composite (a waterfall), in its last a see-through 0.25 behind the composite (an outline): both marked too, 0.5543 and 0.4157
//    where no particle covers more. Each pixel of the render size within one step of 255, nothing written beside it, whatever the fog
//    has before its light and the depth of field makes of the colour before the upscaler. Without the depth of field's pass the
//    same, from the colour before the upscaler, which has no blur then; with the fog's extinction behind its light the colour before is the composite's. Said to be written in just
//    those frames: not without a composite, nor for a version that takes no mask (both copies given back), nor with DLSS. The
//    composite's and the depth of field's state is as before our hooks. Three planted shaders miss: without the 0.8, without the tone
//    mapper's scale, both masks swapped.
//    Solid surfaces whose texture moves, in every frame: water (the material's flags 64, written behind the sun light,
//    where the hook takes the material) in the picture's third eighth, a draw of lava over its second to fourth eighth with something
//    solid before all but the fourth: composition 1 on both, whatever smoke is over them, the reactive mask as without them (0.3 under
//    the smoke). Flags 96 and 32 elsewhere are no water. With the lava all behind the solid, without its draw, and without the sun
//    light's hook, none of it is marked. The lava draw's state is as before our hook. Two planted shaders miss: the class left out, the
//    reactive mask 1 too.

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#if defined(GAME_RYSE)
#include "src/games/rysesonofrome/graphics.hpp"
#elif defined(GAME_ROME)
#include "src/games/twromeremastered/dlaa.hpp"
#elif defined(GAME_WH3)
#include "src/games/twwarhammer3/taa_dlss.hpp"
#endif
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "linear DLSS test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

using Microsoft::WRL::ComPtr;

static int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT SRV_UAV = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static mock::Device mock_device;
static mock::CommandList mock_list;
static twattila::dlaa_bridge::Shared shared = {};

struct Made {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11RenderTargetView> rtv;
};

static Made Make(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* data = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  Made made;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr ? &initial : nullptr), made.texture.GetAddressOf())));
  if ((bind & D3D11_BIND_SHADER_RESOURCE) != 0) REQUIRE(SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.srv.GetAddressOf())));
  if ((bind & D3D11_BIND_UNORDERED_ACCESS) != 0) REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.uav.GetAddressOf())));
  if ((bind & D3D11_BIND_RENDER_TARGET) != 0) REQUIRE(SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, made.rtv.GetAddressOf())));
  return made;
}

static twattila::dlaa_bridge::Texture Bridged(DXGI_FORMAT format) {
  const Made made = Make(WIDTH, HEIGHT, format, SRV_UAV);
  return {.texture = made.texture, .srv = made.srv, .uav = made.uav};
}

static float FromHalf(uint16_t value) {
  const uint32_t exponent = (value >> 10) & 0x1Fu;
  const uint32_t mantissa = value & 0x3FFu;
  const float result = (exponent == 0) ? std::ldexp(static_cast<float>(mantissa), -24)
                                       : std::ldexp(static_cast<float>(mantissa | 0x400u), static_cast<int>(exponent) - 25);
  return ((value & 0x8000u) != 0) ? -result : result;
}

static uint16_t ToHalf(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, 4);
  const int exponent = static_cast<int>((bits >> 23) & 0xFFu) - 127 + 15;
  return (exponent <= 0) ? uint16_t{0} : static_cast<uint16_t>((exponent << 10) | ((bits >> 13) & 0x3FFu));
}

using Texel = std::array<uint16_t, 4>;

// The top-left `width` x `height` of a texture, by default an R16G16B16A16_FLOAT one.
template <typename Value = Texel, DXGI_FORMAT FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT>
static std::vector<Value> ReadBack(ID3D11Texture2D* texture, UINT width, UINT height) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = FORMAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  const D3D11_BOX box = {.right = width, .bottom = height, .back = 1};
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture, 0, &box);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<Value> texels(static_cast<size_t>(width) * height);
  for (UINT row = 0; row < height; ++row) {
    std::memcpy(&texels[static_cast<size_t>(row) * width], static_cast<const std::byte*>(mapped.pData) + (static_cast<size_t>(row) * mapped.RowPitch), width * sizeof(Value));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

static float Red(ID3D11Texture2D* texture) { return FromHalf(ReadBack(texture, 1, 1)[0][0]); }

static void Fill(const ComPtr<ID3D11UnorderedAccessView>& uav, float grey) {
  const std::array<float, 4> value = {grey, grey, grey, 1.f};
  context->ClearUnorderedAccessViewFloat(uav.Get(), value.data());
}

struct Feed {
  const char* name;
  bool dlss;
  uint32_t preset;  // NGX's: 11 K, 12 L, 13 M, 0 NVIDIA's choice
  bool reconstruct;
  float exposure;                 // L2
  std::array<bool, 2> root;       // with the row on: at 100 %, at 50 %
};

// What a frame showed.
struct Frame {
  float input;     // the upscaler's colour
  float output;    // its result back in the add-on's hands, linear
  bool says_root;  // the bridge's flag
};

// The game's hook once: the grey 0.25 in, the upscaler's answer 0.5.
static Frame Run(const Feed& feed, bool row, bool half);

#if defined(GAME_RYSE)
constexpr std::array<Feed, 4> FEEDS = {{
    {"K", true, 11, false, 1.f, {false, false}},
    {"M", true, 13, false, 0.f, {true, true}},
    {"L", true, 12, false, 0.f, {true, true}},
    {"Ray Reconstruction, L picked", true, 12, true, 0.f, {true, true}},
}};

static Frame Run(const Feed& feed, bool row, bool half) {
  namespace graphics = rysesonofrome::graphics;
  namespace constants = rysesonofrome::dlss::constants;
  auto& bridge = twattila::dlaa_bridge::bridge;
  const UINT width = half ? WIDTH / 2 : WIDTH;
  const UINT height = half ? HEIGHT / 2 : HEIGHT;
  static std::array<std::array<Made, 2>, 2> pictures;  // by scale: the TAA's colour, its target
  static Made scene_data;                              // the linear depth and the velocity: 0
  static ComPtr<ID3D11VertexShader> vertex_shader;
  static ComPtr<ID3D11Buffer> per_frame;
  static constants::internal::SharedData mirror;
  if (!vertex_shader) {
    REQUIRE(SUCCEEDED(device->CreateVertexShader(__0x52594504.data(), __0x52594504.size(), nullptr, vertex_shader.GetAddressOf())));
    scene_data = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    constexpr std::array<float, 4> ZERO = {};
    context->ClearRenderTargetView(scene_data.rtv.Get(), ZERO.data());
    // The camera: view-projection rows (z / w rises with distance), then its position in row 6.
    constexpr std::array<float, 28> CAMERA = {1.f, 0.f, 0.f, 0.f, 0.f, 1.7777778f, 0.f, 0.f, 0.f, 0.f, 1.f, -.1f, 0.f, 0.f, 1.f, 0.f};
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(CAMERA), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = CAMERA.data()};
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, per_frame.GetAddressOf())));
    constants::internal::shared.data = &mirror;
    constants::Watch(per_frame.Get(), sizeof(CAMERA));
    constants::internal::OnUpdateBufferRegion(&mock_device, CAMERA.data(), {reinterpret_cast<uint64_t>(per_frame.Get())}, 0, sizeof(CAMERA));
  }
  auto& [colour, target] = pictures[half ? 1 : 0];
  if (!colour.texture) {
    colour = Make(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    target = Make(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    const float encoded = std::pow(.25f, 1.f / 2.2f);
    const std::array<float, 4> grey = {encoded, encoded, encoded, 1.f};
    context->ClearRenderTargetView(colour.rtv.Get(), grey.data());
  }
  graphics::requested_mode.store(half ? graphics::AAMode::DLSS_PERFORMANCE : graphics::AAMode::DLAA);
  graphics::preset.store(feed.preset);
  graphics::upscaler.store(static_cast<int>(feed.dlss ? twattila::dlaa_bridge::UPSCALER_DLSS : twattila::dlaa_bridge::UPSCALER_FSR));
  graphics::dlss_input.store(row ? 2 : 1);
  graphics::state.device = &mock_device;
  graphics::state.display_width = WIDTH;
  graphics::state.display_height = HEIGHT;
  ++graphics::state.frame;
  bridge.upscaler = feed.dlss ? twattila::dlaa_bridge::UPSCALER_DLSS : twattila::dlaa_bridge::UPSCALER_FSR;
  bridge.guides = feed.reconstruct;
  bridge.ray_tracing = feed.reconstruct;
  rysesonofrome::upscaling::SetUse({.ray_tracing = feed.reconstruct, .guides = feed.reconstruct, .upscaler = bridge.upscaler + 1, .ray_reconstruction = (feed.reconstruct ? 1u : 0u)});
  rysesonofrome::ray_tracing::internal::state.guides_frame = rysesonofrome::ray_tracing::internal::state.frame - (feed.reconstruct ? 0 : 1);
  // The rays' copy of last frame's light (ray_tracing.hpp): it is linear.
  bridge.color_square_root = false;

  Fill(bridge.output.uav, .5f);
  context->ClearState();
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->VSSetConstantBuffers(2, 1, per_frame.GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 3> sources = {scene_data.srv.Get(), scene_data.srv.Get(), colour.srv.Get()};
  context->PSSetShaderResources(2, static_cast<UINT>(sources.size()), sources.data());
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
      .cmd_list = &mock_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
  graphics::OnTaaDraw(command);
  context->ClearState();
  CHECK("setup", graphics::runtime.last_frame == graphics::state.frame);
  if (graphics::runtime.last_frame != graphics::state.frame) std::printf("  status: %s\n", graphics::state.status.c_str());
  return {.input = Red(bridge.color.texture.Get()), .output = Red(graphics::runtime.output.resource.Get()), .says_root = bridge.color_square_root};
}

#elif defined(GAME_ROME)
// The two After choices of DLSS Input. FSR always runs before the tone mapper (tw_romer_before_tm).
constexpr std::array<Feed, 4> FEEDS = {{
    {"K", true, 11, false, 0.f, {false, false}},
    {"M", true, 13, false, 0.f, {true, true}},
    {"L", true, 12, false, 0.f, {true, true}},
    {"NVIDIA's choice (K at 100 %, M at 50 %)", true, 0, false, 0.f, {false, true}},
}};

static Frame Run(const Feed& feed, bool row, bool half) {
  namespace dlaa = twromeremastered::dlaa;
  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& state = dlaa::internal::state;
  const UINT width = half ? WIDTH / 2 : WIDTH;
  const UINT height = half ? HEIGHT / 2 : HEIGHT;
  static std::array<std::array<Made, 2>, 2> scenes;  // by scale: the tone mapper's target, the depth
  auto& [target, depth] = scenes[half ? 1 : 0];
  if (!target.texture) {
    target = Make(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    depth = Make(width, height, DXGI_FORMAT_R32_FLOAT, SRV_UAV);
    Fill(depth.uav, .5f);
  }
  dlaa::sliders = {.method = 5.f,
                   .dlss_input = (row ? 2.f : 1.f),
                   .dlaa_preset = (feed.preset == 11 ? 0.f : (feed.preset == 13 ? 1.f : (feed.preset == 12 ? 2.f : 3.f)))};
  REQUIRE(twattila::feature_settings::AaSettings(dlaa::sliders).dlaa_preset == feed.preset);
  bridge.upscaler = twattila::anti_aliasing::UpscalerOf(twattila::feature_settings::AaSettings(dlaa::sliders).method);
  bridge.fg_backend = twattila::feature_settings::AaSettings(dlaa::sliders).frame_backend;
  ++state.frame;
  state.upscaler = {WIDTH, HEIGHT};
  state.upscaler_frame = half ? state.frame - 1 : 0;
  constexpr std::array<float, 16> IDENTITY = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
  state.camera = {.view = IDENTITY, .projection = IDENTITY, .view_projection = IDENTITY, .jittered_view_projection = IDENTITY,
                  .inverse_view_projection = IDENTITY, .frame = state.frame};
  state.depth = depth.srv;
  state.depth_size = {width, height};
  state.depth_frame = state.frame;

  Fill(bridge.output.uav, .5f);
  const float encoded = std::pow(.25f, 1.f / 2.2f);
  const std::array<float, 4> grey = {encoded, encoded, encoded, 1.f};
  context->ClearRenderTargetView(target.rtv.Get(), grey.data());
  context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
  dlaa::OnToneMapped(&mock_list);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  CHECK("setup", state.evaluated_frame == state.frame);
  return {.input = Red(bridge.color.texture.Get()), .output = std::pow(Red(dlaa::internal::objects.result.Get()), 2.2f), .says_root = bridge.color_square_root};
}

#elif defined(GAME_WH3)
// The two After choices of DLSS Input, which act below 100 % only. FSR always runs before the tone mapper (tw_wh3_before_tm).
constexpr std::array<Feed, 5> FEEDS = {{
    {"K", true, 11, false, 0.f, {false, false}},
    {"M", true, 13, false, 0.f, {false, true}},
    {"L", true, 12, false, 0.f, {false, true}},
    {"NVIDIA's choice (K at 100 %, M at 50 %)", true, 0, false, 0.f, {false, true}},
    {"Ray Reconstruction, L picked", true, 12, true, 0.f, {false, true}},
}};

namespace dlss = twwarhammer3::taa_dlss;

// The scene's textures (100 %: the TAA's colour, linear; 50 %: the tone mapper's picture, gamma 2.2), and the TAA's others.
struct Scene {
  Made colour = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, SRV_UAV | D3D11_BIND_RENDER_TARGET);
  Made target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, SRV_UAV);
  Made depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, SRV_UAV);
  Made velocity = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT, SRV_UAV);
};
static Scene& TheScene() {
  static Scene scene;
  return scene;
}

// The hook of one frame on what `colour` holds; the picture's result is in the returned texture.
static ID3D11Texture2D* Hook(const Feed& feed, bool row, bool half) {
  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& state = dlss::internal::state;
  Scene& scene = TheScene();
  state.settings = {};
  state.settings.method = feed.dlss ? twattila::anti_aliasing::Method::DLAA : twattila::anti_aliasing::Method::FSR;
  state.settings.dlaa_preset = feed.preset;
  state.settings.ray_reconstruction = feed.reconstruct;
  state.settings.reflection_distance_hint = false;
  state.settings.frame_gamma = 2.2f;
  state.settings.before_tone_map = false;
  state.settings.tone_mapped_root = row;
  ++state.frame;
  state.guides_frame = state.frame - (feed.reconstruct ? 0 : 1);
  state.rr_particles_frame = state.frame;
  state.rr_before_particles_frame = state.frame;
  state.camera_seen = true;
  bridge.upscaler = twattila::anti_aliasing::UpscalerOf(state.settings.method);
  bridge.fg_backend = state.settings.frame_backend;
  bridge.guides = feed.reconstruct;
  // Before the tone mapper K takes the game's own exposure, here K and NVIDIA's choice at 100 %.
  bridge.options.exposure_texture = !half && !feed.reconstruct && (feed.preset == 11 || feed.preset == 0);
  bridge.options.fsr_masks = false;
  const auto bit = [](twattila::dlaa_bridge::RrExtraInput input) { return 1u << input; };
  bridge.rr_extra = feed.reconstruct ? ((dlss::rr_particle_layer_row != 0.f ? bit(twattila::dlaa_bridge::RR_EXTRA_PARTICLE_LAYER) : 0u)
                                        | (dlss::rr_color_before_row != 0.f && dlss::rr_particle_layer_row == 0.f ? bit(twattila::dlaa_bridge::RR_EXTRA_COLOR_BEFORE) : 0u)
                                        | (dlss::rr_dof_guide_row != 0.f && !half ? bit(twattila::dlaa_bridge::RR_EXTRA_DOF_GUIDE) : 0u))
                                     : 0u;
  Fill(bridge.output.uav, .5f);
  if (half) {
    state.learned_size = {WIDTH / 2, HEIGHT / 2};
    state.taa_reset = false;
    state.tonemap_at_render_size = true;
    context->OMSetRenderTargets(1, scene.colour.rtv.GetAddressOf(), nullptr);
    dlss::OnTonemapDrawnAtRenderSize(&mock_list, scene.colour.srv.Get(), scene.colour.uav.Get());
    context->OMSetRenderTargets(0, nullptr, nullptr);
  } else {
    const std::array<ID3D11ShaderResourceView*, 5> sources = {scene.depth.srv.Get(), nullptr, scene.velocity.srv.Get(), nullptr, scene.colour.srv.Get()};
    context->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
    context->CSSetUnorderedAccessViews(1, 1, scene.target.uav.GetAddressOf(), nullptr);
    dlss::internal::Resolve(context.Get());
    context->ClearState();
  }
  CHECK("setup", state.evaluated_frame == state.frame);
  return half ? scene.colour.texture.Get() : scene.target.texture.Get();
}

static Frame Run(const Feed& feed, bool row, bool half) {
  auto& bridge = twattila::dlaa_bridge::bridge;
  Fill(TheScene().colour.uav, half ? std::pow(.25f, 1.f / 2.2f) : .25f);
  const float output = Red(Hook(feed, row, half));
  return {.input = Red(bridge.color.texture.Get()), .output = (half ? std::pow(output, 2.2f) : output), .says_root = bridge.color_square_root};
}

// L5.
static void Particles() {
  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& objects = dlss::internal::state.objects;
  Scene& scene = TheScene();
  std::mt19937 random(2745);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  // `scale` x a cube, so dark values are common; alpha 0 to 1. A quarter of the texels: no particle (light 0, T 1).
  std::vector<uint8_t> empty(size_t{WIDTH} * HEIGHT);
  for (auto& texel : empty) texel = (random() & 3u) == 0u ? 1 : 0;
  const auto noise = [&](float scale, bool particles) {
    std::vector<Texel> texels(size_t{WIDTH} * HEIGHT);
    for (size_t index = 0; index < texels.size(); ++index) {
      const bool none = particles && empty[index] != 0;
      for (size_t channel = 0; channel < 3; ++channel) {
        const float value = unit(random);
        texels[index][channel] = none ? uint16_t{0} : ToHalf(scale * value * value * value);
      }
      texels[index][3] = ToHalf(none ? 1.f : unit(random));
    }
    return Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, texels.data(), WIDTH * sizeof(Texel));
  };
  const Made picture = noise(2.f, false);
  const Made light = noise(1.f, true);
  const Made before = noise(2.f, false);
  bridge.rr_extra_textures[twattila::dlaa_bridge::RR_EXTRA_PARTICLE_LAYER] = Bridged(DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.rr_extra_textures[twattila::dlaa_bridge::RR_EXTRA_COLOR_BEFORE] = Bridged(DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Feed& feed = FEEDS[4];
  const auto run = [&](bool layer, bool colour_before, bool row, bool half) {
    dlss::rr_particle_layer_row = layer ? 1.f : 0.f;
    dlss::rr_color_before_row = colour_before ? 1.f : 0.f;
    objects.rr_particles = {.texture = light.texture, .srv = light.srv};
    objects.rr_before_particles = {.texture = before.texture, .srv = before.srv};
    context->CopyResource(scene.colour.texture.Get(), picture.texture.Get());
    Hook(feed, row, half);
    return ReadBack(bridge.color.texture.Get(), (half ? WIDTH / 2 : WIDTH), (half ? HEIGHT / 2 : HEIGHT));
  };
  for (const bool half : {true, false}) {
    const UINT width = half ? WIDTH / 2 : WIDTH;
    const UINT height = half ? HEIGHT / 2 : HEIGHT;
    for (const bool row : {false, true}) {
      const std::vector<Texel> whole = run(false, false, row, half);
      const std::vector<Texel> colour = run(true, false, row, half);
      const std::vector<Texel> layer = ReadBack(bridge.rr_extra_textures[twattila::dlaa_bridge::RR_EXTRA_PARTICLE_LAYER].texture.Get(), width, height);
      const std::vector<Texel> particles = ReadBack(light.texture.Get(), width, height);
      size_t changed = 0;
      size_t past_rounding = 0;
      double worst = 0.;
      // A stored half float's largest error: one step of its size.
      const auto step = [](double value) { return std::ldexp(1., std::max(static_cast<int>(std::floor(std::log2(std::max(value, 1e-9)))), -14) - 10); };
      for (size_t index = 0; index < whole.size(); ++index) {
        for (size_t channel = 0; channel < 3; ++channel) {
          const double blended = FromHalf(layer[index][channel]) + ((1. - FromHalf(layer[index][3])) * FromHalf(colour[index][channel]));
          const double want = half ? double{FromHalf(whole[index][channel])}
                                   : FromHalf(particles[index][channel]) + (double{FromHalf(particles[index][3])} * FromHalf(whole[index][channel]));
          const double off = std::abs(blended - want);
          worst = std::max(worst, off / (want + .01));
          // The bar: what the half floats of the layer, its alpha, the colour and the picture can add up to.
          const double without = FromHalf(colour[index][channel]);
          const double rounding = step(FromHalf(layer[index][channel])) + (step(FromHalf(layer[index][3])) * without)
                                  + (half ? ((1. - FromHalf(layer[index][3])) * step(without)) + step(want) : 0.);
          if (off > (1.01 * rounding) + (1e-6 * want)) ++past_rounding;
          if (colour[index][channel] != whole[index][channel]) ++changed;
        }
      }
      std::printf("L5 particle layer at %s, DLSS Square Root %s: %zu of %zu values past the half floats' own rounding (want 0), the worst %.5f of the picture; the colour is without particles in %zu\n",
                  (half ? "50 %" : "100 %"), (row ? "on" : "off"), past_rounding, whole.size() * 3, worst, changed);
      CHECK("L5", past_rounding == 0);
      if (half) {
        CHECK("L5", changed > whole.size());  // the layer row does something: most texels have a particle
        CHECK("L5", run(false, true, row, half) == whole);
      }
    }
  }
  dlss::rr_particle_layer_row = 0.f;
  dlss::rr_color_before_row = 0.f;
}

// L6 and L7: at 50 % after the tone mapper.
static void Waiting() {
  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& state = dlss::internal::state;
  Scene& scene = TheScene();
  constexpr std::array<uint32_t, 4> NOTHING = {};
  const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(NOTHING), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = NOTHING.data()};
  ComPtr<ID3D11Buffer> camera;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, camera.GetAddressOf())));
  struct Case {
    const char* name;
    uint32_t ready;
    bool opening;
    bool taken;
  };
  constexpr std::array<Case, 5> CASES = {{
      {"up", twattila::dlaa_bridge::READY_UP, false, true},
      {"starting", 0, false, false},
      {"warming ahead", twattila::dlaa_bridge::READY_WARMING, false, false},
      {"opening", twattila::dlaa_bridge::READY_UP, true, false},
      {"up again", twattila::dlaa_bridge::READY_UP, false, true},
  }};
  // A frame's TAA whose camera draws 1920 x 1080 of `screen` into `target`.
  const auto resolve = [&](const std::array<float, 2>& screen, const Made& target) {
    ++state.frame;
    state.guides_frame = state.frame - 1;
    state.below_100 = true;
    state.uploaded_sizes[reinterpret_cast<uint64_t>(camera.Get())] = {.screen = screen, .viewport = {static_cast<float>(WIDTH / 2), static_cast<float>(HEIGHT / 2)}};
    const std::array<ID3D11ShaderResourceView*, 5> sources = {scene.depth.srv.Get(), nullptr, scene.velocity.srv.Get(), nullptr, scene.colour.srv.Get()};
    context->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
    context->CSSetUnorderedAccessViews(1, 1, target.uav.GetAddressOf(), nullptr);
    context->CSSetConstantBuffers(0, 1, camera.GetAddressOf());
    dlss::internal::Resolve(context.Get());
    context->ClearState();
  };
  constexpr std::array<float, 2> SCREEN = {static_cast<float>(WIDTH), static_cast<float>(HEIGHT)};
  for (const Case& wanted : CASES) {
    Hook(FEEDS[0], false, true);  // its settings, its set
    state.good_sizes.assign(1, std::array<UINT, 2>{WIDTH / 2, HEIGHT / 2});
    state.learned_size = {};
    shared.ready = wanted.ready;
    bridge.opening.active = wanted.opening;
    resolve(SCREEN, scene.target);
    shared.ready = twattila::dlaa_bridge::READY_UP;
    bridge.opening.active = false;
    const bool taken = state.scaled_frame == state.frame;
    std::printf("L6 50 %%, the helper %s: the game's upscale is taken over: %d (want %d)\n", wanted.name, taken ? 1 : 0, wanted.taken ? 1 : 0);
    CHECK("L6", taken == wanted.taken);
  }
  // L7: the same render size of a smaller display is another share: 50 % of 4K, then 75 % of 2560 x 1440. Without the main view's camera:
  // the size is learned, and no set is made for that display.
  const float before = state.learned_share;
  const Made smaller = Make(2560, 1440, DXGI_FORMAT_R16G16B16A16_FLOAT, SRV_UAV);
  state.camera_seen = false;
  resolve({2560.f, 1440.f}, smaller);
  std::printf("L7 1920 x 1080 of 3840 x 2160, then of 2560 x 1440: the share is %.2f, then %.2f (want 0.50, 0.75)\n", before, state.learned_share);
  CHECK("L7", before == .5f && state.learned_share == .75f && state.scale_proof == dlss::internal::ScaleProof::GOOD);
  state.below_100 = false;
  state.uploaded_sizes.clear();
}

// L8.
static ComPtr<ID3DBlob> Compile(std::string_view source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no compiler");
    REQUIRE(false);
  }
  return code;
}

static void Masks() {
  using enum twattila::dlaa_bridge::FsrMask;
  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& state = dlss::internal::state;
  Scene& scene = TheScene();
  // The game's composite in short: its light and its T by thirds of the width, blended as light + T x the scene; the interface's target.
  const auto vertex_code = Compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, 0, 1); }", "vs_5_0");
  const auto pixel_code = Compile(
      "cbuffer c : register(b0) { float g_width; }\n"
      "void main(float4 p : SV_Position, out float4 o0 : SV_Target0, out float4 o1 : SV_Target1) {\n"
      "  const uint third = uint(p.x * 3.f / g_width);\n"
      "  o0 = third == 0 ? float4(0, 0, 0, 1) : (third == 1 ? float4(0, 0, 0, .4f) : float4(.5f, .5f, .5f, .9f));\n"
      "  o1 = 0;\n"
      "}",
      "ps_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, pixel_shader.GetAddressOf())));
  D3D11_BLEND_DESC blend_desc = {};
  blend_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD,
                                .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  ComPtr<ID3D11BlendState> blend;
  REQUIRE(SUCCEEDED(device->CreateBlendState(&blend_desc, blend.GetAddressOf())));
  const auto constants = [](const std::array<float, 4>& values) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
    ComPtr<ID3D11Buffer> buffer;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf())));
    return buffer;
  };
  const Made interface_target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET);
  const Made flags = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, SRV_UAV);
  const Made resolved_depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, SRV_UAV);
  // The G-buffer's material, and the lava's draw: a sloped triangle over the viewport, its depth tested and written.
  const Made material = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
  const auto slope_code = Compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 2 ? 3 : -1, id == 1 ? 3 : -1, id == 1 ? .9f : .3f, 1); }", "vs_5_0");
  const auto lava_code = Compile("float4 main() : SV_Target { return float4(.6f, .6f, .6f, 1); }", "ps_5_0");
  ComPtr<ID3D11VertexShader> slope_shader;
  ComPtr<ID3D11PixelShader> lava_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(slope_code->GetBufferPointer(), slope_code->GetBufferSize(), nullptr, slope_shader.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreatePixelShader(lava_code->GetBufferPointer(), lava_code->GetBufferSize(), nullptr, lava_shader.GetAddressOf())));
  const D3D11_TEXTURE2D_DESC depth_buffer_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT,
                                                  .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  ComPtr<ID3D11Texture2D> depth_buffer;
  ComPtr<ID3D11DepthStencilView> depth_view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&depth_buffer_desc, nullptr, depth_buffer.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth_buffer.Get(), nullptr, depth_view.GetAddressOf())));
  const D3D11_DEPTH_STENCIL_DESC depth_test_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
  ComPtr<ID3D11DepthStencilState> depth_test;
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&depth_test_desc, depth_test.GetAddressOf())));
  constexpr std::array<uint32_t, 3> TRIANGLE = {0, 1, 2};
  const D3D11_BUFFER_DESC indices_desc = {.ByteWidth = sizeof(TRIANGLE), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_INDEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA indices_data = {.pSysMem = TRIANGLE.data()};
  ComPtr<ID3D11Buffer> indices;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&indices_desc, &indices_data, indices.GetAddressOf())));
  // Its brightness (squared: the scale of 2), no automatic exposure.
  const auto tone_mapping = constants({std::sqrt(2.f), 0.f, 0.f, 0.f});
  const auto camera = constants({});
  constexpr uint32_t TAKES = twattila::dlaa_bridge::FSR_INPUT_REACTIVE | twattila::dlaa_bridge::FSR_INPUT_COMPOSITION;
  bridge.fsr_masks = {Bridged(DXGI_FORMAT_R8_UNORM), Bridged(DXGI_FORMAT_R8_UNORM)};

  ComPtr<ID3D11DeviceContext1> context1;
  REQUIRE(SUCCEEDED(context.As(&context1)));
  enum class Lava : uint8_t { SEEN, HIDDEN, NONE };
  struct Passes {
    bool composite = true;
    bool extinction_last = false;
    bool depth_of_field = true;
    bool sun = true;
    Lava lava = Lava::SEEN;
  };
  // One frame, each pass with our hook: the sun light, the water and the lava behind it, the fog, the composite with a see-through thing before and behind it, the depth of field, the
  // TAA's place, the tone mapper's end.
  const auto play = [&](twattila::anti_aliasing::Method method, bool half, const Passes& passes = {}) {
    const UINT width = half ? WIDTH / 2 : WIDTH;
    const UINT height = half ? HEIGHT / 2 : HEIGHT;
    state.settings = {};
    state.settings.method = method;
    state.settings.before_tone_map = true;
    state.settings.dlaa_preset = 12;
    ++state.frame;
    state.camera_seen = true;
    state.below_100 = half;
    if (half) {
      state.uploaded_sizes[reinterpret_cast<uint64_t>(camera.Get())] = {.screen = {static_cast<float>(WIDTH), static_cast<float>(HEIGHT)},
                                                                         .viewport = {static_cast<float>(width), static_cast<float>(height)}};
    } else {
      state.scale_proof = dlss::internal::ScaleProof::NONE;
    }
    bridge.upscaler = twattila::anti_aliasing::UpscalerOf(method);
    bridge.fg_backend = state.settings.frame_backend;
    bridge.guides = false;
    bridge.rr_extra = 0;
    bridge.options.exposure_texture = false;
    bridge.options.fsr_masks = method == twattila::anti_aliasing::Method::FSR;
    for (const auto& mask : bridge.fsr_masks) Fill(mask.uav, .5f);
    Fill(bridge.output.uav, .5f);
    namespace actions = renodx::utils::command_action;
    const auto cover = [&](UINT top, UINT bottom, float grey) {
      const std::array<float, 4> value = {grey, grey, grey, 1.f};
      const D3D11_RECT rows = {.left = 0, .top = static_cast<LONG>(top), .right = static_cast<LONG>(width), .bottom = static_cast<LONG>(bottom)};
      context1->ClearView(scene.colour.rtv.Get(), value.data(), &rows, 1);
    };
    const auto fog = [&](uint32_t shader_hash) {
      actions::CommandContext<actions::DrawArguments> draw = {.cmd_list = &mock_list, .arguments = {.vertex_count = 4, .instance_count = 1}, .matched_shader_hash = shader_hash};
      const auto followed = dlss::internal::OnFog(draw);
      Fill(scene.colour.uav, (shader_hash == dlss::internal::FOG_EXTINCTION ? .05f : .1f));
      if (followed.post_callback != nullptr) followed.post_callback(draw, nullptr);
    };
    // Every surface's flags 32, then the sun light's hook, then the water's 64 and other surfaces' 96.
    const auto flag = [&](UINT top, UINT bottom, float flags) {
      const std::array<float, 4> value = {0.f, 0.f, 0.f, flags / 255.f};
      const D3D11_RECT rows = {.left = 0, .top = static_cast<LONG>(top), .right = static_cast<LONG>(width), .bottom = static_cast<LONG>(bottom)};
      context1->ClearView(material.rtv.Get(), value.data(), &rows, 1);
    };
    flag(0, height, 32.f);
    if (passes.sun) {
      const std::array<ID3D11ShaderResourceView*, 3> gbuffer = {scene.colour.srv.Get(), scene.colour.srv.Get(), material.srv.Get()};
      context->PSSetShaderResources(7, static_cast<UINT>(gbuffer.size()), gbuffer.data());
      dlss::WriteGuides(context.Get(), 7, 1, 1.f);
      context->ClearState();
    }
    flag(height / 4, height * 3 / 8, 64.f);
    flag(height / 2, height, 96.f);
    context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
    const auto over = [&](UINT top, UINT bottom, float far_depth) {
      const D3D11_VIEWPORT viewport = {.TopLeftY = static_cast<float>(top), .Width = static_cast<float>(width), .Height = static_cast<float>(bottom - top), .MaxDepth = far_depth};
      context->RSSetViewports(1, &viewport);
    };
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(slope_shader.Get(), nullptr, 0);
    context->OMSetRenderTargets(0, nullptr, depth_view.Get());
    context->OMSetDepthStencilState(depth_test.Get(), 0);
    over(0, (passes.lava == Lava::HIDDEN ? height / 2 : height * 3 / 8), .1f);
    context->Draw(3, 0);
    if (passes.lava != Lava::NONE) {
      constexpr std::array<float, 4> FACTOR = {.5f, .25f, 1.f, .75f};
      over(height / 8, height / 2, 1.f);
      context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R32_UINT, 0);
      context->PSSetShader(lava_shader.Get(), nullptr, 0);
      context->OMSetRenderTargets(1, scene.colour.rtv.GetAddressOf(), depth_view.Get());
      context->OMSetDepthStencilState(depth_test.Get(), 5);
      context->OMSetBlendState(blend.Get(), FACTOR.data(), 0x3FFFFFFFu);
      actions::CommandContext<actions::DrawIndexedArguments> draw = {.cmd_list = &mock_list, .arguments = {.index_count = 3, .instance_count = 1},
                                                                     .matched_shader_hash = dlss::internal::LAVA_SHADERS[0]};
      const auto followed = dlss::internal::OnMovingSurface(draw);
      CHECK("L8", method == twattila::anti_aliasing::Method::FSR || followed.post_callback == nullptr);
      context->DrawIndexedInstanced(3, 1, 0, 0, 0);
      if (followed.post_callback != nullptr) followed.post_callback(draw, nullptr);
      ComPtr<ID3D11RenderTargetView> bound;
      ComPtr<ID3D11DepthStencilView> bound_depth;
      ComPtr<ID3D11DepthStencilState> bound_test;
      ComPtr<ID3D11BlendState> bound_blend;
      ComPtr<ID3D11PixelShader> bound_shader;
      std::array<float, 4> bound_factor = {};
      UINT bound_mask = 0;
      UINT bound_reference = 0;
      context->OMGetRenderTargets(1, bound.GetAddressOf(), bound_depth.GetAddressOf());
      context->OMGetDepthStencilState(bound_test.GetAddressOf(), &bound_reference);
      context->OMGetBlendState(bound_blend.GetAddressOf(), bound_factor.data(), &bound_mask);
      context->PSGetShader(bound_shader.GetAddressOf(), nullptr, nullptr);
      CHECK("L8", bound == scene.colour.rtv && bound_depth == depth_view && bound_test == depth_test && bound_reference == 5);
      CHECK("L8", bound_shader == lava_shader && bound_blend == blend && bound_factor == FACTOR && bound_mask == 0x3FFFFFFFu);
    }
    context->ClearState();
    context->OMSetRenderTargets(1, scene.colour.rtv.GetAddressOf(), nullptr);
    Fill(scene.colour.uav, .7f);
    if (!passes.extinction_last) fog(dlss::internal::FOG_EXTINCTION);
    fog(dlss::internal::FOG_LIGHTS[0]);
    if (passes.extinction_last) {
      fog(dlss::internal::FOG_EXTINCTION);
      Fill(scene.colour.uav, .1f);
    }
    context->ClearState();
    cover(height / 2, height * 3 / 4, .3f);
    if (passes.composite) {
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
      const auto thirds = constants({viewport.Width, 0.f, 0.f, 0.f});
      const std::array<ID3D11RenderTargetView*, 2> targets = {scene.colour.rtv.Get(), interface_target.rtv.Get()};
      constexpr std::array<float, 4> FACTOR = {.25f, .5f, .75f, 1.f};
      context->RSSetViewports(1, &viewport);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->PSSetShader(pixel_shader.Get(), nullptr, 0);
      context->PSSetConstantBuffers(0, 1, thirds.GetAddressOf());
      context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
      context->OMSetBlendState(blend.Get(), FACTOR.data(), 0x7FFFFFFFu);
      actions::CommandContext<actions::DrawArguments> draw = {.cmd_list = &mock_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .matched_shader_hash = 0x43606BB8u};
      const auto followed = dlss::internal::OnParticleComposite(draw);
      std::array<ComPtr<ID3D11RenderTargetView>, 2> bound;
      ComPtr<ID3D11BlendState> bound_blend;
      std::array<float, 4> bound_factor = {};
      UINT bound_mask = 0;
      std::array<ID3D11RenderTargetView*, 2> views = {};
      context->OMGetRenderTargets(static_cast<UINT>(views.size()), views.data(), nullptr);
      bound[0].Attach(views[0]);
      bound[1].Attach(views[1]);
      context->OMGetBlendState(bound_blend.GetAddressOf(), bound_factor.data(), &bound_mask);
      CHECK("L8", followed.post_callback == nullptr && bound[0] == scene.colour.rtv && bound[1] == interface_target.rtv);
      CHECK("L8", bound_blend == blend && bound_factor == FACTOR && bound_mask == 0x7FFFFFFFu);
      context->DrawInstanced(3, 1, 0, 0);
      context->ClearState();
      CHECK("L8", std::abs(FromHalf(ReadBack(scene.colour.texture.Get(), width, 1)[width - 1][0]) - .59f) < .001f);  // the game's own draw stands
    }
    cover(height * 3 / 4, height, .25f);
    if (passes.depth_of_field) {
      actions::CommandContext<actions::DispatchArguments> dispatch = {.cmd_list = &mock_list, .arguments = {.group_count_x = 1, .group_count_y = 1, .group_count_z = 1},
                                                                      .matched_shader_hash = 0x2A0D335Cu};
      context->CSSetShaderResources(3, 1, scene.colour.srv.GetAddressOf());
      const auto followed = dlss::internal::OnSeeThroughDone(dispatch);
      ComPtr<ID3D11ShaderResourceView> bound;
      ComPtr<ID3D11UnorderedAccessView> bound_output;
      context->CSGetShaderResources(3, 1, bound.GetAddressOf());
      context->CSGetUnorderedAccessViews(0, 1, bound_output.GetAddressOf());
      CHECK("L8", followed.post_callback == nullptr && bound == scene.colour.srv && !bound_output);
      context->ClearState();
    }
    if (passes.depth_of_field) Fill(scene.colour.uav, .9f);  // the blurred picture: what no mask may be made of
    const std::array<ID3D11ShaderResourceView*, 5> sources = {scene.depth.srv.Get(), nullptr, scene.velocity.srv.Get(), nullptr, scene.colour.srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 3> outputs = {flags.uav.Get(), scene.target.uav.Get(), resolved_depth.uav.Get()};
    context->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
    context->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
    context->CSSetConstantBuffers(0, 1, camera.GetAddressOf());
    dlss::internal::Resolve(context.Get());
    context->ClearState();
    CHECK("setup", state.evaluated_frame == state.frame && (state.whole_picture_frame == state.frame) == half);
    context->PSSetConstantBuffers(3, 1, tone_mapping.GetAddressOf());
    dlss::OnTonemapEnd(&mock_list);
    context->ClearState();
    return shared.fsr_masks_written != 0;
  };
  // Composition by the rows (upper half, third quarter, last quarter) and the thirds of the width; the reactive mask is half of it.
  using Want = std::array<std::array<float, 3>, 3>;
  // Over it 1 in the composition alone: on the water, on the lava.
  struct Moving {
    bool water = true;
    bool lava = true;
  };
  // Values further off than one step of 255 from `want`, and any written beside the render size: not looked at in a size's first frame,
  // whose masks were first made for the size before (FSR reads none there).
  const auto wrong = [&](bool half, const Want& want, const Moving& moving = {}, bool first_frame = false) {
    const UINT width = half ? WIDTH / 2 : WIDTH;
    const UINT height = half ? HEIGHT / 2 : HEIGHT;
    size_t count = 0;
    for (const auto mask : {FSR_MASK_COMPOSITION, FSR_MASK_REACTIVE}) {
      const auto values = ReadBack<uint8_t, DXGI_FORMAT_R8_UNORM>(bridge.fsr_masks[mask].texture.Get(), WIDTH, HEIGHT);
      const float share = (mask == FSR_MASK_COMPOSITION ? 1.f : .5f);
      for (UINT y = 0; y < HEIGHT; ++y) {
        const size_t rows = (y < height / 2 ? 0 : (y < height * 3 / 4 ? 1 : 2));
        const bool marked = mask == FSR_MASK_COMPOSITION
                            && ((moving.water && y >= height / 4 && y < height * 3 / 8) || (moving.lava && y >= height * 3 / 8 && y < height / 2));
        for (UINT x = 0; x < WIDTH; ++x) {
          if (first_frame && (x >= width || y >= height)) continue;
          const float cover = marked ? 1.f : (share * want[rows][static_cast<UINT>((static_cast<float>(x) + .5f) * 3.f / static_cast<float>(width))]);
          const float expected = (x < width && y < height) ? cover : .5f;
          if (std::abs(static_cast<float>(values[(static_cast<size_t>(y) * WIDTH) + x]) - (expected * 255.f)) > 1.01f) ++count;
        }
      }
    }
    return count;
  };
  constexpr Want COVER = {{{0.f, .6f, .1f}, {0.f, .6f, .1f}, {0.f, .6f, .1f}}};
  // 0.8 x sqrt(3) x: (0.6 - 0.2), (0.5 - 0.2); the fire over the waterfall is cut to 1: 0.8 x 1.
  constexpr Want WANT = {{{0.f, .6f, .8f}, {.5543f, .6f, .8f}, {.4157f, .6f, .4157f}}};
  // The waterfall in both pictures: only what covers it is marked, the fire by 0.8 x sqrt(3) x (1 - 0.6).
  constexpr Want LATE = {{{0.f, .6f, .8f}, {0.f, .6f, .5543f}, {.4157f, .6f, .4157f}}};
  using twattila::anti_aliasing::Method;
  for (const bool half : {false, true}) {
    const char* const scale = half ? "50 %" : "100 %";
    state.scale_proof = dlss::internal::ScaleProof::NONE;
    state.learned_size = {};
    state.exposure_frame = UINT64_MAX;
    state.objects.rr_particles = {};
    state.objects.rr_before_particles = {};
    shared.fsr_inputs = TAKES;
    const bool first = play(Method::FSR, half);
    const size_t first_wrong = wrong(half, COVER, {}, true);
    const bool second = play(Method::FSR, half);
    const size_t second_wrong = wrong(half, WANT);
    std::printf("L8 %s: the first frame's masks written %d, %zu values off; the second's %d, %zu off (want 1 0 1 0)\n", scale, first ? 1 : 0, first_wrong, second ? 1 : 0, second_wrong);
    CHECK("L8", first && first_wrong == 0);
    CHECK("L8", second && second_wrong == 0);
    const bool no_field = play(Method::FSR, half, {.depth_of_field = false});
    const size_t no_field_wrong = wrong(half, WANT);
    const bool late = play(Method::FSR, half, {.extinction_last = true});
    const size_t late_wrong = wrong(half, LATE);
    std::printf("L8 %s: without the depth of field's pass written %d, %zu off; with the extinction last %d, %zu off (want 1 0 1 0)\n", scale, no_field ? 1 : 0, no_field_wrong, late ? 1 : 0, late_wrong);
    CHECK("L8", no_field && no_field_wrong == 0);
    CHECK("L8", late && late_wrong == 0);
    // Not drawn first: the texture still holds the lava of the frame before.
    play(Method::FSR, half, {.lava = Lava::NONE});
    const size_t no_lava_wrong = wrong(half, WANT, {.lava = false});
    play(Method::FSR, half, {.lava = Lava::HIDDEN});
    const size_t hidden_wrong = wrong(half, WANT, {.lava = false});
    play(Method::FSR, half, {.sun = false});
    const size_t no_material_wrong = wrong(half, WANT, {.water = false});
    std::printf("L8 %s: water and lava: the lava hidden %zu off, not drawn %zu off, no material %zu off (want 0 0 0)\n", scale, hidden_wrong, no_lava_wrong, no_material_wrong);
    CHECK("L8", hidden_wrong == 0 && no_lava_wrong == 0 && no_material_wrong == 0);
    const bool without = play(Method::FSR, half, {.composite = false});
    const bool kept = state.objects.rr_particles.texture && state.objects.rr_before_particles.texture;
    shared.fsr_inputs = 0;
    const bool refused = play(Method::FSR, half);
    const bool given_back = !state.objects.rr_particles.texture && !state.objects.rr_before_particles.texture && !state.objects.moving_surface.texture && !state.objects.gbuffer_material;
    shared.fsr_inputs = TAKES;
    const bool dlss_frame = play(Method::DLAA, half);
    std::printf("L8 %s: written without a composite %d, for a version that takes none %d, with DLSS %d (want 0 0 0); the copies kept %d, given back %d (want 1 1)\n", scale,
                without ? 1 : 0, refused ? 1 : 0, dlss_frame ? 1 : 0, kept ? 1 : 0, given_back ? 1 : 0);
    CHECK("L8", !without && !refused && !dlss_frame && kept && given_back);
  }

  std::ifstream file(std::filesystem::path(__FILE__).parent_path() / "../../src/games/twwarhammer3/fsr_masks.cs_5_0.hlsl", std::ios::binary);
  std::string source((std::istreambuf_iterator<char>(file)), {});
  std::erase(source, '\r');
  struct Planted {
    const char* name;
    std::string_view from;
    std::string_view to;
    size_t least = size_t{WIDTH} * HEIGHT / 4;
  };
  // The last two reach the water's eighth of the picture and the water's and the lava's.
  constexpr std::array<Planted, 6> PLANTED = {{
      {"shader, nothing", "", ""},
      {"shader, without the 0.8", "0.8f * saturate", "1.f * saturate"},
      {"shader, without the tone mapper's scale", "exposure = t_exposure[uint2(0, 0)]", "exposure = 1.f"},
      {"shader, both masks swapped", "register(u0);\nRWTexture2D<float> u_reactive : register(u1)", "register(u1);\nRWTexture2D<float> u_reactive : register(u0)"},
      {"mark, the class left out", "& 96u) == 64u", "& 96u) == 1u", size_t{WIDTH} * HEIGHT / 9},
      {"mark, the reactive mask 1 too", "u_reactive[id.xy] = 0.5f * (1.f - left)", "u_reactive[id.xy] = moving ? 1.f : (0.5f * (1.f - left))", size_t{WIDTH} * HEIGHT / 5},
  }};
  play(Method::FSR, false);  // the scale is known again
  const auto ours = state.objects.fsr_masks;
  for (const auto& [name, from, to, least] : PLANTED) {
    std::string changed = source;
    const size_t place = changed.find(from);
    REQUIRE(place != std::string::npos);
    changed.replace(place, from.size(), to);
    const auto code = Compile(changed, "cs_5_0");
    REQUIRE(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, state.objects.fsr_masks.ReleaseAndGetAddressOf())));
    play(Method::FSR, false);
    const size_t off = wrong(false, WANT);
    std::printf("L8 planted %s: %zu values off (want %s)\n", name, off, from.empty() ? "0" : "many");
    CHECK("L8", from.empty() ? off == 0 : off > least);
  }
  state.objects.fsr_masks = ours;
  bridge.options.fsr_masks = false;
  bridge.fsr_masks = {};
  shared.fsr_inputs = 0;
}
#endif

int main() {
  const auto adapter = tw_test::Adapter();
  REQUIRE(adapter != nullptr);
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())));
  mock_device.native = device;
  mock_list.owner = &mock_device;
  mock_list.native = context;

  // The bridge as the helper's start and Prepare leave it, a thread in the helper's place.
  auto& bridge = twattila::dlaa_bridge::bridge;
  shared.ready = twattila::dlaa_bridge::READY_UP;
  bridge.started = true;
  bridge.failed = false;
  bridge.shared = &shared;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);  // never set: the helper never ends
  REQUIRE(bridge.request != nullptr && bridge.done != nullptr && bridge.process != nullptr);
  REQUIRE(SUCCEEDED(device.As(&bridge.device)));
  REQUIRE(SUCCEEDED(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  std::atomic<bool> stop = false;
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      shared.evaluated = 1u;
      shared.done_value = shared.value;  // no value of its own: every request waits for its answer
      SetEvent(bridge.done);
    }
  });
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.fg_format = twattila::frame_generation::Format();
  bridge.color = Bridged(DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.depth = Bridged(DXGI_FORMAT_R32_FLOAT);
  bridge.motion = Bridged(DXGI_FORMAT_R16G16_FLOAT);
  bridge.output = Bridged(DXGI_FORMAT_R16G16B16A16_FLOAT);
#if defined(GAME_WH3)
  const Made exposure = Make(1, 1, DXGI_FORMAT_R16_FLOAT, SRV_UAV);
  bridge.dlss_exposure_texture = {.texture = exposure.texture, .srv = exposure.srv, .uav = exposure.uav};
  REQUIRE(dlss::internal::Create(device.Get()));
#endif

  for (const bool half : {false, true}) {
    const char* const scale = half ? "50 %" : "100 %";
    for (const Feed& feed : FEEDS) {
      for (const bool row : {false, true}) {
        const Frame frame = Run(feed, row, half);
        const bool root = row && feed.root[half ? 1 : 0];
        std::printf("%s, %s, DLSS Square Root %s: 0.25 reaches it as %.4f (want %.2f), the bridge says root %d, exposure %.0f (want %.0f), its 0.5 comes back as %.4f (want %.2f)\n",
                    scale, feed.name, (row ? "on" : "off"), frame.input, (root ? .5 : .25), frame.says_root ? 1 : 0, shared.dlss_exposure, feed.exposure,
                    frame.output, (root ? .25 : .5));
        CHECK("L1", std::abs(frame.input - (root ? .5f : .25f)) < .002f);
        CHECK("L1", frame.says_root == root);
        CHECK("setup", (shared.ray_reconstruction != 0) == feed.reconstruct);
        CHECK("L2", shared.dlss_exposure == feed.exposure);
#if defined(GAME_WH3)
        CHECK("L2", (shared.dlss_exposure_written != 0) == bridge.options.exposure_texture);
#endif
        CHECK("L4", std::abs(frame.output - (root ? .25f : .5f)) < .002f);
      }
    }
    const Feed& feed = FEEDS[2];
    std::array<uint32_t, 6> resets = {};
    constexpr std::array<bool, 6> ROWS = {false, false, true, true, false, false};
    Run(feed, false, half);
    for (size_t index = 0; index < ROWS.size(); ++index) {
      Run(feed, ROWS[index], half);
      resets[index] = shared.reset;
    }
    const uint32_t changes = feed.root[half ? 1 : 0] ? 1 : 0;
    std::printf("L3 %s, L, the row off off on on off off: the history starts again %u %u %u %u %u %u (want 0 0 %u 0 %u 0)\n", scale, resets[0], resets[1], resets[2], resets[3],
                resets[4], resets[5], changes, changes);
    CHECK("L3", (resets == std::array<uint32_t, 6>{0, 0, changes, 0, changes, 0}));
  }
#if defined(GAME_WH3)
  Particles();
  Waiting();
  Masks();
#endif

  stop = true;
  helper.join();
  std::printf("private memory %.2f GB at its peak\n%s: %d failures\n", tw_test::PrivateGb(true), (failures == 0 ? "PASS" : "FAIL"), failures);
  std::fflush(stdout);
  // The add-ons' statics hold device objects: no destructors in an order of their own.
  std::_Exit(failures == 0 ? 0 : 1);
}
