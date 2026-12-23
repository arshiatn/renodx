/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's trees in the rays against the picture's (R-2601): the add-on's own Capture (twattila/rt_core.hpp) on the GPU over 40
// tree meshes of the game's packs (meshes.py: 20 trunks, 20 leaves and bushes, spread evenly; and three trunks by name, the tall ones
// whose corners sit at the foot), eight instances each: the ground leaning 0, 5,
// 10 and 20 degrees, each twice (another turn, size, place and lean direction), a strong wind blowing.
// The game blends two sets of instance rows a vertex (TEXCOORD0-2 along the ground, TEXCOORD3-5 upright) and adds the wind; the
// rays hold one still shape a mesh, placed by one set of rows (dlaa_helper/rt_place.cs_6_5.hlsl: rows now x the inverse of the
// rows its shape was captured with). Reference: the game's vertex shader's world positions (the add-on's capture version of it),
// every instance, without wind, over its w as the game's projection takes it (a trunk's two weights are halves and need not add up to 1).
// Judged: the distance of each corner of each still copy from it, 12 frames after a mesh's first draw.
// Bars (design rev 2 of R-2601, written before any data):
//   U1 ground at 10 degrees: a mesh's middle corner at most 0.05 m off (leaves 0.15 m) in 95 % of the meshes of a kind (a share, so of the
//      even spread alone; the named trunks are told);
//   U2 ground at 0 degrees: every corner at most 1 mm off;
//   U3 the first frames, before the facts: U2 as well;
//   U4 ground at 10 degrees: every mesh's mean distance by triangle area at most 0.25 m (R-2601's review: the middle corner of a tall trunk
//      sits at its foot, so U1 passed one whose top was 9 m off; set by calculation before its first run: over all pack meshes only the
//      seven that no set fits better pass it);
//   F1 the facts read back (RT plant facts) are the mesh file's: the same set by each corner's triangle area and squared distance from the
//      root, the largest sway weight, the box within 1 mm;
//   V1 the still leaves' w (the UV) is the game's capture version's, bit for bit;
//   S1 the game's shaders, stream output target and topology are back after each Capture.
// Planted faults, each must fail its bar:
//   P1 the ground's rows for all, the shape in the wind of its moment (what the add-on did): U1 from 5 degrees on, and U2;
//   P2 the leaves' weight not turned round: leaves fail U1 or U2;
//   P3 the shape in the wind of its moment, the right rows: U2;
//   P4 no facts (upright for all): trunks fail U1 and leaves fail U4 (written as "leaves fail U1"; at 10 degrees just 95 % of these leaves
//      pass U1 upright, so U4 is the bar that sees the same fault, ground cover standing upright).
// Told, no bar: the facts' bytes a mesh and the CPU time of a Capture that reads them against one that does not.
// PLANT_BASE (run.ps1 -Base): a tree before R-2601: its own table's fields alone, judged by the same bars (must fail).
// tests.exe <meshes.py's file>
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twattila/rt_core.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Plant rays test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }

