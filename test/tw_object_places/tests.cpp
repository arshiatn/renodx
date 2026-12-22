/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Two copies of one mesh told apart by where they stand (src/games/twattila/object_places.hpp, Host::object_engine): rt_core.hpp's own
// Capture and Trace on the graphics card over a small scene drawn the way each engine draws:
//   cry_own     CryEngine, a constant buffer an object, written when it moves;
//   cry_one     one buffer written again for every draw, the place counted from the camera;
//   cry_pool    the same from eight buffers in turn;
//   ue_421      Unreal 4.21: an object's constants from a pool of buffers, written once and when it moves;
//   ue_423      Unreal 4.23: the objects' rows in one structured buffer, their numbers in a dynamic vertex stream, a compute shader
//               that writes the changed rows;
//   ue_joined   the same, one draw for all objects of a mesh;
//   ue_static   ue_423 with a stream that isn't dynamic (what the claim about it says).
// The helper is a stand-in with its rules (tw_rays_stand_in.hpp). Judged each frame, the triangles in the rays' scene against those drawn
// (corners within 5 mm):
//   A  every drawn triangle is in the scene;
//   B  nothing else is, but objects not drawn now where they were drawn last (a removed one's are told);
//   C  a mesh is captured once: none in a frame where only the camera, the draws' order, the drawn set or an object's place changes, or
//      another object of a known mesh comes into view;
//   F  fence pieces swapping in and out of view: none that stands is lost; with Remix's distance from rest some are;
//   G  a new scene's still triangles a frame within the budget and one mesh, all in soon after;
//   H  told: the CPU's cost a constant buffer write and a still draw;
//   I  what is captured every frame (two soldiers, two flags of one mesh each) and what only the shadow maps draw (casters behind the
//      camera, CryEngine's styles): every object in once, however many of its mesh there are, in however many passes and maps it is drawn.
// Built with PLACES_BASE against a tree without Host::object_engine (run.ps1 -Base) the faults themselves are judged: a copy that comes
// into view after its mesh was captured alone is missing whole, as the second soldier, flag and caster where one buffer holds every
// object's matrix (Ryse's own way); the copy is missing in every style but the two whose number stream is dynamic (each
// of their draws is captured in every frame); what moved is left at its old place.
// Faults to plant (run.ps1 -Tree; each must FAIL): a place not compared (A), the other constants not compared (A), a mesh's build rows
// not written (A), an object's place out of the key of what is captured every frame (I), a new copy never takes a gone one's place (B), a mesh's end not told (B), an older read-back's rows over newer (A).
// tests.exe [marked]: marked: the draws of a thing that moves are marked dynamic, as a host with a rule of its own does.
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
#include <map>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "../tw_rays_stand_in.hpp"
#include "src/games/twwarhammer3/rt_outside_view_gs.h"

#define Prepare PrepareForTest
#define TraceScene TraceSceneForTest
#include "src/games/twattila/rt_core.hpp"
#undef TraceScene
#undef Prepare

#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;
using twattila::dlaa_bridge::test_scene;
using twattila::dlaa_bridge::TestScene;
using Vector = std::array<float, 3>;
using Matrix = std::array<float, 16>;  // rows

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#ifdef PLACES_BASE
#define CHECK_FIX(x) do { } while (false)
#define CHECK_BASE(x) CHECK(x)
#else
#define CHECK_FIX(x) CHECK(x)
#define CHECK_BASE(x) do { } while (false)
namespace places = twattila::object_places;
#endif

extern "C" __declspec(dllexport) const char* const NAME = "Object places test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, reshade::api::effect_runtime*, const char*, const char*, char*, size_t*) { return false; }

namespace {

enum Style { CRY_OWN, CRY_ONE, CRY_POOL, UE_421, UE_423, UE_JOINED, UE_STATIC, STYLES };
constexpr std::array<const char*, STYLES> NAMES = {"cry_own", "cry_one", "cry_pool", "ue_421", "ue_423", "ue_joined", "ue_static"};
constexpr UINT TARGET_SIZE = 64;
constexpr UINT SHADOW_SIZE = 128;
constexpr UINT SHADOW_MAPS = 4;
constexpr UINT TRIANGLES = 6;
constexpr UINT CORNERS = TRIANGLES * 3;
constexpr UINT MESHES = 8;
constexpr UINT OBJECT_ROWS = 35;
constexpr UINT MAX_OBJECTS = 4096;

constexpr const char* SHADERS = R"(
cbuffer PER_INSTANCE : register(b1) { float4 ObjWorldMatrix[3]; float4 BendInfo; }
cbuffer PER_FRAME : register(b2) { float4 g_VS_ViewProjMatr[4]; float4 before[2]; float4 g_VS_WorldViewPos; float4 between[3]; float4 g_VS_ViewProjZeroMatr[4]; }
float4 cry(float3 position : POSITION) : SV_Position {
  const float4 local = float4(position.xy, position.z + BendInfo.x, 1.f);
  const float4 world = float4(dot(ObjWorldMatrix[0], local), dot(ObjWorldMatrix[1], local), dot(ObjWorldMatrix[2], local), 1.f);
  return float4(dot(g_VS_ViewProjMatr[0], world), dot(g_VS_ViewProjMatr[1], world), dot(g_VS_ViewProjMatr[2], world), dot(g_VS_ViewProjMatr[3], world));
}
float4 cry_shadow(float3 position : POSITION, out float depth : TEXCOORD0) : SV_Position { const float4 clip = cry(position); depth = clip.w; return clip; }
struct Moving { float4 clip : SV_Position; float4 motion : TEXCOORD0; };
Moving cry_moving(float3 position : POSITION) { const Moving moving = {cry(position), g_VS_ViewProjMatr[0]}; return moving; }
float4 cry_near(float3 position : POSITION) : SV_Position {
  const float4 local = float4(position.xy, position.z + BendInfo.x, 1.f);
  const float4 world = float4(dot(ObjWorldMatrix[0], local), dot(ObjWorldMatrix[1], local), dot(ObjWorldMatrix[2], local), 1.f);
  return float4(dot(g_VS_ViewProjZeroMatr[0], world), dot(g_VS_ViewProjZeroMatr[1], world), dot(g_VS_ViewProjZeroMatr[2], world), dot(g_VS_ViewProjZeroMatr[3], world));
}
Moving cry_near_moving(float3 position : POSITION) { const Moving moving = {cry_near(position), g_VS_ViewProjZeroMatr[0]}; return moving; }
cbuffer View : register(b0) { float4 view[137]; }
cbuffer Primitive : register(b1) { float4 primitive[35]; }
cbuffer Loose : register(b2) { float4 loose[8]; }
StructuredBuffer<float4> objects : register(t0);
float4 Clip(float3 seen) { return seen.x * view[0] + seen.y * view[1] + seen.z * view[2] + view[3]; }
float4 ue(float3 position : ATTRIBUTE0) : SV_Position {
  position += loose[5].xyz;
  return Clip((position.x * primitive[0].xyz + position.y * primitive[1].xyz + position.z * primitive[2].xyz) + (primitive[3].xyz + view[62].xyz));
}
float4 ue_scene(float3 position : ATTRIBUTE0, uint number : ATTRIBUTE13) : SV_Position {
  const uint first = number * 35;
  position += loose[5].xyz;
  return Clip((position.x * objects[first].xyz + position.y * objects[first + 1].xyz + position.z * objects[first + 2].xyz) + (objects[first + 3].xyz + view[62].xyz));
}
Buffer<float4> changed_rows : register(t0);
Buffer<uint> changed_numbers : register(t1);
RWStructuredBuffer<float4> written : register(u0);
cbuffer Scatter : register(b0) { uint4 unused; uint4 counts; }
[numthreads(64, 1, 1)] void scatter(uint3 id : SV_DispatchThreadID) { if (id.x < counts.w) written[changed_numbers[id.x]] = changed_rows[id.x]; }
float4 pixel() : SV_Target { return 1.f; }
// Total War's rigid draws: the object's rows in a second stream, one an instance.
float3 Stood(float3 position, float4 rows[3]) { return float3(dot(rows[0], float4(position, 1.f)), dot(rows[1], float4(position, 1.f)), dot(rows[2], float4(position, 1.f))); }
float4 tw(float3 position : POSITION, float4 rows[3] : ROW) : SV_Position { return Clip(Stood(position, rows)); }
void tw_capture(float3 position : POSITION, float4 rows[3] : ROW, out float4 clip : SV_Position, out float4 world : TEXCOORD0) {
  clip = 0.f;
  world = float4(Stood(position, rows), 1.f);
}
void tw_rows(float3 position : POSITION, float4 rows[3] : ROW, out float4 clip : SV_Position, out float4 placed[4] : TEXCOORD0) {
  clip = 0.f;
  placed[0] = rows[0];
  placed[1] = rows[1];
  placed[2] = rows[2];
  placed[3] = float4(position, 1.f);
}
)";

struct Object {
  const char* name = "";
  UINT mesh = 0;
  Vector place = {};
  float turn = 0.f;
  float scale = 1.f;
  float bend = 0.f;     // Unreal's loose constants, CryEngine's BendInfo: a shift along z, metres
  bool drawn = true;
  bool exists = true;
  bool moves = false;
  bool every_frame = false;  // the host has it captured every frame (skinned, waving)
  bool casts = false;        // drawn into every shadow map (CryEngine's styles); not `drawn`: there alone
  UINT shadow_mesh = UINT32_MAX;  // the mesh its shadow is drawn with: another level of detail
  UINT material = 0;              // its pixel shader's constants: 1 or 2 (0: none), the scale of its mask's UV
  bool shadow_alone = false;      // not `drawn` for so long that the rays have that mesh whole
  int passes = 1;
  bool written = false;  // its constants as they are now
  ComPtr<ID3D11Buffer> constants;
  uint32_t number = UINT32_MAX;
  // Where it was drawn last.
  std::vector<TestScene::Triangle> last;
};

Vector Corner(UINT mesh, UINT corner) {
  const float at = static_cast<float>((mesh * CORNERS) + corner);
  return {std::sin(at * 1.7f) * 0.8f, std::cos(at * 2.3f) * 0.8f, 0.2f + (0.7f * std::abs(std::sin(at * 0.9f)))};
}

// rows x column vectors: a view 60 degrees wide from `eye`, turned by `yaw` about z (up).
Matrix ViewProjection(const Vector& eye, float yaw) {
  constexpr float FOCAL = 1.7320508f;
  constexpr float NEAR_PLANE = 0.25f;
  constexpr float FAR_PLANE = 4000.f;
  constexpr float DEPTH_SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  const float c = std::cos(yaw);
  const float s = std::sin(yaw);
  const Vector right = {c, s, 0.f};
  const Vector forward = {-s, c, 0.f};
  const auto along = [&](const Vector& axis) { return -((axis[0] * eye[0]) + (axis[1] * eye[1]) + (axis[2] * eye[2])); };
  return {FOCAL * right[0], FOCAL * right[1], 0.f, FOCAL * along(right),
          0.f, 0.f, FOCAL, -FOCAL * eye[2],
          DEPTH_SCALE * forward[0], DEPTH_SCALE * forward[1], 0.f, (DEPTH_SCALE * along(forward)) - (NEAR_PLANE * DEPTH_SCALE),
          forward[0], forward[1], 0.f, along(forward)};
}

