/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What moves in Ryse, in the rays' scene: the add-on's own SceneDraw (rysesonofrome/ray_tracing.hpp), Capture and Trace
// (twattila/rt_core.hpp) on the graphics card over a small scene drawn as the game draws it: three RGBA16F targets and the
// depth, a moving object with its R8G8 motion as a fourth; each mesh at its own offset of one vertex buffer. Two cells:
//   one_buffer (an argument)  every object's matrix in ONE buffer at VS b1, written again (discard) before each draw, as the game
//      does it (its table of one vertex constant buffer a slot and size): nothing in rt_core's key tells two objects of a mesh apart;
//   without it  each object with a buffer of its own.
// The helper is a stand-in with its two rules (dlaa_helper/rt_d3d12.hpp): a still mesh stays until it is
// not drawn for RECENT_FRAMES (300) frames, one captured again under its key is replaced; dynamic ones are the frame's alone.
// Judged each frame: the triangles in the rays' scene against those drawn (world corners within 5 mm).
//   A  every drawn triangle is in the scene once, in every frame (none missing);
//   B  nothing else is in it (no second caster, no frozen copy), but in the one frame an object starts to move;
//   C  things that stand are captured once, not every frame (also where the vertex shader only declares the wave constants);
//   D  RELEASE_FRAMES after its last motion a mesh is a still one again, where it stands now;
//   E  WavingVertexShader over the game's dumped vertex shaders: as the disassembly says which constants are read (<list>: hash and
//      0 or 1 a line, made by the lane's waves.py from the disassembly's "[unused]" marks). Without the arguments: left out.
//   F  the sun's casters (Shadow Casters Out of View): crates and soldiers drawn into two of the sun's maps after the picture, the first
//      of each in the view: what is behind the camera is in the scene, once a map at most, what is in the view is the G-buffer's alone;
//      the same with nothing but known still things in the picture (rt_core learns the frame's view from a capture).
// In one_buffer A leaves out, and tells, one thing: of still objects with one mesh only the first drawn is captured. That needs the
// object's place in the key (capture_key_1222, Host::object_engine): with it the exception (still_copy) goes and A holds for all.
// Faults to plant (run.ps1 -Tree <a tree with the old file>; each must FAIL): the G-buffer's three targets alone (A), the fourth
// target taken but its meshes forgotten when they stop (B), rt_core without the leaving copies (B), waves not looked for (A and B),
// SceneDraw without every_draw (A, in one_buffer alone), without it for the casters (F, in one_buffer alone), without the frame's view
// at its first G-buffer draw (F's second step, in both cells).
// Told, no bar: an object that comes into view after another one with the same mesh was captured alone (rt_core's short key).
// tests.exe [one_buffer] [<dump folder> <list>]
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
  uint32_t still_captures = 0;  // with triangles, ever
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
      const bool collapsed = triangle[0] == triangle[1] && triangle[1] == triangle[2];  // a caster's in the view
      if (!std::isnan(triangle[0][0]) && !collapsed) triangles.push_back(triangle);
    }
    if ((capture.flags & RT_DYNAMIC) != 0) {
      test_scene.moving.insert(test_scene.moving.end(), triangles.begin(), triangles.end());
    } else {
      if (!triangles.empty()) ++test_scene.still_captures;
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

#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace rays = rysesonofrome::ray_tracing;
namespace action = renodx::utils::command_action;
using twattila::dlaa_bridge::test_scene;
using twattila::dlaa_bridge::TestScene;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Ryse movers test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, reshade::api::effect_runtime*, const char*, const char*, char*, size_t*) { return false; }

