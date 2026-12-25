/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The casters of Ryse's Torch and Lamp Shadows through the ray scene's own code on the graphics card: the add-on's SceneDraw
// (rysesonofrome/ray_tracing.hpp, torch_shadows.hpp), then rt_core's Capture and Trace; the helper is a stand-in that reads the
// captured triangles. Three people of one mesh behind the camera, drawn into one lamp's square (and two of the sun's maps), every
// matrix through one buffer written again before each draw, as the game does it.
// Bars: with the row off all three are in the scene from the sun's maps, each at most once a map; with it on a square the rays take over (Square::whole) has all three people in the scene, each triangle once; it goes back to the
// game's map only where rt_core has no room; the game's caster pixel shaders of the lamps' atlas are taken (SceneCoverage).
// Faults planted by the test itself (Planted), each must break a bar: the first copy of a mesh alone (no every_draw), rt_core not
// asked whether it took a caster (no Settle), no view from a known still thing.
// tests.exe <the game's packs' csos>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twattila/dlaa_bridge.hpp"

// The helper's stand-in, in place of the two calls that would start and ask the real one.
namespace twattila::dlaa_bridge {
struct TestScene {
  using Corner = std::array<float, 3>;
  using Triangle = std::array<Corner, 3>;
  struct Still {
    uint64_t drawn = 0;
    std::vector<Triangle> triangles;
  };
  std::map<uint64_t, Still> still;
  std::vector<Triangle> moving;
  uint64_t frame = 0;
};
static TestScene test_scene;

inline bool PrepareForTest(ID3D11Device*, UINT, UINT, bool, bool, DXGI_FORMAT, bool, uint32_t, uint32_t, uint32_t, bool, const PrepareOptions&) {
  return true;
}

inline bool TraceSceneForTest(ID3D11DeviceContext* context, const TraceRequest& request) {
  ++test_scene.frame;
  test_scene.moving.clear();
  D3D11_TEXTURE2D_DESC desc = {};
  bridge.rt_vertices.texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
  context->GetDevice(device.GetAddressOf());
  if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return false;
  context->CopyResource(staging.Get(), bridge.rt_vertices.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
  for (const RtCapture& capture : request.captures) {
    std::vector<TestScene::Triangle> triangles;
    for (uint32_t first = 0; first + 2 < capture.vertex_count; first += 3) {
      TestScene::Triangle triangle;
      for (uint32_t corner = 0; corner < 3; ++corner) {
        const uint32_t vertex = capture.first_vertex + first + corner;
        std::memcpy(triangle[corner].data(), static_cast<const uint8_t*>(mapped.pData) + (size_t{vertex / RT_TRANSFER_WIDTH} * mapped.RowPitch)
                                                 + (size_t{vertex % RT_TRANSFER_WIDTH} * 16), 12);
      }
      if (!std::isnan(triangle[0][0])) triangles.push_back(triangle);
    }
    if ((capture.flags & RT_DYNAMIC) != 0) {
      test_scene.moving.insert(test_scene.moving.end(), triangles.begin(), triangles.end());
    } else {
      test_scene.still[capture.key] = {.drawn = test_scene.frame, .triangles = std::move(triangles)};
    }
  }
  context->Unmap(staging.Get(), 0);
  for (const uint64_t key : request.drawn) {
    if (const auto mesh = test_scene.still.find(key); mesh != test_scene.still.end()) mesh->second.drawn = test_scene.frame;
  }
  return true;
}
}  // namespace twattila::dlaa_bridge

#define Prepare PrepareForTest
#define TraceScene TraceSceneForTest
#include "src/games/rysesonofrome/ray_tracing.hpp"
#undef TraceScene
#undef Prepare

#include "../tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace rays = rysesonofrome::ray_tracing;
namespace action = renodx::utils::command_action;
using twattila::dlaa_bridge::test_scene;
using twattila::dlaa_bridge::TestScene;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Ryse torch casters test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, reshade::api::effect_runtime*, const char*, const char*, char*, size_t*) { return false; }

