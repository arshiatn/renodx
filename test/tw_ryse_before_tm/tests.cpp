/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ryse's frame with the upscaler before the tone mapper (README_DLSS.md), on the graphics card at a display of 3840x2160: the
// add-on's own hooks around the shaders the player runs (the add-on's where it replaces one, else the game's), a stand-in for the
// helper that answers a known picture. Arguments: the build's embed folder, the folder with the game's shaders, a folder for the
// pictures, then the parts to run (numbers of cells, S1, S8; none: all). Bars, set before any run:
// S0 The test shows something: 80 % of the picture is neither black nor white, and every pass gives light.
// S2 The frame at 67 % and 50 % is the frame of the game's own passes at 100 % on that picture with the same nearest depth and
//    motion: every value within 1 / 1023. With the depth of field, a lens flare, sun shafts; motion blur on and off; SDR and HDR.
// S3 The same at 100 %, without a texture of ours for the game's targets.
// S4 One evaluation a frame, before the first pass that reads the scene, never at the game's copy of it.
// S5 A frame without the helper's answer is the game's own; the state after every hooked draw is as the game bound it.
// S6 The colour DLSS gets is the scene's, linear; the bridge says "not a root".
// S7 The exposure is the tone mapper's factor within 0.1 %, 1 before the first, handed over with every evaluation of K; none for L.
// S8 The history starts again at the first frame, not in the steady ones; once when the row changes.
// S1 Depth, motion and jitter are those of the place behind the tone mapper bit for bit, still and moving, with and without hair.
//    Without the depth and motion pass: the jitter bit for bit, the motion within 0.01 pixel, the depth within 1e-6.
// S9 A pass the table doesn't know (scene to a half-size target and back over the scene) is as at 100 %, with one log line; a draw
//    that has the scene bound in a slot it doesn't declare is left alone, without a line.
// S9b An overlay that reads no twin, over the tone mapper's target, is as at 100 %; S9c the same draw, not known: one log line.
// S9d A clear, a whole copy and part copies between render-size targets are as at 100 % (boxes on whole texels of both sizes); after
//    a whole copy from a texture without a twin the readers get exactly the game's.
// S11 The scene copy the rays keep is made before the place: byte for byte that of the place behind the tone mapper.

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
#include <format>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/rysesonofrome/graphics.hpp"
#include "src/games/rysesonofrome/shared.h"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Ryse before the tone mapper test";
static std::vector<std::string> messages;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  if (messages.size() < 400) std::printf("  log: %s\n", message);
  messages.emplace_back(message);
}

using Microsoft::WRL::ComPtr;
namespace graphics = rysesonofrome::graphics;
namespace display = rysesonofrome::graphics::display;
namespace twins = twattila::display_twins;

static int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); std::fflush(stdout); std::_Exit(1); } } while (false)

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT TEXTURE = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
constexpr DXGI_FORMAT SCENE_FORMAT = DXGI_FORMAT_R11G11B10_FLOAT;
constexpr DXGI_FORMAT HALF_FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT;  // the add-on's upgrade of the game's 8-bit targets
// Draws of the test's own, which the table doesn't know.
constexpr uint32_t FLARE_SHADER = 0xF1A2E001;       // into its cleared target
constexpr uint32_t OVERLAY_SHADER = 0x44D3DE7F;     // the table's
constexpr uint32_t UNKNOWN_OVERLAY = 0xF1A2E002;    // the same machine code
constexpr uint32_t UNKNOWN_HALVE = 0xF1A2E003;      // the scene and the depth into a half-size target
constexpr uint32_t UNKNOWN_ADD = 0xF1A2E004;        // a tenth of its t0
constexpr uint32_t STRAY_SHADER = 0xF1A2E005;       // the scene bound where it declares nothing
constexpr uint32_t UNKNOWN_READ = 0xF1A2E006;       // t0 into a small target

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext1> context;
static mock::Device mock_device;
// No tracked state: the bound shaders come from Run itself.
struct UntrackedList : mock::CommandList {
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }
};
static UntrackedList mock_list;
static twattila::dlaa_bridge::Shared shared = {};
static std::atomic<uint32_t> evaluations = 0;
static std::atomic<uint32_t> answer = 1;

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

static ComPtr<ID3D11Buffer> Constants(const std::vector<float>& values) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
  return buffer;
}

static float FromHalf(uint16_t value) {
  const uint32_t exponent = (value >> 10) & 0x1Fu;
  const uint32_t mantissa = value & 0x3FFu;
  const float result = (exponent == 0) ? std::ldexp(static_cast<float>(mantissa), -24) : std::ldexp(static_cast<float>(mantissa | 0x400u), static_cast<int>(exponent) - 25);
  return ((value & 0x8000u) != 0) ? -result : result;
}

static uint16_t ToHalf(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, 4);
  const int exponent = static_cast<int>((bits >> 23) & 0xFFu) - 127 + 15;
  return (exponent <= 0) ? uint16_t{0} : static_cast<uint16_t>((exponent << 10) | ((bits >> 13) & 0x3FFu));
}

using Texel = std::array<uint16_t, 4>;

static std::vector<std::byte> ReadBack(ID3D11Texture2D* texture, UINT texel_bytes, UINT* width, UINT* height) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  *width = desc.Width;
  *height = desc.Height;
  std::vector<std::byte> bytes(size_t{desc.Width} * desc.Height * texel_bytes);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(&bytes[size_t{row} * desc.Width * texel_bytes], static_cast<const std::byte*>(mapped.pData) + (size_t{row} * mapped.RowPitch), size_t{desc.Width} * texel_bytes);
  }
  context->Unmap(staging.Get(), 0);
  return bytes;
}

static std::vector<Texel> Halves(ID3D11Texture2D* texture) {
  UINT width = 0;
  UINT height = 0;
  const auto bytes = ReadBack(texture, sizeof(Texel), &width, &height);
  std::vector<Texel> texels(size_t{width} * height);
  std::memcpy(texels.data(), bytes.data(), bytes.size());
  return texels;
}

// ---- The passes
static std::filesystem::path embed_folder;
static std::filesystem::path game_folder;
static std::filesystem::path picture_folder;

struct PixelShader {
  ComPtr<ID3D11PixelShader> shader;
  twins::Declared declared;  // the game's
};
struct VertexShader {
  ComPtr<ID3D11VertexShader> shader;
  twins::Declared declared;
};

static std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, 0, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    REQUIRE(false);
  }
  return code;
}

static const PixelShader& Pixel(uint32_t hash) {
  static std::map<uint32_t, PixelShader> shaders;
  auto& entry = shaders[hash];
  if (entry.shader != nullptr) return entry;
  static const std::map<uint32_t, const char*> OWN = {
      {FLARE_SHADER, "float4 main(float4 p : SV_Position0, float4 uv : TEXCOORD0) : SV_Target0 { float2 d = uv.xy - float2(0.6f, 0.4f); return float4(0.5f, 0.3f, 0.2f, 0.f) * exp(-dot(d, d) * 60.f); }"},
      {STRAY_SHADER, "float4 main(float4 p : SV_Position0, float4 uv : TEXCOORD0) : SV_Target0 { return uv; }"},
      {UNKNOWN_HALVE, "SamplerState s : register(s0); Texture2D scene : register(t0); Texture2D depth : register(t2);"
                      "float4 main(float4 p : SV_Position0, float4 uv : TEXCOORD0) : SV_Target0 { return scene.SampleLevel(s, uv.xy, 0) * (1.f + depth.SampleLevel(s, uv.xy, 0).x); }"},
      {UNKNOWN_ADD, "SamplerState s : register(s0); Texture2D source : register(t0); float4 main(float4 p : SV_Position0, float4 uv : TEXCOORD0) : SV_Target0 { return source.SampleLevel(s, uv.xy, 0) * .1f; }"},
      {UNKNOWN_READ, "SamplerState s : register(s0); Texture2D source : register(t0); float4 main(float4 p : SV_Position0, float4 uv : TEXCOORD0) : SV_Target0 { return source.SampleLevel(s, uv.xy, 0); }"},
  };
  if (const auto own = OWN.find(hash); own != OWN.end()) {
    const auto code = Compile(own->second, "ps_5_0");
    entry.declared = twins::ReadDeclarations({static_cast<const uint8_t*>(code->GetBufferPointer()), code->GetBufferSize()});
    REQUIRE(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, entry.shader.GetAddressOf())));
    return entry;
  }
  const auto game = ReadFile(game_folder / std::format("0x{:08X}.ps_5_0.cso", hash == UNKNOWN_OVERLAY ? OVERLAY_SHADER : hash));
  const auto ours = ReadFile(embed_folder / std::format("0x{:08X}.cso", hash));
  REQUIRE(!game.empty());
  entry.declared = twins::ReadDeclarations(game);
  const auto& code = ours.empty() ? game : ours;
  REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, entry.shader.GetAddressOf())));
  return entry;
}

// The game's full-screen vertex stage: uv everywhere, the view ray in TEXCOORD1.
static const VertexShader& FullScreen() {
  static VertexShader shader;
  if (shader.shader == nullptr) {
    const auto code = Compile("cbuffer rays : register(b0) { float4 corner; float4 across; float4 down; }"
                              "void main(uint id : SV_VertexID, out float4 p : SV_Position0, out float4 a : TEXCOORD0, out float4 b : TEXCOORD1, out float4 c : TEXCOORD2) {"
                              "  const float2 uv = float2((id << 1) & 2, id & 2); p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);"
                              "  a = float4(uv, 0, 0); c = a; b = float4(corner.xyz + across.xyz * uv.x + down.xyz * uv.y, 0); }", "vs_5_0");
    REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.shader.GetAddressOf())));
  }
  return shader;
}

