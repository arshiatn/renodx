/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Rome Remastered's frame with the upscaler before the tone mapper (README.md), on the graphics card at a display of 3840x2160: the
// add-on's own hooks around the shaders the player runs (the add-on's where it replaces one, else the game's), a stand-in for the
// helper that answers a known picture. Arguments: the build's embed folder, the folders with the game's shaders (two, the second for
// what the first lacks), a folder for the pictures, then the parts to run (numbers of cells, R2, R3, R6, tone; none: all). Bars, set
// before any run:
// R0 The test shows something: 80 % of the picture is neither black nor white, and every pass gives light.
// R1 The frame at 67 % (2572x1446) and 50 % is the frame of the game's own passes at 100 % on that picture with the same nearest
//    depth and the bloom's levels of that render size: every value within 1 / 1023. With and without the heat haze (both of its shaders), each of the 12 tone mappers, SDR and
//    HDR, SMAA and FXAA.
// R2 The scene through an upscaler that changes nothing comes back within 1 step of its own format, 0 and 1e-4 to 60, and what the
//    half float it is handed over in (DLSS Programming Guide 310.9.16 3.1.2) makes of its light: 2^-24 at the least, 1 / 1024 of it, as
//    the way back from BT.2020 spreads that. (The first run's bar was the step alone: missed below 0.0027, light of 2.2e-6; the same
//    numbers come out of a half float's rounding alone, to the last digit.)
// R3 The adapted exposure after 1 and after 200 frames is the game's at 100 % within 0.1 %, its counts sum to the picture's pixels, for
//    both of its counting passes.
// R4 One evaluation a frame, at the first pass that reads the finished scene (the haze, the bright pass, the counts, the tone mapper),
//    with the scene's size. Nothing is followed behind the last pass that reads it.
// R5 The first frames, and a frame without the helper's answer after good ones, are the game's own bit for bit; the state after every
//    hooked command is as the game bound it.
// R6 The scene's 0.25 arrives as 0.25, linear, for K, L, M, FSR and XeSS; K and XeSS get the tone mapper's factor within 0.1 % with every
//    evaluation, 1 before the first tone mapper, the others none; the history starts again on a camera cut, another size, preset or place, never in 20
//    steady frames.
// R7 At 100 % the same as R1, in the target the interface draws into, without a texture of ours for the game's targets.
// R8 The bloom's copy shader before the place draws the game's own target, bit for bit.
// R10 An overlay the table doesn't know, reading nothing, over the tone mapper's target: as at 100 %, one log line; the bloom's last draw
//    logs none.
// R11 Frame generation's picture is the finished one at the display's size; a debug view of the render size covers the picture.

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "src/games/twromeremastered/dlaa.hpp"
#include "src/games/twromeremastered/shared.h"
#include "../tw_twin_frame.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Rome Remastered before the tone mapper test";

using Microsoft::WRL::ComPtr;
namespace dlaa = twromeremastered::dlaa;
namespace place = twromeremastered::dlaa::internal;
namespace display = twromeremastered::dlaa::internal::display;
namespace twins = twattila::display_twins;

constexpr uint32_t OVERLAY_SHADER = 0xF1A2E001;  // the test's own, which the table doesn't know
constexpr uint32_t HAZE_SHADER = 0x6923EB5A;
constexpr uint32_t HEAT_SHADER = 0x33841788;
constexpr uint32_t BRIGHT_SHADER = 0x8199AACD;
constexpr uint32_t COPY_SHADER = 0x58795F87;
constexpr uint32_t BLUR_ACROSS_SHADER = 0xEDE160FB;
constexpr uint32_t BLUR_DOWN_SHADER = 0x2F557C34;
constexpr uint32_t ADD_SHADER = 0x0E3C89F9;
constexpr uint32_t LIT_COUNT_SHADER = 0xF5A0FF75;
constexpr uint32_t COUNT_SHADER = 0x2B9B88C3;
constexpr uint32_t SUM_SHADER = 0x3C355C35;
constexpr uint32_t ADAPT_SHADER = 0x6A1D2178;
constexpr uint32_t LIT_ADAPT_SHADER = 0x957AC07D;
constexpr uint32_t SMAA_SHADER = 0x3FCAE7F4;
constexpr uint32_t FXAA_SHADER = 0xEEFF2F33;
constexpr uint32_t UPSCALE_SHADER = 0xC0AFE726;
constexpr UINT ATLAS_LEVELS = 6;  // the most

// ---- The passes
static std::filesystem::path embed_folder;
static std::array<std::filesystem::path, 2> game_folders;

struct Shader {
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11ComputeShader> compute;
  twins::Declared declared;  // the game's
};

// By the first letter of the stage: v, p or c.
static const Shader& Get(uint32_t hash, char stage) {
  static std::map<uint32_t, Shader> shaders;
  auto& entry = shaders[hash];
  if (entry.vertex != nullptr || entry.pixel != nullptr || entry.compute != nullptr) return entry;
  std::vector<uint8_t> game;
  if (hash == OVERLAY_SHADER) {
    const auto code = Compile("float4 main(float4 p : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 { return float4(uv * .1f, .05f, 0.f); }", "ps_5_0");
    const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    game.assign(bytes, bytes + code->GetBufferSize());
  }
  for (const auto& folder : game_folders) {
    if (game.empty()) game = ReadFile(folder / std::format("0x{:08X}.{}s_5_0.cso", hash, stage));
  }
  REQUIRE(!game.empty());
  const auto ours = ReadFile(embed_folder / std::format("0x{:08X}.cso", hash));
  const auto& code = ours.empty() ? game : ours;
  entry.declared = twins::ReadDeclarations(game);
  if (stage == 'v') REQUIRE(SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, entry.vertex.GetAddressOf())));
  if (stage == 'p') REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, entry.pixel.GetAddressOf())));
  if (stage == 'c') REQUIRE(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, entry.compute.GetAddressOf())));
  return entry;
}

struct Numbers {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};
static Numbers MakeNumbers(UINT count, UINT stride) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = count * stride, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
                                  .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = stride};
  Numbers numbers;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, numbers.buffer.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(numbers.buffer.Get(), nullptr, numbers.srv.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(numbers.buffer.Get(), nullptr, numbers.uav.GetAddressOf())));
  constexpr std::array<UINT, 4> ZERO = {};
  context->ClearUnorderedAccessViewUint(numbers.uav.Get(), ZERO.data());
  return numbers;
}

template <typename T>
static std::vector<T> ReadNumbers(const Numbers& numbers) {
  D3D11_BUFFER_DESC desc = {};
  numbers.buffer->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), numbers.buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<T> values(desc.ByteWidth / sizeof(T));
  std::memcpy(values.data(), mapped.pData, desc.ByteWidth);
  context->Unmap(staging.Get(), 0);
  return values;
}

// A bloom texture: a level each for its sizes. The game's traces: 1536 x 864 with six levels at a render width of 3840 and 2572, 768 x
// 432 with five at 1920.
constexpr bool HasSmallBloom(UINT render_width) { return render_width <= 1920; }
struct Atlas {
  UINT width = 0;
  UINT height = 0;
  UINT levels = 0;
  ComPtr<ID3D11Texture2D> texture;
  std::array<ComPtr<ID3D11ShaderResourceView>, ATLAS_LEVELS> srvs;
  std::array<ComPtr<ID3D11RenderTargetView>, ATLAS_LEVELS> rtvs;
};
static Atlas MakeAtlas(UINT render_width) {
  const bool small_bloom = HasSmallBloom(render_width);
  Atlas atlas = {.width = small_bloom ? 768u : 1536u, .height = small_bloom ? 432u : 864u, .levels = small_bloom ? ATLAS_LEVELS - 1 : ATLAS_LEVELS};
  const D3D11_TEXTURE2D_DESC desc = {.Width = atlas.width, .Height = atlas.height, .MipLevels = atlas.levels, .ArraySize = 1, .Format = SCENE_FORMAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = TEXTURE};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, atlas.texture.GetAddressOf())));
  for (UINT level = 0; level < atlas.levels; ++level) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {.Format = SCENE_FORMAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MostDetailedMip = level, .MipLevels = 1}};
    const D3D11_RENDER_TARGET_VIEW_DESC rtv = {.Format = SCENE_FORMAT, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = level}};
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(atlas.texture.Get(), &srv, atlas.srvs[level].GetAddressOf())));
    REQUIRE(SUCCEEDED(device->CreateRenderTargetView(atlas.texture.Get(), &rtv, atlas.rtvs[level].GetAddressOf())));
  }
  return atlas;
}