namespace {

constexpr UINT TARGET_SIZE = 64;
constexpr UINT TRIANGLES = 6;  // a mesh
constexpr UINT CORNERS = TRIANGLES * 3;
constexpr UINT STRIDE = 20;  // position, bone

constexpr const char* VERTEX_SHADERS = R"(
cbuffer PER_INSTANCE : register(b1) { float4 ObjWorldMatrix[3]; float4 BendInfo; }
cbuffer PER_FRAME : register(b2) { float4 g_VS_ViewProjMatr[4]; }
cbuffer BONES : register(b4) { float4 bones[2]; }
float4 Place(float3 position) {
  const float4 local = float4(position, 1.f);
  const float4 world = float4(dot(ObjWorldMatrix[0], local), dot(ObjWorldMatrix[1], local), dot(ObjWorldMatrix[2], local), 1.f);
  return float4(dot(g_VS_ViewProjMatr[0], world), dot(g_VS_ViewProjMatr[1], world), dot(g_VS_ViewProjMatr[2], world), dot(g_VS_ViewProjMatr[3], world));
}
float4 rigid(float3 position : POSITION) : SV_Position { return Place(position); }
float4 skinned(float3 position : POSITION, uint bone : BLENDINDICES) : SV_Position { return Place(position + bones[bone].xyz); }
)";
constexpr const char* PIXEL_SHADER = "float4 main() : SV_Target { return 1.f; }";

struct Constants {
  std::array<std::array<float, 4>, 3> world;
  std::array<float, 4> bend;
};

enum { RIGID, SKINNED, SHADERS };
enum class Planted { NONE, FIRST_COPY_ALONE, NOT_ASKED, NO_VIEW };