Matrix Inverse(const Matrix& matrix) {
  std::array<std::array<double, 8>, 4> rows = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) rows[row][column] = matrix[(row * 4) + column];
    rows[row][row + 4] = 1.0;
  }
  for (size_t column = 0; column < 4; ++column) {
    size_t pivot = column;
    for (size_t row = column + 1; row < 4; ++row) pivot = std::abs(rows[row][column]) > std::abs(rows[pivot][column]) ? row : pivot;
    std::swap(rows[column], rows[pivot]);
    const double scale = rows[column][column];
    for (double& value : rows[column]) value /= scale;
    for (size_t row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = rows[row][column];
      for (size_t at = 0; at < 8; ++at) rows[row][at] -= factor * rows[column][at];
    }
  }
  Matrix inverse;
  for (size_t at = 0; at < 16; ++at) inverse[at] = static_cast<float>(rows[at / 4][(at % 4) + 4]);
  return inverse;
}

struct Counts {
  uint32_t missing = 0;
  uint32_t extra = 0;
  uint32_t still = 0;    // captures
  uint32_t moving = 0;   // triangles
};

// The rows of Total War's rigid objects: in a stream each draw is placed from (Attila, Thrones, Warhammer III), a dynamic one each draw is
// captured every frame with (Rome II's branches, Warhammer I and II, Troy, Pharaoh), one that isn't dynamic (no game's by its logs).
enum Streams { STREAM_PLACED, STREAM_DYNAMIC, STREAM_STILL, STREAMS };
constexpr std::array<const char*, STREAMS> STREAM_NAMES = {"placed from its stream", "a dynamic stream", "a stream that stays"};