// What every frame shares.
struct World {
  std::vector<uint32_t> known_packed;
  Made known;         // the upscaler's answer: that picture, linear
  Made known_scene;   // the same in gamma 2.2, as aa_scene_finish gives it to the passes
  Made distortion;
  Made noise;         // 64 x 64
  Made shadow;
  ComPtr<ID3D11ShaderResourceView> grade;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11BlendState> add;
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11RasterizerState> scissor;
  ComPtr<ID3D11Buffer> settings;
};
static World world;

// The game's textures at a size.
struct Chain {
  UINT width = 0;
  UINT height = 0;
  Made source, scene, haze, half, tonemapped, weights, final, back_buffer, depth;
  Atlas bloom, blurred;
  std::array<UINT, 2> bright = {};  // the picture's size whose half and step the bright pass has
  Numbers tiles, sums, adapted;
  Made dsv;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11Buffer> camera;
  const Made* last_scene = nullptr;  // what the last frame's tone mapper read
};
static void SetBloom(Chain* chain, UINT render_width, const std::array<UINT, 2>& bright) {
  chain->bright = bright;
  chain->half = Make(bright[0] / 2, bright[1] / 2, SCENE_FORMAT, TEXTURE);
  chain->bloom = MakeAtlas(render_width);
  chain->blurred = MakeAtlas(render_width);
}
static Chain MakeChain(UINT width, UINT height, DXGI_FORMAT scene_format = SCENE_FORMAT) {
  Chain chain = {.width = width, .height = height};
  for (Made* made : {&chain.source, &chain.scene}) *made = Make(width, height, scene_format, TEXTURE);
  chain.haze = Make(width, height, SCENE_FORMAT, TEXTURE);
  for (Made* made : {&chain.tonemapped, &chain.final}) *made = Make(width, height, HALF_FORMAT, TEXTURE);
  chain.weights = Make(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, TEXTURE);
  chain.back_buffer = Make(WIDTH, HEIGHT, HALF_FORMAT, TEXTURE);
  SetBloom(&chain, width, {width, height});
  chain.tiles = MakeNumbers(((width + 15) / 16) * ((height + 15) / 16) * 64, 4);
  chain.sums = MakeNumbers(64, 4);
  chain.adapted = MakeNumbers(1, 16);
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, chain.dsv.texture.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(chain.dsv.texture.Get(), nullptr, chain.depth_view.GetAddressOf())));
  chain.camera = Constants(std::vector<float>(48, 0.f));
  return chain;
}

// The scene's depth at `source_width`, taken nearest at `width`.
static Made DepthAt(UINT width, UINT height, UINT source_width, UINT source_height) {
  std::vector<float> depth(size_t{width} * height);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const UINT source_x = static_cast<UINT>((x + .5) * source_width / width);
      const UINT source_y = static_cast<UINT>((y + .5) * source_height / height);
      const double u = (source_x + .5) / source_width;
      const double v = (source_y + .5) / source_height;
      depth[(size_t{y} * width) + x] = static_cast<float>((std::abs(u - .35) < .12 && std::abs(v - .55) < .2) ? .9 : .1 + (.4 * u * v) + (((source_x + source_y) % 2 != 0) ? .3 : 0.));  // two depths side by side: anything but nearest shows
    }
  }
  return Make(width, height, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depth.data(), width * 4);
}

struct Frame {
  uint32_t tone_mapper = 0xB72063D6;
  uint32_t haze = HAZE_SHADER;       // 0: none
  uint32_t counts = COUNT_SHADER;    // 0: no exposure passes
  bool bloom = true;
  bool fxaa = false;
  bool overlay = false;
  bool hooks = true;
  bool camera_moved = false;
};

struct Command {
  uint32_t shader = 0;
  std::map<UINT, ID3D11ShaderResourceView*> inputs;
  ID3D11RenderTargetView* target = nullptr;  // null: a dispatch
  UINT level = 0;                            // of the target
  std::map<UINT, ID3D11UnorderedAccessView*> outputs;
  std::map<UINT, std::vector<float>> constants;
  std::array<UINT, 2> groups = {1, 1};
  uint32_t vertex_shader = 0xDE6BF632;
  bool added = false;
};

struct Bound {
  std::array<ID3D11ShaderResourceView*, 8> pixel = {};
  std::array<ID3D11ShaderResourceView*, 8> compute = {};
  std::array<ID3D11UnorderedAccessView*, 4> outputs = {};
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  D3D11_VIEWPORT viewport = {};
  D3D11_RECT scissor = {};
  std::array<ID3D11Buffer*, 9> pixel_buffers = {};
  std::array<ID3D11Buffer*, 9> compute_buffers = {};
  ID3D11PixelShader* pixel_shader = nullptr;
  ID3D11ComputeShader* compute_shader = nullptr;

  bool operator==(const Bound& other) const { return std::memcmp(this, &other, sizeof(Bound)) == 0; }
};
// Addresses only: every reference is given back at once.
static Bound ReadBound() {
  Bound bound;
  std::memset(&bound, 0, sizeof(bound));
  const auto release = [](auto* object) { if (object != nullptr) object->Release(); };
  context->PSGetShaderResources(0, 8, bound.pixel.data());
  context->CSGetShaderResources(0, 8, bound.compute.data());
  context->CSGetUnorderedAccessViews(0, 4, bound.outputs.data());
  context->OMGetRenderTargets(8, bound.targets.data(), &bound.depth);
  UINT count = 1;
  context->RSGetViewports(&count, &bound.viewport);
  count = 1;
  context->RSGetScissorRects(&count, &bound.scissor);
  context->PSGetConstantBuffers(0, 9, bound.pixel_buffers.data());
  context->CSGetConstantBuffers(0, 9, bound.compute_buffers.data());
  context->PSGetShader(&bound.pixel_shader, nullptr, nullptr);
  context->CSGetShader(&bound.compute_shader, nullptr, nullptr);
  for (auto* view : bound.pixel) release(view);
  for (auto* view : bound.compute) release(view);
  for (auto* view : bound.outputs) release(view);
  for (auto* view : bound.targets) release(view);
  for (auto* buffer : bound.pixel_buffers) release(buffer);
  for (auto* buffer : bound.compute_buffers) release(buffer);
  release(bound.depth);
  release(bound.pixel_shader);
  release(bound.compute_shader);
  return bound;
}

static uint32_t first_reader = 0;  // the command at which the frame's evaluation came
static uint32_t state_changes = 0;
static Made debug_view;            // of the render size, drawn after the tone mapper when set