static const VertexShader& Sprites() {
  static VertexShader shader;
  if (shader.shader == nullptr) {
    const auto code = ReadFile(game_folder / "0x1AA346D8.vs_5_0.cso");
    REQUIRE(!code.empty());
    shader.declared = twins::ReadDeclarations(code);
    REQUIRE(SUCCEEDED(device->CreateVertexShader(code.data(), code.size(), nullptr, shader.shader.GetAddressOf())));
  }
  return shader;
}

struct Draw {
  uint32_t shader = 0;
  std::map<UINT, ID3D11ShaderResourceView*> inputs;
  std::vector<ID3D11RenderTargetView*> targets;
  std::vector<float> constants;
  std::map<UINT, ID3D11ShaderResourceView*> vertex_inputs;
  bool sprites = false;
  bool added = false;
  UINT vertex_count = 3;
};

// What every frame shares.
struct World {
  Made known;            // the upscaler's answer, 3840x2160
  Made known_scene;      // the same in the scene's format
  std::vector<uint32_t> known_packed;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11BlendState> add;
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11RasterizerState> scissor;
  ComPtr<ID3D11Buffer> settings;
  Made luminance;
  Made white;
  Made chart;             // the 16^3 colours, blue by slice, a slight grade on them
  Made shapes;
  Made tiles;
  ComPtr<ID3D11ShaderResourceView> grain;
  ComPtr<ID3D11Buffer> lens;
};
static World world;

// The game's textures at a size.
struct Chain {
  UINT width;
  UINT height;
  Made scene, copy, blur, half, quarter, bright, wide, bloom, near_layer, far_layer, light, shafts_a, shafts_b, tonemapped, flares, edges, weights, smoothed, taa, post, back_buffer, spare_half, spare, late, tiny, flat, noise;
  Made depth, half_depth, velocity, packed, dsv;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11Buffer> per_frame;
};

// The camera of a frame, last frame's and the jitter in pixels.
struct View {
  float turn = .3f;
  float last_turn = .294f;
  float eye = 120.f;
  float last_eye = 120.f;
  std::array<float, 2> jitter = {.3f, .2f};
};
static View view;

static std::array<float, 28> CameraRows(float turn, float eye, float jitter_x, float jitter_y) {
  // Rows of clip x, y, z, w (z / w rises with the distance, near 0.1, far 1000), the position in row 6.
  const float c = std::cos(turn);
  const float s = std::sin(turn);
  constexpr float FAR_PLANE = 1000.f;
  constexpr float NEAR_PLANE = .1f;
  constexpr float SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  const std::array<float, 3> position = {eye, 45.f, 3.f};
  std::array<std::array<float, 4>, 4> rows = {{{c, 0.f, -s, 0.f}, {0.f, 1.7777778f, 0.f, 0.f}, {s * SCALE, 0.f, c * SCALE, -NEAR_PLANE * SCALE}, {s, 0.f, c, 0.f}}};
  for (size_t axis = 0; axis < 4; ++axis) {
    rows[0][axis] += jitter_x * rows[3][axis];
    rows[1][axis] += jitter_y * rows[3][axis];
  }
  for (auto& row : rows) row[3] -= (row[0] * position[0]) + (row[1] * position[1]) + (row[2] * position[2]);
  std::array<float, 28> values = {};
  std::memcpy(values.data(), rows.data(), sizeof(rows));
  std::memcpy(values.data() + 24, position.data(), sizeof(position));
  return values;
}

static graphics::Camera CameraOf(const std::array<float, 28>& rows) {
  const auto camera = graphics::ReadCamera(std::as_bytes(std::span(rows)));
  REQUIRE(camera.has_value());
  return *camera;
}

static Chain MakeChain(UINT width, UINT height) {
  Chain chain = {.width = width, .height = height};
  const auto target = [&](UINT divisor, DXGI_FORMAT format) { return Make(width / divisor, height / divisor, format, TEXTURE); };
  chain.scene = target(1, SCENE_FORMAT);
  chain.copy = target(1, SCENE_FORMAT);
  chain.blur = target(1, SCENE_FORMAT);
  chain.half = target(2, SCENE_FORMAT);
  chain.quarter = target(4, SCENE_FORMAT);
  chain.bright = target(4, SCENE_FORMAT);
  chain.wide = target(4, SCENE_FORMAT);
  chain.bloom = target(4, SCENE_FORMAT);
  chain.near_layer = target(4, HALF_FORMAT);
  chain.far_layer = target(4, HALF_FORMAT);
  chain.light = Make(64, 64, HALF_FORMAT, TEXTURE);
  chain.shafts_a = target(2, HALF_FORMAT);
  chain.shafts_b = target(2, HALF_FORMAT);
  chain.tonemapped = target(1, HALF_FORMAT);
  chain.flares = target(1, SCENE_FORMAT);
  chain.edges = target(1, HALF_FORMAT);
  chain.weights = target(1, HALF_FORMAT);
  chain.smoothed = target(1, HALF_FORMAT);
  chain.taa = target(1, HALF_FORMAT);
  chain.post = target(1, HALF_FORMAT);
  chain.back_buffer = Make(WIDTH, HEIGHT, HALF_FORMAT, TEXTURE);
  chain.packed = target(1, HALF_FORMAT);
  chain.spare_half = target(2, SCENE_FORMAT);
  chain.spare = target(1, SCENE_FORMAT);
  chain.late = target(1, SCENE_FORMAT);
  chain.tiny = Make(64, 64, HALF_FORMAT, TEXTURE);
  chain.flat = target(1, SCENE_FORMAT);
  constexpr std::array<float, 4> FLAT = {.25f, .5f, .125f, 1.f};
  context->ClearRenderTargetView(chain.flat.rtv.Get(), FLAT.data());
  chain.noise = target(1, SCENE_FORMAT);
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, chain.dsv.texture.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(chain.dsv.texture.Get(), nullptr, chain.depth_view.GetAddressOf())));
  chain.per_frame = Constants(std::vector<float>(88, 0.f));
  rysesonofrome::dlss::constants::Watch(chain.per_frame.Get(), 352);
  return chain;
}

// The game's targets in the order of their last draws, and what held their pictures in the last hooked frame.
static std::vector<std::pair<const char*, const Made*>> Stages(const Chain& chain) {
  return {{"half", &chain.half}, {"quarter", &chain.quarter}, {"near", &chain.near_layer}, {"far", &chain.far_layer}, {"scene", &chain.scene}, {"bright", &chain.bright}, {"wide", &chain.wide},
          {"bloom", &chain.bloom}, {"shafts", &chain.shafts_a}, {"shafts, other", &chain.shafts_b}, {"tone-mapped", &chain.tonemapped}, {"flares", &chain.flares}};
}
static std::vector<ComPtr<ID3D11Texture2D>> stage_twins;

// The game's upload of the camera's constants (`view`).
static void SetCamera(const Chain& chain) {
  std::vector<float> per_frame(88, 0.f);
  const auto camera = CameraRows(view.turn, view.eye, view.jitter[0] * 2.f / static_cast<float>(chain.width), view.jitter[1] * 2.f / static_cast<float>(chain.height));
  std::ranges::copy(camera, per_frame.begin());
  // The depth of field's grid: its layers' size (the game sets it for that draw).
  const float grid_width = static_cast<float>(chain.width / 4);
  const float grid_height = static_cast<float>(chain.height / 4);
  per_frame[28] = grid_width;
  per_frame[29] = grid_height;
  per_frame[30] = .5f / grid_width;
  per_frame[31] = .5f / grid_height;
  per_frame[36] = .1f;
  per_frame[37] = 1000.f;
  per_frame[84] = 1.f;
  per_frame[85] = 1.f;
  context->UpdateSubresource(chain.per_frame.Get(), 0, nullptr, per_frame.data(), 0, 0);
  rysesonofrome::dlss::constants::internal::OnUpdateBufferRegion(&mock_device, per_frame.data(), {reinterpret_cast<uint64_t>(chain.per_frame.Get())}, 0, 352);
}

// The render size's depth (linear, over the far plane) and object velocity, and for the reference those stretched by hand.
static std::vector<float> DepthAt(UINT width, UINT height, UINT source_width, UINT source_height) {
  std::vector<float> depth(size_t{width} * height);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const UINT from_x = static_cast<UINT>((x + .5) * source_width / width);
      const UINT from_y = static_cast<UINT>((y + .5) * source_height / height);
      const double u = (from_x + .5) / source_width;
      const double v = (from_y + .5) / source_height;
      const bool box = std::abs(u - .35) < .12 && std::abs(v - .55) < .2;
      depth[(size_t{y} * width) + x] = static_cast<float>(box ? .004 : .02 + (.3 * u * v));
    }
  }
  return depth;
}

struct Frame {
  bool motion_blur = true;
  bool pack = true;  // the velocity pack runs
  bool field = true;
  bool hooks = true;
  uint32_t overlay = 0;   // its shader
  bool unknown = false;   // S9
  bool copies = false;    // S9d
  bool tone_map = true;
};

static uint32_t evaluations_at_copy = 0;
static uint32_t first_reader = 0;  // the pass at which the frame's evaluation came
static uint32_t state_changes = 0;
static bool stray_swapped = false;
static ID3D11ShaderResourceView* late_read = nullptr;  // what the draw behind the copy without a twin read
static std::vector<std::byte> kept_copy;               // the scene copy as the rays keep it

using CommandContext = renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments>;
using Result = renodx::utils::command_action::CallbackResult<CommandContext>;