// The game: its device, its buffers with the events ReShade gives for them, a frame drawn in one of the styles.
class Game {
 public:
  bool Start() {
    if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device_.native.GetAddressOf(), nullptr,
                                 cmd_list_.native.GetAddressOf()))) {
      return false;
    }
    cmd_list_.owner = &device_;
    context_ = cmd_list_.native.Get();
    auto& bridge = twattila::dlaa_bridge::bridge;
    bridge.ray_tracing = true;
    bridge.width = TARGET_SIZE;
    bridge.height = TARGET_SIZE;
    bridge.rt_vertices.texture = Texture(twattila::dlaa_bridge::RT_TRANSFER_WIDTH, 1024, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    device_.native->CreateUnorderedAccessView(bridge.rt_vertices.texture.Get(), nullptr, bridge.rt_vertices.uav.GetAddressOf());
    device_.native->CreateRenderTargetView(Texture(TARGET_SIZE, TARGET_SIZE, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET).Get(), nullptr, target_.GetAddressOf());
    device_.native->CreateDepthStencilView(Texture(TARGET_SIZE, TARGET_SIZE, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL).Get(), nullptr, depth_.GetAddressOf());
    return true;
  }

  // A new scene drawn in `style`.
  void Begin(Style style, bool marked) {
    style_ = style;
    marked_ = marked;
    camera_ = {};
    objects.clear();
    order.clear();
    pool_.clear();
    numbered_.clear();
    changed_.clear();
    core::Host host = {
        .render_size = [] { return std::array<UINT, 2>{TARGET_SIZE, TARGET_SIZE}; },
        .capture_camera = [](ID3D11DeviceContext*, core::Camera* found) {
          *found = camera_;
          return true;
        },
        .scene_draw = [](ID3D11DeviceContext*, core::SceneShader*) { return true; },
        .cascade_view_slot = 2,
        .cascade_view_row = 0,
        .cascade_target = [](const D3D11_TEXTURE2D_DESC& desc) { return desc.Width == SHADOW_SIZE; },
    };
    unreal_ = style >= UE_421;
    scene_buffer_ = style >= UE_423;
#ifndef PLACES_BASE
    static constexpr places::Engine TEST_SCATTER = {.metres = 0.01f, .other_constants = true, .scatter_shader = 1};
    host.object_engine = (scene_buffer_ ? &TEST_SCATTER : (unreal_ ? &places::UNREAL_4_21 : &places::CRYENGINE));
#endif
    core::InstallReplayedScene(host);
    core::internal::cascade_captures = true;
    Forget();
    const std::string entry = (scene_buffer_ ? "ue_scene" : (unreal_ ? "ue" : (style == CRY_OWN ? "cry" : "cry_near")));
    for (size_t moving = 0; moving < vertex_shaders_.size(); ++moving) {
      vertex_code_ = Compile((entry + ((moving != 0 && !unreal_) ? "_moving" : "")).c_str(), "vs_5_0");
      device_.native->CreateVertexShader(vertex_code_->GetBufferPointer(), vertex_code_->GetBufferSize(), nullptr, vertex_shaders_[moving].ReleaseAndGetAddressOf());
      hashes_[moving] = renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(vertex_code_->GetBufferPointer()), vertex_code_->GetBufferSize());
      Created(vertex_code_.Get(), reshade::api::pipeline_subobject_type::vertex_shader, vertex_shaders_[moving].Get());
    }
    const auto shadow_code = Compile("cry_shadow", "vs_5_0");
    device_.native->CreateVertexShader(shadow_code->GetBufferPointer(), shadow_code->GetBufferSize(), nullptr, shadow_shader_.ReleaseAndGetAddressOf());
    shadow_hash_ = renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(shadow_code->GetBufferPointer()), shadow_code->GetBufferSize());
    Created(shadow_code.Get(), reshade::api::pipeline_subobject_type::vertex_shader, shadow_shader_.Get());
    for (auto& map : shadow_maps_) {
      device_.native->CreateDepthStencilView(Texture(SHADOW_SIZE, SHADOW_SIZE, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL).Get(), nullptr, map.ReleaseAndGetAddressOf());
    }
    const auto pixel_code = Compile("pixel", "ps_5_0");
    device_.native->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, pixel_shader_.ReleaseAndGetAddressOf());
    const auto compute_code = Compile("scatter", "cs_5_0");
    device_.native->CreateComputeShader(compute_code->GetBufferPointer(), compute_code->GetBufferSize(), nullptr, scatter_.ReleaseAndGetAddressOf());
    layout_.Reset();
    MakeLayout();
    // CryEngine: one large vertex buffer, a mesh at its offset; Unreal: a buffer a mesh.
    const float unit = (unreal_ ? 100.f : 1.f);
    std::vector<Vector> corners;
    vertex_buffers_.clear();
    for (UINT mesh = 0; mesh < MESHES; ++mesh) {
      for (UINT corner = 0; corner < CORNERS; ++corner) {
        Vector position = Corner(mesh, corner);
        for (float& value : position) value *= unit;
        corners.push_back(position);
      }
      if (unreal_) vertex_buffers_.push_back(Buffer(corners.data() + (size_t{mesh} * CORNERS), CORNERS * 12, D3D11_BIND_VERTEX_BUFFER));
    }
    if (!unreal_) vertex_buffers_.push_back(Buffer(corners.data(), corners.size() * 12, D3D11_BIND_VERTEX_BUFFER));
    std::vector<uint16_t> indices(CORNERS);
    std::iota(indices.begin(), indices.end(), uint16_t{0});
    index_buffer_ = Buffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
    view_ = Dynamic((unreal_ ? 4096 : 256), D3D11_BIND_CONSTANT_BUFFER);
    light_view_ = Dynamic(256, D3D11_BIND_CONSTANT_BUFFER);
    loose_ = Loose(4096);
    for (auto& buffer : turn_buffers_) buffer = Dynamic(256, D3D11_BIND_CONSTANT_BUFFER);
    for (size_t material = 0; material < materials_.size(); ++material) {
      materials_[material] = Dynamic(256, D3D11_BIND_CONSTANT_BUFFER);
      WriteMaterial(material + 1, static_cast<float>(material + 1));
    }
    const D3D11_BUFFER_DESC scene_desc = {.ByteWidth = MAX_OBJECTS * OBJECT_ROWS * 16, .Usage = D3D11_USAGE_DEFAULT,
                                          .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
                                          .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
    device_.native->CreateBuffer(&scene_desc, nullptr, scene_objects_.ReleaseAndGetAddressOf());
    device_.native->CreateShaderResourceView(scene_objects_.Get(), nullptr, scene_view_.ReleaseAndGetAddressOf());
    device_.native->CreateUnorderedAccessView(scene_objects_.Get(), nullptr, scene_output_.ReleaseAndGetAddressOf());
    upload_rows_ = Dynamic(MAX_OBJECTS * OBJECT_ROWS * 16, D3D11_BIND_SHADER_RESOURCE);
    upload_numbers_ = Dynamic(MAX_OBJECTS * OBJECT_ROWS * 4, D3D11_BIND_SHADER_RESOURCE);
    D3D11_SHADER_RESOURCE_VIEW_DESC typed = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER,
                                             .Buffer = {.NumElements = MAX_OBJECTS * OBJECT_ROWS}};
    device_.native->CreateShaderResourceView(upload_rows_.Get(), &typed, upload_views_[0].ReleaseAndGetAddressOf());
    typed.Format = DXGI_FORMAT_R32_UINT;
    device_.native->CreateShaderResourceView(upload_numbers_.Get(), &typed, upload_views_[1].ReleaseAndGetAddressOf());
    for (auto& buffer : number_streams_) {
      buffer = (style == UE_STATIC) ? Loose(MAX_OBJECTS * 4, D3D11_BIND_VERTEX_BUFFER) : Dynamic(MAX_OBJECTS * 4, D3D11_BIND_VERTEX_BUFFER);
    }
    core::Update(SETTINGS);
  }

  size_t Add(Object object) {
    objects.push_back(std::move(object));
    order.push_back(objects.size() - 1);
    return objects.size() - 1;
  }

  // Gone from the game: its buffer back to the pool, its number the last object's.
  void Remove(size_t index) {
    Object& object = objects[index];
    object.exists = false;
    object.drawn = false;
    if (object.constants) pool_.push_back(std::move(object.constants));
    if (object.number != UINT32_MAX) {
      const size_t last = numbered_.back();
      numbered_[object.number] = last;
      numbered_.pop_back();
      if (last != index) {
        objects[last].number = object.number;
        changed_.push_back(last);
      }
      object.number = UINT32_MAX;
    }
  }

  void WriteMaterial(size_t material, float scale) {
    const std::array<float, 4> values = {scale, scale, 0.f, 0.f};
    Write(materials_[material - 1].Get(), values.data(), sizeof(values));
  }

  void Bend(size_t index, float by) {
    objects[index].bend += by;
    objects[index].written = objects[index].written && unreal_;
  }

  void Move(size_t index, const Vector& by, float turn) {
    Object& object = objects[index];
    for (size_t axis = 0; axis < 3; ++axis) object.place[axis] += by[axis];
    object.turn += turn;
    object.moves = true;
    object.written = false;
  }

  // Every object drawn, the trace, the present; judged with `judge`.
  // The rays know nothing any more.
  static void Forget() {
    {
      const std::unique_lock lock(core::internal::runtime.mutex);
      core::internal::ForgetScene();
    }
    test_scene = {.read = true};
  }

  // Whether the last frame's rays have object `index` whole, with its own mesh or its shadow's.
  [[nodiscard]] bool Holds(size_t index, bool shadow) const {
    std::vector<TestScene::Triangle> scene = twattila::dlaa_bridge::SceneTriangles();
    return std::ranges::all_of(Triangles(objects[index], shadow), [&](const TestScene::Triangle& triangle) { return Take(&scene, triangle); });
  }

  Counts Frame(bool judge = true) {
    const Matrix full = ViewProjection(eye, yaw);
    const Matrix zero = ViewProjection({}, yaw);
    camera_ = {.view_projection = full, .inverse_view_projection = Inverse(full), .position = eye};
    if (unreal_) {
      // Its rows are the columns of ours, for centimetres, the translation before them (row 62).
      std::array<std::array<float, 4>, 137> view = {};
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) view[column][row] = zero[(row * 4) + column] * (column < 3 ? 0.01f : 1.f);
      }
      for (size_t axis = 0; axis < 3; ++axis) view[62][axis] = -eye[axis] * 100.f;
      Write(view_.Get(), view.data(), sizeof(view));
    } else {
      std::array<std::array<float, 4>, 14> frame = {};
      std::memcpy(frame[0].data(), full.data(), 64);
      std::copy_n(eye.begin(), 3, frame[6].begin());
      std::memcpy(frame[10].data(), zero.data(), 64);
      Write(view_.Get(), frame.data(), sizeof(frame));
    }
    if (scene_buffer_) WriteSceneRows();
    std::vector<size_t> draws;
    for (const size_t index : order) {
      if (objects[index].exists && objects[index].drawn) draws.push_back(index);
    }
    if (style_ == UE_JOINED) std::ranges::stable_sort(draws, {}, [&](size_t index) { return std::pair{objects[index].mesh, objects[index].bend}; });
    if (scene_buffer_) {
      std::vector<uint32_t> numbers;
      for (const size_t index : draws) numbers.push_back(objects[index].number);
      number_stream_ = number_streams_[frame_ % number_streams_.size()].Get();
      Write(number_stream_, numbers.data(), numbers.size() * 4);
    }
    context_->IASetInputLayout(layout_.Get());
    context_->IASetIndexBuffer(index_buffer_.Get(), DXGI_FORMAT_R16_UINT, 0);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
    context_->OMSetRenderTargets(1, target_.GetAddressOf(), depth_.Get());
    std::vector<TestScene::Triangle> wanted;
    std::vector<size_t> owners;
    LARGE_INTEGER began = {};
    LARGE_INTEGER ended = {};
    capture_ticks = 0;
    for (size_t at = 0; at < draws.size();) {
      size_t joined = 1;
      const auto same = [&](const Object& other) { return other.mesh == objects[draws[at]].mesh && other.bend == objects[draws[at]].bend; };
      while (style_ == UE_JOINED && at + joined < draws.size() && same(objects[draws[at + joined]])) ++joined;
      Object& object = objects[draws[at]];
      Bind(&object, at);
      action::CommandContext<action::DrawIndexedArguments> command = {
          .cmd_list = &cmd_list_, .arguments = {.index_count = CORNERS, .instance_count = static_cast<uint32_t>(joined)}};
      const size_t moving = (object.moves ? 1 : 0);
      context_->VSSetShader(vertex_shaders_[moving].Get(), nullptr, 0);
      core::SceneShader shader = {.hash = hashes_[moving]};
      shader.dynamic = object.every_frame || (marked_ && object.moves);
      shader.every_draw = every_draw && shader.dynamic;
      if (object.material != 0) {
        shader.uv_scale_slot = 3;
        context_->PSSetConstantBuffers(3, 1, materials_[object.material - 1].GetAddressOf());
      }
      QueryPerformanceCounter(&began);
      for (int pass = 0; pass < object.passes; ++pass) core::internal::Capture(command, shader);
      QueryPerformanceCounter(&ended);
      capture_ticks += ended.QuadPart - began.QuadPart;
      for (size_t instance = 0; judge && instance < joined; ++instance) {
        Object& one = objects[draws[at + instance]];
        one.last = Triangles(one);
        wanted.insert(wanted.end(), one.last.begin(), one.last.end());
        owners.insert(owners.end(), one.last.size(), draws[at + instance]);
      }
      at += joined;
    }
    if (!unreal_) DrawShadows(judge, &wanted, &owners);
    QueryPerformanceCounter(&began);
    CHECK(core::Trace(context_, nullptr, camera_));
    QueryPerformanceCounter(&ended);
    trace_ticks = ended.QuadPart - began.QuadPart;
    Counts counts = {.still = test_scene.still_captures, .moving = test_scene.moving_triangles};
    if (judge) Judge(wanted, owners, &counts);
    for (Object& object : objects) object.moves = false;
    context_->ClearState();
    core::Update(SETTINGS);
    ++frame_;
    return counts;
  }

  // Total War's rigid draws (`Streams`), in world space: the scene shader's table and its shaders.
  void BeginStreams(Streams form) {
    streams_ = form;
    camera_ = {};
    objects.clear();
    order.clear();
    const auto game_code = Compile("tw", "vs_5_0");
    stream_code_ = {Compile("tw_capture", "vs_5_0"), Compile("tw_rows", "vs_5_0")};
    device_.native->CreateVertexShader(game_code->GetBufferPointer(), game_code->GetBufferSize(), nullptr, vertex_shaders_[0].ReleaseAndGetAddressOf());
    const auto span_of = [](ID3DBlob* blob) { return std::span(static_cast<const uint8_t*>(blob->GetBufferPointer()), blob->GetBufferSize()); };
    stream_shader_[0] = {.hash = 0x5EED0100, .capture_shader = span_of(stream_code_[0].Get())};
    if (form == STREAM_PLACED) stream_shader_[0].rows_shader = span_of(stream_code_[1].Get());
    const std::array<D3D11_INPUT_ELEMENT_DESC, 4> elements = {{
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ROW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"ROW", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"ROW", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    }};
    if (FAILED(device_.native->CreateInputLayout(elements.data(), 4, game_code->GetBufferPointer(), game_code->GetBufferSize(), layout_.ReleaseAndGetAddressOf()))) std::exit(2);
    std::vector<Vector> corners;
    for (UINT corner = 0; corner < MESHES * CORNERS; ++corner) corners.push_back(Corner(corner / CORNERS, corner % CORNERS));
    vertex_buffers_ = {Buffer(corners.data(), corners.size() * 12, D3D11_BIND_VERTEX_BUFFER)};
    std::vector<uint16_t> indices(CORNERS);
    std::iota(indices.begin(), indices.end(), uint16_t{0});
    index_buffer_ = Buffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
    for (auto& buffer : number_streams_) buffer.Reset();
    const D3D11_BUFFER_DESC desc = {.ByteWidth = MAX_OBJECTS * 48, .Usage = (form == STREAM_STILL ? D3D11_USAGE_DEFAULT : D3D11_USAGE_DYNAMIC), .BindFlags = D3D11_BIND_VERTEX_BUFFER,
                                    .CPUAccessFlags = (form == STREAM_STILL ? 0u : UINT{D3D11_CPU_ACCESS_WRITE})};
    if (FAILED(device_.native->CreateBuffer(&desc, nullptr, number_streams_[0].GetAddressOf()))) std::exit(2);
    const std::unique_lock lock(core::internal::runtime.mutex);
    core::internal::ForgetScene();
    core::internal::runtime.objects = {};
    core::internal::scene_shaders = stream_shader_;
    core::internal::clip_captures = false;
    core::internal::world_captures = false;
    core::internal::host = {
        .camera = [](ID3D11Buffer*, core::Camera* found) {
          *found = camera_;
          return true;
        },
        .render_size = [] { return std::array<UINT, 2>{TARGET_SIZE, TARGET_SIZE}; },
        .main_view = [](ID3D11DeviceContext*) { return true; },
    };
    test_scene = {.read = true};
  }

  // Its frame: the rows of what is in view packed anew into the stream, or each object's where they always were (STREAM_STILL).
  Counts StreamFrame() {
    const Matrix full = ViewProjection(eye, yaw);
    camera_ = {.view_projection = full, .inverse_view_projection = Inverse(full), .position = eye};
    std::vector<size_t> draws;
    for (const size_t index : order) {
      if (objects[index].drawn) draws.push_back(index);
    }
    std::vector<std::array<float, 12>> rows(MAX_OBJECTS);
    for (size_t at = 0; at < (streams_ == STREAM_STILL ? objects.size() : draws.size()); ++at) {
      const Object& object = objects[streams_ == STREAM_STILL ? at : draws[at]];
      const auto axes = Axes(object);
      for (size_t row = 0; row < 3; ++row) {
        for (size_t axis = 0; axis < 3; ++axis) rows[at][(row * 4) + axis] = axes[axis][row];
        rows[at][(row * 4) + 3] = object.place[row];
      }
    }
    Write(number_streams_[0].Get(), rows.data(), rows.size() * 48);
    context_->IASetInputLayout(layout_.Get());
    context_->IASetIndexBuffer(index_buffer_.Get(), DXGI_FORMAT_R16_UINT, 0);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
    context_->VSSetShader(vertex_shaders_[0].Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, view_.GetAddressOf());
    context_->OMSetRenderTargets(1, target_.GetAddressOf(), depth_.Get());
    std::vector<TestScene::Triangle> wanted;
    std::vector<size_t> owners;
    for (size_t at = 0; at < draws.size(); ++at) {
      Object& object = objects[draws[at]];
      const std::array<ID3D11Buffer*, 2> buffers = {vertex_buffers_[0].Get(), number_streams_[0].Get()};
      constexpr std::array<UINT, 2> STRIDES = {12, 48};
      const std::array<UINT, 2> offsets = {object.mesh * CORNERS * 12, static_cast<UINT>(streams_ == STREAM_STILL ? draws[at] : at) * 48};
      context_->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), offsets.data());
      action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list_, .arguments = {.index_count = CORNERS, .instance_count = 1}};
      core::internal::Capture(command, stream_shader_[0]);
      object.last = Triangles(object);
      wanted.insert(wanted.end(), object.last.begin(), object.last.end());
      owners.insert(owners.end(), object.last.size(), draws[at]);
    }
    CHECK(core::Trace(context_, nullptr, camera_));
    Counts counts = {.still = test_scene.still_captures, .moving = test_scene.moving_triangles};
    Judge(wanted, owners, &counts);
    context_->ClearState();
    core::Update(SETTINGS);
    return counts;
  }