namespace {

using Vector = std::array<double, 3>;
using Rows = std::array<std::array<float, 4>, 3>;

constexpr UINT STRIDE = 60;  // a vertex: 30 halves
constexpr std::array<int, 4> LEANS = {0, 5, 10, 20};
constexpr UINT INSTANCES = 8;
constexpr UINT TARGET_SIZE = 64;

struct Mesh {
  uint32_t material = 0;
  std::vector<uint8_t> vertex_data;
  std::vector<uint16_t> indices;
  UINT vertices = 0;
  ComPtr<ID3D11Buffer> vertex_buffer;
  ComPtr<ID3D11Buffer> index_buffer;
};

struct Instance {
  Rows ground;
  Rows upright;
  std::array<float, 3> extra;  // TEXCOORD6
};

float HalfValue(uint16_t half) {
  const int exponent = (half >> 10) & 31;
  const float mantissa = static_cast<float>(half & 1023);
  const float value = (exponent == 0 ? std::ldexp(mantissa, -24) : std::ldexp(mantissa + 1024.f, exponent - 25));
  return ((half & 0x8000) != 0) ? -value : value;
}

double Quantile(std::vector<double> values, double share) {
  std::ranges::sort(values);
  return values[std::min(static_cast<size_t>(share * static_cast<double>(values.size())), values.size() - 1)];
}

double Distance(const Vector& a, const Vector& b) {
  return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

// Instance `index`: its lean LEANS[index / 2].
Instance MakeInstance(UINT index) {
  const float turn = 0.7f + (1.3f * static_cast<float>(index));
  const float size = 0.8f + (0.07f * static_cast<float>(index));
  const float lean = static_cast<float>(LEANS[index / 2]) * 3.14159265f / 180.f;
  const float along = 0.4f + (2.1f * static_cast<float>(index));
  const std::array<float, 3> place = {-220.f + (61.f * static_cast<float>(index)), 12.f + static_cast<float>(index), 140.f - (37.f * static_cast<float>(index))};
  const std::array<std::array<float, 3>, 3> standing = {{{std::cos(turn) * size, 0.f, std::sin(turn) * size},
                                                          {0.f, size, 0.f},
                                                          {-std::sin(turn) * size, 0.f, std::cos(turn) * size}}};
  // The lean about a level axis (Rodrigues).
  const float x = std::cos(along);
  const float z = std::sin(along);
  const float c = std::cos(lean);
  const float s = std::sin(lean);
  const std::array<std::array<float, 3>, 3> leaning = {{{c + (x * x * (1.f - c)), -z * s, x * z * (1.f - c)},
                                                         {z * s, c, -x * s},
                                                         {x * z * (1.f - c), x * s, c + (z * z * (1.f - c))}}};
  Instance made = {};
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 3; ++column) {
      made.upright[row][column] = standing[row][column];
      for (int inner = 0; inner < 3; ++inner) made.ground[row][column] += leaning[row][inner] * standing[inner][column];
    }
    made.upright[row][3] = place[row];
    made.ground[row][3] = place[row];
  }
  if (LEANS[index / 2] == 0) made.ground = made.upright;
  made.extra = {0.31f * static_cast<float>(index), 0.f, 0.5f};
  return made;
}

