/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's ground in the rays against the picture's (R-2613): the add-on's own Capture (twattila/rt_core.hpp) with its eight ground
// captures, on the GPU beside the game's own eight vertex shaders (its packs' bytes), along a ride of FRAMES frames, half a metre a
// frame. The game lifts each vertex of its ground by up to 9 cm with its distance to the camera (from 20 to 30 m), up above height
// 0, down below it.
// The ground: a height map with places on both sides of 0, 7 x 7 tiles of 16 m of which each frame draws those within 60 m, two
// index buffer ranges a tile, one to three tiles a draw. As the game draws it: the tiles' rows in a dynamic vertex buffer filled
// again each frame; and with rows that stay (static), which no trace has shown of the game.
// Bars (written before any run):
//   G1 every ground draw is in the scene in every frame: a capture (or, once its mesh's cluster set is made, a compact draw) with all
//      its vertices, the ground's flag and the dynamic one (a compact draw is dynamic by its kind);
//   G2 every captured vertex is the drawn one, bit for bit, x, y, z and w;
//   G3 the ride meets what it is for: vertices nearer than 20 m, between 20 and 30 m, farther, above and below height 0, each more than 1 %,
//      drawn heights that change from one frame to the next, and both triangles and compact draws;
//   G4 the game's shaders, stream output target, index buffer and topology are back after each Capture;
//   G5 the add-on's table: each of its rows with a ground capture has `follows_camera`.
// Planted faults, each must fail G1 or G2:
//   P1 the capture reads last frame's camera;
//   P2 one of the eight without the lift (what the add-on did from 10-28 to 12-22), that one alone fails;
//   P3 the lift twice;
//   P4 the lift kept: static rows and no `follows_camera` (10-28's fault): the shape in the scene is an earlier frame's;
//   P5 (G5) a row of the table without `follows_camera`.
// tests.exe <folder of the game's .cso files> <src\games\twattila> [the second ride alone, with this fault of its lists; `off`: G18 alone]
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <random>
#include <regex>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twattila/ground_pieces.hpp"
#include "src/games/twattila/rt_core.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Ground capture test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }

namespace {

using Texel = std::array<float, 4>;

constexpr UINT FRAMES = 40;
constexpr UINT GRID = 9;  // a tile's vertices along a side
constexpr UINT TILES = 7;
constexpr float TILE_METRES = 16.f;
constexpr UINT VERTEX_STRIDE = 96;  // POSITION0, NORMAL0-2, TEXCOORD0 (and room), four floats each
constexpr UINT ROWS_STRIDE = 48;    // the game's: POSITION1-3, x, height and z of an instance
constexpr UINT TARGET_SIZE = 64;
constexpr UINT HEIGHTS = 64;

struct Ground {
  uint32_t hash = 0;
  const char* file = nullptr;  // the game's bytes
  std::span<const uint8_t> capture;
  const char* source = nullptr;
  const char* target = nullptr;
};

const std::array<Ground, 8> GROUNDS = {{
    {0x51FCE4CC, "0x51FCE4CC.vs_4_0.cso", __rt_capture_terrain_sm3, "rt_capture_terrain_sm3.vs_4_0.hlsl", "vs_4_0"},
    {0x2FF76986, "0x2FF76986.vs_4_1.cso", __rt_capture_terrain_sm41, "rt_capture_terrain_sm41.vs_4_1.hlsl", "vs_4_1"},
    {0x6ECB6C09, "0x6ECB6C09.vs_4_1.cso", __rt_capture_terrain_old_sm41, "rt_capture_terrain_old_sm41.vs_4_1.hlsl", "vs_4_1"},
    {0x28399869, "0x28399869.vs_4_0.cso", __rt_capture_terrain_old_sm3, "rt_capture_terrain_old_sm3.vs_4_0.hlsl", "vs_4_0"},
    {0x6A0D0455, "0x6A0D0455.vs_4_0.cso", __rt_capture_terrain_custom_material_sm3, "rt_capture_terrain_custom_material_sm3.vs_4_0.hlsl", "vs_4_0"},
    {0xD8DA0B13, "0xD8DA0B13.vs_4_1.cso", __rt_capture_terrain_custom_material_sm41, "rt_capture_terrain_custom_material_sm41.vs_4_1.hlsl", "vs_4_1"},
    {0x829CDC4F, "0x829CDC4F.vs_4_1.cso", __rt_capture_terrain_custom_sm41, "rt_capture_terrain_custom_sm41.vs_4_1.hlsl", "vs_4_1"},
    {0xF1C6020E, "0xF1C6020E.vs_4_0.cso", __rt_capture_terrain_custom_sm3, "rt_capture_terrain_custom_sm3.vs_4_0.hlsl", "vs_4_0"},
}};

std::string Text(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(file)), {});
  std::erase(text, '\r');
  return text;
}

// The rows of the add-on's table that capture ground, and those of them that say so for every frame.
std::array<size_t, 2> TableRows(const std::string& table) {
  const std::regex row(R"(\{\.hash = 0x[0-9A-F]{8}, \.capture_shader = __rt_capture_terrain_[^}]*\})");
  std::array<size_t, 2> rows = {};
  for (std::sregex_iterator at(table.begin(), table.end(), row); at != std::sregex_iterator(); ++at) {
    ++rows[0];
    rows[1] += (at->str().find(".follows_camera = true") != std::string::npos ? 1u : 0u);
  }
  return rows;
}

struct Judged {
  uint64_t draws = 0;
  uint64_t missing = 0;  // G1
  uint64_t vertices = 0;
  uint64_t apart = 0;  // G2
  double farthest = 0.0;
  uint64_t compact = 0;
  uint64_t state_lost = 0;
  // G3
  uint64_t near_camera = 0;
  uint64_t ring = 0;
  uint64_t far_off = 0;
  uint64_t above = 0;
  uint64_t below = 0;
  uint64_t moved = 0;

