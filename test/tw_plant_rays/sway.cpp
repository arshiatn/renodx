/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Attila's trunks and branches in the wind, in the rays against the picture's (R-2602): the add-on's own Capture (twattila/rt_core.hpp) on
// the GPU over every trunk mesh of the game's packs (meshes.py sway), each at 0, 500 and 1000 m from the map's middle on ground leaning 0, 5
// and 10 degrees. Reference: the game's OWN vertex shaders (their bytecode, <folder of the game's cso>), their world position over its w, as
// the projection takes it.
// Winds: Attila's own weather files give a multiplier of 0.175 at most; with the strength along the ground 0.76 the farthest vertex moves
// 0.23 m, the most the recordings show ("strongest"). Old weather definitions in the same packs go to 1.5 ("old files").
// Bars (review of R-2602's design, written before any data):
//   B1 every corner of every swaying copy at most 1 mm from the game's vertex, both winds; every trunk mesh with a sway weight has one, no
//      mesh without a sway weight has any (counted);
//   B2 the 20 trunks the wind moves farthest and the leaves that hang on them, 32 frames of 1/60 s in the strongest wind: from a leaf's corner
//      to its branch as in the game's own vertices, within 1 mm (as a vector);
//   R1 with the room of moving meshes kept for the ground (tessellated_reserved) no trunk has a swaying copy, the frame after they have again;
//   S1 the game's shaders, stream output target and topology are back after each Capture.
// Planted faults, each must fail its bar:
//   F1 the capture not divided by w (as before): B1;
//   F2 trunks stand still (as before): B1;
//   F3 (B2) a trunk one frame late: over 1 mm in at least 10 of the 20 pairs, else the test is blind;
//   F4 (its own exe, run.ps1: rt_core.hpp without the sway weight's test) meshes without a sway weight stream: B1's count;
//   F5 (the same exe: the reserve left out of the swaying copies' tests) R1.
// Told, no bar: the CPU time of a frame's trunk draws with and without swaying copies, their corners.
// sway.exe <meshes.py's sway file> <folder of the game's cso> <folder of twattila's hlsl> [weightless: F4 must be found, nothing else is run]
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "./plants.hpp"

#include "src/games/twattila/rt_core.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;
namespace bridge_api = twattila::dlaa_bridge;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Plant sway test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }

using namespace plant_rays;