static void Run(const Chain& chain, const Command& command, bool hooks) {
  context->ClearState();
  const bool compute = command.target == nullptr;
  const Shader& shader = Get(command.shader, compute ? 'c' : 'p');
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  for (const auto& [slot, values] : command.constants) {
    buffers.push_back(Constants(values));
    if (compute) {
      context->CSSetConstantBuffers(slot, 1, buffers.back().GetAddressOf());
    } else {
      context->PSSetConstantBuffers(slot, 1, buffers.back().GetAddressOf());
      if (slot == 0) context->VSSetConstantBuffers(slot, 1, buffers.back().GetAddressOf());
    }
  }
  context->PSSetConstantBuffers(13, 1, world.settings.GetAddressOf());
  context->CSSetConstantBuffers(13, 1, world.settings.GetAddressOf());
  std::array<ID3D11SamplerState*, 8> samplers;
  samplers.fill(world.sampler.Get());
  context->PSSetSamplers(0, 8, samplers.data());
  context->CSSetSamplers(0, 8, samplers.data());
  twins::Command followed = {.shader = command.shader, .pixel = shader.declared, .compute = compute};
  UINT vertices = 3;
  std::array<UINT, 3> groups = {command.groups[0], command.groups[1], 1};
  if (compute) {
    context->CSSetShader(shader.compute.Get(), nullptr, 0);
    for (const auto& [slot, view] : command.outputs) context->CSSetUnorderedAccessViews(slot, 1, &view, nullptr);
    for (const auto& [slot, view] : command.inputs) context->CSSetShaderResources(slot, 1, &view);
    followed.groups = {&groups[0], &groups[1], &groups[2]};
  } else {
    D3D11_TEXTURE2D_DESC size = {};
    {
      ComPtr<ID3D11Resource> resource;
      command.target->GetResource(resource.GetAddressOf());
      ComPtr<ID3D11Texture2D> texture;
      REQUIRE(SUCCEEDED(resource.As(&texture)));
      texture->GetDesc(&size);
    }
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(size.Width >> command.level), .Height = static_cast<float>(size.Height >> command.level), .MaxDepth = 1.f};
    const D3D11_RECT scissor = {.right = static_cast<LONG>(size.Width >> command.level), .bottom = static_cast<LONG>(size.Height >> command.level)};
    context->RSSetViewports(1, &viewport);
    context->RSSetScissorRects(1, &scissor);
    context->RSSetState(world.scissor.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const Shader& vertex = Get(command.vertex_shader, 'v');
    context->VSSetShader(vertex.vertex.Get(), nullptr, 0);
    context->PSSetShader(shader.pixel.Get(), nullptr, 0);
    // The game's depth view stays bound at the picture's size, untested.
    context->OMSetRenderTargets(1, &command.target, (size.Width == chain.width && size.Height == chain.height) ? chain.depth_view.Get() : nullptr);
    context->OMSetDepthStencilState(world.no_depth.Get(), 0);
    if (command.added) context->OMSetBlendState(world.add.Get(), nullptr, 0xFFFFFFFF);
    for (const auto& [slot, view] : command.inputs) context->PSSetShaderResources(slot, 1, &view);
    followed.vertex = vertex.declared;
    followed.vertex_shader = command.vertex_shader;
    followed.vertex_count = &vertices;
  }
  const auto send = [&] {
    if (compute) {
      context->Dispatch(groups[0], groups[1], groups[2]);
    } else {
      context->Draw(vertices, 0);
    }
  };
  if (!hooks) return send();
  const Bound before = ReadBound();
  const uint32_t evaluated_before = evaluations.load();
  const auto is = [&](const auto& hashes) { return std::ranges::find(hashes, command.shader) != std::ranges::end(hashes); };
  const bool tone_mapper = is(dlaa::TONE_MAPPER_SHADERS);
  // The add-on's order: every command's callback, then its own shader's, the draw, what follows it, and the game's state again.
  bool swapped = display::watching.load() && place::FollowScene(context.Get(), &followed);
  const bool reader = tone_mapper || std::ranges::find(place::SCENE_READERS, command.shader, &place::SceneReader::shader) != place::SCENE_READERS.end();
  if (reader && place::ReachScene(&mock_list, context.Get(), command.shader, compute)) swapped = place::FollowScene(context.Get(), &followed);
  bool drawn = true;
  if (command.shader == SMAA_SHADER) drawn = !dlaa::AliasLastPass(&mock_list);
  if (command.shader == FXAA_SHADER) drawn = !dlaa::SkipFxaa(&mock_list);
  if (command.shader == UPSCALE_SHADER) drawn = !dlaa::Upscale(&mock_list);
  if (drawn) send();
  if (tone_mapper) {
    dlaa::KeepSceneExposure(&mock_list, command.shader);
    if (debug_view.texture != nullptr && dlaa::Evaluated()) {
      ComPtr<ID3D11RenderTargetView> view;
      context->OMGetRenderTargets(1, view.GetAddressOf(), nullptr);
      ComPtr<ID3D11Resource> resource;
      view->GetResource(resource.GetAddressOf());
      ComPtr<ID3D11Texture2D> target;
      REQUIRE(SUCCEEDED(resource.As(&target)));
      dlaa::Stretch(context.Get(), debug_view.texture.Get(), target.Get());
    }
    dlaa::OnToneMapped(&mock_list);
  }
  if (swapped) place::RestoreScene(context.Get());
  if (!(ReadBound() == before)) {
    if (state_changes++ < 5) std::printf("  the state changed at 0x%08X\n", command.shader);
  }
  if (evaluations.load() != evaluated_before) first_reader = command.shader;
}

struct Queue : reshade::api::command_queue {
  uint64_t get_native() const override { return 0; }
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }
  void set_private_data(const uint8_t[16], uint64_t) override {}
  reshade::api::device* get_device() override { return &mock_device; }
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return &mock_list; }
  void begin_debug_event(const char*, const float[4]) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4]) override {}
  bool wait(reshade::api::fence, uint64_t) override { return true; }
  bool signal(reshade::api::fence, uint64_t) override { return true; }
  uint64_t get_timestamp_frequency() const override { return 1; }
};