struct Bound {
  std::array<ID3D11ShaderResourceView*, 10> pixel = {};
  std::array<ID3D11ShaderResourceView*, 2> vertex = {};
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  D3D11_VIEWPORT viewport = {};
  D3D11_RECT scissor = {};
  std::array<ID3D11Buffer*, 3> buffers = {};
  ID3D11PixelShader* shader = nullptr;
  ID3D11VertexShader* vertex_shader = nullptr;

  bool operator==(const Bound& other) const { return std::memcmp(this, &other, sizeof(Bound)) == 0; }
};

// Addresses only: every reference is given back at once.
static Bound ReadBound() {
  Bound bound;
  std::memset(&bound, 0, sizeof(bound));
  const auto release = [](auto* object) { if (object != nullptr) object->Release(); };
  context->PSGetShaderResources(0, 10, bound.pixel.data());
  context->VSGetShaderResources(0, 2, bound.vertex.data());
  context->OMGetRenderTargets(8, bound.targets.data(), &bound.depth);
  UINT count = 1;
  context->RSGetViewports(&count, &bound.viewport);
  count = 1;
  context->RSGetScissorRects(&count, &bound.scissor);
  context->PSGetConstantBuffers(0, 1, &bound.buffers[0]);
  context->VSGetConstantBuffers(0, 1, &bound.buffers[1]);
  context->VSGetConstantBuffers(2, 1, &bound.buffers[2]);
  context->PSGetShader(&bound.shader, nullptr, nullptr);
  context->VSGetShader(&bound.vertex_shader, nullptr, nullptr);
  for (auto* view : bound.pixel) release(view);
  for (auto* view : bound.vertex) release(view);
  for (auto* view : bound.targets) release(view);
  for (auto* buffer : bound.buffers) release(buffer);
  release(bound.depth);
  release(bound.shader);
  release(bound.vertex_shader);
  return bound;
}

static void Run(const Chain& chain, const Draw& draw, bool hooks) {
  context->ClearState();
  D3D11_TEXTURE2D_DESC size = {};
  {
    ComPtr<ID3D11Resource> resource;
    draw.targets[0]->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> texture;
    REQUIRE(SUCCEEDED(resource.As(&texture)));
    texture->GetDesc(&size);
  }
  const PixelShader& pixel = Pixel(draw.shader);
  const VertexShader& vertex = draw.sprites ? Sprites() : FullScreen();
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(size.Width), .Height = static_cast<float>(size.Height), .MaxDepth = 1.f};
  const D3D11_RECT scissor = {.right = static_cast<LONG>(size.Width), .bottom = static_cast<LONG>(size.Height)};
  context->RSSetViewports(1, &viewport);
  context->RSSetScissorRects(1, &scissor);
  context->RSSetState(world.scissor.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex.shader.Get(), nullptr, 0);
  context->PSSetShader(pixel.shader.Get(), nullptr, 0);
  // The game's depth view stays bound at the picture's size, untested.
  context->OMSetRenderTargets(static_cast<UINT>(draw.targets.size()), draw.targets.data(),
                              (size.Width == chain.width && size.Height == chain.height) ? chain.depth_view.Get() : nullptr);
  context->OMSetDepthStencilState(world.no_depth.Get(), 0);
  if (draw.added) context->OMSetBlendState(world.add.Get(), nullptr, 0xFFFFFFFF);
  std::array<ID3D11SamplerState*, 10> samplers;
  samplers.fill(world.sampler.Get());
  context->PSSetSamplers(0, 10, samplers.data());
  context->VSSetSamplers(0, 2, samplers.data());
  for (const auto& [slot, view] : draw.inputs) context->PSSetShaderResources(slot, 1, &view);
  for (const auto& [slot, view] : draw.vertex_inputs) context->VSSetShaderResources(slot, 1, &view);
  const auto constants = Constants(draw.constants.empty() ? std::vector<float>(48, 0.f) : draw.constants);
  context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->PSSetConstantBuffers(1, 1, world.lens.GetAddressOf());
  context->PSSetConstantBuffers(13, 1, world.settings.GetAddressOf());
  const auto rays = graphics::MakeViewRays(CameraOf(CameraRows(view.turn, view.eye, view.jitter[0] * 2.f / static_cast<float>(chain.width), view.jitter[1] * 2.f / static_cast<float>(chain.height))),
                                          std::nullopt);
  std::vector<float> ray_values(12);
  std::memcpy(ray_values.data(), rays.corner.data(), 48);
  // The sprites' vertex stage: its own row (the distances' scale; c0.w a step).
  const auto vertex_constants = Constants(draw.sprites ? std::vector<float>{1.f, 1.f, 0.f, 1.f, 50.f, 1.f, 1.f, .6f, -.1f, 1.f, .005f, -.2f} : ray_values);
  context->VSSetConstantBuffers(0, 1, vertex_constants.GetAddressOf());
  context->VSSetConstantBuffers(2, 1, chain.per_frame.GetAddressOf());

  UINT vertex_count = draw.vertex_count;
  if (!hooks) {
    context->Draw(vertex_count, 0);
    return;
  }
  const Bound before = ReadBound();
  const uint32_t evaluated_before = evaluations.load();
  CommandContext command = {.cmd_list = &mock_list, .arguments = {.vertex_count = vertex_count, .instance_count = 1}, .matched_shader_hash = draw.shader};
  const auto follow = [&] {
    if (!display::watching.load()) return false;
    twins::Command followed = {.shader = draw.shader, .vertex = vertex.declared, .pixel = pixel.declared, .vertex_count = &command.arguments.vertex_count};
    if (draw.sprites) followed.vertex_constants = display::SCREEN_SIZE;
    return graphics::FollowScene(context.Get(), &followed);
  };
  bool swapped = follow();
  Result result = {};
  Result after = {};
  const auto is = [&](const auto& hashes) { return std::ranges::find(hashes, draw.shader) != std::ranges::end(hashes); };
  if (draw.shader == graphics::VELOCITY_PACK_SHADER) graphics::OnVelocityPackDraw(command);
  if (draw.shader == graphics::SCENE_COPY_SHADER) graphics::OnSceneCopyDraw(command);
  if (is(graphics::MOTION_BLUR_SHADERS) || is(graphics::TONEMAP_SHADERS) || draw.shader == graphics::HALF_SCENE_SHADER || draw.shader == graphics::BLOOM_HALF_SHADER) {
    const bool was_watching = display::watching.load();
    graphics::OnFirstSceneReader(command);
    if (!was_watching && display::watching.load()) swapped = follow();
  }
  if (is(graphics::TONEMAP_SHADERS)) after = graphics::OnTonemapDraw(command);
  if (is(std::array{graphics::SMAA_EDGES_SHADER, graphics::SMAA_WEIGHTS_SHADER, graphics::SMAA_BLEND_SHADER})) result = graphics::OnSmaaDraw(command);
  if (draw.shader == graphics::TAA_SHADER) {
    result = graphics::OnTaaDraw(command);
    if (!result.bypass) result = graphics::OnTaaBehindUpscaler(command);
  }
  if (is(graphics::POST_SHADERS)) result = graphics::OnPostDraw(command);
  if (draw.shader == graphics::UPSCALE_SHADER) result = graphics::OnUpscaleDraw(command);
  if (draw.shader == STRAY_SHADER) stray_swapped = swapped;
  if (draw.shader == UNKNOWN_READ) {
    ComPtr<ID3D11ShaderResourceView> bound;
    context->PSGetShaderResources(0, 1, bound.GetAddressOf());
    late_read = bound.Get();
  }
  if (!result.bypass) context->Draw(command.arguments.vertex_count, 0);
  if (after.post_callback != nullptr) after.post_callback(command, nullptr);
  if (result.post_callback != nullptr) result.post_callback(command, nullptr);
  if (swapped) display::twins.Restore(context.Get());
  if (!(ReadBound() == before)) {
    if (state_changes++ < 5) std::printf("  the state changed at 0x%08X\n", draw.shader);
  }
  if (evaluations.load() != evaluated_before) {
    first_reader = draw.shader;
    if (draw.shader == graphics::SCENE_COPY_SHADER) ++evaluations_at_copy;
  }
}

static void Clear(ID3D11RenderTargetView* view, bool hooks) {
  constexpr std::array<float, 4> ZERO = {};
  context->ClearState();
  if (hooks) twins::OnClearTarget(&mock_list, {reinterpret_cast<uint64_t>(view)}, ZERO.data(), 0, nullptr);
  context->ClearRenderTargetView(view, ZERO.data());
}

static void Copy(ID3D11Texture2D* source, ID3D11Texture2D* target, bool hooks) {
  if (hooks && twins::OnCopyTexture(&mock_list, {reinterpret_cast<uint64_t>(source)}, {reinterpret_cast<uint64_t>(target)})) return;
  context->CopyResource(target, source);
}

// A box given in 48ths of the picture.
static void CopyBox(const Chain& chain, ID3D11Texture2D* source, ID3D11Texture2D* target, const std::array<UINT, 4>& box, UINT x, UINT y, bool hooks) {
  const UINT w = chain.width / 48;
  const UINT h = chain.height / 48;
  const D3D11_BOX native = {box[0] * w, box[1] * h, 0, box[2] * w, box[3] * h, 1};
  const reshade::api::subresource_box from = {.left = box[0] * w, .top = box[1] * h, .front = 0, .right = box[2] * w, .bottom = box[3] * h, .back = 1};
  const reshade::api::subresource_box to = {.left = x * w, .top = y * h, .front = 0, .right = (x + box[2] - box[0]) * w, .bottom = (y + box[3] - box[1]) * h, .back = 1};
  if (hooks && twins::OnCopyTextureBox(&mock_list, {reinterpret_cast<uint64_t>(source)}, 0, &from, {reinterpret_cast<uint64_t>(target)}, 0, &to, reshade::api::filter_mode::min_mag_mip_point)) return;
  context->CopySubresourceRegion(target, 0, x * w, y * h, 0, source, 0, &native);
}