namespace {

constexpr UINT TARGET_SIZE = 64;
constexpr UINT TRIANGLES = 6;  // a mesh
constexpr UINT CORNERS = TRIANGLES * 3;
constexpr UINT STRIDE = 20;  // position, bone

// Every vertex shader declares the game's wave constants, as the game's do; one reads them.
constexpr const char* VERTEX_SHADERS = R"(
cbuffer PER_BATCH : register(b0) { float4 g_VS_WorldViewPos; float4 g_VS_AnimGenParams; float4 _WaveInfoX; float4 _WaveAmp; }
cbuffer PER_INSTANCE : register(b1) { float4 ObjWorldMatrix[3]; float4 BendInfo; }
cbuffer PER_FRAME : register(b2) { float4 g_VS_ViewProjMatr[4]; }
cbuffer BONES : register(b4) { float4 bones[2]; }
float4 Place(float3 position) {
  const float4 local = float4(position, 1.f);
  const float4 world = float4(dot(ObjWorldMatrix[0], local), dot(ObjWorldMatrix[1], local), dot(ObjWorldMatrix[2], local), 1.f);
  return float4(dot(g_VS_ViewProjMatr[0], world), dot(g_VS_ViewProjMatr[1], world), dot(g_VS_ViewProjMatr[2], world), dot(g_VS_ViewProjMatr[3], world));
}
float4 rigid(float3 position : POSITION) : SV_Position { return Place(position); }
float4 rigid_moving(float3 position : POSITION, out float4 last : TEXCOORD3) : SV_Position { last = Place(position); return Place(position); }
float4 waving(float3 position : POSITION) : SV_Position { return Place(position + float3(0.f, 0.f, _WaveAmp.x * position.x * g_VS_AnimGenParams.z)); }
float4 skinned(float3 position : POSITION, uint bone : BLENDINDICES) : SV_Position { return Place(position + bones[bone].xyz); }
float4 rigid_shadow(float3 position : POSITION) : SV_Position { return Place(position) + float4(0.f, 0.f, g_VS_WorldViewPos.w, 0.f); }
float4 skinned_shadow(float3 position : POSITION, uint bone : BLENDINDICES) : SV_Position {
  return Place(position + bones[bone].xyz) + float4(0.f, 0.f, g_VS_WorldViewPos.w, 0.f);
}
)";
constexpr const char* PIXEL_SHADER = "float4 main() : SV_Target { return 1.f; }";

struct Constants {
  std::array<std::array<float, 4>, 3> world;
  std::array<float, 4> bend;
};

struct Object {
  const char* name;
  UINT mesh;         // its place in the vertex buffer
  size_t shader;     // standing
  std::array<float, 3> place;
  float turn = 0.f;
  bool moves = false;    // drawn with the fourth target
  bool drawn = true;
  ComPtr<ID3D11Buffer> matrix;
};
enum { RIGID, RIGID_MOVING, WAVING, SKINNED, RIGID_SHADOW, SKINNED_SHADOW, SHADERS };

std::array<float, 3> Corner(UINT mesh, UINT corner) {
  const float at = static_cast<float>((mesh * CORNERS) + corner);
  return {std::sin(at * 1.7f) * 0.8f, std::cos(at * 2.3f) * 0.8f, 0.2f + (0.7f * std::abs(std::sin(at * 0.9f)))};
}

}  // namespace