#ifndef PLACES_BASE
  // Writes `buffers` constant buffers of 256 bytes `rounds` times: the median round's ns a write, and those of the add-on's part of it (its
  // copy of what the game wrote, from the mapped memory).
  std::array<double, 2> WriteCost(size_t buffers, size_t rounds) {
    std::vector<ComPtr<ID3D11Buffer>> made;
    for (size_t index = 0; index < buffers; ++index) made.push_back(Dynamic(256, D3D11_BIND_CONSTANT_BUFFER));
    std::array<std::vector<int64_t>, 2> ticks;
    std::vector<void*> mappings(buffers);
    std::array<float, 64> values = {1.f, 2.f, 3.f};
    LARGE_INTEGER frequency = {};
    QueryPerformanceFrequency(&frequency);
    for (size_t round = 0; round < rounds; ++round) {
      std::array<LARGE_INTEGER, 4> at = {};
      values[0] += 1.f;
      QueryPerformanceCounter(&at[0]);
      for (size_t index = 0; index < buffers; ++index) {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context_->Map(made[index].Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) std::exit(2);
        mappings[index] = mapped.pData;
        std::memcpy(mapped.pData, values.data(), sizeof(values));
      }
      QueryPerformanceCounter(&at[1]);
      for (size_t index = 0; index < buffers; ++index) {
        const reshade::api::resource handle = {reinterpret_cast<uint64_t>(made[index].Get())};
        places::internal::OnMapBuffer(&device_, handle, 0, UINT64_MAX, reshade::api::map_access::write_discard, &mappings[index]);
        places::internal::OnUnmapBuffer(&device_, handle);
      }
      QueryPerformanceCounter(&at[2]);
      for (const auto& buffer : made) context_->Unmap(buffer.Get(), 0);
      QueryPerformanceCounter(&at[3]);
      ticks[0].push_back((at[1].QuadPart - at[0].QuadPart) + (at[3].QuadPart - at[2].QuadPart));
      ticks[1].push_back(at[2].QuadPart - at[1].QuadPart);
      context_->Flush();
    }
    std::array<double, 2> costs = {};
    for (size_t part = 0; part < costs.size(); ++part) {
      std::ranges::nth_element(ticks[part], ticks[part].begin() + static_cast<ptrdiff_t>(rounds / 2));
      costs[part] = double(ticks[part][rounds / 2]) * 1e9 / double(frequency.QuadPart) / double(buffers);
    }
    return costs;
  }
#endif

  std::vector<Object> objects;
  std::vector<size_t> order;
  Vector eye = {0.f, -30.f, 6.f};
  float yaw = 0.f;
  std::string missing_names;
  std::string extra_names;  // since they were told last
  int64_t capture_ticks = 0;
  int64_t trace_ticks = 0;  // of the last frame, the stand-in's part with it
  size_t maps = SHADOW_MAPS;
  bool every_draw = false;  // the host says SceneShader::every_draw of what is captured every frame
#ifdef PLACES_BASE
  bool every_caster = true;
#else
  bool every_caster = false;  // the host has every caster captured every frame, as before Host::object_engine