// One frame of the game from the velocity pack on (the traces' order). The picture is in back_buffer below 100 %, in post at 100 %.
static ID3D11Texture2D* Play(const Chain& chain, const Frame& frame) {
  const float w = static_cast<float>(chain.width);
  const float h = static_cast<float>(chain.height);
  const auto steps = [](float width, float height) {
    return std::vector<float>{-1.f / width, -1.f / height, 1.f / width, -1.f / height, -1.f / width, 1.f / height, 1.f / width, 1.f / height, 0.f, 1.f, 0.f, 0.f};
  };
  const bool hooks = frame.hooks;
  if (hooks) {
    ++graphics::state.frame;
    graphics::present_frame.store(graphics::state.frame);
  }
  if (hooks) first_reader = 0;
  SetCamera(chain);
  // Last frame's camera in the game's uv form and the eye, first in the constants of the velocity pack and of the TAA.
  const auto previous = graphics::MakeViewRays(CameraOf(CameraRows(view.turn, view.eye, 0.f, 0.f)), CameraOf(CameraRows(view.last_turn, view.last_eye, 0.f, 0.f)));
  std::vector<float> batch(28, 0.f);
  std::memcpy(batch.data(), &previous, 80);
  std::vector<float> taa_batch = batch;
  taa_batch[20] = .1f;
  taa_batch[21] = 1000.f;
  if (frame.pack) {
    // The blur's scale, near and far.
    batch[20] = 1.f;
    batch[21] = 1.f;
    batch[22] = 1.f;
    batch[23] = .03f;
    batch[24] = .1f;
    batch[25] = 1000.f;
    Run(chain, {.shader = graphics::VELOCITY_PACK_SHADER, .inputs = {{0, chain.depth.srv.Get()}, {2, chain.velocity.srv.Get()}}, .targets = {chain.packed.rtv.Get()}, .constants = batch}, hooks);
  }
  Run(chain, {.shader = graphics::SCENE_COPY_SHADER, .inputs = {{0, chain.scene.srv.Get()}}, .targets = {chain.copy.rtv.Get()}}, hooks);
  if (hooks && !display::Open()) {
    UINT width = 0;
    UINT height = 0;
    kept_copy = ReadBack(chain.copy.texture.Get(), 4, &width, &height);
  }
  if (frame.motion_blur) {
    const std::map<UINT, ID3D11ShaderResourceView*> guides = {{1, chain.packed.srv.Get()}, {2, world.tiles.srv.Get()}};
    auto inputs = guides;
    inputs[0] = chain.copy.srv.Get();
    Run(chain, {.shader = graphics::MOTION_BLUR_SHADERS[0], .inputs = inputs, .targets = {chain.blur.rtv.Get()}, .constants = std::vector<float>(4, 1.f)}, hooks);
    inputs[0] = chain.blur.srv.Get();
    Run(chain, {.shader = 0x3CB3A474, .inputs = inputs, .targets = {chain.scene.rtv.Get()}, .constants = std::vector<float>(4, 1.f)}, hooks);
  }
  if (frame.field) {
    Run(chain, {.shader = graphics::SCENE_COPY_SHADER, .inputs = {{0, chain.scene.srv.Get()}}, .targets = {chain.copy.rtv.Get()}}, hooks);
    Run(chain, {.shader = graphics::HALF_SCENE_SHADER, .inputs = {{0, chain.scene.srv.Get()}}, .targets = {chain.quarter.rtv.Get()}, .constants = steps(w, h)}, hooks);
    Clear(chain.near_layer.rtv.Get(), hooks);
    Clear(chain.far_layer.rtv.Get(), hooks);
    Run(chain,
        {.shader = 0xF28B6994,
         .inputs = {{2, world.shapes.srv.Get()}, {3, world.shapes.srv.Get()}},
         .targets = {chain.near_layer.rtv.Get(), chain.far_layer.rtv.Get()},
         .constants = std::vector<float>(48, 1.f),
         .vertex_inputs = {{0, chain.quarter.srv.Get()}, {1, chain.depth.srv.Get()}},
         .sprites = true,
         .added = true,
         .vertex_count = 6 * (chain.width / 4) * (chain.height / 4)},
        hooks);
    std::vector<float> field(20, 0.f);
    field[3] = 1.f;
    field[4] = .004f;
    field[5] = -.2f;
    field[8] = 1.f;
    field[9] = 1000.f;
    field[12] = w;
    field[13] = h;
    field[14] = .5f / w;
    field[15] = .5f / h;
    field[16] = 1.f;
    field[17] = 1.f;
    Run(chain,
        {.shader = 0x910E0E0C,
         .inputs = {{0, chain.near_layer.srv.Get()}, {1, chain.far_layer.srv.Get()}, {2, chain.copy.srv.Get()}, {3, chain.depth.srv.Get()}},
         .targets = {chain.scene.rtv.Get()},
         .constants = field},
        hooks);
  }
  Run(chain, {.shader = graphics::BLOOM_HALF_SHADER, .inputs = {{0, chain.scene.srv.Get()}}, .targets = {chain.half.rtv.Get()}, .constants = steps(w, h)}, hooks);
  Run(chain, {.shader = graphics::HALF_SCENE_SHADER, .inputs = {{0, chain.half.srv.Get()}}, .targets = {chain.quarter.rtv.Get()}, .constants = steps(w / 2.f, h / 2.f)}, hooks);
  if (frame.unknown) {
    Run(chain, {.shader = STRAY_SHADER, .inputs = {{4, chain.scene.srv.Get()}}, .targets = {chain.tiny.rtv.Get()}}, hooks);
    Run(chain, {.shader = UNKNOWN_HALVE, .inputs = {{0, chain.scene.srv.Get()}, {2, chain.depth.srv.Get()}}, .targets = {chain.spare_half.rtv.Get()}}, hooks);
    Run(chain, {.shader = UNKNOWN_ADD, .inputs = {{0, chain.spare_half.srv.Get()}}, .targets = {chain.scene.rtv.Get()}, .added = true}, hooks);
  }
  if (frame.copies) {
    // A cleared target, a part of the scene, a part of a texture the upscaler never reached; the whole scene, a part moved.
    Clear(chain.spare.rtv.Get(), hooks);
    CopyBox(chain, chain.scene.texture.Get(), chain.spare.texture.Get(), {8, 8, 20, 24}, 24, 12, hooks);
    CopyBox(chain, chain.flat.texture.Get(), chain.spare.texture.Get(), {0, 0, 8, 8}, 4, 32, hooks);
    Copy(chain.scene.texture.Get(), chain.late.texture.Get(), hooks);
    Run(chain, {.shader = UNKNOWN_ADD, .inputs = {{0, chain.late.srv.Get()}}, .targets = {chain.scene.rtv.Get()}, .added = true}, hooks);
    Run(chain, {.shader = UNKNOWN_ADD, .inputs = {{0, chain.spare.srv.Get()}}, .targets = {chain.scene.rtv.Get()}, .added = true}, hooks);
    Copy(chain.noise.texture.Get(), chain.late.texture.Get(), hooks);
    Run(chain, {.shader = UNKNOWN_READ, .inputs = {{0, chain.late.srv.Get()}}, .targets = {chain.tiny.rtv.Get()}}, hooks);
  }
  auto light = steps(w / 4.f, h / 4.f);
  Run(chain, {.shader = 0xEDAD119F, .inputs = {{0, chain.quarter.srv.Get()}}, .targets = {chain.light.rtv.Get()}, .constants = light}, hooks);
  Run(chain, {.shader = 0x180DD99F, .inputs = {{0, chain.quarter.srv.Get()}, {2, world.luminance.srv.Get()}}, .targets = {chain.bright.rtv.Get()}, .constants = {4.f / w, 0.f, 0.f, 0.f}}, hooks);
  Run(chain, {.shader = 0x180DD99F, .inputs = {{0, chain.bright.srv.Get()}, {2, world.luminance.srv.Get()}}, .targets = {chain.wide.rtv.Get()}, .constants = {0.f, 4.f / h, 0.f, 0.f}}, hooks);
  Run(chain, {.shader = 0x584AA935, .inputs = {{0, chain.bright.srv.Get()}, {1, chain.wide.srv.Get()}, {2, world.luminance.srv.Get()}}, .targets = {chain.bloom.rtv.Get()}, .constants = {0.f, 4.f / h, 0.f, 0.f}}, hooks);
  Run(chain, {.shader = 0x4DFAE399, .inputs = {{0, chain.half_depth.srv.Get()}, {1, chain.half.srv.Get()}}, .targets = {chain.shafts_a.rtv.Get()}}, hooks);
  const std::vector<float> sun = {w, h, .5f / w, .5f / h, 1.f, 1.f, 1.f, 1.f, .6f, .3f, 1.f, 1.f};
  Run(chain, {.shader = 0xF1FCED4E, .inputs = {{0, chain.shafts_a.srv.Get()}}, .targets = {chain.shafts_b.rtv.Get()}, .constants = sun}, hooks);
  Run(chain, {.shader = 0xF1FCED4E, .inputs = {{0, chain.shafts_b.srv.Get()}}, .targets = {chain.shafts_a.rtv.Get()}, .constants = sun}, hooks);
  const std::vector<float> tone = {.1f, 0.f, 0.f, 0.f, 1.f, .98f, .95f, 1.1f, 1.f, .85f, .6f, 1.f, 0.f, .25f, 8.f, 0.f, .22f, .3f, .01f, 11.2f,
                                   1.f, 0.f, 0.f, 0.f, .15f, .15f, .15f, 0.f, 0.f, .9f, 1.1f, 0.f, w, h, 1.f / w, 1.f / h};
  if (!frame.tone_map) {
    if (hooks) graphics::EndScene();
    context->ClearState();
    return nullptr;
  }
  Run(chain,
      {.shader = graphics::TONEMAP_SHADERS[0],
       .inputs = {{0, chain.scene.srv.Get()}, {1, world.luminance.srv.Get()}, {2, chain.bloom.srv.Get()}, {3, chain.packed.srv.Get()}, {7, world.white.srv.Get()}, {8, world.chart.srv.Get()}, {9, chain.shafts_a.srv.Get()}},
       .targets = {chain.tonemapped.rtv.Get()},
       .constants = tone},
      hooks);
  if (frame.overlay != 0) {
    Run(chain, {.shader = frame.overlay, .inputs = {{0, world.white.srv.Get()}}, .targets = {chain.tonemapped.rtv.Get()}, .constants = {.05f, .02f, .08f, 0.f}, .added = true}, hooks);
  }
  Clear(chain.flares.rtv.Get(), hooks);
  Run(chain, {.shader = FLARE_SHADER, .targets = {chain.flares.rtv.Get()}, .added = true}, hooks);
  const Made* picture = &chain.tonemapped;
  const bool scaled = chain.width != WIDTH;
  if (hooks) {
    Run(chain, {.shader = graphics::SMAA_EDGES_SHADER, .inputs = {{0, chain.tonemapped.srv.Get()}}, .targets = {chain.edges.rtv.Get()}}, hooks);
    Run(chain, {.shader = graphics::SMAA_WEIGHTS_SHADER, .inputs = {{0, chain.edges.srv.Get()}}, .targets = {chain.weights.rtv.Get()}}, hooks);
    Run(chain, {.shader = graphics::SMAA_BLEND_SHADER, .inputs = {{0, chain.weights.srv.Get()}, {1, chain.tonemapped.srv.Get()}}, .targets = {chain.smoothed.rtv.Get()}}, hooks);
    Run(chain,
        {.shader = graphics::TAA_SHADER,
         .inputs = {{2, chain.depth.srv.Get()}, {3, chain.velocity.srv.Get()}, {4, chain.smoothed.srv.Get()}, {5, chain.smoothed.srv.Get()}},
         .targets = {chain.taa.rtv.Get()},
         .constants = taa_batch},
        hooks);
    picture = &chain.taa;
  }
  std::vector<float> post(24, 0.f);
  post[0] = 1.2f;
  post[5] = .25f;
  post[6] = 8.f;
  post[8] = .1f;
  post[9] = 1.f;
  post[10] = 1.f;
  post[11] = .2f;
  post[12] = w;
  post[13] = h;
  post[14] = .5f / w;
  post[15] = .5f / h;
  post[16] = 1.f;
  Run(chain,
      {.shader = graphics::POST_SHADERS[1],
       .inputs = {{0, picture->srv.Get()}, {5, chain.flares.srv.Get()}, {6, world.grain.Get()}, {7, world.luminance.srv.Get()}},
       .targets = {chain.post.rtv.Get()},
       .constants = post},
      hooks);
  if (scaled) Run(chain, {.shader = graphics::UPSCALE_SHADER, .inputs = {{0, chain.post.srv.Get()}}, .targets = {chain.back_buffer.rtv.Get()}}, hooks);
  if (hooks) {
    // Where a picture is not the reference's, the first pass that differs.
    stage_twins.clear();
    for (const auto& [name, made] : Stages(chain)) {
      ComPtr<ID3D11Resource> resource;
      if (const auto view = display::twins.Follow(made->srv.Get()); view != nullptr) view->GetResource(resource.GetAddressOf());
      ComPtr<ID3D11Texture2D> texture;
      resource.As(&texture);
      stage_twins.push_back(texture);
    }
    graphics::EndScene();
  }
  context->ClearState();
  return scaled ? chain.back_buffer.texture.Get() : chain.post.texture.Get();
}