// A frame of `chain`; the texture with its finished picture.
static ID3D11Texture2D* Play(Chain& chain, const Frame& frame) {
  const bool hooks = frame.hooks;
  const float w = static_cast<float>(chain.width);
  const float h = static_cast<float>(chain.height);
  const auto whole = [](UINT value) { return std::bit_cast<float>(value); };
  if (hooks) {
    // The camera's upload, a perspective of the picture's shape.
    std::vector<float> camera(48, 0.f);
    for (const size_t diagonal : {0, 5, 10, 15}) camera[diagonal] = 1.f;
    camera[12] = frame.camera_moved ? 5000.f : -10.f;
    camera[13] = -2.f;
    camera[16] = 1.0805525f;
    camera[21] = camera[16] * w / h;
    camera[26] = 1.00004f;
    camera[27] = 1.f;
    camera[30] = -1.00004f;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) {
        for (size_t k = 0; k < 4; ++k) camera[32 + (row * 4) + column] += camera[(row * 4) + k] * camera[16 + (k * 4) + column];
      }
    }
    if (!place::OnUpdateBufferRegion(&mock_device, camera.data(), {reinterpret_cast<uint64_t>(chain.camera.Get())}, 0, 192)) {
      context->UpdateSubresource(chain.camera.Get(), 0, nullptr, camera.data(), 0, 0);
    }
    context->ClearState();
    context->PSSetShaderResources(4, 1, chain.depth.srv.GetAddressOf());
    dlaa::KeepDepth(&mock_list, false, 4);
  }
  // The copy shader before the place, as the particles' step has it.
  Run(chain, {.shader = COPY_SHADER, .inputs = {{0, chain.source.srv.Get()}}, .target = chain.scene.rtv.Get()}, hooks);
  const Made* scene = &chain.scene;
  if (frame.haze != 0) {
    scene = &chain.haze;
    Run(chain, {.shader = frame.haze,
                .inputs = {{0, chain.scene.srv.Get()}, {1, world.noise.srv.Get()}, {2, world.distortion.srv.Get()}},
                .target = chain.haze.rtv.Get(),
                .constants = {{0, {.1f, 1.f, 2.f, 0.f, .004f, .003f, 0.f, 0.f, .5f, .5f, .5f, .9f, 1.f, .56f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f}}}}, hooks);
  }
  chain.last_scene = scene;
  if (frame.bloom) {
    Run(chain, {.shader = BRIGHT_SHADER, .inputs = {{0, scene->srv.Get()}, {1, world.noise.srv.Get()}}, .target = chain.half.rtv.Get(),
                .constants = {{0, {.4f, 1.f, 4.f, 0.f, 1.f / static_cast<float>(chain.bright[0]), 1.f / static_cast<float>(chain.bright[1]), .5f, 0.f}}}}, hooks);
    for (UINT level = 0; level < chain.bloom.levels; ++level) {
      Run(chain, {.shader = COPY_SHADER, .inputs = {{0, (level == 0) ? chain.half.srv.Get() : chain.bloom.srvs[level - 1].Get()}}, .target = chain.bloom.rtvs[level].Get(), .level = level}, hooks);
    }
    for (UINT level = 0; level < chain.bloom.levels; ++level) {
      const std::map<UINT, std::vector<float>> constants = {{0, {whole(9), .5f, 1.f / static_cast<float>(chain.bloom.width >> level), 1.f / static_cast<float>(chain.bloom.height >> level)}}};
      Run(chain, {.shader = BLUR_ACROSS_SHADER, .inputs = {{0, chain.bloom.srvs[level].Get()}}, .target = chain.blurred.rtvs[level].Get(), .level = level, .constants = constants}, hooks);
      Run(chain, {.shader = BLUR_DOWN_SHADER, .inputs = {{0, chain.blurred.srvs[level].Get()}}, .target = chain.bloom.rtvs[level].Get(), .level = level, .constants = constants}, hooks);
    }
    const std::map<UINT, std::vector<float>> constants = {{0, {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, .3f, 0.f}}};
    for (UINT level = chain.bloom.levels - 1; level > 0; --level) {
      Run(chain, {.shader = ADD_SHADER, .inputs = {{0, chain.bloom.srvs[level].Get()}, {1, world.noise.srv.Get()}}, .target = chain.bloom.rtvs[level - 1].Get(), .level = level - 1,
                  .constants = constants, .added = true}, hooks);
    }
    Run(chain, {.shader = ADD_SHADER, .inputs = {{0, chain.bloom.srvs[0].Get()}, {1, world.noise.srv.Get()}}, .target = scene->rtv.Get(), .constants = constants, .added = true}, hooks);
  }
  if (frame.counts != 0) {
    const UINT across = (chain.width + 15) / 16;
    const UINT down = (chain.height + 15) / 16;
    constexpr float LEAST = -8.f;
    constexpr float MOST = 4.f;
    const std::vector<float> size = {whole(chain.width), whole(chain.height), whole(across * down), whole(across)};
    const auto with = [&](std::vector<float> rest) {
      std::vector<float> values = size;
      values.insert(values.end(), rest.begin(), rest.end());
      return values;
    };
    // The light's map over the picture, moved by the depth.
    Run(chain, {.shader = frame.counts,
                .inputs = {{1, scene->srv.Get()}, {2, chain.depth.srv.Get()}, {3, world.shadow.srv.Get()}},
                .outputs = {{0, chain.tiles.uav.Get()}},
                .constants = {{0, with({MOST, LEAST, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 32.f, 0.f, 0.f, 0.f, 0.f, 0.f, -32.f, 0.f, 6.f, 0.f, 3.f, 0.f, 32.f, 0.f, 32.f, 1.f, 64.f, 64.f, 1.f / 64.f, .3f})},
                              {8, {w, h, 1.f / w, 1.f / h}}},
                .groups = {across, down}}, hooks);
    constexpr std::array<UINT, 4> ZERO = {};
    context->ClearUnorderedAccessViewUint(chain.sums.uav.Get(), ZERO.data());
    Run(chain, {.shader = SUM_SHADER, .inputs = {{0, chain.tiles.srv.Get()}}, .outputs = {{1, chain.sums.uav.Get()}}, .constants = {{0, size}}, .groups = {((across * down) + 255) / 256, 1}}, hooks);
    Run(chain, {.shader = (frame.counts == COUNT_SHADER) ? ADAPT_SHADER : LIT_ADAPT_SHADER, .inputs = {{2, chain.sums.srv.Get()}}, .outputs = {{2, chain.adapted.uav.Get()}},
                .constants = {{0, with({MOST, LEAST, .5f, .95f, .016f, 1.f, 1.f, 11.f})}}}, hooks);
  }
  Run(chain, {.shader = frame.tone_mapper,
              .inputs = {{0, scene->srv.Get()}, {1, chain.adapted.srv.Get()}, {2, world.grade.Get()}, {3, world.noise.srv.Get()}},
              .target = chain.tonemapped.rtv.Get(),
              .constants = {{0, {whole(chain.width), whole(chain.height), 0.f, 1.f, 2.2f, 1.f, 4.f, 2.f, 11.f, w / 2, h / 2, 3.f, .078f * w, .04f, .45f, 1.51f, 1.f, 1.f, 1.f, 1.f}}}}, hooks);
  if (frame.overlay) Run(chain, {.shader = OVERLAY_SHADER, .target = chain.tonemapped.rtv.Get(), .added = true}, hooks);
  if (frame.fxaa) {
    Run(chain, {.shader = FXAA_SHADER, .inputs = {{0, chain.tonemapped.srv.Get()}}, .target = chain.final.rtv.Get(),
                .constants = {{0, {whole(chain.width), whole(chain.height), 0.f, 0.f, .75f, .166f, .0833f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f}}}}, hooks);
  } else {
    // The game's SMAA found no edges (the add-on leaves its first two passes out behind an upscaler).
    Run(chain, {.shader = SMAA_SHADER, .inputs = {{0, chain.tonemapped.srv.Get()}, {3, chain.weights.srv.Get()}}, .target = chain.final.rtv.Get(),
                .constants = {{0, {w, h, 1.f / w, 1.f / h}}}, .vertex_shader = 0x7C7C72A8}, hooks);
  }
  const bool scaled = chain.width != WIDTH;
  if (scaled) {
    Run(chain, {.shader = UPSCALE_SHADER, .inputs = {{0, chain.final.srv.Get()}}, .target = chain.back_buffer.rtv.Get(), .constants = {{0, {1.f / WIDTH, 1.f / HEIGHT, 0.f, 0.f}}},
                .vertex_shader = 0x9F3C9B3D}, hooks);
  }
  context->ClearState();
  return scaled ? chain.back_buffer.texture.Get() : chain.final.texture.Get();
}

static uint32_t followed_to_the_end = 0;  // the frames with a result whose commands are still followed at their end

static void Present() {
  static Queue queue;
  if (display::twins.IsOpen() && !display::twins.Learning()) ++followed_to_the_end;
  place::OnPresent(&queue, nullptr, nullptr, nullptr, 0, nullptr);
}