namespace {

constexpr UINT INSTANCES = 3;
constexpr UINT TARGET_SIZE = 64;
constexpr UINT TEXEL = 16;
constexpr UINT INSTANCE_STRIDE = sizeof(Instance);
constexpr double BAR = 0.001;
constexpr size_t BATCH = 64;           // trunk meshes a frame (their swaying copies within the trunks' room)
constexpr int SETTLE_FRAMES = 60;      // at most, until each mesh has its facts and its small form
constexpr size_t PAIR_CORNERS = 64;    // of a trunk's leaves, the corners nearest it
constexpr float START_TIME = 812.3f;

using Texels = std::vector<std::array<float, 4>>;

// A mesh's swaying copy as a frame's trace takes it: its corners (`vertices` an instance), each one's vertex of the game's.
struct Copy {
  Texels corners;
  std::vector<uint32_t> game_vertex;
};

std::vector<uint8_t> ReadBytes(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
  if (bytes.empty()) {
    std::printf("no %s\n", path.c_str());
    std::exit(2);
  }
  return bytes;
}

Vector Place(const std::array<float, 4>& corner) { return {corner[0], corner[1], corner[2]}; }

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  const bool weightless_fault = argc > 4 && std::string_view(argv[4]) == "weightless";
  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), {});
  mock::Device device;
  ComPtr<ID3D11DeviceContext> context;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.native.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    return 2;
  }
  mock::CommandList cmd_list;
  cmd_list.owner = &device;
  cmd_list.native = context;
  uint32_t leaf_meshes = 0;
  size_t meshes_end = 0;
  const std::vector<Mesh> meshes = ReadMeshes(device.native.Get(), bytes, &leaf_meshes, &meshes_end);
  const size_t trunk_meshes = meshes.size() - leaf_meshes;
  uint32_t pair_count = 0;
  std::memcpy(&pair_count, bytes.data() + meshes_end, 4);
  std::vector<std::array<uint32_t, 2>> pairs(pair_count);
  std::memcpy(pairs.data(), bytes.data() + meshes_end + 4, pairs.size() * sizeof(pairs[0]));
  // By the file: whether the wind moves a trunk at all (in the facts' 4095 steps).
  std::vector<bool> weighted(trunk_meshes);
  for (size_t index = 0; index < trunk_meshes; ++index) {
    for (const uint16_t corner : meshes[index].indices) {
      uint16_t half = 0;
      std::memcpy(&half, meshes[index].vertex_data.data() + (size_t{corner} * STRIDE) + 58, 2);
      weighted[index] = weighted[index] || HalfValue(half) * 4095.f >= 0.5f;
    }
  }

  // The game's shaders, and the add-on's tables: as it is; F1; F2 (trunks in three shader models, then leaves).
  constexpr std::array<const char*, 6> GAME_FILES = {"0x77B993FD.vs_4_0", "0xB8C3E83D.vs_4_1", "0x6EEF4062.vs_5_0", "0x46C616F0.vs_4_0", "0x5B880546.vs_4_1", "0xCABCB9D1.vs_5_0"};
  constexpr std::array<const char*, 3> UNDIVIDED = {"rt_capture_branch_sm3.vs_4_0", "rt_capture_branch_sm41.vs_4_1", "rt_capture_branch_sm5.vs_5_0"};
  constexpr size_t LEAVES_AT = 3;
  const std::array<std::span<const uint8_t>, 6> captures = {__rt_capture_branch_sm3, __rt_capture_branch_sm41, __rt_capture_branch_sm5,
                                                            __rt_capture_leaf_sm3, __rt_capture_leaf_sm41, __rt_capture_leaf_sm5};
  std::array<ComPtr<ID3DBlob>, UNDIVIDED.size()> undivided;
  for (size_t model = 0; model < undivided.size(); ++model) {
    const std::string name = UNDIVIDED[model];
    const std::string path = std::string(argv[3]) + "\\" + name + ".hlsl";
    constexpr std::array<D3D_SHADER_MACRO, 2> DEFINES = {{{"RT_CAPTURE_UNDIVIDED", "1"}, {nullptr, nullptr}}};
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompileFromFile(std::wstring(path.begin(), path.end()).c_str(), DEFINES.data(), D3D_COMPILE_STANDARD_FILE_INCLUDE, "main",
                                  name.substr(name.find('.') + 1).c_str(), D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, undivided[model].GetAddressOf(), errors.GetAddressOf()))) {
      std::printf("%s: %s\n", path.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not compiled");
      return 2;
    }
  }
  enum Arm : size_t { ADD_ON, F1_UNDIVIDED, F2_STILL, ARMS };
  constexpr std::array<const char*, ARMS> ARM_NAMES = {"the add-on", "F1 not divided", "F2 trunks still"};
  std::vector<core::SceneShader> shaders;
  for (size_t arm = 0; arm < ARMS; ++arm) {
    for (size_t at = 0; at < captures.size(); ++at) {
      const bool leaf = at >= LEAVES_AT;
      auto& shader = shaders.emplace_back(core::SceneShader{.hash = static_cast<uint32_t>(0x7EE10000u + (arm * 16) + at),
                                                            .capture_shader = captures[at],
                                                            .rows_shader = __motion_record_tree,
                                                            .upright_rows_shader = __rt_rows_tree_upright,
                                                            .plant_facts_shader = __rt_plant_facts_branch,
                                                            .foliage = leaf,
                                                            .sways = !leaf && arm != F2_STILL});
      shader.rest_shaders = {__rt_capture_branch_rest_ground, __rt_capture_branch_rest_upright};
      if (leaf) {
        shader.rest_shaders = {__rt_capture_leaf_rest_ground, __rt_capture_leaf_rest_upright};
        shader.plant_facts_shader = __rt_plant_facts_leaf;
      } else if (arm == F1_UNDIVIDED) {
        shader.capture_shader = {static_cast<const uint8_t*>(undivided[at]->GetBufferPointer()), undivided[at]->GetBufferSize()};
      }
    }
  }
  core::internal::scene_shaders = shaders;
  std::array<ComPtr<ID3D11VertexShader>, 6> game_shaders;
  std::array<ComPtr<ID3D11GeometryShader>, 6> game_outputs;
  std::array<ComPtr<ID3D11InputLayout>, 6> layouts;
  const D3D11_SO_DECLARATION_ENTRY position_output = {.SemanticName = "SV_Position", .SemanticIndex = 0, .ComponentCount = 4};
  for (size_t at = 0; at < game_shaders.size(); ++at) {
    const auto code = ReadBytes(std::string(argv[2]) + "\\" + GAME_FILES[at] + ".cso");
    if (FAILED(device.native->CreateVertexShader(code.data(), code.size(), nullptr, game_shaders[at].GetAddressOf()))
        || FAILED(device.native->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &position_output, 1, &TEXEL, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                      game_outputs[at].GetAddressOf()))
        || FAILED(device.native->CreateInputLayout(ELEMENTS.data(), static_cast<UINT>(ELEMENTS.size()), code.data(), code.size(), layouts[at].GetAddressOf()))) {
      return 2;
    }
  }

  const auto make_buffer = [&](const void* data, size_t size, UINT bind) { return MakeBuffer(device.native.Get(), data, size, bind); };
  constexpr std::array<std::array<float, 3>, INSTANCES> PLACES = {{{0.f, 12.f, 0.f}, {353.6f, 31.f, 353.6f}, {-800.f, 57.f, 600.f}}};
  constexpr std::array<int, INSTANCES> LEANS = {0, 5, 10};
  std::array<Instance, INSTANCES> instances = {};
  for (UINT index = 0; index < INSTANCES; ++index) instances[index] = MakeInstance(index, LEANS[index], PLACES[index]);
  const auto instance_buffer = make_buffer(instances.data(), sizeof(instances), D3D11_BIND_VERTEX_BUFFER);
  // The view's projection (c9 to c12) the identity: the game's shader gives its world position, its w beside it.
  std::array<float, 36 * 4> camera_values = {};
  for (size_t row = 0; row < 4; ++row) camera_values[((9 + row) * 4) + row] = 1.f;
  const auto camera_buffer = make_buffer(camera_values.data(), sizeof(camera_values), D3D11_BIND_CONSTANT_BUFFER);
  struct Wind {
    const char* name;
    std::array<float, 8> values;  // the direction, the gust's start, the multiplier; the strengths along and up
  };
  constexpr std::array<Wind, 2> WINDS = {{{"strongest", {0.8f, 0.6f, 0.f, 0.175f, 0.76f, 0.1f, 0.f, 0.f}}, {"old files", {0.8f, 0.6f, 0.f, 1.5f, 0.76f, 0.1f, 0.f, 0.f}}}};
  const auto wind_buffer = make_buffer(WINDS[0].values.data(), sizeof(WINDS[0].values), D3D11_BIND_CONSTANT_BUFFER);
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
  ComPtr<ID3D11RenderTargetView> colour_view;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11ShaderResourceView> leaf_view;
  device.native->CreateRenderTargetView(colour.Get(), nullptr, colour_view.GetAddressOf());
  device.native->CreateDepthStencilView(depth.Get(), nullptr, depth_view.GetAddressOf());
  device.native->CreateShaderResourceView(leaf_map.Get(), nullptr, leaf_view.GetAddressOf());

  auto& bridge = bridge_api::bridge;
  auto& runtime = core::internal::runtime;
  const auto shared = std::make_unique<bridge_api::Shared>();
  std::vector<uint8_t> cluster_data(16);  // no trace: only asked for being there
  shared->rt_compact_ok = 1;
  bridge.shared = shared.get();
  bridge.cluster_data = cluster_data.data();
  bridge.ray_tracing = true;
  bridge.width = TARGET_SIZE;
  bridge.height = TARGET_SIZE;
  bridge.input_width = TARGET_SIZE;
  bridge.input_height = TARGET_SIZE;
  core::internal::host = {.camera = [](ID3D11Buffer*, core::Camera*) { return true; }};
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.settings = {.sun_shadows = true};
    runtime.frame = 100;
    runtime.traced_frame = 0;
  }

  const auto read_buffer = [&](ID3D11Buffer* source, UINT first_byte, UINT size) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    std::vector<uint8_t> data(size);
    if (FAILED(device.native->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) std::exit(2);
    const D3D11_BOX range = {.left = first_byte, .right = first_byte + size, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, &range);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) std::exit(2);
    std::memcpy(data.data(), mapped.pData, size);
    context->Unmap(staging.Get(), 0);
    return data;
  };
  const auto read_texels = [&](ID3D11Buffer* source, UINT first, UINT count) {
    const auto data = read_buffer(source, first * TEXEL, count * TEXEL);
    Texels texels(count);
    std::memcpy(texels.data(), data.data(), data.size());
    return texels;
  };
  const auto shader_of = [&](size_t index) { return (index % 3) + (index >= trunk_meshes ? LEAVES_AT : 0u); };
  const auto set_time = [&](float time) {
    camera_values[26 * 4] = time;
    context->UpdateSubresource(camera_buffer.Get(), 0, nullptr, camera_values.data(), 0, 0);
  };
  const auto bind_draw = [&](size_t index) {
    const std::array<ID3D11Buffer*, 2> buffers = {meshes[index].vertex_buffer.Get(), instance_buffer.Get()};
    constexpr std::array<UINT, 2> STRIDES = {STRIDE, INSTANCE_STRIDE};
    constexpr std::array<UINT, 2> OFFSETS = {};
    context->IASetInputLayout(layouts[shader_of(index)].Get());
    context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), OFFSETS.data());
    context->IASetIndexBuffer(meshes[index].index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(game_shaders[shader_of(index)].Get(), nullptr, 0);
    const std::array<ID3D11Buffer*, 2> constants = {camera_buffer.Get(), wind_buffer.Get()};
    context->VSSetConstantBuffers(0, 2, constants.data());
    context->PSSetShaderResources(0, 1, leaf_view.GetAddressOf());
    context->OMSetRenderTargets(1, colour_view.GetAddressOf(), depth_view.Get());
  };
  // The game's own vertices of a mesh, every instance's, over their w.
  const auto game_vertices = [&](size_t index) {
    const UINT count = meshes[index].vertices * INSTANCES;
    const Texels empty(count);
    const auto output = make_buffer(empty.data(), size_t{count} * TEXEL, D3D11_BIND_STREAM_OUTPUT);
    bind_draw(index);
    constexpr UINT START = 0;
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    context->GSSetShader(game_outputs[shader_of(index)].Get(), nullptr, 0);
    context->SOSetTargets(1, output.GetAddressOf(), &START);
    context->DrawInstanced(meshes[index].vertices, INSTANCES, 0, 0);
    context->SOSetTargets(0, nullptr, nullptr);
    context->GSSetShader(nullptr, nullptr, 0);
    auto vertices = read_texels(output.Get(), 0, count);
    for (auto& vertex : vertices) vertex = {vertex[0] / vertex[3], vertex[1] / vertex[3], vertex[2] / vertex[3], vertex[3]};
    return vertices;
  };

  // One frame of an arm: each of `drawn` once through Capture; its swaying copies, if any, and its still shapes read where asked.
  uint32_t state_lost = 0;
  double capture_us = 0.0;
  uint32_t swaying_texels = 0;
  std::map<uint64_t, Shape> shapes;
  std::map<size_t, uint64_t> keys;                      // a mesh's still shape
  std::map<size_t, std::array<Rows, INSTANCES>> rows;  // and its instances' rows
  LARGE_INTEGER frequency;
  QueryPerformanceFrequency(&frequency);
  const auto draw_frame = [&](size_t arm, std::span<const size_t> drawn, bool read) {
    std::map<size_t, Copy> copies;
    capture_us = 0.0;
    for (const size_t index : drawn) {
      const Mesh& mesh = meshes[index];
      bind_draw(index);
      action::CommandContext<action::DrawIndexedArguments> command = {
          .cmd_list = &cmd_list, .arguments = {.index_count = static_cast<UINT>(mesh.indices.size()), .instance_count = INSTANCES}};
      const size_t compact_before = runtime.compact.size();
      const size_t captures_before = runtime.captures.size();
      LARGE_INTEGER started;
      LARGE_INTEGER ended;
      QueryPerformanceCounter(&started);
      core::internal::Capture(command, shaders[(arm * captures.size()) + shader_of(index)]);
      QueryPerformanceCounter(&ended);
      capture_us += static_cast<double>(ended.QuadPart - started.QuadPart) * 1e6 / static_cast<double>(frequency.QuadPart);
      ComPtr<ID3D11VertexShader> vertex_shader;
      ComPtr<ID3D11GeometryShader> geometry_shader;
      ComPtr<ID3D11Buffer> target;
      D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
      context->VSGetShader(vertex_shader.GetAddressOf(), nullptr, nullptr);
      context->GSGetShader(geometry_shader.GetAddressOf(), nullptr, nullptr);
      context->SOGetTargets(1, target.GetAddressOf());
      context->IAGetPrimitiveTopology(&topology);
      if (vertex_shader != game_shaders[shader_of(index)] || geometry_shader || target || topology != D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST) ++state_lost;
      const std::unique_lock lock(runtime.mutex);
      if (runtime.captures.size() > captures_before) {
        const auto& capture = runtime.captures.back();
        Shape& shape = shapes[capture.key];
        keys[index] = capture.key;
        shape.corners = read_texels(runtime.objects.captured.Get(), capture.first_vertex, capture.vertex_count);
        const auto build = read_texels(runtime.objects.captured.Get(), capture.first_vertex + capture.vertex_count, 3);
        std::memcpy(shape.build.data(), build.data(), sizeof(shape.build));
      } else if (read && !runtime.placements.empty()) {
        const auto placed = read_texels(runtime.objects.captured.Get(), runtime.placements.back().first_vertex, INSTANCES * 4);
        for (UINT instance = 0; instance < INSTANCES; ++instance) std::memcpy(rows[index][instance].data(), placed[size_t{instance} * 4].data(), sizeof(Rows));
      }
      if (runtime.compact.size() == compact_before) continue;
      Copy& copy = copies[index];
      if (!read) continue;
      const auto set = std::ranges::find_if(runtime.cluster_meshes, [&](const auto& entry) { return entry.second.indices == mesh.index_buffer; });
      const auto& compact = runtime.compact.back();
      const auto remap = read_buffer(set->second.remap.Get(), 0, set->second.vertices * 4);
      copy.game_vertex.resize(set->second.vertices);
      std::memcpy(copy.game_vertex.data(), remap.data(), remap.size());
      copy.corners = read_texels(runtime.objects.captured.Get(), compact.first_vertex, set->second.vertices * INSTANCES);
      CHECK(compact.instances == INSTANCES && compact.set == set->first);
      // A trunk's copy solid; both marked as a placed draw's, the still ones hidden where they stand.
      CHECK((compact.flags & bridge_api::RT_FOLIAGE) == (index >= trunk_meshes ? bridge_api::RT_FOLIAGE : 0u) && (compact.flags & bridge_api::RT_INSTANCED) != 0);
      CHECK((runtime.placements.back().flags & bridge_api::RT_PLACE_HIDDEN) != 0);
    }
    // The trace took them (Trace's own bookkeeping), the next frame.
    const std::unique_lock lock(runtime.mutex);
    swaying_texels = runtime.trunk_vertices;
    for (const auto& capture : runtime.captures) {
      auto& seen = runtime.known[capture.key];
      seen.frame = runtime.frame;
      seen.placed_mesh = true;
    }
    for (const uint64_t set_key : runtime.new_sets) runtime.cluster_meshes.at(set_key).sent = true;
    runtime.captures.clear();
    runtime.captured_keys.clear();
    runtime.masks.clear();
    runtime.placements.clear();
    runtime.compact.clear();
    runtime.compact_cutoffs.clear();
    runtime.new_sets.clear();
    runtime.new_set_bytes = 0;
    runtime.drawn.clear();
    runtime.captured_vertices = 0;
    runtime.dynamic_vertices = 0;
    runtime.dynamic_triangles = 0;
    runtime.dynamic_clusters = 0;
    runtime.tree_vertices = 0;
    runtime.tree_corners = 0;
    runtime.trunk_vertices = 0;
    runtime.set_builds = 0;
    runtime.set_main_ticks = 0;
    runtime.plant_reads = 0;
    ++runtime.frame;
    runtime.camera_moving = true;
    context->Flush();
    return copies;
  };
  // Drawn until each of them that can sway does, or the frames are out.
  const auto settle = [&](size_t arm, std::span<const size_t> drawn, size_t swaying) {
    int frame = 0;
    while (frame < SETTLE_FRAMES && draw_frame(arm, drawn, false).size() < swaying) {
      ++frame;
      Sleep(2);
    }
    // The meshes without a sway weight have had their facts and their sets by then too.
    for (int more = 0; more < 12; ++more) {
      draw_frame(arm, drawn, false);
      Sleep(2);
    }
  };
  set_time(START_TIME);
  {
    const std::array<size_t, 1> first = {0};
    draw_frame(ADD_ON, first, false);  // the objects made
    CHECK(runtime.objects.constants);
    const std::unique_lock lock(runtime.mutex);
    core::internal::ForgetScene();
    shapes.clear();
    keys.clear();
  }

  // B1, F1, F2 (or F4 alone).
  struct Sum {
    double worst = 0.0;
    uint32_t meshes_off = 0;       // with a corner past the bar
    uint32_t swaying = 0;          // of those with a sway weight
    uint32_t weightless = 0;       // of those without
    std::vector<double> mesh_worst;
  };
  std::array<std::array<Sum, WINDS.size()>, ARMS> sums = {};
  double with_us = 0.0;
  double without_us = 0.0;
  uint64_t frame_texels = 0;
  double widest_w = 0.0;
  const auto weighted_meshes = static_cast<uint32_t>(std::ranges::count(weighted, true));
  for (size_t batch = 0; batch < trunk_meshes; batch += BATCH) {
    std::vector<size_t> drawn;
    for (size_t index = batch; index < std::min(batch + BATCH, trunk_meshes); ++index) drawn.push_back(index);
    const auto can_sway = static_cast<size_t>(std::ranges::count_if(drawn, [&](size_t index) { return weighted[index]; }));
    for (size_t arm = 0; arm < (weightless_fault ? 1u : ARMS); ++arm) {
      context->UpdateSubresource(wind_buffer.Get(), 0, nullptr, WINDS[0].values.data(), 0, 0);
      settle(arm, drawn, arm == F2_STILL ? 0 : can_sway);
      for (size_t wind = 0; wind < WINDS.size(); ++wind) {
        context->UpdateSubresource(wind_buffer.Get(), 0, nullptr, WINDS[wind].values.data(), 0, 0);
        const auto copies = draw_frame(arm, drawn, true);
        if (arm == ADD_ON && wind == 0) frame_texels += swaying_texels;
        Sum& sum = sums[arm][wind];
        for (const size_t index : drawn) {
          const auto copy = copies.find(index);
          if (copy != copies.end()) ++(weighted[index] ? sum.swaying : sum.weightless);
          if (!weighted[index] || weightless_fault) continue;
          const auto game = game_vertices(index);
          double worst = 0.0;
          if (copy != copies.end()) {
            const size_t vertices = copy->second.game_vertex.size();
            for (size_t corner = 0; corner < copy->second.corners.size(); ++corner) {
              const auto& real = game[((corner / vertices) * meshes[index].vertices) + copy->second.game_vertex[corner % vertices]];
              worst = std::max(worst, Distance(Place(copy->second.corners[corner]), Place(real)));
              widest_w = std::max(widest_w, std::abs(double{real[3]} - 1.0));
            }
          } else {
            // Without a swaying copy the still one stands there.
            const Shape& shape = shapes[keys[index]];
            for (UINT instance = 0; instance < INSTANCES; ++instance) {
              for (size_t corner = 0; corner < shape.corners.size(); ++corner) {
                const auto& real = game[(size_t{instance} * meshes[index].vertices) + meshes[index].indices[corner]];
                worst = std::max(worst, Distance(PlacedCorner(shape.corners[corner], rows[index][instance][0].data(), shape.build.data()), Place(real)));
              }
            }
          }
          sum.mesh_worst.push_back(worst);
          sum.worst = std::max(sum.worst, worst);
          sum.meshes_off += (worst <= BAR) ? 0u : 1u;
        }
      }
      if (arm == ADD_ON || arm == F2_STILL) {
        double best = 1e9;
        for (int again = 0; again < 8; ++again) {
          draw_frame(arm, drawn, false);
          best = std::min(best, capture_us);
        }
        (arm == ADD_ON ? with_us : without_us) += best;
      }
    }
  }
  std::printf("%zu trunk meshes, %u with a sway weight; a trunk's w at most %.6f from 1\n", trunk_meshes, weighted_meshes, widest_w);
  // R1, F5: the last batch once more, its frame's room all kept for the ground.
  std::array<size_t, 2> in_a_full_room = {};
  {
    std::vector<size_t> drawn;
    for (size_t index = (trunk_meshes - 1) / BATCH * BATCH; index < trunk_meshes; ++index) drawn.push_back(index);
    for (const bool full : {true, false}) {
      runtime.tessellated_reserved = (full ? core::internal::MAX_DYNAMIC_VERTICES : 0u);
      in_a_full_room[full ? 0 : 1] = draw_frame(ADD_ON, drawn, true).size();
    }
    std::printf("R1 the room kept for the ground: %zu trunks sway in it (bar 0), %zu once it's free\n", in_a_full_room[0], in_a_full_room[1]);
    CHECK(in_a_full_room[1] != 0);
  }
  if (weightless_fault) {
    CHECK(in_a_full_room[0] != 0);  // F5
    std::printf("F4 no test of the sway weight: %u meshes without a sway weight stream (bar 0)\n", sums[ADD_ON][0].weightless);
    CHECK(sums[ADD_ON][0].weightless != 0);
    std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILED");
    return failures == 0 ? 0 : 1;
  }
  CHECK(in_a_full_room[0] == 0);  // R1
  for (size_t arm = 0; arm < ARMS; ++arm) {
    for (size_t wind = 0; wind < WINDS.size(); ++wind) {
      const Sum& sum = sums[arm][wind];
      std::printf("B1 %-16s wind %-9s: worst corner %.6f m, a mesh's worst: middle %.6f m, 95 %% %.6f m; %u meshes past 1 mm; swaying %u of %u, without a weight %u\n",
                  ARM_NAMES[arm], WINDS[wind].name, sum.worst, Quantile(sum.mesh_worst, 0.5), Quantile(sum.mesh_worst, 0.95), sum.meshes_off, sum.swaying, weighted_meshes,
                  sum.weightless);
    }
  }
  for (const Sum& sum : sums[ADD_ON]) CHECK(sum.meshes_off == 0 && sum.swaying == weighted_meshes && sum.weightless == 0);  // B1
  for (const Sum& sum : sums[F1_UNDIVIDED]) CHECK(sum.meshes_off != 0 && sum.swaying == weighted_meshes);
  for (const Sum& sum : sums[F2_STILL]) CHECK(sum.meshes_off != 0 && sum.swaying == 0);
  std::printf("the CPU time of a frame with every trunk mesh once: %.1f us with swaying copies, %.1f us without (%.2f us a draw more); %llu swaying corners\n", with_us,
              without_us, (with_us - without_us) / static_cast<double>(weighted_meshes), frame_texels);

  // B2: a trunk and the leaves on it, 32 frames.
  {
    context->UpdateSubresource(wind_buffer.Get(), 0, nullptr, WINDS[0].values.data(), 0, 0);
    std::set<size_t> trunks;
    std::set<size_t> hung;
    for (const auto& [trunk, leaves] : pairs) {
      trunks.insert(trunk);
      hung.insert(leaves);
    }
    std::vector<size_t> drawn(trunks.begin(), trunks.end());
    drawn.insert(drawn.end(), hung.begin(), hung.end());
    set_time(START_TIME);
    settle(ADD_ON, drawn, drawn.size());
    // Where they touch: the leaf corners nearest a trunk's vertex, in the game's own first frame, an instance each.
    struct Touch {
      size_t trunk;
      size_t leaves;
      UINT instance;
      uint32_t trunk_vertex;
      uint32_t leaf_vertex;
      double distance;
    };
    std::map<size_t, std::vector<Touch>> touches;
    std::map<size_t, Texels> game;
    for (const size_t index : drawn) game[index] = game_vertices(index);
    for (const auto& [trunk, leaves] : pairs) {
      const UINT instance = static_cast<UINT>(touches.size() % INSTANCES);
      std::set<uint32_t> trunk_vertices(meshes[trunk].indices.begin(), meshes[trunk].indices.end());
      std::set<uint32_t> leaf_vertices(meshes[leaves].indices.begin(), meshes[leaves].indices.end());
      std::vector<Touch> found;
      for (const uint32_t leaf : leaf_vertices) {
        Touch touch = {trunk, leaves, instance, 0, leaf, 1e9};
        const Vector place = Place(game[leaves][(size_t{instance} * meshes[leaves].vertices) + leaf]);
        for (const uint32_t vertex : trunk_vertices) {
          const double distance = Distance(place, Place(game[trunk][(size_t{instance} * meshes[trunk].vertices) + vertex]));
          if (distance < touch.distance) {
            touch.distance = distance;
            touch.trunk_vertex = vertex;
          }
        }
        found.push_back(touch);
      }
      std::ranges::sort(found, {}, &Touch::distance);
      found.resize(std::min(found.size(), PAIR_CORNERS));
      auto& all = touches[trunk];
      all.insert(all.end(), found.begin(), found.end());
    }
    std::map<size_t, double> worst_gap;
    std::map<size_t, double> worst_late;
    std::map<size_t, Copy> last;
    for (int frame = 0; frame <= 32; ++frame) {
      set_time(START_TIME + (static_cast<float>(frame) / 60.f));
      const auto copies = draw_frame(ADD_ON, drawn, true);
      for (const size_t index : drawn) game[index] = game_vertices(index);
      const auto corner_of = [&](const Copy& copy, uint32_t vertex, UINT instance) {
        const auto found = std::ranges::find(copy.game_vertex, vertex);
        return Place(copy.corners[(size_t{instance} * copy.game_vertex.size()) + static_cast<size_t>(found - copy.game_vertex.begin())]);
      };
      for (const auto& [trunk, all] : touches) {
        if (!copies.contains(trunk)) {
          CHECK(false && "a trunk of a pair stands still");
          continue;
        }
        for (const Touch& touch : all) {
          const Vector leaf = corner_of(copies.at(touch.leaves), touch.leaf_vertex, touch.instance);
          const Vector real_leaf = Place(game[touch.leaves][(size_t{touch.instance} * meshes[touch.leaves].vertices) + touch.leaf_vertex]);
          const Vector real_trunk = Place(game[trunk][(size_t{touch.instance} * meshes[trunk].vertices) + touch.trunk_vertex]);
          const auto off = [&](const Copy& copy) {
            const Vector branch = corner_of(copy, touch.trunk_vertex, touch.instance);
            return Distance({leaf[0] - branch[0], leaf[1] - branch[1], leaf[2] - branch[2]},
                            {real_leaf[0] - real_trunk[0], real_leaf[1] - real_trunk[1], real_leaf[2] - real_trunk[2]});
          };
          worst_gap[trunk] = std::max(worst_gap[trunk], off(copies.at(trunk)));
          if (frame > 0) worst_late[trunk] = std::max(worst_late[trunk], off(last.at(trunk)));
        }
      }
      last = copies;
    }
    double worst = 0.0;
    std::vector<double> late;
    for (const auto& [trunk, all] : touches) {
      worst = std::max(worst, worst_gap[trunk]);
      late.push_back(worst_late[trunk]);
    }
    const auto seen_late = std::ranges::count_if(late, [](double value) { return value > BAR; });
    std::printf("B2 %zu trunks with their leaves, 32 frames: the gap at most %.6f m from the game's own; F3 a frame late: middle %.6f m, least %.6f m, over 1 mm in %d of them\n",
                touches.size(), worst, Quantile(late, 0.5), std::ranges::min(late), static_cast<int>(seen_late));
    CHECK(touches.size() == 20);
    CHECK(worst <= BAR);
    CHECK(seen_late >= 10);  // F3
  }
  CHECK(state_lost == 0);  // S1
  bridge.shared = nullptr;
  bridge.cluster_data = nullptr;
  std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILED");
  return failures == 0 ? 0 : 1;
}