#endif

 private:
  static ComPtr<ID3DBlob> Compile(const char* entry, const char* model) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(SHADERS, std::strlen(SHADERS), nullptr, nullptr, nullptr, entry, model, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(),
                          errors.GetAddressOf()))) {
      std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      std::exit(2);
    }
    return code;
  }
  void Created(ID3DBlob* code, reshade::api::pipeline_subobject_type type, void* handle) {
    reshade::api::shader_desc desc = {.code = code->GetBufferPointer(), .code_size = code->GetBufferSize()};
    const reshade::api::pipeline_subobject subobject = {.type = type, .count = 1, .data = &desc};
    core::internal::OnInitPipeline(&device_, {}, 1, &subobject, {reinterpret_cast<uint64_t>(handle)});
  }
  void MakeLayout() {
    // CryEngine's main pass has a second stream (normals), its shadow pass the first alone.
    const char* const semantic = (unreal_ ? "ATTRIBUTE" : "POSITION");
    const std::array<D3D11_INPUT_ELEMENT_DESC, 2> elements = {{
        {semantic, 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {semantic, 13, DXGI_FORMAT_R32_UINT, 1, 0, (unreal_ ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA), (unreal_ ? 1u : 0u)},
    }};
    for (const UINT count : {(scene_buffer_ || !unreal_) ? 2u : 1u, 1u}) {
      auto& layout = (count == 2 || unreal_) ? layout_ : shadow_layout_;
      if (unreal_ && layout) break;
      if (FAILED(device_.native->CreateInputLayout(elements.data(), count, vertex_code_->GetBufferPointer(), vertex_code_->GetBufferSize(), layout.ReleaseAndGetAddressOf()))) std::exit(2);
#ifndef PLACES_BASE
      std::array<reshade::api::input_element, 2> described = {{
          {.semantic = semantic, .semantic_index = 0, .buffer_binding = 0},
          {.semantic = semantic, .semantic_index = 13, .buffer_binding = 1, .instance_step_rate = (unreal_ ? 1u : 0u)},
      }};
      const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = count, .data = described.data()};
      places::internal::OnInitPipeline(&device_, {}, 1, &subobject, {reinterpret_cast<uint64_t>(layout.Get())});
#endif
    }
  }
  ComPtr<ID3D11Buffer> Buffer(const void* data, size_t bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device_.native->CreateBuffer(&desc, &initial, buffer.GetAddressOf()))) std::exit(2);
    return buffer;
  }
  ComPtr<ID3D11Buffer> Dynamic(UINT bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = bind, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
    return Made(desc, reshade::api::memory_heap::cpu_to_gpu);
  }
  ComPtr<ID3D11Buffer> Loose(UINT bytes, UINT bind = D3D11_BIND_CONSTANT_BUFFER) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    return Made(desc, reshade::api::memory_heap::gpu_only);
  }
  ComPtr<ID3D11Buffer> Made(const D3D11_BUFFER_DESC& desc, reshade::api::memory_heap heap) {
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device_.native->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()))) std::exit(2);
#ifndef PLACES_BASE
    const auto usage = ((desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0 ? reshade::api::resource_usage::constant_buffer : reshade::api::resource_usage::vertex_buffer);
    // The one that was at its address before is gone.
    places::internal::OnDestroyResource(&device_, {reinterpret_cast<uint64_t>(buffer.Get())});
    places::internal::OnInitResource(&device_, reshade::api::resource_desc(desc.ByteWidth, heap, usage), nullptr, usage, {reinterpret_cast<uint64_t>(buffer.Get())});
#endif
    return buffer;
  }
  ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, UINT bind) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind};
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device_.native->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))) std::exit(2);
    return texture;
  }
  // As the game writes it, with ReShade's events.
  void Write(ID3D11Buffer* buffer, const void* data, size_t bytes) {
    [[maybe_unused]] const reshade::api::resource handle = {reinterpret_cast<uint64_t>(buffer)};
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    if (desc.Usage == D3D11_USAGE_DEFAULT) {
      std::vector<std::byte> all(desc.ByteWidth);
      std::memcpy(all.data(), data, std::min<size_t>(bytes, all.size()));
#ifndef PLACES_BASE
      places::internal::OnUpdateBuffer(&device_, all.data(), handle, 0, all.size());
#endif
      context_->UpdateSubresource(buffer, 0, nullptr, all.data(), 0, 0);
      return;
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context_->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) std::exit(2);
#ifndef PLACES_BASE
    places::internal::OnMapBuffer(&device_, handle, 0, UINT64_MAX, reshade::api::map_access::write_discard, &mapped.pData);
#endif
    std::memcpy(mapped.pData, data, bytes);
#ifndef PLACES_BASE
    places::internal::OnUnmapBuffer(&device_, handle);
#endif
    context_->Unmap(buffer, 0);
  }

  static std::array<Vector, 3> Axes(const Object& object) {
    const float c = std::cos(object.turn) * object.scale;
    const float s = std::sin(object.turn) * object.scale;
    return {{{c, s, 0.f}, {-s, c, 0.f}, {0.f, 0.f, object.scale}}};  // the object's x, y and z in the world
  }
  static std::vector<TestScene::Triangle> Triangles(const Object& object, bool shadow = false) {
    const auto axes = Axes(object);
    std::vector<TestScene::Triangle> triangles(TRIANGLES);
    for (UINT corner = 0; corner < CORNERS; ++corner) {
      Vector local = Corner((shadow && object.shadow_mesh != UINT32_MAX) ? object.shadow_mesh : object.mesh, corner);
      local[2] += object.bend;
      for (size_t axis = 0; axis < 3; ++axis) {
        triangles[corner / 3][corner % 3][axis] = (axes[0][axis] * local[0]) + (axes[1][axis] * local[1]) + (axes[2][axis] * local[2]) + object.place[axis];
      }
    }
    return triangles;
  }
  // Unreal's rows of an object: its axes, its place in centimetres, the rest zeros.
  static std::array<std::array<float, 4>, OBJECT_ROWS> UnrealRows(const Object& object) {
    std::array<std::array<float, 4>, OBJECT_ROWS> rows = {};
    const auto axes = Axes(object);
    for (size_t row = 0; row < 3; ++row) std::copy_n(axes[row].begin(), 3, rows[row].begin());
    for (size_t axis = 0; axis < 3; ++axis) rows[3][axis] = object.place[axis] * 100.f;
    rows[3][3] = 1.f;
    return rows;
  }

  void WriteSceneRows() {
    for (size_t index = 0; index < objects.size(); ++index) {
      Object& object = objects[index];
      if (!object.exists) continue;
      if (object.number == UINT32_MAX) {
        object.number = static_cast<uint32_t>(numbered_.size());
        numbered_.push_back(index);
        object.written = false;
      }
      if (!object.written) changed_.push_back(index);
      object.written = true;
    }
    if (changed_.empty()) return;
    std::ranges::sort(changed_);
    changed_.erase(std::ranges::unique(changed_).begin(), changed_.end());
    std::vector<std::array<float, 4>> rows;
    std::vector<uint32_t> numbers;
    for (const size_t index : changed_) {
      if (!objects[index].exists) continue;
      const auto one = UnrealRows(objects[index]);
      rows.insert(rows.end(), one.begin(), one.end());
      for (uint32_t row = 0; row < OBJECT_ROWS; ++row) numbers.push_back((objects[index].number * OBJECT_ROWS) + row);
    }
    changed_.clear();
    Write(upload_rows_.Get(), rows.data(), rows.size() * 16);
    Write(upload_numbers_.Get(), numbers.data(), numbers.size() * 4);
    const std::array<uint32_t, 8> counts = {0, 0, 0, 0, 0, 0, 0, static_cast<uint32_t>(numbers.size())};
    Write(loose_.Get(), counts.data(), sizeof(counts));
    context_->CSSetShader(scatter_.Get(), nullptr, 0);
    context_->CSSetConstantBuffers(0, 1, loose_.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 2> inputs = {upload_views_[0].Get(), upload_views_[1].Get()};
    context_->CSSetShaderResources(0, 2, inputs.data());
    context_->CSSetUnorderedAccessViews(0, 1, scene_output_.GetAddressOf(), nullptr);
    const auto groups = static_cast<UINT>((numbers.size() + 63) / 64);
#ifndef PLACES_BASE
    places::Scattered(context_, groups, true);
#endif
    context_->Dispatch(groups, 1, 1);
    context_->ClearState();
  }

  // CryEngine's constants of an object, its place counted from `from`.
  ID3D11Buffer* CryConstants(Object* object, const Vector& from) {
    const auto axes = Axes(*object);
    std::array<std::array<float, 4>, 4> rows = {};
    for (size_t row = 0; row < 3; ++row) rows[row] = {axes[0][row], axes[1][row], axes[2][row], object->place[row] - from[row]};
    rows[3][0] = object->bend;
    ID3D11Buffer* own = nullptr;
    if (style_ == CRY_OWN) {
      if (!object->constants) object->constants = Dynamic(256, D3D11_BIND_CONSTANT_BUFFER);
      own = object->constants.Get();
    } else {
      own = turn_buffers_[style_ == CRY_POOL ? (turn_++ % turn_buffers_.size()) : 0].Get();
    }
    if (style_ != CRY_OWN || !object->written) Write(own, rows.data(), sizeof(rows));
    object->written = true;
    return own;
  }

  // The casters into each shadow map, from a light above the scene.
  void DrawShadows(bool judge, std::vector<TestScene::Triangle>* wanted, std::vector<size_t>* owners) {
    std::array<std::array<float, 4>, 14> light = {};
    const Matrix matrix = ViewProjection({4.f, -90.f, 40.f}, 0.3f);
    std::memcpy(light[0].data(), matrix.data(), sizeof(matrix));
    Write(light_view_.Get(), light.data(), sizeof(light));
    context_->IASetInputLayout(shadow_layout_.Get());
    LARGE_INTEGER began = {};
    LARGE_INTEGER ended = {};
    for (size_t map = 0; map < maps; ++map) {
      for (size_t index = 0; index < objects.size(); ++index) {
        Object& object = objects[index];
        if (!object.exists || !object.casts) continue;
        const UINT stride = 12;
        const UINT offset = (object.shadow_mesh != UINT32_MAX ? object.shadow_mesh : object.mesh) * CORNERS * 12;
        const std::array<ID3D11Buffer*, 3> buffers = {nullptr, CryConstants(&object, {}), light_view_.Get()};
        context_->IASetVertexBuffers(0, 1, vertex_buffers_[0].GetAddressOf(), &stride, &offset);
        context_->VSSetConstantBuffers(0, 3, buffers.data());
        context_->VSSetShader(shadow_shader_.Get(), nullptr, 0);
        context_->PSSetShader(nullptr, nullptr, 0);
        context_->OMSetRenderTargets(0, nullptr, shadow_maps_[map].Get());
        core::SceneShader shader = {.hash = shadow_hash_};
        shader.dynamic = every_caster || object.every_frame;
        shader.cascade_keep = __rt_outside_view;
        action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list_, .arguments = {.index_count = CORNERS, .instance_count = 1}};
        QueryPerformanceCounter(&began);
        core::internal::Capture(command, shader);
        QueryPerformanceCounter(&ended);
        capture_ticks += ended.QuadPart - began.QuadPart;
        if (!judge || map != 0 || object.drawn || (object.shadow_mesh != UINT32_MAX && !object.shadow_alone)) continue;
        object.last = Triangles(object, true);
        wanted->insert(wanted->end(), object.last.begin(), object.last.end());
        owners->insert(owners->end(), object.last.size(), index);
      }
    }
  }

  void Bind(Object* object, size_t draw) {
    const UINT mesh_offset = (unreal_ ? 0u : object->mesh * CORNERS * 12);
    ID3D11Buffer* const vertices = vertex_buffers_[unreal_ ? object->mesh : 0].Get();
    std::array<ID3D11Buffer*, 2> streams = {vertices, scene_buffer_ ? number_stream_ : (unreal_ ? nullptr : vertices)};
    const std::array<UINT, 2> strides = {12, scene_buffer_ ? 4u : (unreal_ ? 0u : 12u)};
    const std::array<UINT, 2> offsets = {mesh_offset, scene_buffer_ ? static_cast<UINT>(draw * 4) : mesh_offset};
    context_->IASetVertexBuffers(0, 2, streams.data(), strides.data(), offsets.data());
    ID3D11Buffer* own = nullptr;
    if (style_ == UE_421) {
      if (!object->written) {
        // A new buffer from the pool, the old one back to it.
        ComPtr<ID3D11Buffer> fresh;
        if (pool_.empty()) {
          fresh = Dynamic(1024, D3D11_BIND_CONSTANT_BUFFER);
        } else {
          fresh = std::move(pool_.back());
          pool_.pop_back();
        }
        if (object->constants) pool_.insert(pool_.begin(), std::move(object->constants));
        object->constants = std::move(fresh);
        const auto rows = UnrealRows(*object);
        Write(object->constants.Get(), rows.data(), sizeof(rows));
        object->written = true;
      }
      own = object->constants.Get();
    } else if (!unreal_) {
      own = CryConstants(object, (style_ == CRY_OWN ? Vector{} : eye));
    }
    if (unreal_) {
      std::array<std::array<float, 4>, 8> loose = {};
      loose[5][2] = object->bend * 100.f;
      Write(loose_.Get(), loose.data(), sizeof(loose));
      const std::array<ID3D11Buffer*, 3> buffers = {view_.Get(), own, loose_.Get()};
      context_->VSSetConstantBuffers(0, 3, buffers.data());
      if (scene_buffer_) context_->VSSetShaderResources(0, 1, scene_view_.GetAddressOf());
    } else {
      const std::array<ID3D11Buffer*, 3> buffers = {nullptr, own, view_.Get()};
      context_->VSSetConstantBuffers(0, 3, buffers.data());
    }
  }

  static bool Take(std::vector<TestScene::Triangle>* scene, const TestScene::Triangle& triangle) {
    const auto found = std::ranges::find_if(*scene, [&](const TestScene::Triangle& other) {
      for (size_t corner = 0; corner < 3; ++corner) {
        for (size_t axis = 0; axis < 3; ++axis) {
          if (!(std::abs(triangle[corner][axis] - other[corner][axis]) < 0.005f)) return false;
        }
      }
      return true;
    });
    if (found == scene->end()) return false;
    *found = scene->back();
    scene->pop_back();
    return true;
  }

  void Judge(const std::vector<TestScene::Triangle>& wanted, const std::vector<size_t>& owners, Counts* counts) {
    std::vector<TestScene::Triangle> scene = twattila::dlaa_bridge::SceneTriangles();
    missing_names.clear();
    for (size_t index = 0; index < wanted.size(); ++index) {
      if (Take(&scene, wanted[index])) continue;
      ++counts->missing;
      const std::string name = objects[owners[index]].name;
      if (missing_names.find(name) == std::string::npos) missing_names += (missing_names.empty() ? "" : ", ") + name;
    }
    for (const Object& object : objects) {
      if (object.drawn) continue;
      for (const auto& triangle : object.last) Take(&scene, triangle);
    }
    counts->extra = static_cast<uint32_t>(scene.size());
    // By the object it lies nearest to.
    for (const auto& triangle : scene) {
      const auto distance = [&](const Object& object) { return std::hypot(triangle[0][0] - object.place[0], triangle[0][1] - object.place[1], triangle[0][2] - object.place[2]); };
      const std::string name = std::ranges::min_element(objects, {}, distance)->name;
      if (extra_names.find(name) == std::string::npos) extra_names += (extra_names.empty() ? "; more than drawn at: " : ", ") + name;
    }
  }

  static inline const core::Settings SETTINGS = {.sun_shadows = true, .casters_out_of_view = true};
  static inline core::Camera camera_;
  mock::Device device_;
  mock::CommandList cmd_list_;
  ID3D11DeviceContext* context_ = nullptr;
  Style style_ = CRY_OWN;
  bool marked_ = false;
  bool unreal_ = false;
  bool scene_buffer_ = false;
  uint64_t frame_ = 0;
  std::array<uint32_t, 2> hashes_ = {};
  Streams streams_ = STREAM_PLACED;
  std::array<ComPtr<ID3DBlob>, 2> stream_code_;
  std::array<core::SceneShader, 1> stream_shader_ = {};
  size_t turn_ = 0;
  ComPtr<ID3DBlob> vertex_code_;
  std::array<ComPtr<ID3D11VertexShader>, 2> vertex_shaders_;  // of a moving object: CryEngine's gives its motion, too
  ComPtr<ID3D11VertexShader> shadow_shader_;
  uint32_t shadow_hash_ = 0;
  std::array<ComPtr<ID3D11DepthStencilView>, SHADOW_MAPS> shadow_maps_;
  ComPtr<ID3D11Buffer> light_view_;
  ComPtr<ID3D11PixelShader> pixel_shader_;
  ComPtr<ID3D11ComputeShader> scatter_;
  ComPtr<ID3D11InputLayout> layout_;
  ComPtr<ID3D11InputLayout> shadow_layout_;
  ComPtr<ID3D11RenderTargetView> target_;
  ComPtr<ID3D11DepthStencilView> depth_;
  std::vector<ComPtr<ID3D11Buffer>> vertex_buffers_;
  ComPtr<ID3D11Buffer> index_buffer_;
  ComPtr<ID3D11Buffer> view_;
  ComPtr<ID3D11Buffer> loose_;
  std::array<ComPtr<ID3D11Buffer>, 8> turn_buffers_;
  std::array<ComPtr<ID3D11Buffer>, 2> materials_;
  std::vector<ComPtr<ID3D11Buffer>> pool_;
  std::vector<size_t> numbered_;
  std::vector<size_t> changed_;
  ComPtr<ID3D11Buffer> scene_objects_;
  ComPtr<ID3D11ShaderResourceView> scene_view_;
  ComPtr<ID3D11UnorderedAccessView> scene_output_;
  ComPtr<ID3D11Buffer> upload_rows_;
  ComPtr<ID3D11Buffer> upload_numbers_;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> upload_views_;
  std::array<ComPtr<ID3D11Buffer>, 3> number_streams_;
  ID3D11Buffer* number_stream_ = nullptr;
};