// ---- What the frames show
static void MakeWorld() {
  std::vector<Texel> known(size_t{WIDTH} * HEIGHT);
  world.known_packed.resize(known.size());
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const double u = (x + .5) / WIDTH;
      const double v = (y + .5) / HEIGHT;
      const double fine = .5 + (.5 * std::sin(x * .9) * std::sin(y * .7));
      const bool lamp = std::fmod(u * 13., 1.) < .02 && std::fmod(v * 7., 1.) < .04;
      const bool wall = std::fmod((u * 5.) + (v * 2.), 1.) < .5;
      std::array<double, 3> colour = {(wall ? .5 : .12) * (.5 + (fine * .5)) * (1.2 - (v * .5)), (wall ? .4 : .16) * (.6 + (fine * .4)), (wall ? .25 : .22) * (.7 + (fine * .3 * v))};
      if (lamp) colour = {4., 3., 1.5};
      // Values the scene's 11, 11 and 10 bits hold exactly.
      const std::array<uint16_t, 3> bits = {static_cast<uint16_t>(ToHalf(static_cast<float>(colour[0])) & 0xFFF0u), static_cast<uint16_t>(ToHalf(static_cast<float>(colour[1])) & 0xFFF0u),
                                            static_cast<uint16_t>(ToHalf(static_cast<float>(colour[2])) & 0xFFE0u)};
      auto& texel = known[(size_t{y} * WIDTH) + x];
      // Linear BT.2020 with BT.709's light, as aa_dlaa_prepare gives an upscaler this game's scene.
      std::array<double, 3> light = {};
      for (size_t channel = 0; channel < 3; ++channel) light[channel] = std::pow(double{FromHalf(bits[channel])}, 2.2);
      constexpr std::array<std::array<double, 3>, 3> BT2020 = {{{.6274040, .3292820, .0433136}, {.0690970, .9195400, .0113612}, {.0163916, .0880132, .8955950}}};
      for (size_t channel = 0; channel < 3; ++channel) {
        const double value = (BT2020[channel][0] * light[0]) + (BT2020[channel][1] * light[1]) + (BT2020[channel][2] * light[2]);
        texel[channel] = ToHalf(static_cast<float>(value));
        // The nearer of the two halves around it.
        if (value - FromHalf(texel[channel]) > FromHalf(static_cast<uint16_t>(texel[channel] + 1)) - value) ++texel[channel];
      }
      texel[3] = 0x3C00u;
      world.known_packed[(size_t{y} * WIDTH) + x] = (bits[0] >> 4u) | (static_cast<uint32_t>(bits[1] >> 4u) << 11u) | (static_cast<uint32_t>(bits[2] >> 5u) << 22u);
    }
  }
  world.known = Make(WIDTH, HEIGHT, HALF_FORMAT, D3D11_BIND_SHADER_RESOURCE, known.data(), WIDTH * sizeof(Texel));
  world.known_scene = Make(WIDTH, HEIGHT, HALF_FORMAT, D3D11_BIND_SHADER_RESOURCE);
  constexpr UINT WIDE = 1920;
  constexpr UINT HIGH = 1080;
  std::vector<std::array<float, 2>> moves(size_t{WIDE} * HIGH);
  for (size_t index = 0; index < moves.size(); ++index) {
    const float x = static_cast<float>(index % WIDE);
    const float y = static_cast<float>(index / WIDE);
    moves[index] = {.002f * std::sin(x * .02f), .003f * std::cos(y * .03f)};
  }
  world.distortion = Make(WIDE, HIGH, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_SHADER_RESOURCE, moves.data(), WIDE * 8);
  std::vector<uint8_t> noise(size_t{64} * 64);
  for (size_t index = 0; index < noise.size(); ++index) noise[index] = static_cast<uint8_t>((index * 2654435761u) >> 13u);
  world.noise = Make(64, 64, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, noise.data(), 64);
  std::vector<float> shadow(size_t{64} * 64);
  for (size_t index = 0; index < shadow.size(); ++index) shadow[index] = .5f + (.5f * std::sin(static_cast<float>(index % 64) * .3f) * std::cos(static_cast<float>(index / 64) * .2f));
  world.shadow = Make(64, 64, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, shadow.data(), 64 * 4);
  std::vector<float> grade(size_t{16} * 16 * 16 * 4, 1.f);
  for (size_t index = 0; index < 4096; ++index) {
    const std::array<size_t, 3> steps = {index % 16, (index / 16) % 16, index / 256};
    for (size_t channel = 0; channel < 3; ++channel) grade[(index * 4) + channel] = std::pow(static_cast<float>(steps[channel]) / 15.f, 1.f + (.05f * static_cast<float>(channel)));
  }
  const D3D11_TEXTURE3D_DESC grade_desc = {.Width = 16, .Height = 16, .Depth = 16, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA grade_data = {.pSysMem = grade.data(), .SysMemPitch = 256, .SysMemSlicePitch = 4096};
  ComPtr<ID3D11Texture3D> grade_texture;
  REQUIRE(SUCCEEDED(device->CreateTexture3D(&grade_desc, &grade_data, grade_texture.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(grade_texture.Get(), nullptr, world.grade.GetAddressOf())));
  const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler, world.sampler.GetAddressOf())));
  D3D11_BLEND_DESC add = {};
  add.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                         .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  REQUIRE(SUCCEEDED(device->CreateBlendState(&add, world.add.GetAddressOf())));
  const D3D11_DEPTH_STENCIL_DESC no_depth = {.DepthFunc = D3D11_COMPARISON_ALWAYS};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&no_depth, world.no_depth.GetAddressOf())));
  const D3D11_RASTERIZER_DESC raster = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE, .ScissorEnable = TRUE};
  REQUIRE(SUCCEEDED(device->CreateRasterizerState(&raster, world.scissor.GetAddressOf())));
}

static void SetPicture(float mode) {
  std::vector<float> values((sizeof(ShaderInjectData) + 15) / 16 * 4, 1.f);
  ShaderInjectData settings = {};
  std::memcpy(&settings, values.data(), sizeof(settings));
  settings.peak_white_nits = 800.f;
  settings.diffuse_white_nits = 203.f;
  settings.graphics_white_nits = 203.f;
  settings.swap_chain_encoding = (mode != 0.f) ? 1.f : 2.f;
  settings.hdr = mode;
  std::memcpy(values.data(), &settings, sizeof(settings));
  world.settings = Constants(values);
}

// The render size's own scene is another picture: whatever the frame still takes from it shows.
static void FillScene(const Chain& chain, bool known) {
  if (known) {
    context->CopyResource(chain.source.texture.Get(), world.known_scene.texture.Get());
  } else {
    constexpr std::array<float, 4> GREEN = {.02f, 3.f, .02f, 1.f};
    context->ClearRenderTargetView(chain.source.rtv.Get(), GREEN.data());
  }
}

static void ResetExposure(const Chain& chain) {
  constexpr std::array<UINT, 4> ZERO = {};
  context->ClearUnorderedAccessViewUint(chain.adapted.uav.Get(), ZERO.data());
}

enum class Upscaler : uint8_t { K, L, M, FSR, XESS };
static void Pick(Upscaler upscaler, float row = 0.f) {
  auto& sliders = dlaa::sliders;
  sliders = {.dlss_input = row, .texture_lod_bias = 0.f};  // no samplers here
  sliders.method = (upscaler == Upscaler::FSR) ? 6.f : ((upscaler == Upscaler::XESS) ? 7.f : 5.f);
  sliders.dlaa_preset = (upscaler == Upscaler::L) ? 2.f : ((upscaler == Upscaler::M) ? 1.f : 0.f);
  const auto aa = twattila::feature_settings::AaSettings(sliders);
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.upscaler = twattila::anti_aliasing::UpscalerOf(aa.method);
  bridge.fg_backend = aa.frame_backend;
  bridge.options.exposure_texture = place::ReadsSceneExposure(aa, .5f);
}

// As at the game's start.
static void Forget() {
  auto& state = place::state;
  state.display = {};
  state.upscaler = {};
  state.upscaler_frame = 0;
  state.upscaled_frame = 0;
  state.evaluated_frame = 0;
  state.camera = {};
  state.depth_frame = 0;
  state.frame += 100;
  display::watching.store(false);
  display::twins = {};
  place::objects = {};
}

static double Factor(const Chain& chain) { return 4. * ReadNumbers<float>(chain.adapted)[0]; }

static float SentExposure() {
  UINT width = 0;
  UINT height = 0;
  uint16_t value = 0;
  std::memcpy(&value, ReadBack(twattila::dlaa_bridge::bridge.dlss_exposure_texture.texture.Get(), 2, &width, &height).data(), 2);
  return FromHalf(value);
}

static double Green(const Made& made) {
  UINT width = 0;
  UINT height = 0;
  const auto bytes = ReadBack(made.texture.Get(), 4, &width, &height);
  double sum = 0.;
  size_t count = 0;
  for (size_t texel = 0; texel < bytes.size(); texel += 4 * 997) {
    uint32_t value = 0;
    std::memcpy(&value, &bytes[texel], 4);
    sum += FromHalf(static_cast<uint16_t>(((value >> 11u) & 0x7FFu) << 4u));
    ++count;
  }
  return sum / static_cast<double>(count);
}

static uint32_t LogLines(std::string_view hash) {
  return static_cast<uint32_t>(std::ranges::count_if(messages, [&](const std::string& message) { return message.find("table doesn't know") != std::string::npos && message.find(hash) != std::string::npos; }));
}