std::array<float, 3> Corner(UINT mesh, UINT corner) {
  const float at = static_cast<float>((mesh * CORNERS) + corner);
  return {std::sin(at * 1.7f) * 0.8f, std::cos(at * 2.3f) * 0.8f, 0.2f + (0.7f * std::abs(std::sin(at * 0.9f)))};
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <the packs' csos>\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  mock::Device device;
  mock::CommandList cmd_list;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.native.GetAddressOf(), nullptr,
                               cmd_list.native.GetAddressOf()))) {
    return 2;
  }
  cmd_list.owner = &device;
  auto* context = cmd_list.native.Get();

  // A view 60 degrees wide from (0, -30, 6) along +y, z up.
  const float f = 1.7320508f;
  const float near_plane = 0.25f;
  const float far_plane = 4000.f;
  const float depth_scale = far_plane / (far_plane - near_plane);
  const std::array<float, 3> eye = {0.f, -30.f, 6.f};
  const std::array<float, 16> view_projection = {f, 0.f, 0.f, -f * eye[0], 0.f, 0.f, f, -f * eye[2], 0.f, depth_scale, 0.f,
                                                 (-eye[1] * depth_scale) - (near_plane * depth_scale), 0.f, 1.f, 0.f, -eye[1]};
  static core::Camera camera;
  camera = {.view_projection = view_projection, .inverse_view_projection = talesofarise::frame_generation::Inverse(view_projection), .position = eye};
  core::Host host = rays::HOST;
  core::InstallReplayedScene(host);

  const auto make_buffer = [&](const void* data, size_t bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device.native->CreateBuffer(&desc, &initial, buffer.GetAddressOf()))) std::exit(2);
    return buffer;
  };
  const auto make_texture = [&](UINT width, UINT height, DXGI_FORMAT format, UINT bind) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind};
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device.native->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))) std::exit(2);
    return texture;
  };
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.ray_tracing = true;
  bridge.width = TARGET_SIZE;
  bridge.height = TARGET_SIZE;
  bridge.input_width = TARGET_SIZE;
  bridge.input_height = TARGET_SIZE;
  bridge.rt_vertices.texture = make_texture(twattila::dlaa_bridge::RT_TRANSFER_WIDTH, 4, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  device.native->CreateUnorderedAccessView(bridge.rt_vertices.texture.Get(), nullptr, bridge.rt_vertices.uav.GetAddressOf());

  // The game's shaders as it creates them: rt_core and the host look at each one's code (OnInitPipeline).
  const auto compile = [](const char* source, const char* entry, const char* model) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, entry, model, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(),
                          errors.GetAddressOf()))) {
      std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      std::exit(2);
    }
    return code;
  };
  const auto created = [&](ID3DBlob* code, reshade::api::pipeline_subobject_type type, void* handle) {
    reshade::api::shader_desc desc = {.code = code->GetBufferPointer(), .code_size = code->GetBufferSize()};
    const reshade::api::pipeline_subobject subobject = {.type = type, .count = 1, .data = &desc};
    core::internal::OnInitPipeline(&device, {}, 1, &subobject, {reinterpret_cast<uint64_t>(handle)});
  };
  constexpr std::array<const char*, SHADERS> ENTRIES = {"rigid", "skinned"};
  std::array<ComPtr<ID3D11VertexShader>, SHADERS> vertex_shaders;
  std::array<uint32_t, SHADERS> hashes = {};
  ComPtr<ID3D11InputLayout> layout;
  for (size_t index = 0; index < SHADERS; ++index) {
    const auto code = compile(VERTEX_SHADERS, ENTRIES[index], "vs_5_0");
    if (FAILED(device.native->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, vertex_shaders[index].GetAddressOf()))) return 2;
    hashes[index] = renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(code->GetBufferPointer()), code->GetBufferSize());
    created(code.Get(), reshade::api::pipeline_subobject_type::vertex_shader, vertex_shaders[index].Get());
    if (index == SKINNED) {
      constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 2> ELEMENTS = {{
          {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
          {"BLENDINDICES", 0, DXGI_FORMAT_R32_UINT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
      }};
      if (FAILED(device.native->CreateInputLayout(ELEMENTS.data(), 2, code->GetBufferPointer(), code->GetBufferSize(), layout.GetAddressOf()))) return 2;
    }
  }
  ComPtr<ID3D11PixelShader> pixel_shader;
  {
    const auto code = compile(PIXEL_SHADER, "main", "ps_5_0");
    if (FAILED(device.native->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, pixel_shader.GetAddressOf()))) return 2;
    created(code.Get(), reshade::api::pipeline_subobject_type::pixel_shader, pixel_shader.Get());
  }

  std::array<ComPtr<ID3D11RenderTargetView>, 4> target_views;
  for (size_t index = 0; index < target_views.size(); ++index) {
    const auto texture = make_texture(TARGET_SIZE, TARGET_SIZE, index < 3 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET);
    device.native->CreateRenderTargetView(texture.Get(), nullptr, target_views[index].GetAddressOf());
  }
  ComPtr<ID3D11DepthStencilView> depth_view;
  device.native->CreateDepthStencilView(make_texture(TARGET_SIZE, TARGET_SIZE, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL).Get(), nullptr, depth_view.GetAddressOf());

  namespace torch = rysesonofrome::torch_shadows;
  std::vector<std::array<uint32_t, 5>> vertices;
  for (UINT mesh = 0; mesh < 3; ++mesh) {
    for (UINT corner = 0; corner < CORNERS; ++corner) {
      auto& vertex = vertices.emplace_back();
      const auto position = Corner(mesh, corner);
      std::memcpy(vertex.data(), position.data(), 12);
      vertex[3] = 0;
    }
  }
  std::vector<uint16_t> indices(CORNERS);
  for (UINT corner = 0; corner < CORNERS; ++corner) indices[corner] = static_cast<uint16_t>(corner);
  const auto vertex_buffer = make_buffer(vertices.data(), vertices.size() * STRIDE, D3D11_BIND_VERTEX_BUFFER);
  const auto index_buffer = make_buffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
  std::array<float, 28> per_frame = {};
  std::ranges::copy(view_projection, per_frame.begin());
  std::ranges::copy(eye, per_frame.begin() + 24);
  const auto frame_buffer = make_buffer(per_frame.data(), sizeof(per_frame), D3D11_BIND_CONSTANT_BUFFER);
  const std::array<std::array<float, 4>, 2> bones = {};
  const auto bone_buffer = make_buffer(bones.data(), sizeof(bones), D3D11_BIND_CONSTANT_BUFFER);
  ComPtr<ID3D11Buffer> matrix;
  {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
    if (FAILED(device.native->CreateBuffer(&desc, nullptr, matrix.GetAddressOf()))) return 2;
  }
  constexpr UINT ATLAS = 256;
  const auto make_map = [&](ComPtr<ID3D11DepthStencilView>* view) {
    const auto map = make_texture(ATLAS, ATLAS, DXGI_FORMAT_D16_UNORM, D3D11_BIND_DEPTH_STENCIL);
    device.native->CreateDepthStencilView(map.Get(), nullptr, view->GetAddressOf());
    return map;
  };
  ComPtr<ID3D11DepthStencilView> atlas_view;
  std::array<ComPtr<ID3D11DepthStencilView>, 2> sun_views;
  const auto atlas = make_map(&atlas_view);
  const std::array<ComPtr<ID3D11Texture2D>, 2> sun_maps = {make_map(&sun_views[0]), make_map(&sun_views[1])};
  auto& mirror = rysesonofrome::dlss::constants::internal::shared;
  mirror.RegisterModule();
  const auto copy = [&](ID3D11Buffer* buffer, const void* data, uint32_t bytes) {  // constant_mirror.hpp's copy of a write
    auto& snapshot = mirror.data->buffers[buffer];
    snapshot.bytes.resize(bytes);
    std::memcpy(snapshot.bytes.data(), data, bytes);
    snapshot.valid_begin = 0;
    snapshot.valid_end = bytes;
  };
  copy(frame_buffer.Get(), per_frame.data(), sizeof(per_frame));

  const core::Settings settings = {.sun_shadows = true, .casters_out_of_view = true};
  auto& state = torch::internal::state;
  auto& runtime = core::internal::runtime;
  struct Thing {
    UINT mesh;
    std::array<float, 3> place;
    size_t shader = RIGID;
  };
  Planted planted = Planted::NONE;
  const auto draw = [&](const Thing& thing, ID3D11DepthStencilView* map, std::array<float, 4> rect, bool main_view) {
    const Constants constants = {.world = {{{1.f, 0.f, 0.f, thing.place[0]}, {0.f, 1.f, 0.f, thing.place[1]}, {0.f, 0.f, 1.f, thing.place[2]}}}};
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(matrix.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) std::exit(2);
    std::memcpy(mapped.pData, &constants, sizeof(constants));
    context->Unmap(matrix.Get(), 0);
    copy(matrix.Get(), &constants, sizeof(constants));
    const UINT stride = STRIDE;
    const UINT offset = thing.mesh * CORNERS * STRIDE;
    context->IASetInputLayout(layout.Get());
    context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shaders[thing.shader].Get(), nullptr, 0);
    context->PSSetShader(main_view ? pixel_shader.Get() : nullptr, nullptr, 0);
    const std::array<ID3D11Buffer*, 5> constant_buffers = {nullptr, matrix.Get(), frame_buffer.Get(), nullptr, bone_buffer.Get()};
    context->VSSetConstantBuffers(0, 5, constant_buffers.data());
    const D3D11_VIEWPORT viewport = {rect[0], rect[1], rect[2], rect[3], 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    std::array<ID3D11RenderTargetView*, 4> targets = {target_views[0].Get(), target_views[1].Get(), target_views[2].Get(), nullptr};
    if (!main_view) targets = {};
    context->OMSetRenderTargets(4, targets.data(), map);
    torch::internal::current_draw = {.corners = CORNERS, .instances = 1};  // OnDraw's
    core::SceneShader shader = {.hash = hashes[thing.shader]};
    if (planted == Planted::NOT_ASKED) state.asked.reset();
    const uint64_t view_frame = runtime.main_view_frame;
    const bool taken = host.scene_draw(context, &shader);
    if (planted == Planted::FIRST_COPY_ALONE) shader.every_draw = false;
    if (planted == Planted::NO_VIEW) runtime.main_view_frame = view_frame;
    if (taken) {
      action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list, .arguments = {.index_count = CORNERS, .instance_count = 1}};
      core::internal::Capture(command, shader);
    }
  };
  const std::array<float, 4> square = {0.f, 0.f, 64.f, 64.f};
  const std::array<float, 4> whole_map = {0.f, 0.f, float(ATLAS), float(ATLAS)};
  const std::array<Thing, 3> people = {{{1, {-3.f, -45.f, 0.f}}, {1, {3.f, -50.f, 0.f}}, {1, {0.f, -60.f, 0.f}}}};  // behind the camera
  // `row`: Torch and Lamp Shadows on. `units`: corners of characters rt_core already has this frame.
  // `known`: the lane's own count has them too. How many bars it breaks.
  const auto play = [&](const char* what, bool row, bool sun, uint32_t units, bool may_leave_to_the_map, bool soldier_in_view = true, bool known = true) {
    rays::Update(settings);
    torch::SetLamps(row ? 8 : 0, false);
    torch::SetLamps(row ? 8 : 0, false);
    state.last_atlases = {reinterpret_cast<uintptr_t>(atlas.Get())};
    state.last_middles = {{32.f / ATLAS, 32.f / ATLAS}};
    rysesonofrome::shadow_skip::internal::state.sun_maps = {reinterpret_cast<uintptr_t>(sun_maps[0].Get()), reinterpret_cast<uintptr_t>(sun_maps[1].Get())};
    draw({0, {0.f, 0.f, 0.f}}, depth_view.Get(), {0.f, 0.f, float(TARGET_SIZE), float(TARGET_SIZE)}, true);
    if (soldier_in_view) draw({2, {2.f, 5.f, 0.f}, SKINNED}, depth_view.Get(), {0.f, 0.f, float(TARGET_SIZE), float(TARGET_SIZE)}, true);
    runtime.unit_vertices += units;
    runtime.dynamic_vertices += units;
    if (known) state.corners += units;
    if (sun) {
      for (const auto& view : sun_views) {
        for (const Thing& person : people) draw(person, view.Get(), whole_map, false);
      }
    }
    if (row) {
      for (const Thing& person : people) draw(person, atlas_view.Get(), square, false);
    }
    draw({0, {0.f, 0.f, 0.f}}, depth_view.Get(), {0.f, 0.f, float(TARGET_SIZE), float(TARGET_SIZE)}, true);  // the frame goes on
    runtime.unit_vertices -= units;
    runtime.dynamic_vertices -= units;
    core::Trace(context, nullptr, camera);
    std::array<int, 3> found = {};
    for (const auto& triangle : test_scene.moving) {
      for (size_t person = 0; person < people.size(); ++person) {
        for (UINT first = 0; first < CORNERS; first += 3) {
          bool same = true;
          for (UINT corner = 0; corner < 3; ++corner) {
            const auto local = Corner(people[person].mesh, first + corner);
            for (size_t axis = 0; axis < 3; ++axis) same = same && std::abs(triangle[corner][axis] - local[axis] - people[person].place[axis]) < 0.005f;
          }
          found[person] += same ? 1 : 0;
        }
      }
    }
    const bool square_whole = !state.squares.empty() && std::ranges::all_of(state.squares, [](const auto& drawn) { return drawn.wanted && drawn.whole; });
    std::printf("%-66s triangles of the three %2d %2d %2d, square %s\n", what, found[0], found[1], found[2], !row ? "-" : (square_whole ? "whole: the rays take it" : "left to the game's map"));
    context->ClearState();
    if (!row) {
      return std::ranges::all_of(found, [&](int triangles) { return triangles >= int(TRIANGLES) && triangles <= int(TRIANGLES * std::size(sun_views)); }) ? 0 : 1;
    }
    const bool once = std::ranges::all_of(found, [](int triangles) { return triangles == static_cast<int>(TRIANGLES); });
    return (square_whole ? once : may_leave_to_the_map) ? 0 : 1;
  };
  // The game's caster pixel shaders: those of the lamps' atlas in the recordings (the first two) have to be taken.
  for (const char* name : {"1A6DEFEB", "7D0BFBDB", "78B445B5", "9112241F", "410F6112", "5EEBC7F6", "85219D96", "05B74DB5", "7460F0CF", "99EE7E65", "BDF0773D", "FF4EC1EB",
                           "882C0271", "CCE8F274", "A63B1C2F", "A92B0EF8", "AC4AE212", "AF7224A7", "B6191E33", "CE4CC78C", "D6CE4718", "E56BCCA5", "EAFF45F8"}) {
    std::ifstream file(std::filesystem::path(argv[1]) / (std::string("0x") + name + ".ps_5_0.cso"), std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    CHECK(!bytes.empty());
    if (bytes.empty()) continue;
    ComPtr<ID3DBlob> code;
    D3DCreateBlob(bytes.size(), code.GetAddressOf());
    std::memcpy(code->GetBufferPointer(), bytes.data(), bytes.size());
    ComPtr<ID3D11PixelShader> game_shader;
    CHECK(SUCCEEDED(device.native->CreatePixelShader(bytes.data(), bytes.size(), nullptr, game_shader.GetAddressOf())));
    created(code.Get(), reshade::api::pipeline_subobject_type::pixel_shader, game_shader.Get());
    context->PSSetShader(game_shader.Get(), nullptr, 0);
    core::SceneShader shader;
    const bool taken = core::SceneCoverage(context, &shader);
    std::printf("ps %s: %s, uv %s%u\n", name, !taken ? "LEFT OUT" : (shader.foliage ? "cut out" : "solid"), shader.uv_semantic != nullptr ? shader.uv_semantic : "-", shader.uv_semantic_index);
    if (std::string(name) == "1A6DEFEB" || std::string(name) == "7D0BFBDB") CHECK(taken);  // drawn in the traces
  }
  constexpr uint32_t FULL = 22'806'520;  // a few corners below rt_core's end for characters and casters
  const auto play_all = [&] {
    return std::array<int, 10>{
        play("lamp's square only", true, false, 0, false),
        play("two sun maps, then the lamp's square", true, true, 0, false),
        play("row off, two sun maps", false, true, 0, false),
        play("22.8 million corners of characters before it", true, false, FULL, true),
        play("22.8 million before it, two sun maps", true, true, FULL, true),
        play("rt_core full, our count does not know it", true, true, FULL, true, true, false),
        play("19 million before it", true, true, 19'000'000, false),
        play("an empty frame after it", true, false, 0, false),
        play("only a known still thing in view", true, true, 0, false, false),
        play("only a known still thing in view, row off, two sun maps", false, true, 0, false, false),
    };
  };
  CHECK(play_all() == (std::array<int, 10>{}));
  for (const auto& [fault, name] : {std::pair{Planted::FIRST_COPY_ALONE, "the first copy of a mesh alone"}, std::pair{Planted::NOT_ASKED, "rt_core not asked whether it took a caster"},
                                    std::pair{Planted::NO_VIEW, "no view from a known still thing"}}) {
    std::printf("PLANTED %s\n", name);
    planted = fault;
    const auto broken = play_all();
    const bool caught = std::ranges::any_of(broken, [](int bars) { return bars != 0; });
    std::printf("  %s\n", caught ? "caught" : "NOT CAUGHT");
    CHECK(caught);
  }
  planted = Planted::NONE;
  CHECK(play_all() == (std::array<int, 10>{}));  // nothing of the faults stays
  std::printf("%s: %d failure(s)\n", failures == 0 ? "ALL PASS" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