int main(int argc, char** argv) {
  const bool one_buffer = argc > 1 && std::strcmp(argv[1], "one_buffer") == 0;
  const std::span<char*> game_files = std::span(argv, argc).subspan(one_buffer ? 2 : 1);  // E's
  std::printf("every object's matrix in %s\n", one_buffer ? "one buffer, written again for each draw" : "a buffer of its own");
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
  host.capture_camera = [](ID3D11DeviceContext*, core::Camera* found) {
    *found = camera;
    return true;
  };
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
  constexpr std::array<const char*, SHADERS> ENTRIES = {"rigid", "rigid_moving", "waving", "skinned", "rigid_shadow", "skinned_shadow"};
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

  std::array<Object, 12> objects = {{
      {.name = "a column", .mesh = 0, .shader = RIGID, .place = {-6.f, 0.f, 0.f}},
      {.name = "a crate that stands", .mesh = 1, .shader = RIGID, .place = {-3.f, 2.f, 0.f}},
      {.name = "a crate of the same mesh, pushed later", .mesh = 1, .shader = RIGID, .place = {0.f, 2.f, 0.f}, .turn = 0.4f},
      {.name = "a cart that rolls from the start", .mesh = 2, .shader = RIGID, .place = {3.f, 5.f, 0.f}},
      {.name = "a door", .mesh = 3, .shader = RIGID, .place = {6.f, 1.f, 0.f}},
      {.name = "a flag", .mesh = 4, .shader = WAVING, .place = {-6.f, 6.f, 3.f}},
      {.name = "a soldier", .mesh = 5, .shader = SKINNED, .place = {0.f, 8.f, 0.f}},
      {.name = "a wall", .mesh = 6, .shader = RIGID, .place = {6.f, 9.f, 0.f}},
      {.name = "a wall of the same mesh, seen later", .mesh = 6, .shader = RIGID, .place = {-3.f, 9.f, 0.f}, .drawn = false},
      {.name = "a second flag", .mesh = 4, .shader = WAVING, .place = {-2.f, 6.f, 3.f}},
      {.name = "a second soldier", .mesh = 5, .shader = SKINNED, .place = {3.f, 8.f, 0.f}},
      {.name = "a second cart", .mesh = 2, .shader = RIGID, .place = {8.f, 5.f, 0.f}},
  }};
  std::vector<Object> casters;  // F's, drawn into the sun's maps
  std::vector<std::array<uint32_t, 5>> vertices;
  for (UINT mesh = 0; mesh < 7; ++mesh) {
    for (UINT corner = 0; corner < CORNERS; ++corner) {
      auto& vertex = vertices.emplace_back();
      const auto position = Corner(mesh, corner);
      std::memcpy(vertex.data(), position.data(), 12);
      vertex[3] = corner % 2;
    }
  }
  std::vector<uint16_t> indices(CORNERS);
  for (UINT corner = 0; corner < CORNERS; ++corner) indices[corner] = static_cast<uint16_t>(corner);
  const auto vertex_buffer = make_buffer(vertices.data(), vertices.size() * STRIDE, D3D11_BIND_VERTEX_BUFFER);
  const auto index_buffer = make_buffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
  std::array<std::array<float, 4>, 4> batch = {};
  const auto batch_buffer = make_buffer(batch.data(), sizeof(batch), D3D11_BIND_CONSTANT_BUFFER);
  std::array<float, 28> per_frame = {};  // the game's: rows 0-3 the view-projection, row 6 the camera
  std::ranges::copy(view_projection, per_frame.begin());
  std::ranges::copy(eye, per_frame.begin() + 24);
  const auto frame_buffer = make_buffer(per_frame.data(), sizeof(per_frame), D3D11_BIND_CONSTANT_BUFFER);
  // constant_mirror.hpp's copy of the game's write of it (SceneDraw reads the frame's view there).
  auto& mirror = rysesonofrome::dlss::constants::internal::shared;
  mirror.RegisterModule();
  auto& written = mirror.data->buffers[frame_buffer.Get()];
  written.bytes.resize(sizeof(per_frame));
  std::memcpy(written.bytes.data(), per_frame.data(), sizeof(per_frame));
  written.valid_begin = 0;
  written.valid_end = sizeof(per_frame);
  std::array<ComPtr<ID3D11DepthStencilView>, 2> sun_maps;
  for (auto& map : sun_maps) {
    const auto texture = make_texture(TARGET_SIZE * 2, TARGET_SIZE * 2, DXGI_FORMAT_D16_UNORM, D3D11_BIND_DEPTH_STENCIL);
    device.native->CreateDepthStencilView(texture.Get(), nullptr, map.GetAddressOf());
    rysesonofrome::shadow_skip::internal::state.sun_maps.insert(reinterpret_cast<uintptr_t>(texture.Get()));
  }
  std::array<std::array<float, 4>, 2> bones = {};
  const auto bone_buffer = make_buffer(bones.data(), sizeof(bones), D3D11_BIND_CONSTANT_BUFFER);
  const auto matrix_of = [](const Object& object) {
    const float c = std::cos(object.turn);
    const float s = std::sin(object.turn);
    return Constants{.world = {{{c, -s, 0.f, object.place[0]}, {s, c, 0.f, object.place[1]}, {0.f, 0.f, 1.f, object.place[2]}}}};
  };
  for (auto& object : objects) {
    const Constants constants = matrix_of(object);
    object.matrix = make_buffer(&constants, sizeof(constants), D3D11_BIND_CONSTANT_BUFFER);
  }

  ComPtr<ID3D11Buffer> shared_matrix;
  {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
    if (FAILED(device.native->CreateBuffer(&desc, nullptr, shared_matrix.GetAddressOf()))) return 2;
  }

  core::Settings settings = {.sun_shadows = true};
  rays::Update(settings);

  struct Counts {
    uint32_t missing = 0;
    uint32_t extra = 0;
    uint32_t still_copies = 0;  // missing too, one_buffer's told ones
    uint32_t casters = 0;       // F: missing
  };
  std::array<bool, 7> moved_meshes = {};  // moving, or not yet still ones again (D)
  float time = 0.f;
  bool traced_all = true;
  std::string missing_names;
  // One frame: every object drawn (its state from `objects`), the trace, the present.
  const auto frame = [&]() {
    time += 0.37f;
    batch[1][2] = std::sin(time);
    batch[3][0] = 0.9f;
    context->UpdateSubresource(batch_buffer.Get(), 0, nullptr, batch.data(), 0, 0);
    for (size_t bone = 0; bone < bones.size(); ++bone) bones[bone] = {0.4f * std::sin(time + static_cast<float>(bone)), 0.f, 0.3f * std::cos(time), 0.f};
    context->UpdateSubresource(bone_buffer.Get(), 0, nullptr, bones.data(), 0, 0);
    std::vector<TestScene::Triangle> wanted;
    std::vector<const Object*> owners;
    for (const auto& object : objects) moved_meshes[object.mesh] = moved_meshes[object.mesh] || object.moves;
    // Into the picture, or into one of the sun's maps.
    const auto draw_object = [&](const Object& object, ID3D11DepthStencilView* sun_map) {
      const Constants constants = matrix_of(object);
      ID3D11Buffer* const matrix = (one_buffer ? shared_matrix.Get() : object.matrix.Get());
      if (one_buffer) {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(matrix, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) std::exit(2);
        std::memcpy(mapped.pData, &constants, sizeof(constants));
        context->Unmap(matrix, 0);
      } else {
        context->UpdateSubresource(matrix, 0, nullptr, &constants, 0, 0);
      }
      size_t vertex_shader = (object.shader == RIGID && object.moves) ? static_cast<size_t>(RIGID_MOVING) : object.shader;
      if (sun_map != nullptr) {
        vertex_shader = (object.shader == SKINNED) ? SKINNED_SHADOW : RIGID_SHADOW;
      }
      const UINT stride = STRIDE;
      const UINT offset = object.mesh * CORNERS * STRIDE;
      context->IASetInputLayout(layout.Get());
      context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &stride, &offset);
      context->IASetIndexBuffer(index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex_shaders[vertex_shader].Get(), nullptr, 0);
      context->PSSetShader((sun_map != nullptr) ? nullptr : pixel_shader.Get(), nullptr, 0);
      const std::array<ID3D11Buffer*, 5> constant_buffers = {batch_buffer.Get(), matrix, frame_buffer.Get(), nullptr, bone_buffer.Get()};
      context->VSSetConstantBuffers(0, 5, constant_buffers.data());
      std::array<ID3D11RenderTargetView*, 4> targets = {target_views[0].Get(), target_views[1].Get(), target_views[2].Get(),
                                                        object.moves ? target_views[3].Get() : nullptr};
      if (sun_map != nullptr) {
        targets = {};
      }
      context->OMSetRenderTargets(4, targets.data(), (sun_map != nullptr) ? sun_map : depth_view.Get());
      core::SceneShader shader = {.hash = hashes[vertex_shader]};
      if (host.scene_draw(context, &shader)) {
        action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list, .arguments = {.index_count = CORNERS, .instance_count = 1}};
        core::internal::Capture(command, shader);
      }
    };
    const auto world_corners = [&](const Object& object, UINT triangle) {
      const Constants constants = matrix_of(object);
      TestScene::Triangle corners;
      for (UINT corner = 0; corner < 3; ++corner) {
        const UINT index = (triangle * 3) + corner;
        auto local = Corner(object.mesh, index);
        if (object.shader == WAVING) local[2] += batch[3][0] * local[0] * batch[1][2];
        for (size_t axis = 0; axis < 3 && object.shader == SKINNED; ++axis) local[axis] += bones[index % 2][axis];
        for (size_t axis = 0; axis < 3; ++axis) {
          const auto& row = constants.world[axis];
          corners[corner][axis] = (row[0] * local[0]) + (row[1] * local[1]) + (row[2] * local[2]) + row[3];
        }
      }
      return corners;
    };
    for (const auto& object : objects) {
      if (!object.drawn) continue;
      draw_object(object, nullptr);
      for (UINT triangle = 0; triangle < TRIANGLES; ++triangle) {
        wanted.push_back(world_corners(object, triangle));
        owners.push_back(&object);
      }
    }
    for (const auto& map : sun_maps) {
      for (const auto& caster : casters) draw_object(caster, map.Get());
    }
    traced_all = core::Trace(context, nullptr, camera) && traced_all;
    std::vector<TestScene::Triangle> scene = test_scene.moving;
    for (const auto& [key, mesh] : test_scene.still) {
      if (mesh.drawn + 300 >= test_scene.frame) scene.insert(scene.end(), mesh.triangles.begin(), mesh.triangles.end());
    }
    const auto same = [](const TestScene::Triangle& left, const TestScene::Triangle& right) {
      for (size_t corner = 0; corner < 3; ++corner) {
        for (size_t axis = 0; axis < 3; ++axis) {
          if (!(std::abs(left[corner][axis] - right[corner][axis]) < 0.005f)) return false;
        }
      }
      return true;
    };
    Counts counts;
    missing_names.clear();
    for (size_t index = 0; index < wanted.size(); ++index) {
      const auto found = std::ranges::find_if(scene, [&](const TestScene::Triangle& triangle) { return same(triangle, wanted[index]); });
      if (found != scene.end()) {
        *found = scene.back();
        scene.pop_back();
        continue;
      }
      const Object& owner = *owners[index];
      const bool still_copy = one_buffer && owner.shader == RIGID && !moved_meshes[owner.mesh]
                              && std::ranges::any_of(objects, [&](const Object& other) { return &other < &owner && other.drawn && other.mesh == owner.mesh; });
      if (still_copy) {
        ++counts.still_copies;
      } else {
        ++counts.missing;
      }
      if (missing_names.find(owner.name) == std::string::npos) missing_names += std::string(missing_names.empty() ? "" : ", ") + owner.name;
    }
    for (const auto& caster : casters) {
      if (caster.place[1] > eye[1]) continue;  // in the view: the picture's draw has it
      for (UINT triangle = 0; triangle < TRIANGLES; ++triangle) {
        const auto corners = world_corners(caster, triangle);
        const size_t copies = std::erase_if(scene, [&](const TestScene::Triangle& other) { return same(other, corners); });
        if (copies == 0) {
          ++counts.casters;
        } else if (copies > sun_maps.size()) {
          ++counts.extra;
        }
        if (copies == 0 && missing_names.find(caster.name) == std::string::npos) missing_names += std::string(missing_names.empty() ? "" : ", ") + caster.name;
      }
    }
    counts.extra += static_cast<uint32_t>(scene.size());
    context->ClearState();
    rays::Update(settings);
    return counts;
  };
  // `count` frames; their worst counts, and the first one's extra apart.
  const auto frames = [&](const char* what, uint32_t count, uint32_t first_may_double, const auto& move) {
    Counts worst;
    uint32_t first_extra = 0;
    std::string names;
    for (uint32_t index = 0; index < count; ++index) {
      move();
      const Counts counts = frame();
      if (counts.missing + counts.still_copies + counts.casters > worst.missing + worst.still_copies + worst.casters) names = missing_names;
      worst.missing = std::max(worst.missing, counts.missing);
      worst.still_copies = std::max(worst.still_copies, counts.still_copies);
      worst.casters = std::max(worst.casters, counts.casters);
      if (index == 0) {
        first_extra = counts.extra;
      } else {
        worst.extra = std::max(worst.extra, counts.extra);
      }
    }
    std::printf("%-58s missing %3u (TOLD: still copies %2u), casters missing %2u, extra %3u (first frame %u)%s%s\n", what, worst.missing, worst.still_copies, worst.casters, worst.extra, first_extra, names.empty() ? "" : "; missing: ", names.c_str());
    CHECK(worst.missing == 0);  // A
    CHECK(worst.casters == 0);  // F
    CHECK(worst.extra == 0);    // B
    CHECK(first_extra <= first_may_double);
  };
  const auto step = [](Object* object, float speed) {
    object->moves = true;
    object->place[0] += speed;
    object->turn += 0.05f;
  };
  auto& crate = objects[2];
  auto& cart = objects[3];
  auto& door = objects[4];
  auto& soldier = objects[6];
  auto& second_soldier = objects[10];
  auto& second_cart = objects[11];
  frames("two carts and two soldiers move, the rest stands", 5, 0, [&] {
    step(&cart, 0.3f);
    step(&second_cart, 0.2f);
    step(&soldier, 0.1f);
    step(&second_soldier, 0.1f);
  });
  const uint32_t captured_once = test_scene.still_captures;
  std::printf("still captures so far %u (column, %s, door, wall)\n", captured_once, one_buffer ? "one crate" : "two crates");
  CHECK(captured_once == (one_buffer ? 4u : 5u));  // C
  frames("the crate is pushed, the door opens", 6, TRIANGLES * 3, [&] {
    step(&cart, 0.3f);
    step(&second_cart, 0.2f);
    step(&crate, 0.2f);
    step(&door, 0.f);
  });
  frames("the carts, the crate, the door and the soldiers stopped", 6, 0, [&] {
    for (auto* object : {&cart, &second_cart, &crate, &door, &soldier, &second_soldier}) object->moves = false;
  });
  frames("the door again", 4, 0, [&] { step(&door, 0.f); });
  door.moves = false;
  frames("and stopped", 4, 0, [] {});
  CHECK(test_scene.still_captures == captured_once);  // C: the column and the wall still their first ones
  // D: as if RELEASE_FRAMES had gone by since.
  {
    const std::unique_lock lock(rays::internal::state.mutex);
    rays::internal::state.frame += core::internal::RELEASE_FRAMES + 1;
  }
  rays::Update(settings);
  moved_meshes = {};
  frames("a minute later", 5, 0, [] {});
  const uint32_t still_again = test_scene.still_captures - captured_once;
  frame();
  std::printf("captured as still ones again: %u (crates, carts, door); triangles captured a frame after: %zu (two flags, two soldiers)\n", still_again,
              test_scene.moving.size());
  CHECK(still_again == (one_buffer ? 3u : 5u));
  CHECK(test_scene.moving.size() == size_t{4 * TRIANGLES});
  CHECK(traced_all);

  // Told: a second object with a mesh of which one was captured alone.
  objects[8].drawn = true;
  frame();
  const Counts late = frame();
  std::printf("TOLD: a second wall of one mesh comes into view: %u triangles missing from the rays (%s)\n", late.missing + late.still_copies, missing_names.c_str());

  // F.
  casters = {
      {.name = "a crate in the view", .mesh = 1, .shader = RIGID, .place = objects[1].place},
      {.name = "a crate behind the camera", .mesh = 1, .shader = RIGID, .place = {-3.f, -45.f, 0.f}},
      {.name = "a second crate behind it", .mesh = 1, .shader = RIGID, .place = {3.f, -50.f, 0.f}},
      {.name = "a soldier in the view", .mesh = 5, .shader = SKINNED, .place = soldier.place, .turn = soldier.turn},
      {.name = "a soldier behind the camera", .mesh = 5, .shader = SKINNED, .place = {0.f, -45.f, 0.f}},
      {.name = "a second soldier behind it", .mesh = 5, .shader = SKINNED, .place = {6.f, -50.f, 0.f}},
  };
  for (auto& caster : casters) {
    const Constants constants = matrix_of(caster);
    caster.matrix = make_buffer(&constants, sizeof(constants), D3D11_BIND_CONSTANT_BUFFER);
  }
  objects[8].drawn = false;  // the told wall
  settings.casters_out_of_view = true;
  rays::Update(settings);
  frames("casters behind the camera", 4, 0, [] {});
  for (auto& object : objects) object.drawn = object.drawn && object.shader == RIGID;
  frames("the same, only known still things in the picture", 4, 0, [] {});