// The mean of a texture, from 64 x 64 places of it.
static std::array<double, 3> Mean(const Chain& chain, const Made& made) {
  Run(chain, {.shader = UNKNOWN_READ, .inputs = {{0, made.srv.Get()}}, .targets = {chain.tiny.rtv.Get()}}, false);
  std::array<double, 3> sum = {};
  for (const Texel& texel : Halves(chain.tiny.texture.Get())) {
    for (size_t channel = 0; channel < 3; ++channel) sum[channel] += FromHalf(texel[channel]) / 4096.;
  }
  return sum;
}

static void SavePicture(const std::vector<Texel>& texels, const std::string& name) {
  constexpr UINT STEP = 2;
  constexpr UINT WIDE = WIDTH / STEP;
  constexpr UINT HIGH = HEIGHT / STEP;
  std::vector<uint8_t> file(54 + (size_t{WIDE} * HIGH * 3));
  const uint32_t bytes = static_cast<uint32_t>(file.size());
  file[0] = 'B';
  file[1] = 'M';
  std::memcpy(&file[2], &bytes, 4);
  const std::array<uint32_t, 5> header = {54, 40, WIDE, HIGH, 1u | (24u << 16)};
  std::memcpy(&file[10], header.data(), sizeof(header));
  for (UINT y = 0; y < HIGH; ++y) {
    for (UINT x = 0; x < WIDE; ++x) {
      const Texel& texel = texels[(size_t{(HIGH - 1 - y) * STEP} * WIDTH) + (size_t{x} * STEP)];
      for (size_t channel = 0; channel < 3; ++channel) {
        const float value = std::clamp(FromHalf(texel[2 - channel]), 0.f, 1.f);
        file[54 + (((size_t{y} * WIDE) + x) * 3) + channel] = static_cast<uint8_t>((value * 255.f) + .5f);
      }
    }
  }
  std::ofstream(picture_folder / (name + ".bmp"), std::ios::binary).write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
}

struct Difference {
  double worst = 0.;
  size_t past = 0;
  std::array<size_t, 4> box = {WIDTH, HEIGHT, 0, 0};  // of the pixels past it
  size_t worst_index = 0;
};
static Difference Compare(const std::vector<Texel>& a, const std::vector<Texel>& b) {
  Difference difference;
  for (size_t index = 0; index < a.size(); ++index) {
    for (size_t channel = 0; channel < 3; ++channel) {
      const double off = std::abs(double{FromHalf(a[index][channel])} - FromHalf(b[index][channel]));
      if (off > difference.worst) {
        difference.worst = off;
        difference.worst_index = index;
      }
      if (off <= 1. / 1023.) continue;
      ++difference.past;
      const size_t x = index % WIDTH;
      const size_t y = index / WIDTH;
      difference.box = {std::min(difference.box[0], x), std::min(difference.box[1], y), std::max(difference.box[2], x), std::max(difference.box[3], y)};
    }
  }
  return difference;
}

static void Setup(const Chain& chain, uint32_t preset) {
  const bool scaled = chain.width != WIDTH;
  graphics::requested_mode.store(scaled ? graphics::AAMode::DLSS_CUSTOM : graphics::AAMode::DLAA);
  graphics::preset.store(preset);
  graphics::upscaler.store(static_cast<int>(twattila::dlaa_bridge::UPSCALER_DLSS));
  graphics::state.device = &mock_device;
  graphics::state.display_width = WIDTH;
  graphics::state.display_height = HEIGHT;
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.upscaler = twattila::dlaa_bridge::UPSCALER_DLSS;
  bridge.options.exposure_texture = preset == 11;
  rysesonofrome::upscaling::SetUse({.upscaler = bridge.upscaler + 1, .scene_exposure = preset == 11});
}