// A - C in one style.
void Play(Game* game, Style style, bool marked) {
  game->Begin(style, marked);
  game->eye = {0.f, -30.f, 6.f};
  game->yaw = 0.f;
  std::printf("--- %s%s\n", NAMES[style], marked ? ", movers marked dynamic" : "");
  game->Add({.name = "a column", .mesh = 0, .place = {-6.f, 0.f, 0.f}});
  game->Add({.name = "a small column of its mesh", .mesh = 0, .place = {-9.f, 3.f, 0.f}, .scale = 0.5f});
  game->Add({.name = "a wall", .mesh = 1, .place = {6.f, 9.f, 0.f}, .turn = 0.9f});
  const size_t second_wall = game->Add({.name = "a second wall, seen later", .mesh = 1, .place = {-3.f, 9.f, 0.f}, .drawn = false});
  const size_t crate = game->Add({.name = "a crate", .mesh = 2, .place = {0.f, 2.f, 0.f}});
  game->Add({.name = "a crate beside it", .mesh = 2, .place = {1.6f, 2.f, 0.f}, .turn = 0.4f});
  const size_t cart = game->Add({.name = "a cart", .mesh = 3, .place = {3.f, 5.f, 0.f}});
  const size_t door = game->Add({.name = "a door", .mesh = 4, .place = {6.f, 1.f, 0.f}});
  size_t fence = 0;
  for (int piece = 0; piece < 10; ++piece) fence = game->Add({.name = "a fence", .mesh = 5, .place = {-10.f + (2.f * static_cast<float>(piece)), 12.f, 0.f}});
  std::array<size_t, 2> pipes = {};
  std::array<size_t, 2> flags = {};
  if (style >= UE_421) {
    flags[0] = game->Add({.name = "a flag", .mesh = 7, .place = {9.f, 14.f, 0.f}});
    flags[1] = game->Add({.name = "a flag in the same wind", .mesh = 7, .place = {11.f, 14.f, 0.f}});
    pipes[0] = game->Add({.name = "a pipe", .mesh = 6, .place = {-6.f, 14.f, 0.f}});
    pipes[1] = game->Add({.name = "a pipe of its place, bent otherwise", .mesh = 6, .place = {-6.f, 14.f, 0.f}, .bend = 1.5f, .drawn = false});
  }
  std::mt19937 random(5);
  uint32_t last_missing = 0;  // in the frame after them
  // `count` frames: their worst counts. `captures`: the still meshes to be captured in them (-1: not judged), nothing captured as moving.
  const auto frames = [&](const char* what, uint32_t count, int captures, const auto& each) {
    Counts worst;
    uint32_t still = 0;
    uint32_t moving = 0;
    uint32_t bad_frames = 0;
    std::string names;
    for (uint32_t index = 0; index < count; ++index) {
      each(index);
      const Counts counts = game->Frame();
      if (counts.missing > worst.missing) names = game->missing_names;
      CHECK_FIX(counts.missing == 0);  // A
      CHECK_FIX(counts.extra == 0);    // B
      bad_frames += (counts.missing != 0 || counts.extra != 0) ? 1 : 0;
      worst.missing = std::max(worst.missing, counts.missing);
      worst.extra = std::max(worst.extra, counts.extra);
      still += counts.still;
      moving += counts.moving;
    }
    if (captures >= 0) CHECK_FIX(still == static_cast<uint32_t>(captures) && moving == 0);  // C
    last_missing = game->Frame().missing;
    CHECK_FIX(last_missing == 0);
    std::printf("%-60s %2u frames: missing %3u, extra %3u at most, %2u frames wrong; %3u still captures, %4.1f triangles moving a frame%s%s%s\n", what, count,
                worst.missing, worst.extra, bad_frames, still, double(moving) / count, names.empty() ? "" : "; missing: ", names.c_str(), std::exchange(game->extra_names, {}).c_str());
    return still;
  };
  // Unreal 4.23's first rows come back from the card: a cart that moved since then.
  const uint32_t meshes = (style >= UE_421 ? 8 : 6);
  const uint32_t first = frames("the first frames, the cart moves in the second", 14, -1, [&](uint32_t index) {
    if (index == 1) game->Move(cart, {0.3f, 0.f, 0.f}, 0.f);
  });
  CHECK_FIX(first == meshes);
  frames("the scene stands", 5, 0, [](uint32_t) {});
  game->objects[second_wall].drawn = true;
  // The first wall was captured alone (Ryse's lane found it: tw_ryse_movers' line TOLD).
  frames("a second wall comes into view, the first was captured alone", 12, 0, [](uint32_t) {});
  const bool every_frame = style == UE_423 || style == UE_JOINED;  // today: their stream is dynamic
  CHECK_BASE((last_missing != 0 && game->missing_names.find("a second wall") != std::string::npos) != every_frame);
  if (style >= UE_421) {
    game->objects[pipes[1]].drawn = true;
    frames("a second pipe, by its constants alone", 12, 1, [](uint32_t) {});
  }
  frames("the camera moves", 20, 0, [&](uint32_t) {
    game->eye[0] += 0.31f;
    game->eye[1] += 0.17f;
    game->yaw += 0.01f;
  });
  frames("the draws' order and the drawn set change", 20, 0, [&](uint32_t) {
    std::ranges::shuffle(game->order, random);
    for (size_t piece = fence - 9; piece <= fence; ++piece) game->objects[piece].drawn = random() % 2 == 0;
  });
  for (size_t piece = fence - 9; piece <= fence; ++piece) game->objects[piece].drawn = true;
  frames("all drawn again", 3, 0, [](uint32_t) {});
  float speed = 0.f;
  frames("a crate, a cart and a door move", 14, 0, [&](uint32_t) {
    speed = std::min(speed + 0.15f, 0.6f);
    game->Move(crate, {-speed * 0.3f, 0.f, 0.f}, 0.f);
    game->Move(cart, {speed, 0.1f, 0.f}, 0.02f);
    game->Move(door, {}, 0.05f);
  });
  frames("they stop", 14, 0, [&](uint32_t) { game->eye[0] -= 0.2f; });
  CHECK_BASE((last_missing != 0 && game->missing_names.find("a cart") != std::string::npos) != every_frame);
  if (style >= UE_421) {
    // Each bend another mesh: SHAPE_CHANGES of them captured as still ones, then each frame's alone, the last one once it hangs still.
    const uint32_t bent = frames("two flags wave by the same constants", 20, -1, [&](uint32_t) {
      for (const size_t flag : flags) game->Bend(flag, 0.03f);
    });
    CHECK_FIX(bent <= 5);
    const uint32_t hung = frames("they hang still", 70, -1, [](uint32_t) {});
    CHECK_FIX(hung == 1);
    frames("the scene stands", 5, 0, [](uint32_t) {});
  }
  speed = 0.f;
  frames("the cart rolls back to its first place", 18, 0, [&](uint32_t) {
    const Object& moving = game->objects[cart];
    const Vector left = {3.f - moving.place[0], 5.f - moving.place[1], 0.f};
    const float distance = std::sqrt((left[0] * left[0]) + (left[1] * left[1]));
    speed = std::min(speed + 0.15f, 0.6f);
    const float share = (distance <= speed ? 1.f : speed / distance);
    game->Move(cart, {left[0] * share, left[1] * share, 0.f}, -moving.turn * share);
  });
  frames("and stops there", 14, 0, [](uint32_t) {});
  game->Remove(crate);
  const size_t crate_last = game->objects[crate].last.size();
  const Counts gone = game->Frame();
  std::printf("a crate is removed: %zu triangles of it still cast (told: up to 300 frames, as in every game); others missing %u, extra %u\n", crate_last, gone.missing, gone.extra);
  CHECK_FIX(gone.missing == 0 && gone.extra == 0);
  game->Add({.name = "a wall built where nothing stood", .mesh = 1, .place = {-9.f, 6.f, 0.f}});
  frames("a wall is built, in the crate's buffer", 14, 0, [&](uint32_t) { game->eye[0] += 0.1f; });
  frames("the scene stands", 5, 0, [](uint32_t) {});
}

// K: a second building of a mesh the first of which was captured alone.
void PlayStreams(Game* game, Streams form) {
  game->BeginStreams(form);
  game->eye = {0.f, -30.f, 6.f};
  game->yaw = 0.f;
  std::printf("--- K Total War's rigid draws, %s\n", STREAM_NAMES[form]);
  bool missed = false;
  const auto frames = [&](const char* what, uint32_t count, float step) {
    Counts worst;
    std::string missing;
    for (uint32_t index = 0; index < count; ++index) {
      game->eye[0] += step;
      const Counts counts = game->StreamFrame();
      CHECK_FIX(counts.missing == 0 && counts.extra == 0);
      if (counts.missing > worst.missing) missing = game->missing_names;
      worst.missing = std::max(worst.missing, counts.missing);
      worst.extra = std::max(worst.extra, counts.extra);
      missed = missed || missing.find("a second building") != std::string::npos;
    }
    std::printf("%-60s %2u frames: missing %3u, extra %3u at most%s%s%s\n", what, count, worst.missing, worst.extra, missing.empty() ? "" : "; missing: ", missing.c_str(), std::exchange(game->extra_names, {}).c_str());
  };
  const size_t first = game->Add({.name = "a building", .mesh = 1, .place = {-3.f, 5.f, 0.f}});
  game->Add({.name = "a prop", .mesh = 2, .place = {0.f, 2.f, 0.f}});
  frames("the first alone", 6, 0.f);
  game->Add({.name = "a second building", .mesh = 1, .place = {3.f, 6.f, 0.f}, .turn = 0.7f});
  frames("a second one comes into view", 6, 0.f);
  frames("the camera moves", 6, 0.1f);
  std::ranges::reverse(game->order);
  frames("the order turns", 6, 0.1f);
  game->objects[first].drawn = false;
  frames("the first out of view", 6, 0.1f);
  CHECK_BASE(missed == (form == STREAM_STILL));
}