#ifndef MOVERS_BASE
  if (game_files.size() > 1) {
    // E.
    std::ifstream list(game_files[1]);
    std::map<std::string, bool> expected;
    std::string hash;
    int reads = 0;
    while (list >> hash >> reads) expected[hash] = reads != 0;
    uint32_t checked = 0;
    uint32_t waves = 0;
    uint32_t wrong = 0;
    uint32_t named = 0;
    for (const auto& entry : std::filesystem::directory_iterator(game_files[0])) {
      const std::string name = entry.path().filename().string();
      if (name.find(".vs_") == std::string::npos || entry.path().extension() != ".cso") continue;
      const auto found = expected.find(name.substr(2, 8));
      if (found == expected.end()) continue;
      std::ifstream file(entry.path(), std::ios::binary);
      const std::vector<char> code = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
      const std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(code.data()), code.size());
      const bool waving = rays::internal::WavingVertexShader(bytes);
      ++checked;
      waves += waving ? 1 : 0;
      wrong += (waving != found->second) ? 1 : 0;
      named += (std::string_view(code.data(), code.size()).find("_WaveInfoX") != std::string_view::npos || std::string_view(code.data(), code.size()).find("BendInfo") != std::string_view::npos
                || std::string_view(code.data(), code.size()).find("g_VS_AnimGenParams") != std::string_view::npos) ? 1 : 0;
    }
    std::printf("the game's dumped vertex shaders: %u, waving %u, not as the disassembly says %u; CONTROL, the names alone: %u\n", checked, waves, wrong, named);
    CHECK(checked > 100 && waves > 10);
    CHECK(wrong == 0);
    CHECK(named > waves);
  }
#endif
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