// The still copy's corner by rt_place.cs_6_5.hlsl: the rows now x the inverse of the build's, in floats as there.
Vector PlacedCorner(const std::array<float, 4>& corner, const float* now, const float* build) {
  const auto cross = [](const float* a, const float* b) {
    return std::array<float, 3>{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
  };
  const std::array<std::array<float, 3>, 3> cofactors = {cross(build + 4, build + 8), cross(build + 8, build), cross(build, build + 4)};
  const float determinant = (build[0] * cofactors[0][0]) + (build[1] * cofactors[0][1]) + (build[2] * cofactors[0][2]);
  Vector placed = {};
  for (int row = 0; row < 3; ++row) {
    std::array<float, 3> rotation = {};
    for (int column = 0; column < 3; ++column) {
      for (int inner = 0; inner < 3; ++inner) rotation[column] += now[(row * 4) + inner] * (cofactors[column][inner] / determinant);
    }
    const float translation = now[(row * 4) + 3] - ((rotation[0] * build[3]) + (rotation[1] * build[7]) + (rotation[2] * build[11]));
    placed[row] = static_cast<double>((rotation[0] * corner[0]) + (rotation[1] * corner[1]) + (rotation[2] * corner[2]) + translation);
  }
  return placed;
}

// What the helper would hold: a mesh's captured corners and its build rows (its first instance's).
struct Shape {
  std::vector<std::array<float, 4>> corners;
  std::array<float, 12> build = {};
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), {});
  if (bytes.size() < 12 || std::memcmp(bytes.data(), "PLNT", 4) != 0) return 2;
  mock::Device device;
  ComPtr<ID3D11DeviceContext> context;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.native.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    return 2;
  }
  mock::CommandList cmd_list;
  cmd_list.owner = &device;
  cmd_list.native = context;
  const auto make_buffer = [&](const void* data, size_t size, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(size), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device.native->CreateBuffer(&desc, &initial, buffer.GetAddressOf()))) std::exit(2);
    return buffer;
  };
  std::vector<Mesh> meshes;
  uint32_t mesh_count = 0;
  uint32_t named_count = 0;
  std::memcpy(&mesh_count, bytes.data() + 4, 4);
  std::memcpy(&named_count, bytes.data() + 8, 4);
  const size_t spread_count = mesh_count - named_count;
  for (size_t at = 12; meshes.size() < mesh_count;) {
    std::array<uint32_t, 3> head = {};
    std::memcpy(head.data(), bytes.data() + at, sizeof(head));
    Mesh& mesh = meshes.emplace_back(Mesh{.material = head[0], .vertices = head[1]});
    const char* vertex_data = bytes.data() + at + sizeof(head);
    mesh.vertex_data.assign(vertex_data, vertex_data + (size_t{head[1]} * STRIDE));
    mesh.indices.resize(head[2]);
    std::memcpy(mesh.indices.data(), vertex_data + mesh.vertex_data.size(), size_t{head[2]} * 2);
    mesh.vertex_buffer = make_buffer(mesh.vertex_data.data(), mesh.vertex_data.size(), D3D11_BIND_VERTEX_BUFFER);
    mesh.index_buffer = make_buffer(mesh.indices.data(), mesh.indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
    at += sizeof(head) + mesh.vertex_data.size() + (mesh.indices.size() * 2);
  }

  // The game's shader by kind and shader model (its capture version), and the arms' tables, one after the other.
  const std::array<std::array<std::span<const uint8_t>, 3>, 2> game_shaders = {{
      {__rt_capture_branch_sm3, __rt_capture_branch_sm41, __rt_capture_branch_sm5},
      {__rt_capture_leaf_sm3, __rt_capture_leaf_sm41, __rt_capture_leaf_sm5},
  }};
#ifdef PLANT_BASE
  const std::array<const char*, 1> arms = {"the add-on"};
#else
  const std::array<const char*, 5> arms = {"the add-on", "P1 the ground's rows, the wind's shape", "P2 the leaves' weight not turned round",
                                           "P3 the wind's shape", "P4 no facts"};
  using Rest = std::array<std::span<const uint8_t>, 2>;
  const std::array<Rest, 2> rest_shaders = {{{__rt_capture_branch_rest_ground, __rt_capture_branch_rest_upright},
                                             {__rt_capture_leaf_rest_ground, __rt_capture_leaf_rest_upright}}};
  const std::array<std::span<const uint8_t>, 2> facts_shaders = {__rt_plant_facts_branch, __rt_plant_facts_leaf};
#endif
  std::vector<core::SceneShader> shaders;
  for (size_t arm = 0; arm < arms.size(); ++arm) {
    for (size_t kind = 0; kind < 2; ++kind) {
      for (size_t model = 0; model < 3; ++model) {
        core::SceneShader& shader = shaders.emplace_back(core::SceneShader{
            .hash = static_cast<uint32_t>(0x7EE00000u + (arm * 256) + (kind * 16) + model), .capture_shader = game_shaders[kind][model],
            .rows_shader = __motion_record_tree, .foliage = kind == 1});
#ifndef PLANT_BASE
        if (arm != 1) {
          shader.upright_rows_shader = __rt_rows_tree_upright;
          shader.rest_shaders = rest_shaders[arm == 2 ? 0 : kind];
          shader.plant_facts_shader = facts_shaders[arm == 2 ? 0 : kind];
        }
        if (arm == 3) shader.rest_shaders = {game_shaders[kind][model], game_shaders[kind][model]};
        if (arm == 4) shader.plant_facts_shader = {};
#endif
      }
    }
  }
  core::internal::scene_shaders = shaders;

  // The game's state: its vertex layout (the pack's vertices, an instance's rows), camera, wind, targets and a leaf's map.
  const std::array<D3D11_INPUT_ELEMENT_DESC, 15> elements = {{
      {"POSITION", 0, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 2, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 3, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 5, DXGI_FORMAT_R16G16_FLOAT, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 6, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 44, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 7, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 52, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"TEXCOORD", 6, DXGI_FORMAT_R32G32B32_FLOAT, 1, 96, D3D11_INPUT_PER_INSTANCE_DATA, 1},
  }};
  std::array<std::array<ComPtr<ID3D11VertexShader>, 3>, 2> game_vertex_shaders;
  std::array<std::array<ComPtr<ID3D11GeometryShader>, 3>, 2> game_outputs;
  ComPtr<ID3D11InputLayout> layout;
  if (FAILED(device.native->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), game_shaders[0][0].data(), game_shaders[0][0].size(),
                                              layout.GetAddressOf()))) {
    return 2;
  }
  constexpr UINT CORNER = 16;
  constexpr UINT INSTANCE_STRIDE = 108;
  const D3D11_SO_DECLARATION_ENTRY world_output = {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4};
  for (size_t kind = 0; kind < 2; ++kind) {
    for (size_t model = 0; model < 3; ++model) {
      const auto code = game_shaders[kind][model];
      if (FAILED(device.native->CreateVertexShader(code.data(), code.size(), nullptr, game_vertex_shaders[kind][model].GetAddressOf()))
          || FAILED(device.native->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &world_output, 1, &CORNER, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                                        nullptr, game_outputs[kind][model].GetAddressOf()))) {
        return 2;
      }
    }
  }
  std::vector<uint8_t> instance_data(size_t{INSTANCES} * INSTANCE_STRIDE);
  for (UINT index = 0; index < INSTANCES; ++index) {
    // The mesh's first instance leans 10 degrees: its shape is captured there.
    const Instance instance = MakeInstance((index + 4) % INSTANCES);
    static_assert(sizeof(Instance) == INSTANCE_STRIDE);
    std::memcpy(instance_data.data() + (size_t{index} * INSTANCE_STRIDE), &instance, sizeof(instance));
  }
  const auto instance_buffer = make_buffer(instance_data.data(), instance_data.size(), D3D11_BIND_VERTEX_BUFFER);
  std::array<float, 36 * 4> camera_values = {};
  const auto camera_buffer = make_buffer(camera_values.data(), sizeof(camera_values), D3D11_BIND_CONSTANT_BUFFER);
  // wind_VS: the direction, the gust's start, the multiplier; the strengths along and up.
  constexpr std::array<float, 8> WIND = {0.8f, 0.6f, 0.f, 1.f, 0.6f, 0.1f, 0.f, 0.f};
  constexpr std::array<float, 8> STILL = {};
  const auto wind_buffer = make_buffer(WIND.data(), sizeof(WIND), D3D11_BIND_CONSTANT_BUFFER);
  const auto still_buffer = make_buffer(STILL.data(), sizeof(STILL), D3D11_BIND_CONSTANT_BUFFER);
  const auto make_texture = [&](DXGI_FORMAT format, UINT bind) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = TARGET_SIZE, .Height = TARGET_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device.native->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))) std::exit(2);
    return texture;
  };
  const auto colour = make_texture(DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
  const auto depth = make_texture(DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL);
  const auto leaf_map = make_texture(DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
  const auto atlas = make_texture(DXGI_FORMAT_R8_UNORM, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11RenderTargetView> colour_view;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11ShaderResourceView> leaf_view;
  device.native->CreateRenderTargetView(colour.Get(), nullptr, colour_view.GetAddressOf());
  device.native->CreateDepthStencilView(depth.Get(), nullptr, depth_view.GetAddressOf());
  device.native->CreateShaderResourceView(leaf_map.Get(), nullptr, leaf_view.GetAddressOf());

  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& runtime = core::internal::runtime;
  bridge.ray_tracing = true;
  bridge.width = TARGET_SIZE;
  bridge.height = TARGET_SIZE;
  // The leaf's map has its slice already (the atlas's copy is not this test's).
  device.native->CreateUnorderedAccessView(atlas.Get(), nullptr, bridge.rt_atlas.uav.GetAddressOf());
  core::internal::host = {.camera = [](ID3D11Buffer*, core::Camera*) { return true; }};
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.settings = {.sun_shadows = true};
    runtime.frame = 100;
    runtime.traced_frame = 0;
    runtime.atlas_generation = bridge.rt_atlas_generation;
    runtime.atlas_slices.emplace(twattila::rt_scene::internal::AtlasKey(leaf_map.Get(), 3), std::pair{ComPtr<ID3D11Resource>(leaf_map), 0u});
  }

  const auto read_buffer = [&](ID3D11Buffer* source, UINT first, UINT count) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = count * CORNER, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    std::vector<std::array<float, 4>> texels(count);
    if (FAILED(device.native->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) std::exit(2);
    const D3D11_BOX range = {.left = first * CORNER, .right = (first + count) * CORNER, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, &range);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) std::exit(2);
    std::memcpy(texels.data(), mapped.pData, size_t{count} * CORNER);
    context->Unmap(staging.Get(), 0);
    return texels;
  };
  const auto bind_draw = [&](const Mesh& mesh, size_t kind, size_t model, ID3D11Buffer* wind) {
    const std::array<ID3D11Buffer*, 2> buffers = {mesh.vertex_buffer.Get(), instance_buffer.Get()};
    constexpr std::array<UINT, 2> STRIDES = {STRIDE, INSTANCE_STRIDE};
    constexpr std::array<UINT, 2> OFFSETS = {};
    context->IASetInputLayout(layout.Get());
    context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), OFFSETS.data());
    context->IASetIndexBuffer(mesh.index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(game_vertex_shaders[kind][model].Get(), nullptr, 0);
    const std::array<ID3D11Buffer*, 2> constants = {camera_buffer.Get(), wind};
    context->VSSetConstantBuffers(0, 2, constants.data());
    context->PSSetShaderResources(0, 1, leaf_view.GetAddressOf());
    context->OMSetRenderTargets(1, colour_view.GetAddressOf(), depth_view.Get());
  };

  // Reference: every instance's corners by the game's shader without wind.
  std::vector<std::vector<std::array<float, 4>>> references;
  for (size_t index = 0; index < meshes.size(); ++index) {
    const Mesh& mesh = meshes[index];
    const size_t kind = (mesh.material == 75 ? 1 : 0);
    const UINT count = static_cast<UINT>(mesh.indices.size()) * INSTANCES;
    const std::vector<std::array<float, 4>> empty(count);
    const auto output = make_buffer(empty.data(), size_t{count} * CORNER, D3D11_BIND_STREAM_OUTPUT);
    bind_draw(mesh, kind, index % 3, still_buffer.Get());
    constexpr UINT START = 0;
    context->GSSetShader(game_outputs[kind][index % 3].Get(), nullptr, 0);
    context->SOSetTargets(1, output.GetAddressOf(), &START);
    context->DrawIndexedInstanced(static_cast<UINT>(mesh.indices.size()), INSTANCES, 0, 0, 0);
    context->SOSetTargets(0, nullptr, nullptr);
    context->GSSetShader(nullptr, nullptr, 0);
    auto& reference = references.emplace_back(read_buffer(output.Get(), 0, count));
    if (kind == 0) {
      for (auto& corner : reference) corner = {corner[0] / corner[3], corner[1] / corner[3], corner[2] / corner[3], 1.f};
    }
  }

  // One frame of an arm: every mesh drawn once through Capture, then what the trace takes: the new shapes and the places.
  std::map<uint64_t, Shape> shapes;
  std::vector<double> read_us;
  std::vector<double> other_us;
  uint32_t uv_lost = 0;
  uint32_t captures_made = 0;
  uint32_t state_lost = 0;
  using Distances = std::array<std::vector<double>, LEANS.size()>;
  const auto draw_frame = [&](size_t arm, std::vector<Distances>* judged) {
    camera_values[26 * 4] = 3.7f + (0.41f * static_cast<float>(runtime.frame));  // time_in_sec
    context->UpdateSubresource(camera_buffer.Get(), 0, nullptr, camera_values.data(), 0, 0);
    for (size_t index = 0; index < meshes.size(); ++index) {
      const Mesh& mesh = meshes[index];
      const size_t kind = (mesh.material == 75 ? 1 : 0);
      bind_draw(mesh, kind, index % 3, wind_buffer.Get());
      action::CommandContext<action::DrawIndexedArguments> command = {
          .cmd_list = &cmd_list, .arguments = {.index_count = static_cast<UINT>(mesh.indices.size()), .instance_count = INSTANCES}};
      size_t captures_before = 0;
      size_t placements_before = 0;
      {
        const std::unique_lock lock(runtime.mutex);
        captures_before = runtime.captures.size();
        placements_before = runtime.placements.size();
      }
#ifndef PLANT_BASE
      const uint32_t reads_before = runtime.plant_reads;
#endif
      LARGE_INTEGER frequency;
      LARGE_INTEGER started;
      LARGE_INTEGER ended;
      QueryPerformanceFrequency(&frequency);
      QueryPerformanceCounter(&started);
      core::internal::Capture(command, shaders[(arm * 6) + (kind * 3) + (index % 3)]);
      QueryPerformanceCounter(&ended);
#ifndef PLANT_BASE
      const double microseconds = static_cast<double>(ended.QuadPart - started.QuadPart) * 1e6 / static_cast<double>(frequency.QuadPart);
      if (judged != nullptr && arm == 0) (runtime.plant_reads != reads_before ? read_us : other_us).push_back(microseconds);
#endif
      ComPtr<ID3D11VertexShader> vertex_shader;
      ComPtr<ID3D11GeometryShader> geometry_shader;
      ComPtr<ID3D11Buffer> target;
      D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
      context->VSGetShader(vertex_shader.GetAddressOf(), nullptr, nullptr);
      context->GSGetShader(geometry_shader.GetAddressOf(), nullptr, nullptr);
      context->SOGetTargets(1, target.GetAddressOf());
      context->IAGetPrimitiveTopology(&topology);
      if (vertex_shader != game_vertex_shaders[kind][index % 3] || geometry_shader || target || topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) ++state_lost;
      if (judged == nullptr) continue;
      // Its place this frame: a new shape's own rows (after its corners), else its placement's.
      const std::unique_lock lock(runtime.mutex);
      uint64_t key = 0;
      UINT rows_first = 0;
      if (runtime.captures.size() > captures_before) {
        const auto& capture = runtime.captures.back();
        key = capture.key;
        rows_first = capture.first_vertex + capture.vertex_count;
        Shape& shape = shapes[key];
        shape.corners = read_buffer(runtime.objects.captured.Get(), capture.first_vertex, capture.vertex_count);
        const auto build = read_buffer(runtime.objects.captured.Get(), rows_first, 3);
        std::memcpy(shape.build.data(), build.data(), sizeof(shape.build));
        for (size_t corner = 0; arm == 0 && kind == 1 && corner < shape.corners.size(); ++corner) {
          uv_lost += (std::memcmp(&shape.corners[corner][3], &references[index][corner][3], 4) != 0) ? 1u : 0u;
        }
        ++captures_made;
      } else if (runtime.placements.size() > placements_before) {
        key = runtime.placements.back().key;
        rows_first = runtime.placements.back().first_vertex;
      }
      auto& distances = (*judged)[index];
      if (!shapes.contains(key)) {
        std::printf("FAIL mesh %zu not in the scene\n", index);
        ++failures;
        continue;
      }
      const Shape& shape = shapes[key];
      const auto rows = read_buffer(runtime.objects.captured.Get(), rows_first, INSTANCES * 4);
      for (UINT instance = 0; instance < INSTANCES; ++instance) {
        auto& lean = distances[((instance + 4) % INSTANCES) / 2];
        for (size_t corner = 0; corner < mesh.indices.size(); ++corner) {
          const auto& real = references[index][(instance * mesh.indices.size()) + corner];
          lean.push_back(Distance(PlacedCorner(shape.corners[corner], rows[size_t{instance} * 4].data(), shape.build.data()), {real[0], real[1], real[2]}));
        }
      }
    }
    // The trace took them (Trace's own bookkeeping), the next frame.
    const std::unique_lock lock(runtime.mutex);
    for (const auto& capture : runtime.captures) {
      auto& seen = runtime.known[capture.key];
      seen.frame = runtime.frame;
      seen.placed_mesh = true;
    }
    runtime.captures.clear();
    runtime.captured_keys.clear();
    runtime.slices.clear();
    runtime.placements.clear();
    runtime.drawn.clear();
    runtime.captured_vertices = 0;
#ifndef PLANT_BASE
    runtime.plant_reads = 0;
#endif
    ++runtime.frame;
    runtime.camera_moving = true;
    context->Flush();
  };

  // Each mesh's triangles' areas (its first instance's; one factor to another's), for U4.
  std::vector<std::vector<double>> areas;
  for (size_t index = 0; index < meshes.size(); ++index) {
    auto& triangles = areas.emplace_back();
    for (size_t first = 0; first + 2 < meshes[index].indices.size(); first += 3) {
      const auto& a = references[index][first];
      const auto& b = references[index][first + 1];
      const auto& c = references[index][first + 2];
      const Vector along = {double{b[0]} - a[0], double{b[1]} - a[1], double{b[2]} - a[2]};
      const Vector across = {double{c[0]} - a[0], double{c[1]} - a[1], double{c[2]} - a[2]};
      triangles.push_back(0.5 * std::hypot((along[1] * across[2]) - (along[2] * across[1]), (along[2] * across[0]) - (along[0] * across[2]),
                                           (along[0] * across[1]) - (along[1] * across[0])));
    }
  }

  constexpr size_t LEAN_5 = 1;
  constexpr size_t LEAN_10 = 2;
  // The bars over an arm's frame: by kind (0 trunks, 1 leaves) and lean, U1; by kind, U2 and U4.
  struct Verdict {
    std::array<std::array<bool, LEANS.size()>, 2> middle = {};
    std::array<bool, 2> level = {};
    std::array<bool, 2> area = {};
  };
  const auto judge = [&](const char* name, const std::vector<Distances>& distances) {
    Verdict verdict;
    for (size_t kind = 0; kind < 2; ++kind) {
      const double bar = (kind == 0 ? 0.05 : 0.15);
      for (size_t lean = 0; lean < LEANS.size(); ++lean) {
        std::vector<double> middles;
        double worst = 0.0;
        double worst_mean = 0.0;
        for (size_t index = 0; index < meshes.size(); ++index) {
          if ((meshes[index].material == 75 ? 1u : 0u) != kind) continue;
          const auto& corners = distances[index][lean];
          const double middle = Quantile(corners, 0.5);
          const double mesh_worst = std::ranges::max(corners);
          double weighted = 0.0;
          double all = 0.0;
          for (size_t corner = 0; corner < corners.size(); ++corner) {
            const double triangle = areas[index][(corner % meshes[index].indices.size()) / 3];
            weighted += triangle * corners[corner];
            all += triangle;
          }
          const double mean = weighted / all;
          worst = std::max(worst, mesh_worst);
          worst_mean = std::max(worst_mean, mean);
          if (index < spread_count) {
            middles.push_back(middle);
          } else if (lean == LEAN_10) {
            std::printf("  %-34s named trunk %zu ground 10 deg: middle corner %.4f m, mean by area %.4f m, worst corner %.4f m\n", name, index - spread_count, middle,
                        mean, mesh_worst);
          }
        }
        const auto within = std::ranges::count_if(middles, [&](double value) { return value <= bar; });
        verdict.middle[kind][lean] = static_cast<double>(within) >= 0.95 * static_cast<double>(middles.size());
        if (lean == 0) verdict.level[kind] = worst <= 0.001;
        if (lean == LEAN_10) verdict.area[kind] = worst_mean <= 0.25;
        std::printf("  %-34s %-6s ground %2d deg: middle corner, meshes' middle %.4f m, 95 %% %.4f m, worst mesh %.4f m; %d of %d within %.2f m; all: worst mean by area "
                    "%.4f m, worst corner %.4f m\n",
                    name, kind == 0 ? "trunks" : "leaves", LEANS[lean], Quantile(middles, 0.5), Quantile(middles, 0.94), std::ranges::max(middles),
                    static_cast<int>(within), static_cast<int>(middles.size()), bar, worst_mean, worst);
      }
    }
    return verdict;
  };
  const bool warm = [&] {
    draw_frame(0, nullptr);  // the objects made
    return true;
  }();
  CHECK(warm && runtime.objects.constants);
  {
    const std::unique_lock lock(runtime.mutex);
    core::internal::ForgetScene();
  }
  std::vector<Verdict> verdicts;
  for (size_t arm = 0; arm < arms.size(); ++arm) {
    captures_made = 0;
    std::vector<Distances> first(meshes.size());
    draw_frame(arm, &first);
    if (arm == 0) {
      const Verdict before = judge("the first frame", first);
      CHECK(before.level[0] && before.level[1]);  // U3
    }
    for (int frame = 0; frame < 11; ++frame) {
      std::vector<Distances> between(meshes.size());
      draw_frame(arm, &between);
      Sleep(5);
    }
    std::vector<Distances> settled(meshes.size());
    draw_frame(arm, &settled);
    verdicts.push_back(judge(arms[arm], settled));
    std::printf("  %s: %u shapes captured for %zu meshes\n", arms[arm], captures_made, meshes.size());
  }
  CHECK(state_lost == 0);  // S1
  CHECK(uv_lost == 0);     // V1
  const auto passes = [](const Verdict& verdict) {
    return verdict.middle[0][LEAN_10] && verdict.middle[1][LEAN_10] && verdict.level[0] && verdict.level[1];
  };
  CHECK(passes(verdicts[0]));  // U1, U2
  CHECK(verdicts[0].area[0] && verdicts[0].area[1]);  // U4