// I in one style.
void PlayEveryFrame(Game* game, Style style) {
  game->Begin(style, false);
  game->eye = {0.f, -30.f, 6.f};
  game->yaw = 0.f;
  const bool casters = style < UE_421;
  std::printf("--- %s, what is captured every frame\n", NAMES[style]);
  std::vector<size_t> walking;
  std::vector<size_t> waving;
  game->Add({.name = "a crate", .mesh = 2, .place = {0.f, 2.f, 0.f}});
  walking.push_back(game->Add({.name = "a soldier", .mesh = 3, .place = {3.f, 5.f, 0.f}, .every_frame = true}));
  walking.push_back(game->Add({.name = "a second soldier", .mesh = 3, .place = {5.f, 5.f, 0.f}, .every_frame = true}));
  waving.push_back(game->Add({.name = "a flag", .mesh = 7, .place = {9.f, 14.f, 0.f}, .every_frame = true}));
  waving.push_back(game->Add({.name = "a second flag", .mesh = 7, .place = {11.f, 14.f, 0.f}, .every_frame = true}));
  uint32_t captured = 4 * TRIANGLES;
  if (casters) {
    game->Add({.name = "a caster behind the camera", .mesh = 4, .place = {-4.f, -60.f, 0.f}, .drawn = false, .casts = true});
    game->Add({.name = "a second caster behind the camera", .mesh = 4, .place = {4.f, -60.f, 0.f}, .drawn = false, .casts = true});
    walking.push_back(game->Add({.name = "a soldier behind the camera", .mesh = 5, .place = {0.f, -64.f, 0.f}, .drawn = false, .every_frame = true, .casts = true}));
    game->Add({.name = "a column that casts", .mesh = 0, .place = {-6.f, 0.f, 0.f}, .casts = true});  // nothing of it from the maps
    captured += TRIANGLES;  // the soldier's: the others stand
  }
  std::string missing;
  const auto frames = [&](const char* what, uint32_t count, bool judge_captures, const auto& each) {
    Counts worst;
    uint32_t most = 0;
    missing.clear();
    for (uint32_t index = 0; index < count; ++index) {
      each();
      const Counts counts = game->Frame();
      CHECK_FIX(counts.missing == 0 && counts.extra == 0);
      if (judge_captures) CHECK_FIX(counts.moving == captured && counts.still == 0);
      if (counts.missing > worst.missing) missing = game->missing_names;
      worst.missing = std::max(worst.missing, counts.missing);
      worst.extra = std::max(worst.extra, counts.extra);
      most = std::max(most, counts.moving);
    }
    std::printf("%-60s %2u frames: missing %3u, extra %3u at most; %3u triangles captured in a frame at most%s%s%s\n", what, count, worst.missing, worst.extra, most,
                missing.empty() ? "" : "; missing: ", missing.c_str(), std::exchange(game->extra_names, {}).c_str());
  };
  frames("they stand", 6, false, [] {});
  frames("soldiers walk, flags wave, the camera moves", 12, true, [&] {
    for (const size_t index : walking) game->Move(index, {0.1f, 0.05f, 0.f}, 0.03f);
    for (const size_t index : waving) game->Bend(index, 0.03f);
    game->eye[0] += 0.1f;
  });
  const bool one_buffer = style == CRY_ONE;
  for (const char* name : {"a second soldier", "a second flag", "a second caster"}) {
    CHECK_BASE((missing.find(name) != std::string::npos) == one_buffer);
  }
  for (Object& object : game->objects) object.passes = 2;
  frames("each is drawn in two passes", 6, true, [] {});
#ifndef PLACES_BASE
  game->every_draw = true;
  frames("the host says every_draw of them", 6, true, [] {});
  game->every_draw = false;
#endif
  if (casters) {
    // A scene of its own: what was placed stays 300 frames.
    game->Forget();
    game->every_caster = true;
    game->Frame(false);
    captured += 3 * TRIANGLES;
    frames("every caster captured every frame", 6, true, [] {});
#ifndef PLACES_BASE
    game->every_caster = false;
#endif
  }
}

#ifndef PLACES_BASE
// L: one mesh with two materials whose masks are scaled otherwise: their UVs are captured with the mesh, so each has its own.
void PlayMaterials(Game* game) {
  game->Begin(UE_421, false);
  game->eye = {0.f, -30.f, 6.f};
  game->yaw = 0.f;
  game->Add({.name = "a fence", .mesh = 1, .place = {-3.f, 5.f, 0.f}, .material = 1});
  game->Add({.name = "a second fence", .mesh = 1, .place = {3.f, 5.f, 0.f}, .material = 1});
  const size_t other = game->Add({.name = "a fence of another material", .mesh = 1, .place = {6.f, 5.f, 0.f}, .material = 2});
  const auto captures = [&](uint32_t count) {
    uint32_t still = 0;
    for (uint32_t index = 0; index < count; ++index) {
      const Counts counts = game->Frame();
      CHECK(counts.missing == 0 && counts.extra == 0 && counts.moving == 0);
      still += counts.still;
    }
    return still;
  };
  const uint32_t first = captures(4);
  game->Move(other, {0.f, 0.3f, 0.f}, 0.f);
  const uint32_t moved = captures(4);
  game->WriteMaterial(2, 3.f);
  const uint32_t changed = captures(4);
  std::printf("L one mesh, two materials: %u captures, %u once one was moved, %u once a material changed\n", first, moved, changed);
  CHECK(first == 2);
  CHECK(moved == 0);
  CHECK(changed == 1);
}

// M: an object's levels of detail, two things that stand at one place, a thing that goes out of view as it moves.
void PlayLevels(Game* game, Style style) {
  game->Begin(style, false);
  game->eye = {0.f, -30.f, 6.f};
  game->yaw = 0.f;
  std::printf("--- %s, levels of detail\n", NAMES[style]);
  game->Add({.name = "a wall", .mesh = 1, .place = {6.f, 9.f, 0.f}});
  std::array<size_t, 3> levels = {};
  for (size_t level = 0; level < levels.size(); ++level) {
    levels[level] = game->Add({.name = "a statue", .mesh = static_cast<UINT>(4 + level), .place = {3.f, 4.f, 0.f}, .turn = 0.5f, .drawn = level == 0});
  }
  const std::array<size_t, 2> house = {game->Add({.name = "a house", .mesh = 0, .place = {-6.f, 5.f, 0.f}}), game->Add({.name = "its roof", .mesh = 2, .place = {-6.f, 5.f, 0.f}})};
  const std::array<size_t, 2> cart = {game->Add({.name = "a cart", .mesh = 3, .place = {0.f, 8.f, 0.f}, .drawn = false}),
                                      game->Add({.name = "a cart from afar", .mesh = 7, .place = {0.f, 8.f, 0.f}, .drawn = false})};
  // Nothing that is drawn no more may still be there, but `kept`.
  const auto frames = [&](const char* what, uint32_t count, std::initializer_list<size_t> kept, const auto& each) {
    Counts worst;
    uint32_t gone = 0;
    for (uint32_t index = 0; index < count; ++index) {
      each(index);
      for (size_t object = 0; object < game->objects.size(); ++object) {
        if (!game->objects[object].drawn && std::ranges::find(kept, object) == kept.end()) game->objects[object].last.clear();
      }
      const Counts counts = game->Frame();
      CHECK(counts.missing == 0 && counts.extra == 0);
      worst.missing = std::max(worst.missing, counts.missing);
      worst.extra = std::max(worst.extra, counts.extra);
      for (const size_t object : kept) gone += (game->Holds(object, false) ? 0 : 1);
    }
    CHECK(gone == 0);
    std::printf("%-60s %3u frames: missing %3u, extra %3u at most; without what should stay %u%s\n", what, count, worst.missing, worst.extra, gone,
                std::exchange(game->extra_names, {}).c_str());
  };
  const auto show = [&](size_t level) {
    for (size_t other = 0; other < levels.size(); ++other) game->objects[levels[other]].drawn = other == level;
  };
  frames("they stand", 100, {}, [](uint32_t) {});
  frames("the statue's next level", 6, {}, [&](uint32_t) { show(1); });
  frames("back and forth", 24, {}, [&](uint32_t frame) { show((frame / 6) % 2); });
  frames("both for 20 frames, then the next alone", 26, {}, [&](uint32_t frame) {
    show(0);
    game->objects[levels[1]].drawn = frame < 20;
  });
  frames("three levels in six frames, and back", 12, {}, [&](uint32_t frame) { show(std::min(frame, 11 - frame) / 2); });
  show(0);
  frames("the roof goes behind a tree, the house stays", 40, {house[1]}, [&](uint32_t) { game->objects[house[1]].drawn = false; });
  frames("the roof is back, the house goes behind it", 40, {house[0]}, [&](uint32_t frame) {
    game->objects[house[1]].drawn = true;
    game->objects[house[0]].drawn = frame < 4;
    if (frame < 4) game->objects[house[0]].last.clear();
  });
  frames("a cart rolls, from afar in its other level", 24, {house[0]}, [&](uint32_t frame) {
    for (size_t level = 0; level < cart.size(); ++level) {
      game->Move(cart[level], {0.2f, 0.f, 0.f}, 0.02f);
      game->objects[cart[level]].drawn = level == (frame / 8) % 2;
    }
  });
  frames("and is out of view", 6, {house[0]}, [&](uint32_t) {
    for (const size_t level : cart) game->objects[level].drawn = false;
  });
}