// The render size's own scene is another picture: whatever the frame still takes from it shows.
static void FillScene(const Chain& chain, bool known) {
  if (known) {
    context->CopyResource(chain.scene.texture.Get(), world.known_scene.texture.Get());
  } else {
    constexpr std::array<float, 4> GREEN = {.02f, 3.f, .02f, 1.f};
    context->ClearRenderTargetView(chain.scene.rtv.Get(), GREEN.data());
  }
}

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
      std::array<double, 3> colour = {(wall ? .3 : .04) * (.3 + fine) * (1.2 - v), (wall ? .22 : .06) * (.4 + fine), (wall ? .12 : .1) * (.6 + (fine * v))};
      if (lamp) colour = {40., 26., 9.};
      auto& texel = known[(size_t{y} * WIDTH) + x];
      // Values the scene's 11, 11 and 10 bits hold exactly.
      const std::array<uint16_t, 3> bits = {static_cast<uint16_t>(ToHalf(static_cast<float>(colour[0])) & 0xFFF0u), static_cast<uint16_t>(ToHalf(static_cast<float>(colour[1])) & 0xFFF0u),
                                            static_cast<uint16_t>(ToHalf(static_cast<float>(colour[2])) & 0xFFE0u)};
      texel = {bits[0], bits[1], bits[2], 0x3C00u};
      world.known_packed[(size_t{y} * WIDTH) + x] = (bits[0] >> 4u) | (static_cast<uint32_t>(bits[1] >> 4u) << 11u) | (static_cast<uint32_t>(bits[2] >> 5u) << 22u);
    }
  }
  world.known = Make(WIDTH, HEIGHT, HALF_FORMAT, D3D11_BIND_SHADER_RESOURCE, known.data(), WIDTH * sizeof(Texel));
  world.known_scene = Make(WIDTH, HEIGHT, SCENE_FORMAT, D3D11_BIND_SHADER_RESOURCE, world.known_packed.data(), WIDTH * 4);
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
  constexpr std::array<float, 4> LIGHT = {.18f, .18f, .18f, .18f};
  constexpr std::array<float, 4> WHITE = {1.f, 1.f, 1.f, 1.f};
  world.luminance = Make(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, LIGHT.data(), 16);
  world.white = Make(1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, WHITE.data(), 16);
  std::vector<float> chart(size_t{256} * 16 * 4, 1.f);
  for (size_t index = 0; index < 4096; ++index) {
    const std::array<size_t, 3> steps = {index % 16, index / 256, (index % 256) / 16};
    for (size_t channel = 0; channel < 3; ++channel) chart[(index * 4) + channel] = std::pow(static_cast<float>(steps[channel]) / 15.f, 1.f + (.05f * static_cast<float>(channel)));
  }
  world.chart = Make(256, 16, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, chart.data(), 256 * 16);
  std::vector<float> shapes(size_t{64} * 64 * 4, 0.f);
  for (size_t index = 0; index < 4096; ++index) {
    const double x = (static_cast<double>(index % 64) - 31.5) / 32.;
    const double y = (static_cast<double>(index / 64) - 31.5) / 32.;
    for (size_t channel = 0; channel < 4; ++channel) shapes[(index * 4) + channel] = ((x * x) + (y * y) < 1.) ? 1.f : 0.f;
  }
  world.shapes = Make(64, 64, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, shapes.data(), 64 * 16);
  std::vector<float> tiles(size_t{16} * 9 * 4, .52f);
  world.tiles = Make(16, 9, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, tiles.data(), 16 * 16);
  std::vector<float> grain(size_t{16} * 16 * 16, .5f);
  const D3D11_TEXTURE3D_DESC grain_desc = {.Width = 16, .Height = 16, .Depth = 16, .MipLevels = 1, .Format = DXGI_FORMAT_R32_FLOAT, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA grain_data = {.pSysMem = grain.data(), .SysMemPitch = 64, .SysMemSlicePitch = 1024};
  ComPtr<ID3D11Texture3D> grain_texture;
  REQUIRE(SUCCEEDED(device->CreateTexture3D(&grain_desc, &grain_data, grain_texture.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(grain_texture.Get(), nullptr, world.grain.GetAddressOf())));
  world.lens = Constants(std::vector<float>(16, .1f));
}

static void SetPicture(bool hdr) {
  ShaderInjectData settings = {};
  settings.peak_white_nits = 1000.f;
  settings.diffuse_white_nits = 203.f;
  settings.graphics_white_nits = 203.f;
  settings.swap_chain_encoding = hdr ? 1.f : 2.f;
  settings.hdr = hdr ? 1.f : 0.f;
  for (float* one : {&settings.bloom, &settings.vignette, &settings.sun_shafts, &settings.lens_flare, &settings.film_grain, &settings.motion_blur_camera, &settings.motion_blur_object,
                     &settings.depth_of_field, &settings.ext_exposure, &settings.ext_highlights, &settings.ext_shadows, &settings.ext_contrast, &settings.ext_saturation, &settings.ext_highlight_saturation}) {
    *one = 1.f;
  }
  settings.sharpening = .5f;
  std::vector<float> values((sizeof(settings) + 15) / 16 * 4, 0.f);
  std::memcpy(values.data(), &settings, sizeof(settings));
  world.settings = Constants(values);
}

// The guides of a chain at the render size, and the reference's, the same stretched.
static void SetGuides(Chain* chain, Chain* reference) {
  const auto depth = DepthAt(chain->width, chain->height, chain->width, chain->height);
  chain->depth = Make(chain->width, chain->height, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depth.data(), chain->width * 4);
  const auto far_depth = DepthAt(WIDTH, HEIGHT, chain->width, chain->height);
  reference->depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, far_depth.data(), WIDTH * 4);
  const auto half_depth = DepthAt(chain->width / 2, chain->height / 2, chain->width / 2, chain->height / 2);
  chain->half_depth = Make(chain->width / 2, chain->height / 2, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, half_depth.data(), chain->width / 2 * 4);
  reference->half_depth = chain->half_depth;
  chain->velocity = Make(chain->width, chain->height, DXGI_FORMAT_R16G16_UNORM, TEXTURE);
  constexpr std::array<float, 4> ZERO = {};
  context->ClearRenderTargetView(chain->velocity.rtv.Get(), ZERO.data());
  // A picture of its own at the render size, for a copy.
  std::vector<uint32_t> noise(size_t{chain->width} * chain->height);
  for (size_t index = 0; index < noise.size(); ++index) noise[index] = static_cast<uint32_t>(index * 2654435761u) & 0x3BEFBDEFu;
  context->UpdateSubresource(chain->noise.texture.Get(), 0, nullptr, noise.data(), chain->width * 4, 0);
}

// The blended hair's motion and depth, as its hook leaves them (hair_motion.hpp): a box of the picture.
static void SetHair(const Chain& chain) {
  auto& hair = graphics::runtime.hair;
  if (hair.device == nullptr || hair.width != chain.width) {
    hair = {.device = device, .width = chain.width, .height = chain.height};
    std::vector<std::array<float, 2>> motion(size_t{chain.width} * chain.height, {.01f, -.02f});
    std::vector<float> depth(size_t{chain.width} * chain.height, -1.f);
    for (UINT y = chain.height / 4; y < chain.height / 2; ++y) std::fill_n(depth.begin() + (size_t{y} * chain.width) + (chain.width / 4), chain.width / 4, .01f);
    const Made motion_texture = Make(chain.width, chain.height, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_SHADER_RESOURCE, motion.data(), chain.width * 8);
    const Made depth_texture = Make(chain.width, chain.height, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depth.data(), chain.width * 4);
    hair.motion = {.texture = motion_texture.texture, .srv = motion_texture.srv};
    hair.depth = {.texture = depth_texture.texture, .srv = depth_texture.srv};
  }
  // Play counts the frame up first.
  hair.frame = graphics::state.frame + 1;
}

static void StretchPacked(const Chain& chain, Chain* reference) {
  UINT width = 0;
  UINT height = 0;
  const auto bytes = ReadBack(chain.packed.texture.Get(), sizeof(Texel), &width, &height);
  std::vector<Texel> coarse(size_t{width} * height);
  std::memcpy(coarse.data(), bytes.data(), bytes.size());
  std::vector<Texel> large(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      large[(size_t{y} * WIDTH) + x] = coarse[(size_t{static_cast<UINT>((y + .5) * height / HEIGHT)} * width) + static_cast<UINT>((x + .5) * width / WIDTH)];
    }
  }
  reference->packed = Make(WIDTH, HEIGHT, HALF_FORMAT, TEXTURE, large.data(), WIDTH * sizeof(Texel));
}