#ifndef PLANT_BASE
  // P1 to P4.
  for (size_t kind = 0; kind < 2; ++kind) {
    for (size_t lean = LEAN_5; lean < LEANS.size(); ++lean) CHECK(!verdicts[1].middle[kind][lean]);
    CHECK(!verdicts[1].level[kind]);
    CHECK(!verdicts[3].level[kind]);
  }
  CHECK(!verdicts[2].middle[1][LEAN_10] || !verdicts[2].level[1]);
  CHECK(!verdicts[4].middle[0][LEAN_10] && !verdicts[4].area[1]);

  // F1: each mesh's facts by its file's vertices.
  {
    const std::unique_lock lock(runtime.mutex);
    uint32_t matched = 0;
    uint32_t upright = 0;
    for (const Mesh& mesh : meshes) {
      double upright_pull = 0.0;
      double all_pull = 0.0;
      std::vector<Vector> places;
      std::vector<double> weights;
      float sway = 0.f;
      std::array<float, 3> low = {1e9f, 1e9f, 1e9f};
      std::array<float, 3> high = {-1e9f, -1e9f, -1e9f};
      for (const uint16_t corner : mesh.indices) {
        std::array<uint16_t, 30> halves = {};
        std::memcpy(halves.data(), mesh.vertex_data.data() + (size_t{corner} * STRIDE), STRIDE);
        const float x = HalfValue(halves[22]);
        const float y = HalfValue(halves[23]);
        const float turned = ((y > 0.f && y < 1.f) ? 1.f - y : std::clamp(y, 0.f, 1.f));
        const float second = (mesh.material == 75 ? turned : y);
        const float first = (mesh.material == 75 ? 1.f - turned : x);
        weights.push_back(second);
        Vector& corner_place = places.emplace_back();
        sway = std::max(sway, HalfValue(halves[29]));
        for (int axis = 0; axis < 3; ++axis) {
          const float place = ((HalfValue(halves[axis]) * first) + (HalfValue(halves[4 + axis]) * second)) / (first + second);
          corner_place[axis] = place;
          low[axis] = std::min(low[axis], place);
          high[axis] = std::max(high[axis], place);
        }
      }
      for (size_t corner = 0; corner < places.size(); ++corner) {
        const size_t first = corner / 3 * 3;
        const double a = Distance(places[first], places[first + 1]);
        const double b = Distance(places[first + 1], places[first + 2]);
        const double c = Distance(places[first + 2], places[first]);
        const double half = (a + b + c) / 2.0;
        const double root_distance = Distance(places[corner], {});
        const double pull = std::sqrt(std::max(half * (half - a) * (half - b) * (half - c), 0.0)) * root_distance * root_distance;  // Heron
        upright_pull += pull * weights[corner];
        all_pull += pull;
      }
      const bool stands = upright_pull >= 0.5 * all_pull;
      upright += stands ? 1u : 0u;
      const bool found = std::ranges::any_of(runtime.plants, [&](const auto& entry) {
        const auto& plant = entry.second;
        bool same = plant.read && plant.upright == stands && std::abs(plant.sway - sway) <= 0.001f;
        for (int axis = 0; axis < 3; ++axis) same = same && std::abs(plant.low[axis] - low[axis]) <= 0.001f && std::abs(plant.high[axis] - high[axis]) <= 0.001f;
        return same;
      });
      matched += found ? 1u : 0u;
    }
    std::printf("  the facts of %u of %zu meshes are their file's; %u stand upright\n", matched, meshes.size(), upright);
    CHECK(matched == meshes.size());
  }
  std::vector<double> kilobytes;
  for (const Mesh& mesh : meshes) kilobytes.push_back(static_cast<double>(mesh.indices.size()) * CORNER / 1024.0);
  CHECK(!read_us.empty());
  if (!read_us.empty()) {
    std::printf("  the facts, once a mesh: %.1f KB in the middle, %.0f KB at most; a Capture that reads them %.1f us in the middle, %.1f us at most; one that does "
                "not %.1f us in the middle\n",
                Quantile(kilobytes, 0.5), std::ranges::max(kilobytes), Quantile(read_us, 0.5), std::ranges::max(read_us), Quantile(other_us, 0.5));
  }
#endif
  std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILED");
  return failures == 0 ? 0 : 1;
}