  [[nodiscard]] bool Passed() const { return missing == 0 && apart == 0 && vertices != 0; }
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::string code_folder = argv[1];
  const std::string source_folder = argv[2];
  mock::Device device;
  ComPtr<ID3D11DeviceContext> context;
  const auto adapter = tw_test::Adapter();
  if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.native.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    return 2;
  }
  DXGI_ADAPTER_DESC1 adapter_desc = {};
  adapter->GetDesc1(&adapter_desc);
  std::printf("on %ls\n", adapter_desc.Description);
  mock::CommandList cmd_list;
  cmd_list.owner = &device;
  cmd_list.native = context;
  const auto make_buffer = [&](const void* data, size_t size, UINT bind, D3D11_USAGE usage = D3D11_USAGE_DEFAULT) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(size), .Usage = usage, .BindFlags = bind,
                                    .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? D3D11_CPU_ACCESS_WRITE : 0u)};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device.native->CreateBuffer(&desc, &initial, buffer.GetAddressOf()))) std::exit(2);
    return buffer;
  };

  // A tile: its corners within the unit square, its own small heights in y (the high frequency map's part).
  std::mt19937 random(2613);
  const auto range = [&random](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
  std::vector<Texel> tile;
  for (UINT z = 0; z < GRID; ++z) {
    for (UINT x = 0; x < GRID; ++x) {
      tile.push_back({static_cast<float>(x) / (GRID - 1), range(-0.3f, 0.3f), static_cast<float>(z) / (GRID - 1), 1.f});
      for (int other = 1; other < 6; ++other) tile.push_back({range(-1.f, 1.f), range(-1.f, 1.f), range(-1.f, 1.f), range(0.f, 1.f)});
    }
  }
  static_assert(sizeof(Texel) * 6 == VERTEX_STRIDE);
  const auto tile_buffer = make_buffer(tile.data(), tile.size() * sizeof(Texel), D3D11_BIND_VERTEX_BUFFER);
  std::vector<uint16_t> indices;
  for (UINT z = 0; z + 1 < GRID; ++z) {
    for (UINT x = 0; x + 1 < GRID; ++x) {
      const auto corner = static_cast<uint16_t>((z * GRID) + x);
      const auto next_row = static_cast<uint16_t>(corner + GRID);
      indices.insert(indices.end(), {corner, next_row, static_cast<uint16_t>(corner + 1), static_cast<uint16_t>(corner + 1), next_row, static_cast<uint16_t>(next_row + 1)});
    }
  }
  const auto index_buffer = make_buffer(indices.data(), indices.size() * sizeof(uint16_t), D3D11_BIND_INDEX_BUFFER);
  const UINT half = static_cast<UINT>(indices.size()) / 2;

  std::vector<Texel> texels(size_t{HEIGHTS} * HEIGHTS);
  for (Texel& texel : texels) texel = {range(0.f, 1.f), 0.f, 0.f, 0.f};
  const D3D11_TEXTURE2D_DESC height_desc = {.Width = HEIGHTS, .Height = HEIGHTS, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA height_data = {.pSysMem = texels.data(), .SysMemPitch = HEIGHTS * sizeof(Texel)};
  ComPtr<ID3D11Texture2D> height_map;
  ComPtr<ID3D11ShaderResourceView> height_view;
  if (FAILED(device.native->CreateTexture2D(&height_desc, &height_data, height_map.GetAddressOf()))
      || FAILED(device.native->CreateShaderResourceView(height_map.Get(), nullptr, height_view.GetAddressOf()))) {
    return 2;
  }
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device.native->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());
  // vs_height_map_cb: the low map x 4, the high one x 1, 2 m down (heights of about -2 to 2 m); its size and texel; the world's metres
  // (the map centred: + 0.5).
  constexpr float WORLD = 400.f;
  const std::array<Texel, 6> heights = {{{4.f, 1.f, 2.f, 0.f},
                                         {0.f, 1.f, 0.f, 0.f},
                                         {static_cast<float>(HEIGHTS), static_cast<float>(HEIGHTS), 1.f / HEIGHTS, 1.f / HEIGHTS},
                                         {WORLD, WORLD, WORLD, WORLD},
                                         {0.5f, 0.f, 0.f, 1.f},
                                         {}}};
  const auto heights_buffer = make_buffer(heights.data(), sizeof(heights), D3D11_BIND_CONSTANT_BUFFER);

  const auto make_texture = [&](DXGI_FORMAT format, UINT bind) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = TARGET_SIZE, .Height = TARGET_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device.native->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))) std::exit(2);
    return texture;
  };
  const auto colour = make_texture(DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  const auto depth = make_texture(DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL);
  ComPtr<ID3D11RenderTargetView> colour_view;
  ComPtr<ID3D11DepthStencilView> depth_view;
  device.native->CreateRenderTargetView(colour.Get(), nullptr, colour_view.GetAddressOf());
  device.native->CreateDepthStencilView(depth.Get(), nullptr, depth_view.GetAddressOf());

  // The game's shaders and the planted captures.
  constexpr UINT CORNER = sizeof(Texel);
  const D3D11_SO_DECLARATION_ENTRY world_output = {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4};
  const std::array<D3D11_INPUT_ELEMENT_DESC, 8> elements = {{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"POSITION", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"POSITION", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
  }};
  struct GameGround {
    ComPtr<ID3D11VertexShader> shader;
    ComPtr<ID3D11GeometryShader> output;
    ComPtr<ID3D11InputLayout> layout;
  };
  std::array<GameGround, GROUNDS.size()> games;
  std::array<std::vector<uint8_t>, GROUNDS.size()> unlifted;
  std::array<std::vector<uint8_t>, GROUNDS.size()> twice;
  for (size_t index = 0; index < GROUNDS.size(); ++index) {
    const Ground& ground = GROUNDS[index];
    std::ifstream file(code_folder + "\\" + ground.file, std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), {});
    GameGround& game = games[index];
    if (code.empty() || FAILED(device.native->CreateVertexShader(code.data(), code.size(), nullptr, game.shader.GetAddressOf()))
        || FAILED(device.native->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &world_output, 1, &CORNER, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                      game.output.GetAddressOf()))
        || FAILED(device.native->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), game.layout.GetAddressOf()))) {
      std::printf("SETUP FAILED: the game's %s\n", ground.file);
      return 2;
    }
    const std::string path = source_folder + "\\" + ground.source;
    const std::string source = Text(path);
    const auto planted = [&](std::string_view from, std::string_view to, std::vector<uint8_t>* made) {
      const size_t at = source.find(from);
      if (at == std::string::npos || source.find(from, at + 1) != std::string::npos) return false;
      std::string changed = source;
      changed.replace(at, from.size(), to);
      ComPtr<ID3DBlob> blob;
      ComPtr<ID3DBlob> errors;
      if (FAILED(D3DCompile(changed.data(), changed.size(), path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", ground.target, 0, 0,
                            blob.GetAddressOf(), errors.GetAddressOf()))) {
        if (errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
        return false;
      }
      const auto* bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
      made->assign(bytes, bytes + blob->GetBufferSize());
      return true;
    };
    if (!planted("r0.y = r0.z * r0.y;", "r0.y = min(r0.y, 0);", &unlifted[index]) || !planted("0.0900000036", "0.1800000072", &twice[index])) {
      std::printf("SETUP FAILED: %s has no lift to change\n", ground.source);
      return 2;
    }
  }

  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& runtime = core::internal::runtime;
  bridge.ray_tracing = true;
  bridge.width = TARGET_SIZE;
  bridge.height = TARGET_SIZE;
  // A helper that takes compact draws (CompactState), nothing sent to it.
  const auto shared = std::make_unique<twattila::dlaa_bridge::Shared>();
  std::vector<uint8_t> cluster_data(1);
  shared->rt_compact_ok = 1;
  core::internal::host = {.camera = [](ID3D11Buffer*, core::Camera*) { return true; }};

  const auto read_buffer = [&](ID3D11Buffer* source, UINT first, UINT count) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = count * CORNER, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    std::vector<Texel> read(count);
    if (FAILED(device.native->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) std::exit(2);
    const D3D11_BOX box = {.left = first * CORNER, .right = (first + count) * CORNER, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) std::exit(2);
    std::memcpy(read.data(), mapped.pData, size_t{count} * CORNER);
    context->Unmap(staging.Get(), 0);
    return read;
  };

  constexpr UINT MOST_CORNERS = 6 * (GRID - 1) * (GRID - 1) * 3;
  const std::vector<Texel> empty(MOST_CORNERS);
  const auto drawn_buffer = make_buffer(empty.data(), empty.size() * CORNER, D3D11_BIND_STREAM_OUTPUT);

  struct Arm {
    bool dynamic_rows = true;
    bool follows_camera = true;
    bool last_camera = false;
    std::span<const uint8_t> capture;
  };
  uint32_t arms_run = 0;
  // One ride of one ground shader. `heights_before`: the drawn heights of the frame before, by tile and corner.
  const auto ride = [&](size_t index, const Arm& arm) {
    const GameGround& game = games[index];
    const std::array<core::SceneShader, 1> shaders = {{{.hash = 0x7E600000u + (arms_run++ * 16u) + static_cast<uint32_t>(index), .capture_shader = arm.capture, .terrain = true,
                                                        .follows_camera = arm.follows_camera}}};
    Judged judged;
    core::internal::scene_shaders = shaders;
    {
      const std::unique_lock lock(runtime.mutex);
      bridge.shared = shared.get();
      bridge.cluster_data = cluster_data.data();
      runtime.settings = {.sun_shadows = true};
      runtime.frame += 1000;
      runtime.traced_frame = 0;
      runtime.known.clear();
      runtime.short_keys.clear();
      runtime.cluster_meshes.clear();
      runtime.index_buffer_sets.clear();
      runtime.objects = {};
    }
    // The tiles' rows: x along the row, y the map's small heights, z.
    struct Rows {
      std::array<Texel, 3> rows;
      float x = 0.f;
      float z = 0.f;
    };
    std::vector<Rows> tiles;
    for (UINT z = 0; z < TILES; ++z) {
      for (UINT x = 0; x < TILES; ++x) {
        const float at_x = (static_cast<float>(x) - 2.f) * TILE_METRES;
        const float at_z = (static_cast<float>(z) - 2.f) * TILE_METRES;
        tiles.push_back({.rows = {{{TILE_METRES, 0.f, 0.f, at_x}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, TILE_METRES, at_z}}}, .x = at_x + (TILE_METRES / 2), .z = at_z + (TILE_METRES / 2)});
      }
    }
    std::vector<Texel> all_rows;
    for (const Rows& one : tiles) all_rows.insert(all_rows.end(), one.rows.begin(), one.rows.end());
    const auto rows_buffer = make_buffer(all_rows.data(), all_rows.size() * CORNER, D3D11_BIND_VERTEX_BUFFER, arm.dynamic_rows ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT);
    std::array<std::array<Texel, 36>, 2> cameras = {};
    const std::array<ComPtr<ID3D11Buffer>, 2> camera_buffers = {make_buffer(cameras[0].data(), sizeof(cameras[0]), D3D11_BIND_CONSTANT_BUFFER),
                                                                make_buffer(cameras[0].data(), sizeof(cameras[0]), D3D11_BIND_CONSTANT_BUFFER)};
    std::map<uint64_t, std::vector<Texel>> kept;  // what the scene holds of a draw that is not captured every frame
    std::map<std::pair<size_t, UINT>, std::vector<float>> before;
    for (UINT frame = 0; frame < FRAMES; ++frame) {
      const float along = static_cast<float>(frame) * 0.5f;
      cameras[1] = cameras[0];
      cameras[0][0] = {-14.f + (along * 0.8f), 3.f, -9.f + (along * 0.6f), 0.f};
      // view, projection and view_projection of any kind: they may not touch the captured place.
      for (size_t row = 1; row < 13; ++row) cameras[0][row] = {range(-1.f, 1.f), range(-1.f, 1.f), range(-1.f, 1.f), range(-1.f, 1.f)};
      if (frame == 0) {
        cameras[1] = cameras[0];
        cameras[1][0][0] -= 0.4f;
        cameras[1][0][2] -= 0.3f;
      }
      context->UpdateSubresource(camera_buffers[0].Get(), 0, nullptr, cameras[0].data(), 0, 0);
      context->UpdateSubresource(camera_buffers[1].Get(), 0, nullptr, cameras[1].data(), 0, 0);
      std::vector<size_t> seen;
      for (size_t tile_index = 0; tile_index < tiles.size(); ++tile_index) {
        if (!arm.dynamic_rows || std::hypot(tiles[tile_index].x - cameras[0][0][0], tiles[tile_index].z - cameras[0][0][2]) < 60.f) seen.push_back(tile_index);
      }
      if (arm.dynamic_rows) {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(rows_buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) std::exit(2);
        for (size_t place = 0; place < seen.size(); ++place) std::memcpy(static_cast<char*>(mapped.pData) + (place * ROWS_STRIDE), tiles[seen[place]].rows.data(), ROWS_STRIDE);
        context->Unmap(rows_buffer.Get(), 0);
      }
      UINT instances = 1;
      for (UINT first = 0; first < seen.size(); first += instances) {
        instances = std::min<UINT>(1 + (first % 3), static_cast<UINT>(seen.size()) - first);
        for (UINT part = 0; part < 2; ++part) {
          const std::array<ID3D11Buffer*, 2> buffers = {tile_buffer.Get(), rows_buffer.Get()};
          constexpr std::array<UINT, 2> STRIDES = {VERTEX_STRIDE, ROWS_STRIDE};
          constexpr std::array<UINT, 2> OFFSETS = {};
          context->IASetInputLayout(game.layout.Get());
          context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), OFFSETS.data());
          context->IASetIndexBuffer(index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
          context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
          context->VSSetShader(game.shader.Get(), nullptr, 0);
          const std::array<ID3D11Buffer*, 2> constants = {camera_buffers[arm.last_camera ? 1 : 0].Get(), heights_buffer.Get()};
          context->VSSetConstantBuffers(0, 2, constants.data());
          context->VSSetShaderResources(0, 1, height_view.GetAddressOf());
          context->VSSetSamplers(0, 1, sampler.GetAddressOf());
          context->OMSetRenderTargets(1, colour_view.GetAddressOf(), depth_view.Get());
          const action::DrawIndexedArguments arguments = {.index_count = half, .instance_count = instances, .first_index = part * half, .vertex_offset = 0, .first_instance = first};
          action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list, .arguments = arguments};
          size_t captures_before = 0;
          UINT vertices_before = 0;
          {
            const std::unique_lock lock(runtime.mutex);
            captures_before = runtime.captures.size();
            vertices_before = runtime.captured_vertices;
          }
          core::internal::Capture(command, shaders[0]);
          ComPtr<ID3D11VertexShader> vertex_shader;
          ComPtr<ID3D11GeometryShader> geometry_shader;
          ComPtr<ID3D11Buffer> target;
          ComPtr<ID3D11Buffer> bound_indices;
          DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
          UINT index_offset = 0;
          D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
          context->VSGetShader(vertex_shader.GetAddressOf(), nullptr, nullptr);
          context->GSGetShader(geometry_shader.GetAddressOf(), nullptr, nullptr);
          context->SOGetTargets(1, target.GetAddressOf());
          context->IAGetIndexBuffer(bound_indices.GetAddressOf(), &index_format, &index_offset);
          context->IAGetPrimitiveTopology(&topology);
          if (vertex_shader != game.shader || geometry_shader || target || bound_indices != index_buffer || index_format != DXGI_FORMAT_R16_UINT
              || topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) {
            ++judged.state_lost;
          }

          // What the scene holds of this draw now.
          const std::unique_lock lock(runtime.mutex);
          ++judged.draws;
          std::vector<Texel> held;
          ComPtr<ID3D11Buffer> remap;
          UINT block = 0;
          if (runtime.captured_vertices > vertices_before) {
            held = read_buffer(runtime.objects.captured.Get(), vertices_before, runtime.captured_vertices - vertices_before);
            if (runtime.captures.size() == captures_before && !runtime.compact.empty()
                && runtime.compact.back().first_vertex + (runtime.compact.back().instances * runtime.cluster_meshes.at(runtime.compact.back().set).vertices)
                       == runtime.captured_vertices) {
              const auto& mesh = runtime.cluster_meshes.at(runtime.compact.back().set);
              remap = mesh.remap;
              block = mesh.vertices;
              ++judged.compact;
              if ((runtime.compact.back().flags & twattila::dlaa_bridge::RT_TERRAIN) == 0 || held.size() != size_t{block} * instances) ++judged.missing;
            } else {
              constexpr uint32_t WANTED = twattila::dlaa_bridge::RT_TERRAIN | twattila::dlaa_bridge::RT_DYNAMIC;
              if (runtime.captures.empty() || held.size() != size_t{half} * instances || (arm.follows_camera && (runtime.captures.back().flags & WANTED) != WANTED)) ++judged.missing;
              kept[runtime.last_key] = held;
            }
          } else if (const auto entry = kept.find(runtime.last_key); entry != kept.end()) {
            held = entry->second;  // marked drawn alone: an earlier frame's shape
          }

          // The drawn ground: the game's own shader with this frame's camera, the same vertices in the same order.
          const std::array<ID3D11Buffer*, 1> now = {camera_buffers[0].Get()};
          context->VSSetConstantBuffers(0, 1, now.data());
          constexpr UINT START = 0;
          context->GSSetShader(game.output.Get(), nullptr, 0);
          context->SOSetTargets(1, drawn_buffer.GetAddressOf(), &START);
          if (remap) {
            context->IASetIndexBuffer(remap.Get(), DXGI_FORMAT_R32_UINT, 0);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
            context->DrawIndexedInstanced(block, instances, 0, 0, first);
          } else {
            context->DrawIndexedInstanced(half, instances, part * half, 0, first);
          }
          context->SOSetTargets(0, nullptr, nullptr);
          context->GSSetShader(nullptr, nullptr, 0);
          const UINT count = (remap ? block : half) * instances;
          const auto drawn = read_buffer(drawn_buffer.Get(), 0, count);
          judged.vertices += count;
          if (held.size() != drawn.size()) {
            ++judged.missing;
            continue;
          }
          for (UINT vertex = 0; vertex < count; ++vertex) {
            const Texel& real = drawn[vertex];
            if (std::memcmp(&held[vertex], &real, sizeof(Texel)) != 0) ++judged.apart;
            judged.farthest = std::max(judged.farthest, std::hypot(double{held[vertex][0]} - real[0], double{held[vertex][1]} - real[1], double{held[vertex][2]} - real[2]));
            const double flat = std::hypot(double{real[0]} - cameras[0][0][0], double{real[2]} - cameras[0][0][2]);
            ++(flat < 20.0 ? judged.near_camera : flat < 30.0 ? judged.ring : judged.far_off);
            ++(real[1] < 0.f ? judged.below : judged.above);
          }
          if (!remap && instances == 1) {
            auto& last = before[{seen[first], part}];
            for (UINT vertex = 0; vertex < last.size(); ++vertex) judged.moved += (last[vertex] != drawn[vertex][1] ? 1u : 0u);
            last.clear();
            for (const Texel& corner : drawn) last.push_back(corner[1]);
          }
        }
      }
      // The trace took them (Trace's own bookkeeping), the next frame.
      context->Flush();
      const std::unique_lock lock(runtime.mutex);
      for (const auto& capture : runtime.captures) {
        if ((capture.flags & twattila::dlaa_bridge::RT_DYNAMIC) == 0) runtime.known[capture.key].frame = runtime.frame;
      }
      for (const uint64_t set_key : runtime.new_sets) runtime.cluster_meshes.at(set_key).sent = true;
      runtime.captures.clear();
      runtime.captured_keys.clear();
      runtime.drawn.clear();
      runtime.compact.clear();
      runtime.new_sets.clear();
      runtime.new_set_bytes = 0;
      runtime.captured_vertices = 0;
      runtime.dynamic_vertices = 0;
      runtime.dynamic_triangles = 0;
      runtime.dynamic_clusters = 0;
      runtime.set_builds = 0;
      // A frame here takes far less than a game's: the sets a worker is still making are waited for, or a busy PC ends the ride before the first.
      for (const auto& [set_key, mesh] : runtime.cluster_meshes) {
        if (mesh.making.valid()) mesh.making.wait();
      }
      ++runtime.frame;
    }
    return judged;
  };
  const auto tell = [](const char* arm, const Ground& ground, const Judged& judged) {
    std::printf("  %-46s %08X: %llu draws (%llu compact), %llu missing; %llu vertices, %llu apart, at most %.4f m\n", arm, ground.hash,
                static_cast<unsigned long long>(judged.draws), static_cast<unsigned long long>(judged.compact), static_cast<unsigned long long>(judged.missing),
                static_cast<unsigned long long>(judged.vertices), static_cast<unsigned long long>(judged.apart), judged.farthest);
  };

  const size_t first_ground = (argc > 3 ? GROUNDS.size() : 0);  // a planted fault of the second ride: that one alone
  std::printf("G1-G4 the ground captured where it is drawn\n");
  for (size_t index = first_ground; index < GROUNDS.size(); ++index) {
    for (const bool dynamic_rows : {true, false}) {
      const Judged judged = ride(index, {.dynamic_rows = dynamic_rows, .capture = GROUNDS[index].capture});
      tell(dynamic_rows ? "dynamic rows, as the game" : "static rows", GROUNDS[index], judged);
      CHECK(judged.missing == 0);     // G1
      CHECK(judged.apart == 0);       // G2
      CHECK(judged.state_lost == 0);  // G4
      const uint64_t share = judged.vertices / 100;
      CHECK(share != 0 && judged.near_camera > share && judged.ring > share && judged.far_off > share && judged.above > share && judged.below > share);  // G3
      CHECK(judged.moved != 0 && judged.compact != 0 && judged.compact < judged.draws);
    }
  }

  std::printf("planted faults\n");
  for (size_t index = first_ground; index < GROUNDS.size(); ++index) {
    const auto fails = [&](const char* arm, const Arm& planted) {
      const Judged judged = ride(index, planted);
      tell(arm, GROUNDS[index], judged);
      if (judged.Passed()) {
        std::printf("FAIL %s was not caught\n", arm);
        ++failures;
      } else {
        std::printf("    CAUGHT\n");
      }
    };
    fails("P1 last frame's camera", {.last_camera = true, .capture = GROUNDS[index].capture});
    fails("P2 without the lift", {.capture = unlifted[index]});
    fails("P3 the lift twice", {.capture = twice[index]});
    fails("P4 the lift kept", {.dynamic_rows = false, .follows_camera = false, .capture = GROUNDS[index].capture});
  }

  // The second ride, KEPT (R-2507): the ground out of view, by the tiles the engine tells (ground_pieces.hpp, CaptureGround). 12 x 12 tiles of
  // 64 m, two levels of mesh by distance, tiles of two and six meshes, custom ones that stand 60 m and 170 m out of their square with a sea
  // tile of the same rows; the camera turns round, walks 500 m and comes back, then stands for 3,700 frames. What is out of view is not
  // drawn, one tile in 64 is. A model of the helper holds the captures by their keys; every 7th request is refused.
  // NVIDIA room: none has ground that follows the camera (test/AGENTS.md).
  //   G6 each mesh of each tile drawn is in the request's scene once; one of a tile not drawn, once if it stood still when the tile was last
  //      drawn, the helper took it, and its own box is 32 m or more away now; nothing else is;
  //   G7 every corner there is what the game's own shader gives with THIS frame's camera, bit for bit (one of a buffer that went and came back
  //      with other corners: as it was, until its tile's next draw);
  //   G17 the ride meets what it is for: pieces taken, pieces named out of view, meshes captured as drawn, refused requests, meshes that wait for room.
  //   G18 nothing told (the row off, or no plug-in): through the draws' callback the captures are byte for byte those of Capture alone, and
  //      each mesh drawn is there once, nothing else. The digest it prints holds no address: the same from two builds.
  // In it: a tile without indices between two others; a list with a wrong count (G9); a buffer destroyed (G10); three passes of the custom
  // tiles, and frames that draw them without the sea (G11); several new tiles of one mesh in one draw (G13); the same tiles in another view
  // before the main one (G16); frames in which every new mesh waits for room.
  //   G19 while the frame's list of captures is three quarters full no piece is taken: a new mesh is captured as drawn (G6 finds it there once) and
  //      is taken in a later frame.
  // Planted faults, each must turn it red (run.ps1 -Step faults: a changed copy of the add-on's source, or a word for the list here): P6 near =
  // 22 m; P7 the box of the tile before; P8 the tile of an empty mesh told and the check of the counts out; P9 a piece named without being
  // drawn; P10 a piece known although its request was refused; P11 one place for two tiles with the same rows; P12 a tile once a frame, not each of
  // its meshes; P13 the tile's square for its mesh's box; P14 the tiles taken by another view's draw; P15 a mesh that waits for room left out;
  // P16 ground without its tiles left out; P17 its passes captured one by one; P18 a piece's key with the mask's word behind it (12-29's fault: each
  // piece was captured as drawn too); P19 a full list keeps no piece back.
  const std::string_view tile_fault = (argc > 3 ? argv[3] : "");
  // How a draw reaches the add-on: its tiles told; nothing told, by the draws' callback; Capture alone.
  enum class Way { TOLD, UNTOLD, DIRECT };
  struct Digest {
    uint64_t value = 14695981039346656037ull;
    uint64_t captures = 0;
    std::map<uint64_t, uint64_t> keys;  // a key holds addresses: its number by its first capture stands for it
    void Add(std::span<const std::byte> bytes) {
      for (const std::byte one : bytes) value = (value ^ static_cast<uint64_t>(one)) * 1099511628211ull;
    }
  };
  const auto second_ride = [&](Way way) {
    const bool is_told = way == Way::TOLD;
    Digest digest;
    constexpr UINT SIDE = 12;
    constexpr float METRES = 64.f;
    constexpr uint32_t CUSTOM_NUMBER = 5000;  // a custom tile's number; the sea's under it is its plain one
    const GameGround& plain = games[1];
    const GameGround& custom = games[5];
    const std::array<core::SceneShader, 2> shaders = {{
        {.hash = 0x7E700001u, .capture_shader = GROUNDS[1].capture, .terrain = true, .follows_camera = true},
        {.hash = 0x7E700002u, .capture_shader = GROUNDS[5].capture, .terrain = true, .follows_camera = true, .drawn_in_passes = true},
    }};
    core::internal::scene_shaders = shaders;
    {
      const std::unique_lock lock(runtime.mutex);
      shared->rt_compact_ok = 0;
      runtime.settings = {.sun_shadows = true};
      runtime.frame += 1000;
      runtime.traced_frame = 0;
      runtime.known.clear();
      core::internal::ForgetWaiting();
      runtime.short_keys.clear();
      runtime.objects = {};
      runtime.keep_seen = true;
    }
    // Vertex buffers: the plain tile, one that is changed on the ride, the custom ones far out of their square.
    const auto moved_tile = [&](float metres) {
      std::vector<Texel> moved = tile;
      for (size_t vertex = 0; vertex < moved.size(); vertex += 6) moved[vertex][0] += metres / METRES;
      return moved;
    };
    const std::array<ComPtr<ID3D11Buffer>, 4> vertex_buffers = {make_buffer(tile.data(), tile.size() * CORNER, D3D11_BIND_VERTEX_BUFFER),
                                                                make_buffer(tile.data(), tile.size() * CORNER, D3D11_BIND_VERTEX_BUFFER),
                                                                make_buffer(moved_tile(60.f).data(), tile.size() * CORNER, D3D11_BIND_VERTEX_BUFFER),
                                                                make_buffer(moved_tile(170.f).data(), tile.size() * CORNER, D3D11_BIND_VERTEX_BUFFER)};
    struct Mesh {
      UINT buffer = 0;
      UINT first = 0;
      UINT count = 0;
      auto operator<=>(const Mesh&) const = default;
    };
    struct Instance {
      uint32_t number = 0;  // the tile's
      size_t place = 0;     // its rows
      Mesh mesh;
      bool is_custom = false;
      UINT level = 0;  // 0 always, else 1 near or 2 far
      std::array<float, 4> box = {};
      // The model.
      bool drawn = false;
      bool still = false;       // when its tile was last drawn
      bool taken = false;       // the helper has it
      bool is_changed = false;  // since the helper took it
      std::vector<Texel> corners;
    };
    const UINT all = static_cast<UINT>(indices.size());
    std::vector<Texel> rows;
    std::vector<Instance> instances;
    for (UINT z = 0; z < SIDE; ++z) {
      for (UINT x = 0; x < SIDE; ++x) {
        const uint32_t number = (z * SIDE) + x;
        rows.insert(rows.end(), {{METRES, 0.f, 0.f, static_cast<float>(x) * METRES}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, METRES, static_cast<float>(z) * METRES}});
        const auto add = [&](Mesh mesh, UINT level = 0) { instances.push_back({.number = number, .place = number, .mesh = mesh, .level = level}); };
        if (number % 4 == 0) {
          const UINT meshes = (number % 8 == 0 ? 6u : 2u);
          for (UINT mesh = 0; mesh < meshes; ++mesh) add({.first = mesh * 60, .count = 60});
        } else if (number % 9 == 1) {
          add({.count = all});
          instances.push_back({.number = number + CUSTOM_NUMBER, .place = number, .mesh = {.buffer = (number % 2 == 0 ? 2u : 3u), .count = half}, .is_custom = true});
        } else if (number % 7 == 3) {
          add({.buffer = 1, .count = half});
        } else {
          add({.count = all}, 1);
          add({.first = half, .count = half}, 2);
        }
      }
    }
    // As the game: neighbours of one mesh are one draw.
    std::ranges::stable_sort(instances, {}, [](const Instance& one) { return std::pair{one.is_custom, one.mesh}; });
    const auto place_rows = make_buffer(rows.data(), rows.size() * CORNER, D3D11_BIND_VERTEX_BUFFER);
    const auto told_rows = make_buffer(std::vector<char>(instances.size() * 2 * ROWS_STRIDE).data(), instances.size() * 2 * ROWS_STRIDE, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DYNAMIC);
    UINT corners_all = 0;
    for (const Instance& one : instances) corners_all += one.mesh.count;
    const auto truth_buffer = make_buffer(std::vector<Texel>(corners_all).data(), size_t{corners_all} * CORNER, D3D11_BIND_STREAM_OUTPUT);
    const std::array<Texel, 36> no_camera = {};
    static std::array<std::pair<ID3D11Buffer*, std::array<float, 3>>, 2> eyes;  // of the main view, of the other
    const std::array<ComPtr<ID3D11Buffer>, 2> camera_buffers = {make_buffer(no_camera.data(), sizeof(no_camera), D3D11_BIND_CONSTANT_BUFFER),
                                                                make_buffer(no_camera.data(), sizeof(no_camera), D3D11_BIND_CONSTANT_BUFFER)};
    for (size_t view = 0; view < eyes.size(); ++view) eyes[view].first = camera_buffers[view].Get();
    core::internal::host = {.camera = [](ID3D11Buffer* buffer, core::Camera* camera) {
      const auto eye = std::ranges::find(eyes, buffer, &std::pair<ID3D11Buffer*, std::array<float, 3>>::first);
      if (eye == eyes.end()) return false;
      camera->position = eye->second;
      return true;
    }};
    ComPtr<ID3D11Texture2D> other_depth;
    ComPtr<ID3D11DepthStencilView> other_depth_view;
    const D3D11_TEXTURE2D_DESC other_desc = {.Width = TARGET_SIZE / 2, .Height = TARGET_SIZE / 2, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT,
                                             .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
    if (FAILED(device.native->CreateTexture2D(&other_desc, nullptr, other_depth.GetAddressOf()))
        || FAILED(device.native->CreateDepthStencilView(other_depth.Get(), nullptr, other_depth_view.GetAddressOf()))) {
      std::exit(2);
    }

    const auto bind = [&](const GameGround& game, UINT buffer, ID3D11Buffer* its_rows, size_t view) {
      const std::array<ID3D11Buffer*, 2> buffers = {vertex_buffers[buffer].Get(), its_rows};
      constexpr std::array<UINT, 2> STRIDES = {VERTEX_STRIDE, ROWS_STRIDE};
      constexpr std::array<UINT, 2> OFFSETS = {};
      context->IASetInputLayout(game.layout.Get());
      context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), OFFSETS.data());
      context->IASetIndexBuffer(index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(game.shader.Get(), nullptr, 0);
      const std::array<ID3D11Buffer*, 2> constants = {camera_buffers[view].Get(), heights_buffer.Get()};
      context->VSSetConstantBuffers(0, 2, constants.data());
      context->VSSetShaderResources(0, 1, height_view.GetAddressOf());
      context->VSSetSamplers(0, 1, sampler.GetAddressOf());
    };
    // The game's own corners of every instance with the main camera.
    const auto read_truth = [&] {
      const UINT offset = 0;
      context->SOSetTargets(1, truth_buffer.GetAddressOf(), &offset);
      for (const Instance& one : instances) {
        const GameGround& game = (one.is_custom ? custom : plain);
        bind(game, one.mesh.buffer, place_rows.Get(), 0);
        context->GSSetShader(game.output.Get(), nullptr, 0);
        context->DrawIndexedInstanced(one.mesh.count, 1, one.mesh.first, 0, static_cast<UINT>(one.place));
      }
      context->SOSetTargets(0, nullptr, nullptr);
      context->GSSetShader(nullptr, nullptr, 0);
      return read_buffer(truth_buffer.Get(), 0, corners_all);
    };
    const auto place_camera = [&](size_t view, const std::array<float, 3>& eye) {
      std::array<Texel, 36> camera = {};
      camera[0] = {eye[0], eye[1], eye[2], 0.f};
      eyes[view].second = eye;
      context->UpdateSubresource(camera_buffers[view].Get(), 0, nullptr, camera.data(), 0, 0);
    };
    // Each mesh's own box, from its corners: the lift moves their height alone.
    place_camera(0, {});
    {
      const auto truth = read_truth();
      size_t at = 0;
      for (Instance& one : instances) {
        one.box = {INFINITY, INFINITY, -INFINITY, -INFINITY};
        for (const Texel& corner : std::span(truth).subspan(at, one.mesh.count)) {
          one.box = {std::min(one.box[0], corner[0]), std::min(one.box[1], corner[2]), std::max(one.box[2], corner[0]), std::max(one.box[3], corner[2])};
        }
        at += one.mesh.count;
      }
    }

    constexpr UINT TURN = 36;
    constexpr UINT WALK = 100;
    constexpr UINT RIDE = TURN + (WALK * 2);
    constexpr UINT CHANGE_FRAME = 90;
    uint64_t missing = 0;
    uint64_t twice_or_strange = 0;
    uint64_t apart = 0;
    uint64_t pieces_taken = 0;
    uint64_t pieces_named = 0;
    uint64_t as_drawn = 0;
    uint64_t refused_requests = 0;
    uint64_t waited = 0;
    uint64_t held_back = 0;   // G19: meshes that a full list kept from being pieces
    uint64_t taken_full = 0;  // and pieces taken all the same
    uint64_t first_bad = UINT64_MAX;
    std::map<uint64_t, std::vector<Texel>> held;  // the helper's meshes
    std::map<uint64_t, uint64_t> held_named;      // and the request each was last in

    for (UINT frame = 0; frame < RIDE + (is_told ? 3700 : 0); ++frame) {
      const bool standing = frame >= RIDE;
      const bool judged_frame = !standing || frame + 1 == RIDE + 3700;
      const float turned = static_cast<float>(std::min(frame, RIDE)) * 6.2831853f / TURN;
      const float walked = 5.f * static_cast<float>(frame < TURN ? 0 : (frame < TURN + WALK ? frame - TURN : (standing ? 0 : RIDE - frame)));
      const std::array<float, 3> eye = {130.f + (walked * 0.8f), 3.f, 140.f + (walked * 0.6f)};
      place_camera(0, eye);
      place_camera(1, {eye[0] + 300.f, 3.f, eye[2]});
      if (frame == CHANGE_FRAME) {
        // The buffer goes, and another with other corners comes at its address.
        std::vector<Texel> other = tile;
        for (size_t vertex = 0; vertex < other.size(); vertex += 6) other[vertex][1] += 1.5f;
        context->UpdateSubresource(vertex_buffers[1].Get(), 0, nullptr, other.data(), 0, 0);
        const std::unique_lock lock(core::internal::gone_buffers.mutex);
        core::internal::gone_buffers.handles.push_back(reinterpret_cast<uintptr_t>(vertex_buffers[1].Get()));
        core::internal::buffers_gone.store(true);
        for (Instance& one : instances) one.is_changed = one.is_changed || one.mesh.buffer == 1;
      }
      const bool waits = frame >= 50 && frame < 62;
      const bool full = is_told && frame >= 62 && frame < 70;  // what waited is wanted at once
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.waiting.clear();
        if (waits) {
          runtime.waiting[0x5EEDu] = {.first_frame = runtime.frame, .last_frame = runtime.frame};
        }
        if (full) {
          // Other things' captures, without a corner.
          runtime.captures.assign(twattila::dlaa_bridge::RT_CAPTURES / 4 * 3, {.key = 0x5EEDu, .flags = twattila::dlaa_bridge::RT_DYNAMIC, .instances = 1});
        }
      }
      const auto still = [](const Instance& one, const std::array<float, 3>& from) {
        const float x = std::max({one.box[0] - from[0], from[0] - one.box[2], 0.f});
        const float z = std::max({one.box[1] - from[2], from[2] - one.box[3], 0.f});
        return (x * x) + (z * z) >= 32.f * 32.f;
      };
      const bool wrong_list = is_told && !standing && frame % 29 == 28;
      for (Instance& one : instances) {
        const std::array<float, 2> middle = {(static_cast<float>(one.place % SIDE) + 0.5f) * METRES - eye[0], (static_cast<float>(one.place / SIDE) + 0.5f) * METRES - eye[2]};
        const float away = std::hypot(middle[0], middle[1]);
        const bool in_view = away < 50.f || ((middle[0] * std::cos(turned)) + (middle[1] * std::sin(turned))) > away * 0.7f || (one.place + frame) % 64 == 0;
        const bool level = one.level == 0 || (one.level == 1) == (away < 200.f);
        const bool sea_left_out = !one.is_custom && one.place % 9 == 1 && one.place % 4 != 0 && frame % 5 == 0;
        one.drawn = !standing && in_view && level && !sea_left_out;
      }

      // The draws: another view's of the same tiles, then the main one's; the custom tiles in three passes.
      const auto draw_list = [&](bool is_custom, size_t view, UINT pass) {
        std::vector<twattila::ground_pieces::GroundTile> told;
        std::vector<const Instance*> listed;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(told_rows.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) std::exit(2);
        std::vector<UINT> row_of;
        // As the game: the rows of each pass of the custom tiles lie in other bytes of the buffer.
        UINT row = (is_custom ? pass * 64 : 0);
        for (const Instance& one : instances) {
          if (!one.drawn || one.is_custom != is_custom) continue;
          if (one.place % 5 == 2) {
            ++row;  // a tile whose mesh is not there yet: its row, no draw
            if (tile_fault == "empty_told") told.push_back({.tile = 9000});
          }
          std::memcpy(static_cast<char*>(mapped.pData) + (size_t{row} * ROWS_STRIDE), &rows[one.place * 3], ROWS_STRIDE);
          auto& tile_told = told.emplace_back();
          std::memcpy(tile_told.row, &rows[one.place * 3], ROWS_STRIDE);
          tile_told.low_x = one.box[0];
          tile_told.low_z = one.box[1];
          tile_told.high_x = one.box[2];
          tile_told.high_z = one.box[3];
          tile_told.index_count = one.mesh.count + ((wrong_list && told.size() == 1) ? 3u : 0u);
          tile_told.first_index = one.mesh.first;
          tile_told.tile = one.number;
          if (tile_fault == "box_before" && !listed.empty()) {
            const auto& box = listed.back()->box;
            tile_told.low_x = box[0];
            tile_told.low_z = box[1];
            tile_told.high_x = box[2];
            tile_told.high_z = box[3];
          } else if (tile_fault == "square") {
            tile_told.low_x = static_cast<float>(one.place % SIDE) * METRES;
            tile_told.low_z = static_cast<float>(one.place / SIDE) * METRES;
            tile_told.high_x = tile_told.low_x + METRES;
            tile_told.high_z = tile_told.low_z + METRES;
          }
          listed.push_back(&one);
          row_of.push_back(row++);
        }
        context->Unmap(told_rows.Get(), 0);
        if (is_told) {
          twattila::ground_pieces::next_tiles = told;
        }
        const core::SceneShader& shader = shaders[is_custom ? 1 : 0];
        for (size_t first = 0; first < listed.size();) {
          size_t count = 1;
          while (first + count < listed.size() && listed[first + count]->mesh == listed[first]->mesh && row_of[first + count] == row_of[first] + count) ++count;
          const Mesh& mesh = listed[first]->mesh;
          bind(is_custom ? custom : plain, mesh.buffer, told_rows.Get(), view);
          context->OMSetRenderTargets(pass == 0 ? 0 : 1, pass == 0 ? nullptr : colour_view.GetAddressOf(), view == 0 ? depth_view.Get() : other_depth_view.Get());
          const action::DrawIndexedArguments arguments = {.index_count = mesh.count, .instance_count = static_cast<UINT>(count), .first_index = mesh.first, .vertex_offset = 0,
                                                          .first_instance = row_of[first]};
          action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list, .arguments = arguments};
          command.callback_data = &shader;
          if (way == Way::DIRECT) {
            core::internal::Capture(command, shader);
          } else {
            core::internal::CaptureDraw(command, nullptr);
          }
          first += count;
        }
        twattila::ground_pieces::next_tiles = {};
      };
      if (!standing) {
        draw_list(false, 1, 0);
        draw_list(true, 1, 0);
        draw_list(false, 0, 1);
        // Without its numbers a mesh's passes are told by their targets, the third one's are the second's (Runtime::pass_mesh_draws).
        for (UINT pass = 0; pass < ((wrong_list || !is_told) ? 2u : 3u); ++pass) draw_list(true, 0, std::min(pass, 1u));
      }

      const std::unique_lock lock(runtime.mutex);
      if (standing) {
        // The present's walk: what no frame drew for 3,600 frames is forgotten.
        std::erase_if(runtime.known, [&](const auto& known) { return known.second.frame + 3600 < runtime.frame; });
      }
      core::internal::NameGroundOutOfView(eye);
      const bool refused = !standing && frame % 7 == 6;
      // The model: what each tile's last draw left, before this request.
      std::map<uint32_t, bool> tile_drawn;
      for (const Instance& one : instances) tile_drawn[one.number] = tile_drawn[one.number] || one.drawn;
      // A list with a wrong count: nothing is kept out of view until its tile is drawn again.
      for (Instance& one : instances) {
        if (wrong_list) {
          one.still = false;
        } else if (tile_drawn[one.number]) {
          one.still = is_told && one.drawn && still(one, eye);
        }
      }
      if (refused) {
        ++refused_requests;
        // Trace has read the corners before it asks. Without a read between them the next frame's stream output, which begins at the same place,
        // and this one's are on the graphics card at once: whole meshes of the next frame then held this one's corners (12-29).
        if (runtime.captured_vertices != 0) read_buffer(runtime.objects.captured.Get(), 0, runtime.captured_vertices);
        core::internal::ForgetLostCaptures();
      } else {
        std::vector<Texel> captured;
        if (judged_frame && runtime.captured_vertices != 0) captured = read_buffer(runtime.objects.captured.Get(), 0, runtime.captured_vertices);
        const std::vector<Texel> truth = (judged_frame ? read_truth() : std::vector<Texel>{});
        struct Seen {
          int64_t there = 0;    // in the scene less in the model, by its corners on the map
          int64_t exactly = 0;  // the same with their heights
        };
        std::map<uint64_t, Seen> seen;
        const auto count_mesh = [&seen](std::span<const Texel> corners, int64_t by) {
          std::array<uint64_t, 2> hash = {14695981039346656037ull, 14695981039346656037ull};
          for (const Texel& corner : corners) {
            for (const size_t part : {0, 2}) hash[0] = (hash[0] ^ std::bit_cast<uint32_t>(corner[part])) * 1099511628211ull;
            for (const float part : corner) hash[1] = (hash[1] ^ std::bit_cast<uint32_t>(part)) * 1099511628211ull;
          }
          Seen& mesh = seen[hash[0]];
          mesh.there += by;
          seen[hash[1] | 1u].exactly += by;
          return mesh.there;
        };
        for (const uint64_t key : runtime.drawn) {
          held_named[key] = runtime.frame;
          digest.Add(std::as_bytes(std::span(&digest.keys.try_emplace(key, digest.keys.size()).first->second, 1)));
          if (const auto mesh = held.find(key); mesh != held.end() && judged_frame) count_mesh(mesh->second, 1);
          pieces_named += (held.contains(key) ? 1u : 0u);
        }
        for (const auto& capture : runtime.captures) {
          const auto corners = std::span(captured).subspan(capture.first_vertex, capture.vertex_count);
          auto without_address = capture;
          without_address.key = digest.keys.try_emplace(capture.key, digest.keys.size()).first->second;
          digest.Add(std::as_bytes(std::span(&without_address, 1)));
          digest.Add(std::as_bytes(corners));
          ++digest.captures;
          const size_t one = (capture.instances != 0 && (capture.flags & twattila::dlaa_bridge::RT_DYNAMIC) != 0) ? size_t{capture.instances} * 3 : corners.size();
          for (size_t first = 0; first < corners.size(); first += one) count_mesh(corners.subspan(first, one), 1);
          if ((capture.flags & twattila::dlaa_bridge::RT_DYNAMIC) != 0) {
            as_drawn += corners.size() / one;
            continue;
          }
          ++pieces_taken;
          taken_full += (full ? 1u : 0u);
          held[capture.key].assign(corners.begin(), corners.end());
          held_named[capture.key] = runtime.frame;
          auto& known = runtime.known[capture.key];
          if (known.gone && known.captured_again) known = {};
          known.frame = runtime.frame;
          known.triangles = capture.vertex_count / 3;
        }
        std::erase_if(held, [&](const auto& mesh) { return held_named[mesh.first] + 3600 < runtime.frame; });
        size_t at = 0;
        for (Instance& one : instances) {
          if (judged_frame) {
            const auto now = std::span(truth).subspan(at, one.mesh.count);
            at += one.mesh.count;
            // Taken with this request, or taken again over a buffer that went.
            const bool takes = one.drawn && one.still && (!one.taken || one.is_changed) && !waits && !full;
            held_back += (one.drawn && one.still && !one.taken && full ? 1u : 0u);
            waited += (one.drawn && one.still && !one.taken && waits ? 1u : 0u);
            if (takes) {
              one.taken = true;
              one.is_changed = false;
            }
            if (!one.taken || !one.is_changed) one.corners.assign(now.begin(), now.end());
            if (one.drawn) {
              count_mesh(now, -1);
            } else if (one.still && one.taken && still(one, eye)) {
              count_mesh(one.corners, -1);
            }
          }
        }
        for (const auto& [hash, one] : seen) {
          missing += static_cast<uint64_t>(std::max<int64_t>(-one.there, 0));
          twice_or_strange += static_cast<uint64_t>(std::max<int64_t>(one.there, 0));
          apart += static_cast<uint64_t>(std::max<int64_t>(one.exactly, 0));
          if ((one.there != 0 || one.exactly != 0) && first_bad == UINT64_MAX) first_bad = frame;
        }
        // The first bad frame: which meshes.
        for (size_t index = 0, said = 0; first_bad == frame && index < instances.size() && said < 12; ++index) {
          const Instance& one = instances[index];
          if (!one.drawn && !(one.still && one.taken && still(one, eye))) continue;
          const int64_t there = count_mesh(one.corners, 0);
          if (there == 0 || (index != 0 && said != 0 && one.mesh == instances[index - 1].mesh)) continue;
          ++said;
          std::printf("    tile %u (custom %d, buffer %u, %u indices from %u): %lld; drawn %d, still %d, taken %d\n", one.number, one.is_custom ? 1 : 0, one.mesh.buffer, one.mesh.count,
                      one.mesh.first, static_cast<long long>(there), one.drawn ? 1 : 0, one.still ? 1 : 0, one.taken ? 1 : 0);
        }
      }
      core::internal::ClearCaptures();
      runtime.dynamic_vertices = 0;
      runtime.dynamic_triangles = 0;
      runtime.dynamic_clusters = 0;
      if (refused) {
        for (auto& [key, known] : runtime.known) {
          if (known.frame == runtime.frame) known.frame = known.before;
        }
      }
      ++runtime.frame;
    }
    std::printf("  %s: %zu meshes of tiles: %llu missing, %llu twice or strange, %llu apart (first in frame %lld); %llu pieces taken, %llu named, %llu captured as drawn, %llu waited, %llu requests refused\n",
                is_told ? "told" : (way == Way::UNTOLD ? "nothing told" : "Capture alone"), instances.size(), static_cast<unsigned long long>(missing), static_cast<unsigned long long>(twice_or_strange), static_cast<unsigned long long>(apart),
                static_cast<long long>(first_bad), static_cast<unsigned long long>(pieces_taken), static_cast<unsigned long long>(pieces_named),
                static_cast<unsigned long long>(as_drawn), static_cast<unsigned long long>(waited), static_cast<unsigned long long>(refused_requests));
    CHECK(missing == 0 && twice_or_strange == 0);  // G6
    CHECK(apart == 0);                             // G7
    CHECK(as_drawn > 1000 && refused_requests != 0 && (!is_told || (pieces_taken > 100 && pieces_named > 1000 && waited != 0)));  // G17
    if (is_told) {
      std::printf("  a full list kept %llu meshes back, %llu pieces were taken\n", static_cast<unsigned long long>(held_back), static_cast<unsigned long long>(taken_full));
      CHECK(held_back != 0);
      CHECK(taken_full == 0);  // G19
    }
    return digest;
  };
  if (tile_fault != "off") {
    second_ride(Way::TOLD);
  }
  std::printf("G18 the ground without its tiles\n");
  {
    const Digest by_callback = second_ride(Way::UNTOLD);
    const Digest alone = second_ride(Way::DIRECT);
    std::printf("  %llu captures, digest %016llX by the callback; %llu, %016llX by Capture alone\n", static_cast<unsigned long long>(by_callback.captures),
                static_cast<unsigned long long>(by_callback.value), static_cast<unsigned long long>(alone.captures), static_cast<unsigned long long>(alone.value));
    CHECK(by_callback.captures > 1000 && by_callback.captures == alone.captures && by_callback.value == alone.value);  // G18
  }
  if (argc > 3) {
    std::printf("KEPT %s\n", failures == 0 ? "PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
  }

  std::printf("G5 the add-on's table\n");
  std::string table = Text(source_folder + "\\addon.cpp");
  const auto rows = TableRows(table);
  std::printf("  %zu rows capture ground, %zu of them every frame\n", rows[0], rows[1]);
  CHECK(rows[0] == GROUNDS.size() && rows[1] == rows[0]);
  constexpr std::string_view EVERY_FRAME = ", .follows_camera = true}";
  if (const size_t at = table.find(EVERY_FRAME); at != std::string::npos) table.replace(at, EVERY_FRAME.size(), "}");
  const auto planted_rows = TableRows(table);
  const bool caught = planted_rows[0] == GROUNDS.size() && planted_rows[1] == planted_rows[0] - 1;
  std::printf("  P5 a row without it: %s\n", caught ? "CAUGHT" : "FAIL, not caught");
  failures += caught ? 0 : 1;

  std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILED");
  return failures == 0 ? 0 : 1;
}