// J: casters that stand, in one of CryEngine's styles.
void PlayCasters(Game* game, Style style) {
  constexpr uint32_t LEFT_FRAMES = static_cast<uint32_t>(places::KEPT_FRAMES + (2 * places::ViewPlaces::NOTE_FRAMES)) + 2;
  game->Begin(style, false);
  game->eye = {0.f, -30.f, 6.f};
  game->yaw = 0.f;
  std::printf("--- %s, casters that stand\n", NAMES[style]);
  const size_t crate = game->Add({.name = "a crate", .mesh = 2, .place = {0.f, 2.f, 0.f}, .casts = true});
  const size_t wall = game->Add({.name = "a wall behind the camera", .mesh = 1, .place = {-4.f, -60.f, 0.f}, .drawn = false, .casts = true});
  const size_t far_wall = game->Add({.name = "a second wall behind the camera", .mesh = 1, .place = {4.f, -60.f, 0.f}, .drawn = false, .casts = true});
  const size_t statue = game->Add({.name = "a statue", .mesh = 0, .place = {3.f, 4.f, 0.f}, .casts = true, .shadow_mesh = 6});
  const auto frames = [&](const char* what, uint32_t count, uint32_t captures, uint32_t moving, const auto& each) {
    Counts worst;
    uint32_t still = 0;
    std::string missing;
    for (uint32_t index = 0; index < count; ++index) {
      each();
      const Counts counts = game->Frame();
      CHECK(counts.missing == 0 && counts.extra == 0);
      CHECK(counts.moving <= moving);
      if (counts.missing > worst.missing) missing = game->missing_names;
      worst.missing = std::max(worst.missing, counts.missing);
      worst.extra = std::max(worst.extra, counts.extra);
      worst.moving = std::max(worst.moving, counts.moving);
      still += counts.still;
    }
    CHECK(still == captures);
    std::printf("%-60s %3u frames: missing %3u, extra %3u at most; meshes captured once %u, triangles of the frame alone %u at most%s%s%s\n", what, count, worst.missing,
                worst.extra, still, worst.moving, missing.empty() ? "" : "; missing: ", missing.c_str(), std::exchange(game->extra_names, {}).c_str());
  };
  // The statue's shadow has another mesh: its triangles outside the view are looked for every frame, there are none.
  frames("they stand", 4, 3, TRIANGLES, [] {});
  frames("the camera moves", 4, 0, TRIANGLES, [&] { game->eye[0] += 0.1f; });
  const size_t later = game->Add({.name = "a third wall, later", .mesh = 1, .place = {0.f, -66.f, 0.f}, .turn = 1.f, .drawn = false, .casts = true});
  frames("one more of a mesh behind the camera", 4, 0, TRIANGLES, [] {});
  frames("it is moved there", 12, 0, TRIANGLES, [&] { game->Move(later, {0.1f, 0.05f, 0.f}, 0.03f); });
  frames("and stands", 4, 0, TRIANGLES, [] {});
  // The main view's draws have another stream: its own mesh, once; the shadows' one goes.
  frames("the camera turns, the walls are in view", 4, 1, 0, [&] {
    game->yaw = 3.1415927f;
    for (const size_t index : {wall, far_wall}) game->objects[index].drawn = true;
    for (const size_t index : {crate, statue}) game->objects[index].drawn = false;
    game->objects[statue].casts = false;  // its place is the view's still: judged once it is not
  });
  game->objects[statue].casts = true;
  for (uint32_t frame = 0; frame < LEFT_FRAMES; ++frame) game->Frame(false);
  game->objects[statue].shadow_alone = true;
  frames("the statue's shadow alone for long: its mesh, whole", 4, 0, 0, [] {});
  frames("the camera turns back, the statue is in view", 4, 0, TRIANGLES, [&] {
    game->yaw = 0.f;
    game->objects[statue].shadow_alone = false;
    for (const size_t index : {crate, statue}) game->objects[index].drawn = true;
    for (const size_t index : {wall, far_wall}) game->objects[index].drawn = false;
  });
  // The main view leaves out what stands behind a wall, the shadow maps don't.
  frames("the third wall is taken away, the crate goes behind another", LEFT_FRAMES, 0, TRIANGLES, [&] {
    game->objects[later].exists = false;
    game->objects[crate].drawn = false;
  });
  // The statue's shadow has a mesh of its own: from one frame to the next that one is there.
  uint32_t neither = 0;
  game->objects[statue].drawn = false;
  for (uint32_t frame = 0; frame < LEFT_FRAMES; ++frame) {
    game->Frame(false);
    neither += (game->Holds(statue, false) || game->Holds(statue, true)) ? 0 : 1;
  }
  CHECK(neither == 0);
  CHECK(game->Holds(statue, true) && !game->Holds(statue, false));
  std::printf("the statue goes behind a wall: %u of %u frames without it or its shadow's mesh\n", neither, LEFT_FRAMES);
}
#endif

#ifndef PLACES_BASE
// F: `pieces` of a fence 2 m apart, each frame a random few out of view; how many that never moved were taken for another
// piece that came into view. `rest`: they stood long enough for START_DISTANCE; else Remix's distance holds.
uint32_t Fence(bool rest) {
  constexpr uint32_t PIECES = 400;
  constexpr uint64_t FRAMES = 400;
  std::mt19937 random(11);
  places::Copies copies;
  places::ViewPlaces view_places;
  std::vector<bool> seen(PIECES);
  for (uint32_t piece = 0; piece < PIECES; ++piece) seen[piece] = random() % 2 == 0;
  uint32_t lost = 0;
  for (uint64_t frame = 1000; frame < 1000 + FRAMES; ++frame) {
    for (uint32_t piece = 0; piece < PIECES; ++piece) {
      if (random() % 10 == 0) seen[piece] = !seen[piece];
      if (!seen[piece]) continue;
      const places::Place place = {.position = {2.f * static_cast<float>(piece), 0.f, 0.f}, .axes = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f}};
      if (places::Copy* copy = places::FindPlace(&copies, place); copy != nullptr) {
        copy->drawn_frame = frame;
        continue;
      }
      copies.list.push_back({.place = place, .first_frame = frame, .drawn_frame = frame});
    }
    lost += places::EndFrame(&copies, &view_places, frame, frame - 1);
    // As after RESTED_FRAMES, or never at rest.
    for (places::Copy& copy : copies.list) copy.first_frame = (rest ? 0 : frame);
  }
  return lost;
}
#endif

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const bool marked = argc > 1 && std::string_view(argv[1]) == "marked";
  static Game game;
  if (!game.Start()) return 2;
  for (int style = 0; style < STYLES; ++style) Play(&game, static_cast<Style>(style), marked);
  for (int style = 0; style < STYLES; ++style) PlayEveryFrame(&game, static_cast<Style>(style));
#ifndef PLACES_BASE
  for (const Style style : {CRY_OWN, CRY_ONE, CRY_POOL}) PlayCasters(&game, style);
  for (const Style style : {CRY_ONE, CRY_POOL, UE_421, UE_423, UE_JOINED}) PlayLevels(&game, style);
  PlayMaterials(&game);
#endif

  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  // The median frame's seconds: the PC is busy beside it.
  const auto median = [&](std::vector<int64_t> ticks) {
    std::ranges::nth_element(ticks, ticks.begin() + static_cast<ptrdiff_t>(ticks.size() / 2));
    return double(ticks[ticks.size() / 2]) / double(frequency.QuadPart);
  };
  // H: a still draw's time, 600 objects of 5 meshes standing, the camera moving.
  for (const Style style : {CRY_ONE, UE_421, UE_423}) {
    game.Begin(style, false);
    for (int index = 0; index < 600; ++index) {
      game.Add({.name = "an object", .mesh = static_cast<UINT>(index % 5), .place = {static_cast<float>(index % 30) * 2.f, static_cast<float>(index / 30) * 2.f, 0.f}});
    }
    test_scene.read = false;
    for (int warm = 0; warm < 40; ++warm) game.Frame(false);
    std::vector<int64_t> ticks;
    std::vector<int64_t> trace_ticks;
    for (int timed = 0; timed < 41; ++timed) {
      game.eye[0] += 0.05f;
      game.Frame(false);
      ticks.push_back(game.capture_ticks);
      trace_ticks.push_back(game.trace_ticks);
    }
    std::printf("H %-9s a still draw: %.0f ns, Trace %.1f us a frame (600 objects of 5 meshes, %u still captures, %u moving triangles in the last frame)\n", NAMES[style],
                median(ticks) * 1e9 / 600.0, median(trace_ticks) * 1e6, test_scene.still_captures,
                test_scene.moving_triangles);
  }
  // 600 casters of 5 meshes behind the camera in one shadow map: captured every frame (a base's: the first of a mesh alone), placed.
  for (const bool every : {true, false}) {
    game.Begin(CRY_ONE, false);
    game.maps = 1;
    game.every_caster = every;
    for (int index = 0; index < 600; ++index) {
      game.Add({.name = "a caster", .mesh = static_cast<UINT>(index % 5), .place = {static_cast<float>(index % 30) * 2.f, -80.f - (static_cast<float>(index / 30) * 2.f), 0.f},
                .drawn = false, .casts = true});
    }
    // One in view: the shadow maps' draws wait for the main view's.
    game.Add({.name = "an object", .mesh = 6, .place = {0.f, 2.f, 0.f}});
    test_scene.read = false;
    for (int warm = 0; warm < 40; ++warm) game.Frame(false);
    std::vector<int64_t> ticks;
    std::vector<int64_t> trace_ticks;
#ifndef PLACES_BASE
    core::internal::runtime.object_report = {};
#endif
    for (int timed = 0; timed < 41; ++timed) {
      game.Frame(false);
      ticks.push_back(game.capture_ticks);
      trace_ticks.push_back(game.trace_ticks);
    }
    std::printf("H a still caster's draw, %s: %.0f ns, Trace %.1f us a frame (600 of 5 meshes, %u moving triangles in the last frame)\n", every ? "captured every frame" : "placed",
                median(ticks) * 1e9 / 600.0, median(trace_ticks) * 1e6, test_scene.moving_triangles);
#ifndef PLACES_BASE
    CHECK(core::internal::runtime.object_report.moved == 0);
#endif
#ifdef PLACES_BASE
    break;
#endif
  }
  game.maps = SHADOW_MAPS;
#ifndef PLACES_BASE
  for (const size_t buffers : {size_t{500}, size_t{5000}}) {
    const auto costs = game.WriteCost(buffers, 41);
    std::printf("H a constant buffer's write: %.0f ns, its copy %.0f ns more (%zu buffers)\n", costs[0], costs[1], buffers);
  }
  // F.
  const uint32_t lost_ours = Fence(true);
  const uint32_t lost_remix = Fence(false);
  std::printf("F fence pieces that stand and were lost in 400 frames: %u; with Remix's distance from rest: %u\n", lost_ours, lost_remix);
  CHECK(lost_ours == 0);
  CHECK(lost_remix > 0);
  // G: 1500 meshes at once (Unreal's, each bent otherwise) under a budget of 30 a frame (its own numbers told).
  {
    places::Budget budget;
    budget.Begin(1, 1.0 / 60.0, true);
    CHECK(budget.room == 2000000);
    budget.Begin(31, 1.0 / 60.0, false);
    CHECK(budget.room == 500000);
    budget.Begin(32, 10.0, false);
    CHECK(budget.room == 1500000);
    game.Begin(UE_421, false);
    for (int index = 0; index < 1500; ++index) {
      game.Add({.name = "an object", .mesh = static_cast<UINT>(index % 5), .place = {static_cast<float>(index % 40) * 2.f, static_cast<float>(index / 40) * 2.f, 0.f},
                .bend = 0.001f * static_cast<float>(index)});
    }
    test_scene.read = false;
    uint32_t most = 0;
    uint32_t captured = 0;
    uint32_t frames = 0;
    constexpr uint32_t ROOM = 30 * TRIANGLES;
    for (; frames < 200 && captured < 1500; ++frames) {
      {
        const std::unique_lock lock(core::internal::runtime.mutex);
        core::internal::runtime.mesh_budget.room = ROOM;
      }
      const Counts counts = game.Frame(false);
      most = std::max(most, test_scene.still_triangles);
      captured += counts.still;
    }
    std::printf("G 1500 meshes, room for %u triangles a frame: %u at most in one, all in after %u frames\n", ROOM, most, frames);
    CHECK(most <= ROOM + TRIANGLES);
    CHECK(captured == 1500);
    CHECK(frames <= (1500 * TRIANGLES / ROOM) + 2);
  }
#endif
  for (int form = 0; form < STREAMS; ++form) PlayStreams(&game, static_cast<Streams>(form));
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