int main(int argc, char** argv) {
  REQUIRE(argc >= 5);
  embed_folder = argv[1];
  game_folders = {argv[2], argv[3]};
  picture_folder = argv[4];
  const auto wanted = [&](std::string_view part) { return argc < 6 || std::ranges::find(argv + 5, argv + argc, part, [](const char* text) { return std::string_view(text); }) != argv + argc; };
  StartDevice();
  const auto same = [](ID3D11Resource* resource) { return resource; };
  display::game_resource = same;
  display::current_resource = same;
  twins::internal::host = {.twins = &display::twins, .mutex = &display::mutex, .watching = &display::watching};
  MakeWorld();
  // Frame generation, for its picture without the interface: the pass's own shaders are a plain copy here.
  auto& generation = twattila::frame_generation::internal::state;
  const auto vertex_code = Compile("void main(uint id : SV_VertexID, out float4 p : SV_Position0, out float2 a : TEXCOORD0) { a = float2((id << 1) & 2, id & 2); p = float4(a * float2(2, -2) + float2(-1, 1), 0, 1); }", "vs_5_0");
  const auto pixel_code = Compile("Texture2D t : register(t0); float4 main(float4 p : SV_Position0) : SV_Target0 { return t.Load(int3(p.xy, 0)); }", "ps_5_0");
  static const std::array<float, 4> injection = {};
  generation.settings.multiplier = 2;
  generation.format = HALF_FORMAT;
  generation.vertex_code = {static_cast<const uint8_t*>(vertex_code->GetBufferPointer()), vertex_code->GetBufferSize()};
  generation.pixel_code = {static_cast<const uint8_t*>(pixel_code->GetBufferPointer()), pixel_code->GetBufferSize()};
  generation.hdr10_pixel_code = generation.pixel_code;
  generation.injection = injection.data();
  generation.injection_bytes = sizeof(injection);
  auto& bridge = twattila::dlaa_bridge::bridge;
  StandInHelper helper;
  const Made hudless = Make(WIDTH, HEIGHT, HALF_FORMAT, TEXTURE);
  bridge.fg_hudless_rtv = hudless.rtv;
  const auto answer_known = [&] { context->CopyResource(bridge.output.texture.Get(), world.known.texture.Get()); };
  answer_known();

  // The game's own scene holds 6 bits a colour, the upscaler's result more: the reference starts from that result.
  Chain reference = MakeChain(WIDTH, HEIGHT, HALF_FORMAT);
  const auto make_chain = [&](UINT width, UINT height) {
    Chain chain = MakeChain(width, height);
    chain.depth = DepthAt(width, height, width, height);
    reference.depth = DepthAt(WIDTH, HEIGHT, width, height);
    // The bloom has the render size's levels; where those are the small ones the bright pass fills that size's half (dlaa.hpp).
    SetBloom(&reference, width, HasSmallBloom(width) ? std::array{width, height} : std::array{WIDTH, HEIGHT});
    return chain;
  };
  // `count` frames of the game's own passes at 100 % on the known picture.
  const auto play_reference = [&](Frame frame, uint32_t count) {
    frame.hooks = false;
    ResetExposure(reference);
    ID3D11Texture2D* shown = nullptr;
    for (uint32_t index = 0; index < count; ++index) {
      FillScene(reference, true);
      shown = Play(reference, frame);
    }
    return shown;
  };
  const auto play = [&](Chain& chain, const Frame& frame) {
    FillScene(chain, false);
    ID3D11Texture2D* const shown = Play(chain, frame);
    Present();
    return shown;
  };
  // The first frames: the render size's picture, then the passes' textures, then the upscaler.
  const auto start = [&](Chain& chain, const Frame& frame) {
    Forget();
    answer.store(1);
    for (int index = 0; index < 4; ++index) play(chain, frame);
    CHECK("setup", place::state.evaluated_frame + 1 == place::state.frame);
    ResetExposure(chain);
  };
  const auto compare = [&](const char* bar, const std::string& name, ID3D11Texture2D* ours, ID3D11Texture2D* theirs) {
    const auto picture = Halves(ours);
    const auto want = Halves(theirs);
    const Difference difference = Compare(picture, want);
    std::printf("%s %s: worst %.6f (bar 0.000978), %zu of %zu values past it\n", bar, name.c_str(), difference.worst, difference.past, want.size() * 3);
    if (difference.past != 0) {
      const size_t at = difference.worst_index;
      std::printf("  between (%zu, %zu) and (%zu, %zu), the worst at (%zu, %zu): %.4f %.4f %.4f, want %.4f %.4f %.4f\n", difference.box[0], difference.box[1], difference.box[2], difference.box[3],
                  at % WIDTH, at / WIDTH, FromHalf(picture[at][0]), FromHalf(picture[at][1]), FromHalf(picture[at][2]), FromHalf(want[at][0]), FromHalf(want[at][1]), FromHalf(want[at][2]));
    }
    CHECK(bar, difference.past == 0);
  };

  // R1: the known picture back in the game's gamma, before any pass: within 1 / 1023 of the picture it was made from.
  {
    SetPicture(1.f);
    Pick(Upscaler::K);
    Chain chain = make_chain(1920, 1080);
    const Frame frame = {.haze = 0, .counts = 0, .bloom = false};
    start(chain, frame);
    if (place::objects.result != nullptr) context->CopyResource(world.known_scene.texture.Get(), place::objects.result.Get());
    const auto result = Halves(world.known_scene.texture.Get());
    double worst = 0.;
    for (size_t index = 0; index < result.size(); ++index) {
      const uint32_t want = world.known_packed[index];
      const std::array<uint16_t, 3> bits = {static_cast<uint16_t>((want & 0x7FFu) << 4u), static_cast<uint16_t>(((want >> 11u) & 0x7FFu) << 4u), static_cast<uint16_t>((want >> 22u) << 5u)};
      for (size_t channel = 0; channel < 3; ++channel) worst = std::max(worst, std::abs(double{FromHalf(result[index][channel])} - FromHalf(bits[channel])) / std::max(1., double{FromHalf(bits[channel])}));
    }
    std::printf("R1 the known picture in the game's gamma: worst %.6f (bar 0.000978, of the value above 1)\n", worst);
    CHECK("R1", worst < 1. / 1023.);
  }

  struct Cell {
    const char* name;
    UINT width;
    UINT height;
    Frame frame;
    float mode;
    uint32_t reader;
  };
  const std::vector<Cell> cells = {
      {"67 %, HDR, haze", 2572, 1446, {}, 1.f, HAZE_SHADER},
      {"67 %, SDR, no haze, FXAA", 2572, 1446, {.haze = 0, .fxaa = true}, 0.f, BRIGHT_SHADER},
      {"50 %, HDR, haze, the lit counts", 1920, 1080, {.haze = HEAT_SHADER, .counts = LIT_COUNT_SHADER}, 4.f, HEAT_SHADER},
      {"50 %, HDR, no haze, no bloom, the lit counts", 1920, 1080, {.haze = 0, .counts = LIT_COUNT_SHADER, .bloom = false}, 1.f, LIT_COUNT_SHADER},
      {"50 %, HDR, neither haze, bloom nor counts", 1920, 1080, {.tone_mapper = 0xB1E8D323, .haze = 0, .counts = 0, .bloom = false}, 1.f, 0xB1E8D323},
      {"67 %, HDR, an overlay not known", 2572, 1446, {.haze = 0, .overlay = true}, 1.f, BRIGHT_SHADER},
      {"100 %, HDR, haze", WIDTH, HEIGHT, {}, 1.f, HAZE_SHADER},
      {"100 %, HDR, no haze, FXAA, an overlay not known", WIDTH, HEIGHT, {.haze = 0, .fxaa = true, .overlay = true}, 1.f, BRIGHT_SHADER},
  };
  for (size_t number = 0; number < cells.size(); ++number) {
    if (!wanted(std::to_string(number))) continue;
    const Cell& cell = cells[number];
    const bool scaled = cell.width != WIDTH;
    SetPicture(cell.mode);
    Pick(Upscaler::K);
    Chain chain = make_chain(cell.width, cell.height);
    messages.clear();
    state_changes = 0;

    // R5: the first frames are the game's own; the second one learns.
    Forget();
    answer.store(1);
    Frame stock_frame = cell.frame;
    stock_frame.hooks = false;
    const auto stock = [&](uint32_t frames) {
      ResetExposure(chain);
      for (uint32_t index = 0; index < frames; ++index) {
        FillScene(chain, false);
        Play(chain, stock_frame);
      }
      return Halves(scaled ? chain.back_buffer.texture.Get() : chain.final.texture.Get());
    };
    const auto first_want = stock(2);
    ResetExposure(chain);
    std::array<uint32_t, 4> counts = {};
    const auto counted = [&](size_t index) {
      const uint32_t before = evaluations.load();
      ID3D11Texture2D* const shown = play(chain, cell.frame);
      counts[index] = evaluations.load() - before;
      return shown;
    };
    counted(0);
    const auto first = Halves(counted(1));
    size_t changed = 0;
    for (size_t index = 0; index < first.size(); ++index) changed += (first[index] != first_want[index]) ? 1 : 0;
    counted(2);
    counted(3);
    std::printf("R4 %s: evaluations a frame %u %u %u %u, at pass 0x%08X (want 0x%08X), sent %ux%u\n", cell.name, counts[0], counts[1], counts[2], counts[3], first_reader, cell.reader, shared.width, shared.height);
    // At 100 % nothing has to be learnt from the upscaler's target.
    CHECK("R4", counts[0] == 0 && counts[2] == 1 && counts[3] == 1 && first_reader == cell.reader);
    CHECK("R4", shared.width == cell.width && shared.height == cell.height);
    std::printf("R5 %s: the second frame: %zu pixels differ from the game's own (want 0)\n", cell.name, changed);
    CHECK("R5", changed == 0 && counts[1] == 0);

    // R1, R7: three steady frames against three of the game's own.
    ResetExposure(chain);
    ID3D11Texture2D* shown = nullptr;
    for (int index = 0; index < 3; ++index) shown = play(chain, cell.frame);
    ID3D11Texture2D* const want = play_reference(cell.frame, 3);
    const Made& reference_picture = (cell.frame.fxaa ? reference.tonemapped : reference.final);
    if (cell.frame.bloom) {
      // The bloom's textures have the same size in both: how far they are apart, before what is added to the scene.
      for (const auto& [name, ours, theirs] : std::to_array<std::tuple<const char*, ID3D11Texture2D*, ID3D11Texture2D*>>(
               {{"half", chain.half.texture.Get(), reference.half.texture.Get()}, {"bloom", chain.bloom.texture.Get(), reference.bloom.texture.Get()}, {"blurred", chain.blurred.texture.Get(), reference.blurred.texture.Get()}})) {
        UINT width = 0;
        UINT height = 0;
        const auto mine = ReadBack(ours, 4, &width, &height);
        const std::array<UINT, 2> size = {width, height};
        const auto game = ReadBack(theirs, 4, &width, &height);
        size_t differ = 0;
        size_t place = 0;
        if (mine.size() == game.size()) {
          for (size_t texel = 0; texel < mine.size(); texel += 4) {
            if (std::memcmp(&mine[texel], &game[texel], 4) == 0) continue;
            if (differ++ == 0) place = texel / 4;
          }
        }
        std::printf("  %s: %ux%u and %ux%u, %zu texels differ, the first at (%zu, %zu)\n", name, size[0], size[1], width, height, differ, place % width, place / width);
      }
    }
    compare(scaled ? "R1" : "R7", cell.name, shown, cell.frame.fxaa ? reference_picture.texture.Get() : want);
    {
      const auto picture = Halves(reference_picture.texture.Get());
      size_t between = 0;
      for (const Texel& texel : picture) between += (FromHalf(texel[1]) > .02f && FromHalf(texel[1]) < .98f) ? 1 : 0;
      const double glow = cell.frame.bloom ? Green(reference.half) : 1.;
      std::printf("R0 %s: %.1f %% of the picture between black and white (bar 80), the bloom's green %.4f, the exposure %.4f\n", cell.name, 100. * static_cast<double>(between) / static_cast<double>(picture.size()), glow,
                  Factor(reference));
      CHECK("R0", between * 10 > picture.size() * 8 && glow > .0005);
      const std::string file = std::format("cell_{}", number);
      SavePicture(Halves(shown), file + "_ours");
      SavePicture(picture, file + "_reference");
    }
    // R11: the picture without the interface.
    {
      const auto kept = Halves(hudless.texture.Get());
      const auto finished = Halves(shown);
      size_t differ = 0;
      for (size_t index = 0; index < kept.size(); ++index) differ += (kept[index] != finished[index]) ? 1 : 0;
      if (cell.frame.overlay) {
        std::printf("R11 %s: not judged (the overlay comes after it)\n", cell.name);
      } else {
        std::printf("R11 %s: frame generation's picture differs from the finished one in %zu pixels (want 0)\n", cell.name, differ);
        CHECK("R11", differ == 0);
      }
    }
    // R8: the copy before the place.
    {
      UINT width = 0;
      UINT height = 0;
      const auto source = ReadBack(chain.source.texture.Get(), 4, &width, &height);
      const auto drawn = ReadBack(chain.scene.texture.Get(), 4, &width, &height);
      std::printf("R8 %s: the copy before the place is the game's: %d (want 1)\n", cell.name, source == drawn ? 1 : 0);
      CHECK("R8", source == drawn);
    }
    if (cell.frame.overlay) {
      // At 100 % the tone mapper's target is the game's own: the overlay touches no texture of ours.
      const uint32_t want_lines = scaled ? 1 : 0;
      std::printf("R10 %s: %u log lines for the overlay (want %u), %u for the bloom's last draw (want 0)\n", cell.name, LogLines("f1a2e001"), want_lines, LogLines("0e3c89f9"));
      CHECK("R10", LogLines("f1a2e001") == want_lines && LogLines("0e3c89f9") == 0);
    }
    // R5: the helper gone after good frames.
    for (int index = 0; index < 20; ++index) play(chain, cell.frame);
    std::printf("R4 %s: %u frames with a result followed to their end (want 0)\n", cell.name, followed_to_the_end);
    CHECK("R4", std::exchange(followed_to_the_end, 0u) == 0);
    answer.store(0);
    ResetExposure(chain);
    const auto alone = Halves(play(chain, cell.frame));
    const auto alone_want = stock(1);
    changed = 0;
    for (size_t index = 0; index < alone.size(); ++index) changed += (alone[index] != alone_want[index]) ? 1 : 0;
    std::printf("R5 %s: without an answer %zu pixels differ from the game's own (want 0); %u commands left another state (want 0)\n", cell.name, changed, state_changes);
    CHECK("R5", changed == 0 && state_changes == 0);
    answer.store(1);
  }

  if (wanted("tone")) {
    // R1: each tone mapper, at 50 %.
    SetPicture(1.f);
    Pick(Upscaler::K);
    Chain chain = make_chain(1920, 1080);
    for (const uint32_t shader : dlaa::TONE_MAPPER_SHADERS) {
      const Frame frame = {.tone_mapper = shader};
      start(chain, frame);
      ID3D11Texture2D* const shown = play(chain, frame);
      compare("R1", std::format("50 %, tone mapper 0x{:08X}", shader), shown, play_reference(frame, 1));
    }
    // R11: a debug view of the render size.
    const Frame frame = {};
    start(chain, frame);
    debug_view = Make(chain.width, chain.height, HALF_FORMAT, TEXTURE);
    constexpr std::array<float, 4> PURPLE = {.5f, 0.f, .5f, 1.f};
    context->ClearRenderTargetView(debug_view.rtv.Get(), PURPLE.data());
    const auto picture = Halves(play(chain, frame));
    debug_view = {};
    const Texel purple = {ToHalf(.5f), 0, ToHalf(.5f), ToHalf(1.f)};
    std::printf("R11 a debug view covers %zu of %zu pixels\n", static_cast<size_t>(std::ranges::count(picture, purple)), picture.size());
    CHECK("R11", static_cast<size_t>(std::ranges::count(picture, purple)) == picture.size());
  }

  if (wanted("R3")) {
    SetPicture(1.f);
    Pick(Upscaler::K);
    for (const UINT width : {1920u, 2572u}) {
      const UINT height = (width == 1920) ? 1080 : 1446;
      Chain chain = make_chain(width, height);
      for (const uint32_t counting : {COUNT_SHADER, LIT_COUNT_SHADER}) {
        const Frame frame = {.haze = 0, .counts = counting, .bloom = false};
        start(chain, frame);
        for (const uint32_t frames : {1u, 200u}) {
          ResetExposure(chain);
          for (uint32_t index = 0; index < frames; ++index) play(chain, frame);
          play_reference(frame, frames);
          const auto ours = ReadNumbers<float>(chain.adapted);
          const auto theirs = ReadNumbers<float>(reference.adapted);
          uint64_t pixels = 0;
          const auto our_counts = ReadNumbers<uint32_t>(chain.sums);
          const auto their_counts = ReadNumbers<uint32_t>(reference.sums);
          uint64_t moved = 0;  // the pixels counted at another brightness, twice
          for (size_t index = 0; index < our_counts.size(); ++index) {
            pixels += our_counts[index];
            moved += std::max(our_counts[index], their_counts[index]) - std::min(our_counts[index], their_counts[index]);
          }
          double worst = 0.;
          for (size_t index = 0; index < 4; ++index) worst = std::max(worst, std::abs((double{ours[index]} / theirs[index]) - 1.));
          std::printf("R3 from %u, counts 0x%08X, %u frames: exposure %.6f, want %.6f; the four values within %.5f %% (bar 0.1); %llu pixels counted (want %u), %llu of them at another brightness (bar 0.1 %%)\n", width, counting, frames, ours[0], theirs[0],
                      worst * 100., static_cast<unsigned long long>(pixels), WIDTH * HEIGHT, static_cast<unsigned long long>(moved / 2));
          CHECK("R3", worst < .001 && pixels == uint64_t{WIDTH} * HEIGHT && moved * 500 <= pixels);
        }
      }
    }
  }

  if (wanted("R2")) {
    // The scene through an upscaler that changes nothing, at 100 %.
    SetPicture(1.f);
    Pick(Upscaler::K);
    Chain chain = make_chain(WIDTH, HEIGHT);
    std::vector<uint32_t> ramp(size_t{WIDTH} * HEIGHT);
    for (size_t index = 0; index < ramp.size(); ++index) {
      const double share = static_cast<double>(index % 4096) / 4095.;
      const uint16_t half = (index % 4096 == 0) ? uint16_t{0} : ToHalf(static_cast<float>(1e-4 * std::pow(6e5, share)));
      ramp[index] = (half >> 4u) | (static_cast<uint32_t>(half >> 4u) << 11u) | (static_cast<uint32_t>(half >> 5u) << 22u);
    }
    const Frame frame = {.haze = 0, .counts = 0, .bloom = false};
    start(chain, frame);
    const auto once = [&] {
      context->UpdateSubresource(chain.source.texture.Get(), 0, nullptr, ramp.data(), WIDTH * 4, 0);
      Play(chain, frame);
      Present();
    };
    once();
    context->CopyResource(bridge.output.texture.Get(), bridge.color.texture.Get());
    once();
    const auto back = Halves(place::objects.result.Get());
    answer_known();
    constexpr std::array<double, 3> SPREAD = {2.321, 1.266, 1.238};  // the sizes of the numbers in each row of BT.2020 to BT.709
    std::array<uint32_t, 3> worst = {};
    std::array<uint32_t, 3> steps = {};
    double held_from = 0.;  // the brightness above which every value is within a step
    for (size_t index = 0; index < 4096; ++index) {
      const std::array<uint32_t, 3> want = {ramp[index] & 0x7FFu, (ramp[index] >> 11u) & 0x7FFu, ramp[index] >> 22u};
      const double half_step = std::max(std::exp2(-24.), std::pow(double{FromHalf(static_cast<uint16_t>(want[0] << 4u))}, 2.2) / 1024.);
      for (size_t channel = 0; channel < 3; ++channel) {
        const uint32_t shift = (channel == 2) ? 5u : 4u;
        const double value = FromHalf(back[index][channel]);
        const double exact = FromHalf(static_cast<uint16_t>(want[channel] << shift));
        const double step = FromHalf(static_cast<uint16_t>((want[channel] + 1) << shift)) - exact;
        const double light = std::pow(exact, 2.2);
        const double room = half_step * SPREAD[channel];
        const double rounding = (value > exact) ? std::pow(light + room, 1. / 2.2) - exact : exact - std::pow(std::max(light - room, 0.), 1. / 2.2);
        const auto off = static_cast<uint32_t>(std::ceil(std::abs(value - exact) / step * 1000.));
        steps[channel] = std::max(steps[channel], off);
        worst[channel] = std::max(worst[channel], static_cast<uint32_t>(std::ceil(std::abs(value - exact) / (step + rounding) * 1000.)));
        if (off > 1000) held_from = std::max(held_from, exact);
      }
    }
    std::printf("R2 the worst is %u, %u and %u thousandths of a step and the half float's rounding (bar 1000); of a step alone %u, %u and %u, the last value past one %.6f\n", worst[0], worst[1], worst[2],
                steps[0], steps[1], steps[2], held_from);
    CHECK("R2", std::ranges::max(worst) <= 1000);
  }

  if (wanted("R6")) {
    SetPicture(1.f);
    Chain chain = make_chain(1920, 1080);
    const Frame frame = {.haze = 0};
    for (const auto& [name, upscaler, reads] : std::to_array<std::tuple<const char*, Upscaler, bool>>(
             {{"K", Upscaler::K, true}, {"L", Upscaler::L, false}, {"M", Upscaler::M, false}, {"FSR", Upscaler::FSR, false}, {"XeSS", Upscaler::XESS, true}})) {
      Pick(upscaler);
      Forget();
      answer.store(1);
      const auto grey_frame = [&](const Frame& one) {
        const float encoded = std::pow(.25f, 1.f / 2.2f);
        const std::array<float, 4> grey = {encoded, encoded, encoded, 1.f};
        context->ClearRenderTargetView(chain.source.rtv.Get(), grey.data());
        Play(chain, one);
        Present();
      };
      ResetExposure(chain);
      grey_frame(frame);
      grey_frame(frame);
      // Two tone mappers ran since the texture was made (at 1): the first evaluation gets the last one's factor.
      const double first_want = reads ? Factor(chain) : 1.;
      grey_frame(frame);
      const bool first = shared.reset != 0;
      const float before_first = reads ? SentExposure() : 1.f;
      const uint32_t written = shared.dlss_exposure_written;
      UINT width = 0;
      UINT height = 0;
      Texel texel = {};
      std::memcpy(&texel, ReadBack(bridge.color.texture.Get(), sizeof(Texel), &width, &height).data(), sizeof(texel));
      uint32_t resets = 0;
      double worst = 0.;
      bool every = true;
      for (int index = 0; index < 20; ++index) {
        const double factor = Factor(chain);
        grey_frame(frame);
        resets += (shared.reset != 0) ? 1 : 0;
        every = every && (shared.dlss_exposure_written != 0) == reads;
        if (reads) worst = std::max(worst, std::abs((SentExposure() / factor) - 1.));
      }
      grey_frame({.haze = 0, .camera_moved = true});
      const bool cut = shared.reset != 0;
      std::printf("R6 %s: 0.25 arrives as %.5f, the bridge says root %d; the first exposure %.4f (want %.4f), then within %.4f %% of the tone mapper's (bar 0.1 + the texture's step), handed over %u and %s; the history starts again "
                  "at the first %d, in 20 steady frames %u, at the cut %d\n",
                  name, FromHalf(texel[0]), bridge.color_square_root ? 1 : 0, before_first, first_want, worst * 100., written, every ? "every time as it should" : "NOT as it should", first ? 1 : 0, resets, cut ? 1 : 0);
      CHECK("R6", std::abs(FromHalf(texel[0]) - .25f) < .0025f && !bridge.color_square_root && std::abs((before_first / first_want) - 1.) < .001 + (1. / 2048.) && worst < .001 + (1. / 2048.) && every && (written != 0) == reads);
      CHECK("R6", first && resets == 0 && cut);
    }
    // The place changes, one step each way.
    Pick(Upscaler::L);
    Forget();
    for (int index = 0; index < 4; ++index) play(chain, frame);
    std::array<uint32_t, 4> resets = {};
    dlaa::sliders.dlss_input = 1.f;
    for (size_t index = 0; index < 2; ++index) {
      play(chain, frame);
      resets[index] = shared.reset;
    }
    const uint32_t behind = first_reader;
    dlaa::sliders.dlss_input = 0.f;
    for (size_t index = 2; index < 4; ++index) {
      play(chain, frame);
      resets[index] = shared.reset;
    }
    std::printf("R6 behind the tone mapper and back: the history starts again %u %u %u %u (want 1 0 1 0), the place 0x%08X then 0x%08X\n", resets[0], resets[1], resets[2], resets[3], behind, first_reader);
    CHECK("R6", (resets == std::array<uint32_t, 4>{1, 0, 1, 0}) && behind == frame.tone_mapper && first_reader == BRIGHT_SHADER);
  }

  std::printf("%s, %d failure(s)\n", failures == 0 ? "PASS" : "FAIL", failures);
  std::fflush(stdout);
  // The device's objects go with the process.
  std::_Exit(failures == 0 ? 0 : 1);
}