int main(int argc, char** argv) {
  REQUIRE(argc >= 4);
  embed_folder = argv[1];
  game_folder = argv[2];
  picture_folder = argv[3];
  const auto wanted = [&](std::string_view part) { return argc < 5 || std::ranges::find(argv + 4, argv + argc, part, [](const char* text) { return std::string_view(text); }) != argv + argc; };
  const auto adapter = tw_test::Adapter();
  REQUIRE(adapter != nullptr);
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  ComPtr<ID3D11DeviceContext> plain;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, plain.GetAddressOf())));
  REQUIRE(SUCCEEDED(plain.As(&context)));
  mock_device.native = device;
  mock_list.owner = &mock_device;
  mock_list.native = plain;
  static rysesonofrome::dlss::constants::internal::SharedData mirror;
  rysesonofrome::dlss::constants::internal::shared.data = &mirror;
  const auto same = [](ID3D11Resource* resource) { return resource; };
  display::game_resource = same;
  display::current_resource = same;
  twins::internal::host = {.twins = &display::twins, .mutex = &graphics::runtime_mutex, .watching = &display::watching};

  // The bridge as the helper's start and Prepare leave it, a thread in the helper's place.
  auto& bridge = twattila::dlaa_bridge::bridge;
  shared.ready = twattila::dlaa_bridge::READY_UP;
  bridge.started = true;
  bridge.failed = false;
  bridge.shared = &shared;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  REQUIRE(bridge.request != nullptr && bridge.done != nullptr && bridge.process != nullptr);
  REQUIRE(SUCCEEDED(device.As(&bridge.device)));
  REQUIRE(SUCCEEDED(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  std::atomic<bool> stop = false;
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      ++evaluations;
      shared.evaluated = answer.load();
      shared.done_value = shared.value;
      SetEvent(bridge.done);
    }
  });
  MakeWorld();
  const auto bridged = [](DXGI_FORMAT format, UINT width, UINT height) -> twattila::dlaa_bridge::Texture {
    const Made made = Make(width, height, format, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
    return {.texture = made.texture, .srv = made.srv, .uav = made.uav};
  };
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.fg_format = twattila::frame_generation::Format();
  bridge.color = bridged(HALF_FORMAT, WIDTH, HEIGHT);
  bridge.depth = bridged(DXGI_FORMAT_R32_FLOAT, WIDTH, HEIGHT);
  bridge.motion = bridged(DXGI_FORMAT_R16G16_FLOAT, WIDTH, HEIGHT);
  bridge.output = bridged(HALF_FORMAT, WIDTH, HEIGHT);
  bridge.dlss_exposure_texture = bridged(DXGI_FORMAT_R16_FLOAT, 1, 1);
  context->CopyResource(bridge.output.texture.Get(), world.known.texture.Get());

  struct Cell {
    const char* name;
    UINT width;
    UINT height;
    Frame frame;
    bool hdr;
  };
  const std::vector<Cell> cells = {
      {"50 %, HDR", 1920, 1080, {}, true},
      {"50 %, SDR", 1920, 1080, {}, false},
      {"67 %, HDR", 2560, 1440, {}, true},
      {"67 %, HDR, no motion blur, no depth of field", 2560, 1440, {.motion_blur = false, .field = false}, true},
      {"50 %, HDR, no velocity pack", 1920, 1080, {.motion_blur = false, .pack = false}, true},
      {"67 %, HDR, an overlay of the table", 2560, 1440, {.overlay = OVERLAY_SHADER}, true},
      {"50 %, HDR, an overlay of the table", 1920, 1080, {.overlay = OVERLAY_SHADER}, true},
      {"67 %, HDR, the overlay not known", 2560, 1440, {.overlay = UNKNOWN_OVERLAY}, true},
      {"67 %, HDR, passes not known", 2560, 1440, {.unknown = true}, true},
      {"67 %, HDR, clears and copies", 2560, 1440, {.copies = true}, true},
      {"100 %, HDR, passes not known, clears, copies, an overlay", 3840, 2160, {.overlay = OVERLAY_SHADER, .unknown = true, .copies = true}, true},
      {"100 %, HDR", 3840, 2160, {}, true},
      {"100 %, HDR, no motion blur, no depth of field", 3840, 2160, {.motion_blur = false, .field = false}, true},
  };
  Chain reference = MakeChain(WIDTH, HEIGHT);
  const auto lines = [](std::string_view hash) {
    return std::ranges::count_if(messages, [&](const std::string& message) { return message.find("table doesn't know") != std::string::npos && message.find(hash) != std::string::npos; });
  };
  for (const Cell& cell : cells) {
    if (!wanted(std::to_string(&cell - cells.data()))) continue;
    messages.clear();
    stray_swapped = false;
    SetPicture(cell.hdr);
    Chain chain = MakeChain(cell.width, cell.height);
    SetGuides(&chain, &reference);
    constexpr std::array<float, 4> ZERO = {};
    context->ClearRenderTargetView(chain.packed.rtv.Get(), ZERO.data());
    graphics::Reset();
    Setup(chain, 11);
    graphics::dlss_input.store(0);
    answer.store(1);
    state_changes = 0;
    evaluations_at_copy = 0;
    // The scene is learnt, then its passes' textures, then the upscaler runs.
    std::array<uint32_t, 6> counts = {};
    std::array<uint32_t, 6> resets = {};
    std::array<float, 6> exposures = {};
    ID3D11Texture2D* shown = nullptr;
    for (size_t index = 0; index < counts.size(); ++index) {
      FillScene(chain, false);
      const uint32_t before = evaluations.load();
      shown = Play(chain, cell.frame);
      counts[index] = evaluations.load() - before;
      resets[index] = shared.reset;
      UINT width = 0;
      UINT height = 0;
      uint16_t exposure = 0;
      std::memcpy(&exposure, ReadBack(bridge.dlss_exposure_texture.texture.Get(), 2, &width, &height).data(), 2);
      exposures[index] = FromHalf(exposure);
    }
    const auto picture = Halves(shown);
    StretchPacked(chain, &reference);
    FillScene(reference, true);
    Frame reference_frame = cell.frame;
    reference_frame.pack = false;
    reference_frame.hooks = false;
    const auto want = Halves(Play(reference, reference_frame));
    const Difference difference = Compare(picture, want);
    std::printf("S2 / S3 %s: worst %.6f (bar 0.000978), %zu of %zu values past it\n", cell.name, difference.worst, difference.past, want.size() * 3);
    if (difference.past != 0) {
      const size_t at = difference.worst_index;
      std::printf("  between (%zu, %zu) and (%zu, %zu), the worst at (%zu, %zu): %.4f %.4f %.4f, want %.4f %.4f %.4f\n", difference.box[0], difference.box[1], difference.box[2], difference.box[3],
                  at % WIDTH, at / WIDTH, FromHalf(picture[at][0]), FromHalf(picture[at][1]), FromHalf(picture[at][2]), FromHalf(want[at][0]), FromHalf(want[at][1]), FromHalf(want[at][2]));
      const auto stages = Stages(reference);
      for (size_t stage = 0; stage < stages.size(); ++stage) {
        if (stage_twins[stage] == nullptr) continue;
        std::array<D3D11_TEXTURE2D_DESC, 2> descs = {};
        stage_twins[stage]->GetDesc(descs.data());
        stages[stage].second->texture->GetDesc(&descs[1]);
        std::printf("  %s: ours %ux%u format %d, reference %ux%u format %d", stages[stage].first, descs[0].Width, descs[0].Height, static_cast<int>(descs[0].Format), descs[1].Width, descs[1].Height,
                    static_cast<int>(descs[1].Format));
        if (descs[0].Width == descs[1].Width && descs[0].Height == descs[1].Height && descs[0].Format == descs[1].Format) {
          const UINT bytes = (descs[0].Format == SCENE_FORMAT) ? 4 : 8;
          UINT width = 0;
          UINT height = 0;
          const auto ours = ReadBack(stage_twins[stage].Get(), bytes, &width, &height);
          const auto theirs = ReadBack(stages[stage].second->texture.Get(), bytes, &width, &height);
          size_t differ = 0;
          for (size_t texel = 0; texel < ours.size(); texel += bytes) differ += (std::memcmp(&ours[texel], &theirs[texel], bytes) != 0) ? 1 : 0;
          std::printf(": %zu of %zu texels differ", differ, ours.size() / bytes);
        }
        std::printf("\n");
      }
    }
    CHECK("S2", difference.past == 0);
    // S0: the picture shows the passes: few of its texels are black or white, each pass gave something.
    {
      size_t between = 0;
      for (const Texel& texel : want) between += (FromHalf(texel[1]) > .02f && FromHalf(texel[1]) < .98f) ? 1 : 0;
      std::printf("S0 %s: %.1f %% of the picture between black and white (bar 80), the passes' green:", cell.name, 100. * static_cast<double>(between) / static_cast<double>(want.size()));
      CHECK("S0", between * 10 > want.size() * 8);
      const std::vector<std::pair<const char*, const Made*>> stages = {{"scene", &reference.scene}, {"quarter", &reference.quarter}, {"near", &reference.near_layer}, {"far", &reference.far_layer},
                                                                      {"bloom", &reference.bloom}, {"shafts", &reference.shafts_a}, {"flares", &reference.flares}, {"tone-mapped", &reference.tonemapped}};
      for (const auto& [name, made] : stages) {
        const double green = Mean(reference, *made)[1];
        std::printf(" %s %.4f", name, green);
        if (cell.frame.field || (made != &reference.near_layer && made != &reference.far_layer)) CHECK("S0", green > .0005 && green < 100.);
      }
      std::printf("\n");
    }
    std::printf("S4 %s: evaluations a frame %u %u %u %u %u %u (want 0 0 1 1 1 1), at pass 0x%08X, at the game's copy %u\n", cell.name, counts[0], counts[1], counts[2], counts[3], counts[4],
                counts[5], first_reader, evaluations_at_copy);
    CHECK("S4", (counts == std::array<uint32_t, 6>{0, 0, 1, 1, 1, 1}));
    CHECK("S4", evaluations_at_copy == 0);
    std::printf("S5 %s: %u draws left another state\n", cell.name, state_changes);
    CHECK("S5", state_changes == 0);
    std::printf("S8 %s: the history starts again %u %u %u %u (want 1 0 0 0)\n", cell.name, resets[2], resets[3], resets[4], resets[5]);
    CHECK("S8", resets[2] == 1 && resets[3] == 0 && resets[4] == 0 && resets[5] == 0);
    const double luminance = .1 + (1. * (.18 - .1));
    const double factor = std::clamp((1.02999997 - (2. / (2. + std::log2(1. + luminance)))) / luminance, .25, 8.) * 1.1 * .9;
    std::printf("S7 %s: exposure %.5f at the steady frames (want %.5f)\n", cell.name, exposures[5], factor);
    CHECK("S7", std::abs((exposures[5] / factor) - 1.) < .001 + (1. / 2048.));
    {
      UINT width = 0;
      UINT height = 0;
      const auto colour = ReadBack(bridge.color.texture.Get(), sizeof(Texel), &width, &height);
      Texel texel = {};
      std::memcpy(&texel, colour.data(), sizeof(texel));
      if (cell.frame.overlay == UNKNOWN_OVERLAY) {
        std::printf("S9c %s: %d log lines (want 1)\n", cell.name, static_cast<int>(lines("F1A2E002")));
        CHECK("S9c", lines("F1A2E002") == 1);
      }
      if (cell.frame.unknown) {
        std::printf("S9 %s: %d and %d log lines (want 1 and 1), the draw with an old binding: %d lines, swapped %d (want 0 and 0)\n", cell.name, static_cast<int>(lines("F1A2E003")),
                    static_cast<int>(lines("F1A2E004")), static_cast<int>(lines("F1A2E005")), stray_swapped ? 1 : 0);
        CHECK("S9", lines("F1A2E003") == 1 && lines("F1A2E004") == 1 && lines("F1A2E005") == 0 && !stray_swapped);
      }
      if (cell.frame.copies) {
        std::printf("S9d %s: behind a copy without a twin the game's own texture is read: %d (want 1)\n", cell.name, late_read == chain.late.srv.Get() ? 1 : 0);
        CHECK("S9d", late_read == chain.late.srv.Get());
      }
      std::printf("S6 %s: the scene's 3.0 reaches DLSS as %.4f, the bridge says root %d\n", cell.name, FromHalf(texel[1]), bridge.color_square_root ? 1 : 0);
      CHECK("S6", std::abs(FromHalf(texel[1]) - 3.f) < .03f && !bridge.color_square_root);
    }
    if (cell.hdr) {
      std::string file = cell.name;
      for (char& letter : file) {
        if (letter == ' ' || letter == ',' || letter == '%') letter = '_';
      }
      SavePicture(picture, file + "_ours");
      SavePicture(want, file + "_reference");
    }
    // The helper stops answering: the next frames are the game's own; the frame right after takes the TAA's colour as it is.
    answer.store(0);
    FillScene(chain, false);
    Play(chain, cell.frame);
    FillScene(chain, false);
    const auto alone = Halves(Play(chain, cell.frame));
    graphics::requested_mode.store(graphics::AAMode::OFF);
    FillScene(chain, false);
    const auto stock = Halves(Play(chain, cell.frame));
    const Difference left = Compare(alone, stock);
    size_t changed = 0;
    for (size_t index = 0; index < alone.size(); ++index) changed += (alone[index] != stock[index]) ? 1 : 0;
    std::printf("S5 %s: without an answer %zu pixels differ from the game's own frame (want 0; worst %.6f)\n", cell.name, changed, left.worst);
    CHECK("S5", changed == 0);
  }
  // S1 and S11: what the upscaler gets here and behind the tone mapper, in the same frame of a moving camera.
  for (const Frame& frame : {Frame{}, Frame{.motion_blur = false, .pack = false}}) {
    if (!wanted("S1")) break;
    for (const bool moving : {false, true}) {
      for (const bool hair : {false, true}) {
        if (hair && !frame.pack) continue;
        Chain chain = MakeChain(1920, 1080);
        SetGuides(&chain, &reference);
        answer.store(1);
        std::array<std::vector<std::byte>, 2> depths;
        std::array<std::vector<std::byte>, 2> motions;
        std::array<std::vector<std::byte>, 2> copies;
        std::array<std::array<float, 2>, 2> jitters = {};
        for (const int row : {0, 1}) {
          graphics::Reset();
          Setup(chain, 11);
          graphics::dlss_input.store(row);
          view = {.last_turn = view.turn};
          for (uint32_t index = 0; index < 5; ++index) {
            view.last_turn = view.turn;
            view.last_eye = view.eye;
            if (moving) {
              view.turn = .3f + (.002f * static_cast<float>(index));
              view.eye = 120.f + (.03f * static_cast<float>(index));
            }
            view.jitter = {.3f - (.1f * static_cast<float>(index)), .05f * static_cast<float>(index)};
            if (hair) SetHair(chain);
            FillScene(chain, false);
            Play(chain, frame);
          }
          CHECK("S1", row == 1 || display::result_frame.load() == graphics::state.frame);
          UINT width = 0;
          UINT height = 0;
          depths[row] = ReadBack(graphics::runtime.depth.resource.Get(), 4, &width, &height);
          motions[row] = ReadBack(graphics::runtime.motion.resource.Get(), 4, &width, &height);
          copies[row] = kept_copy;
          jitters[row] = {shared.jitter_x, shared.jitter_y};
        }
        double depth_off = 0.;
        double motion_off = 0.;
        double motion_size = 0.;
        for (size_t index = 0; index < depths[0].size(); index += 4) {
          std::array<float, 2> depth = {};
          std::array<std::array<uint16_t, 2>, 2> motion = {};
          for (size_t row = 0; row < 2; ++row) {
            std::memcpy(&depth[row], &depths[row][index], 4);
            std::memcpy(motion[row].data(), &motions[row][index], 4);
          }
          depth_off = std::max(depth_off, std::abs(double{depth[0]} - depth[1]));
          for (size_t axis = 0; axis < 2; ++axis) {
            motion_off = std::max(motion_off, std::abs(double{FromHalf(motion[0][axis])} - FromHalf(motion[1][axis])));
            motion_size = std::max(motion_size, std::abs(double{FromHalf(motion[1][axis])}));
          }
        }
        std::printf("S1 %s, %s camera%s: depth off by %.3g, motion by %.3g pixel (of up to %.2f), jitter %.4f %.4f against %.4f %.4f; bytes the same %d %d; S11 the kept copy the same %d\n",
                    frame.pack ? "from the velocity pack" : "without it", moving ? "moving" : "still", hair ? ", hair" : "", depth_off, motion_off, motion_size, jitters[0][0], jitters[0][1], jitters[1][0], jitters[1][1],
                    depths[0] == depths[1] ? 1 : 0, motions[0] == motions[1] ? 1 : 0, copies[0] == copies[1] ? 1 : 0);
        CHECK("S1", jitters[0] == jitters[1] && (jitters[1][0] != 0.f));
        if (frame.pack) {
          CHECK("S1", depths[0] == depths[1] && motions[0] == motions[1]);
        } else {
          CHECK("S1", depth_off <= 1e-6 && motion_off <= .01);
        }
        if (moving || hair) CHECK("S1", motion_size > .5);
        CHECK("S11", !copies[0].empty() && copies[0] == copies[1]);
      }
    }
  }
  view = {};
  // S7: XeSS gets the exposure too; a frame without a tone mapper keeps it. S8: twenty steady frames, then the camera jumps, the
  // preset and the size change.
  if (wanted("S8")) {
    Chain chain = MakeChain(1920, 1080);
    SetGuides(&chain, &reference);
    graphics::Reset();
    Setup(chain, 11);
    graphics::dlss_input.store(0);
    answer.store(1);
    uint32_t steady = 0;
    const auto play = [&](const Chain& frame_chain, const Frame& frame) {
      FillScene(frame_chain, false);
      shared.reset = 9;
      Play(frame_chain, frame);
      return shared.reset;
    };
    for (uint32_t index = 0; index < 23; ++index) {
      const uint32_t reset = play(chain, {.field = false});
      if (index > 2) steady += reset;
    }
    view.eye = view.last_eye = 220.f;
    const std::array<uint32_t, 2> cut = {play(chain, {.field = false}), play(chain, {.field = false})};
    graphics::preset.store(13);
    const std::array<uint32_t, 2> preset = {play(chain, {.field = false}), play(chain, {.field = false})};
    Chain other = MakeChain(2560, 1440);
    SetGuides(&other, &reference);
    std::array<uint32_t, 4> size = {};
    for (uint32_t& reset : size) reset = play(other, {.field = false});
    std::printf("S8 twenty steady frames %u (want 0), a cut %u %u (want 1 0), the preset %u %u, the size %u %u %u %u (want 9 9 1 0; 9: no evaluation)\n", steady, cut[0], cut[1], preset[0], preset[1], size[0], size[1],
                size[2], size[3]);
    CHECK("S8", steady == 0 && cut[0] == 1 && cut[1] == 0 && preset[1] == 0 && std::ranges::count(size, 1u) == 1 && size[3] == 0);
    const auto exposure = [&] {
      UINT width = 0;
      UINT height = 0;
      uint16_t value = 0;
      std::memcpy(&value, ReadBack(bridge.dlss_exposure_texture.texture.Get(), 2, &width, &height).data(), 2);
      return FromHalf(value);
    };
    graphics::upscaler.store(static_cast<int>(twattila::dlaa_bridge::UPSCALER_XESS));
    bridge.upscaler = twattila::dlaa_bridge::UPSCALER_XESS;
    rysesonofrome::upscaling::SetUse({.upscaler = bridge.upscaler + 1, .scene_exposure = true});
    for (uint32_t index = 0; index < 3; ++index) play(other, {.field = false});
    const float before = exposure();
    const uint32_t written = shared.dlss_exposure_written;
    play(other, {.field = false, .tone_map = false});
    play(other, {.field = false});
    std::printf("S7 XeSS: exposure %.5f, handed over %u; behind a frame without a tone mapper %.5f, handed over %u\n", before, written, exposure(), shared.dlss_exposure_written);
    CHECK("S7", before != 1.f && exposure() == before && written == 1 && shared.dlss_exposure_written == 1);
    CHECK("S6", !bridge.color_square_root);
  }
  // S8: the row's change starts the history again, once; S7: L gets no exposure.
  if (wanted("S8")) {
    Chain chain = MakeChain(1920, 1080);
    SetGuides(&chain, &reference);
    graphics::Reset();
    Setup(chain, 12);
    answer.store(1);
    std::array<uint32_t, 8> resets = {};
    constexpr std::array<int, 8> ROWS = {0, 0, 0, 0, 1, 1, 0, 0};
    for (size_t index = 0; index < ROWS.size(); ++index) {
      graphics::dlss_input.store(ROWS[index]);
      FillScene(chain, false);
      shared.reset = 9;
      Play(chain, {});
      resets[index] = shared.reset;
    }
    std::printf("S8 row 0 0 0 0 1 1 0 0: reset %u %u %u %u %u %u %u %u (want 9 9 1 0 1 0 1 0; 9: no evaluation); L's exposure texture %u\n", resets[0], resets[1], resets[2], resets[3], resets[4],
                resets[5], resets[6], resets[7], shared.dlss_exposure_written);
    CHECK("S8", resets[2] == 1 && resets[3] == 0 && resets[4] == 1 && resets[5] == 0 && resets[6] == 1 && resets[7] == 0);
    CHECK("S7", shared.dlss_exposure_written == 0);
  }
  stop = true;
  helper.join();
  std::printf("private memory %.2f GB at its peak\n%s: %d failures\n", tw_test::PrivateGb(true), (failures == 0 ? "PASS" : "FAIL"), failures);
  std::fflush(stdout);
  std::_Exit(failures == 0 ? 0 : 1);
}
