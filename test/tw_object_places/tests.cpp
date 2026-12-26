/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The list of a game's things by their matrix (src/games/twattila/object_places.hpp, Host::object_engine): rt_core.hpp's own Capture and
// Trace on the graphics card over a small scene drawn the way each engine draws, the helper's own shaders behind it (tw_rays_stand_in.hpp):
//   cry_own     CryEngine, a constant buffer an object, written when it moves;
//   cry_one     one buffer written again for every draw, the place counted from the camera;
//   cry_pool    the same from eight buffers in turn;
//   ue_421      Unreal 4.21: an object's constants from a pool of buffers, written once and when it moves;
//   ue_423      Unreal 4.23: the objects' rows in one structured buffer, their numbers in a dynamic vertex stream, a compute shader
//               that writes the changed rows;
//   ue_joined   the same, one draw for all objects of a mesh;
//   ue_static   ue_423 with a stream that isn't dynamic.
// The judge is NVIDIA's rule in doubles (Judge); the triangles in the rays' scene are its list's, corners within 5 mm. Bars (B1 is in each:
// all that was drawn is in the scene):
//   B2  2,000 random frames in each style: things come, go, move, turn; the camera turns, walks, jumps; frames not traced, requests refused;
//   B3  5,000 frames out of view: there; taken away in view: gone in the first frame;   B4  a cut, a look back;   B5  10,000 things;
//   B6  pieces round one point;   B7  a mesh's last thing goes, in view and out of it;   B8  the view test in C++ is rt_kept_view's;   B9  a tiny first copy;
//   B10 a buffer or a leaf's mask written again, a buffer freed and taken again;   B11 matrices that can't be read;   B12 lost read-backs, many rows, another level;
//   B13 a shape that changes;   B14 one mesh to the view and the shadow maps;   B16 rt_place without a list writes what it wrote before;
//   B17 a mesh is captured once;   B19 a sky is emptied;   B20 many shapes round one point;   B21 a full room;   B22 casters beside known
//   still things alone;   B23 a scene that no frame draws any more;   B24 a frame that comes to no trace, then one that does;   B25 captures to
//   one place in one submission, a read of each before the next one;   B26 a still mesh cut out by its pixel shader's mask, first drawn with
//   Leaf Micromaps off or their room full, keeps its holes;   B27 a mesh the helper has no room for waits for it;   L two materials whose masks are scaled otherwise;   I what is captured every frame: once, in every pass and map.
// Planted faults (faults.py: one build with all of them, chosen by `fault <n>`; each must FAIL its bar).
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
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "kept_boxes.h"
#include "place.h"
#include "place_base.h"
#include "place_claimed.h"

#include "test/tw_device.hpp"
#include "test/tw_rays_stand_in.hpp"
#include "src/games/twwarhammer3/rt_outside_view_gs.h"

#define Prepare PrepareForTest
#define TraceScene TraceSceneForTest
#define ReadRoom ReadRoomForTest
#include "src/games/twattila/rt_core.hpp"
#undef ReadRoom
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
// The planted fault (0: none): faults.py's in the add-on's files (tw_fault), and these in the helper's part and the game's.
static int planted = 0;
enum HelperFault { FAULT_CLAIMED = 101, FAULT_NOT_LISTED, FAULT_WHILE_PLACED, FAULT_NO_PRESENT, FAULT_OTHER_READ };
namespace places = twattila::object_places;

extern "C" __declspec(dllexport) const char* const NAME = "Object places test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  if (level <= 2) std::printf("log: %s\n", message);
}
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, reshade::api::effect_runtime*, const char*, const char*, char*, size_t*) { return false; }

namespace {

enum Style { CRY_OWN, CRY_ONE, CRY_POOL, UE_421, UE_423, UE_JOINED, UE_STATIC, STYLES };
constexpr std::array<const char*, STYLES> NAMES = {"cry_own", "cry_one", "cry_pool", "ue_421", "ue_423", "ue_joined", "ue_static"};
constexpr UINT TARGET_SIZE = 64;
constexpr UINT SHADOW_SIZE = 128;
constexpr UINT SHADOW_MAPS = 4;
constexpr UINT TRIANGLES = 6;
constexpr UINT CORNERS = TRIANGLES * 3;
constexpr UINT MESHES = 10;
constexpr UINT SECTION = 9;  // CryEngine's buffer again from index SECTION_INDEX on
constexpr UINT SECTION_INDEX = 5000;
constexpr UINT SECTION_VERTEX = 6000;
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
Buffer<float4> output : register(t0);
RWBuffer<float4> output_read : register(u0);
[numthreads(64, 1, 1)] void read_output(uint3 id : SV_DispatchThreadID) { output_read[id.x] = output[id.x]; }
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
  bool casts = false;        // drawn into every shadow map (CryEngine's styles); not `drawn`: there alone
  UINT material = 0;              // its pixel shader's constants: 1 or 2 (0: none), the scale of its mask's UV
  bool sky = false;               // rt_skies empties it
  bool every_frame = false;       // the host has it captured every frame (skinned, waving)
  uint32_t passes = 1;            // the picture's passes that draw it
  bool cut_out = false;           // by a mask, its cut-off the picture's own in the picture, the shadow maps' in them
  bool clipped = false;           // by the mask of its pixel shader (SceneShader::clip_cut_outs)
  uint32_t run = 1;               // instances of one draw without rows of their own, all at its place
  uint32_t stray = 0;             // drawn without indices while index buffer 1 or 2 is still bound (0: with indices)
  bool written = false;  // its constants as they are now
  ComPtr<ID3D11Buffer> constants;
  uint32_t number = UINT32_MAX;
};

static std::array<float, MESHES> mesh_shift = {};  // written into the buffer: along x, metres
static UINT shift_from = 0;                        // the first corner of a mesh that is written so

Vector Corner(UINT mesh, UINT corner) {
  if (mesh == 6 || mesh == 7) {
    // Round its place on every side: six corners of a cube of 2 m and more.
    constexpr std::array<Vector, 6> CUBE = {{{-1.f, -1.f, -1.f}, {1.f, -1.f, 1.f}, {-1.f, 1.f, 1.f}, {1.f, 1.f, -1.f}, {1.f, 1.f, 1.f}, {-1.f, -1.f, 1.f}}};
    return CUBE[(corner + (corner / 3)) % CUBE.size()];
  }
  const float at = static_cast<float>((mesh * CORNERS) + corner);
  return {(std::sin(at * 1.7f) * 0.8f) + (corner >= shift_from ? mesh_shift[mesh] : 0.f) + (mesh == 8 ? 50.f : 0.f), std::cos(at * 2.3f) * 0.8f, 0.2f + (0.7f * std::abs(std::sin(at * 0.9f)))};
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
  uint32_t drawn_missing = 0;
  uint32_t still = 0;    // captures
  uint32_t moving = 0;   // triangles
};

std::array<Vector, 3> Axes(const Object& object) {
  const float c = std::cos(object.turn) * object.scale;
  const float s = std::sin(object.turn) * object.scale;
  return {{{c, s, 0.f}, {-s, c, 0.f}, {0.f, 0.f, object.scale}}};  // the object's x, y and z in the world
}

// NVIDIA's rule in doubles over what the game drew: dxvk-remix a437ee8, rtx_draw_call_tracker.cpp findOrCreateReplacementInstance
// (:237-358) and garbageCollectReplacementInstances (:541-616), its box test exact (place_card::Meets). Ours in it, each with its record: a
// mesh the rays don't have can't stand (a refused request, a mesh written again), a box comes back at the next trace, and 30 presents without a
// draw of the scene are a loading screen (Update): nothing of it is known any more.
class Judge {
 public:
  struct Mesh {
    bool known = false;      // in the rays' scene
    bool captured = false;   // in this frame
    bool asked = false;      // its box, in an earlier trace
    bool back = false;
  };
  struct Thing {
    size_t object = 0;
    UINT mesh = 0;
    Object as;  // where it stands
    place_card::Vector middle = {};
    uint64_t created = 0;
    uint64_t seen = 0;
    uint64_t moved = 0;
    bool unsure = false;  // the box answers otherwise 0.1 % larger or smaller
  };
  using Key = std::tuple<UINT, float, float, float, float, float, float>;

  static Key KeyOf(UINT mesh, const Object& object) { return {mesh, object.bend, object.place[0], object.place[1], object.place[2], object.turn, object.scale}; }

  void Draw(size_t index, const Object& object, UINT mesh, uint64_t frame) {
    Mesh& state = meshes[{mesh, object.bend}];
    if (!state.known && !state.captured) state = {.captured = true};
    const auto same = by_key_.find(KeyOf(mesh, object));
    if (same != by_key_.end()) {
      things[same->second].seen = frame;
      return;
    }
    const place_card::Vector middle = MiddleOf(object, mesh);
    size_t nearest = SIZE_MAX;
    double distance = 0.25;  // uniqueObjectDistance squared, metres
    for (size_t other = 0; state.back && other < things.size(); ++other) {
      const Thing& thing = things[other];
      if (thing.mesh != mesh || thing.seen == frame || !meshes[{thing.mesh, thing.as.bend}].back) continue;
      double squared = 0.0;
      for (size_t axis = 0; axis < 3; ++axis) squared += (thing.middle[axis] - middle[axis]) * (thing.middle[axis] - middle[axis]);
      if (squared >= distance) continue;
      distance = squared;
      nearest = other;
    }
    if (nearest == SIZE_MAX) {
      nearest = things.size();
      things.push_back({.created = frame});
    } else {
      by_key_.erase(KeyOf(things[nearest].mesh, things[nearest].as));
      things[nearest].moved = frame;
    }
    Thing& thing = things[nearest];
    thing.object = index;
    thing.mesh = mesh;
    thing.as = object;
    thing.middle = middle;
    thing.seen = frame;
    by_key_[KeyOf(mesh, object)] = nearest;
  }

  // The trace after the frame's draws.
  void Trace(const Matrix& view_projection, const Vector& eye, uint64_t frame, bool accepted) {
    for (auto& [key, mesh] : meshes) {
      mesh.back = mesh.back || (mesh.asked && !mesh.captured);
      mesh.asked = mesh.asked || mesh.captured;
    }
    const bool cut = std::hypot(eye[0] - traced_[0], eye[1] - traced_[1], eye[2] - traced_[2]) > 3.f;
    const bool most = things.size() >= 10'000;
    const place_card::View view = {.rows = view_projection};
    Erase([&](Thing& thing) {
      thing.unsure = false;
      if (thing.seen == frame) return false;
      const Mesh& mesh = meshes[{thing.mesh, thing.as.bend}];
      if (cut || most || thing.created == thing.seen || thing.moved == thing.seen || (!mesh.known && !mesh.captured)) return true;
      if (!mesh.back) return false;
      const place_card::Box box = BoxOf(thing.mesh, thing.as.bend);
      const place_card::Rows rows = RowsOf(thing.as);
      const bool in_view = Meets(box, rows, view, 1.0);
      thing.unsure = in_view != Meets(box, rows, view, 1.001) || in_view != Meets(box, rows, view, 0.999);
      asked += 1;
      unsure += (thing.unsure ? 1 : 0);
      return in_view && !thing.unsure;
    });
    if (accepted) {
      traced_ = eye;
      for (auto& [key, mesh] : meshes) mesh.known = mesh.known || mesh.captured;
    }
  }
  void EndFrame(bool scene_drawn) {
    for (auto& [key, mesh] : meshes) mesh.captured = false;
    sceneless_ = (scene_drawn ? 0 : sceneless_ + 1);
    if (sceneless_ == 30) {
      things.clear();
      meshes.clear();
      by_key_.clear();
    }
  }
  void Erase(const auto& gone) {
    for (size_t index = 0; index < things.size();) {
      if (!gone(things[index])) {
        ++index;
        continue;
      }
      by_key_.erase(KeyOf(things[index].mesh, things[index].as));
      if (index + 1 != things.size()) {
        things[index] = std::move(things.back());
        by_key_[KeyOf(things[index].mesh, things[index].as)] = index;
      }
      things.pop_back();
    }
  }
  [[nodiscard]] static place_card::Box BoxOf(UINT mesh, float bend) {
    place_card::Box box = {.low = {1e9f, 1e9f, 1e9f}, .high = {-1e9f, -1e9f, -1e9f}};
    for (UINT corner = 0; corner < CORNERS; ++corner) {
      Vector position = Corner(mesh, corner);
      position[2] += bend;
      for (size_t axis = 0; axis < 3; ++axis) {
        box.low[axis] = std::min(box.low[axis], position[axis]);
        box.high[axis] = std::max(box.high[axis], position[axis]);
      }
    }
    return box;
  }
  [[nodiscard]] static place_card::Rows RowsOf(const Object& object) {
    const auto axes = Axes(object);
    place_card::Rows rows = {};
    for (size_t row = 0; row < 3; ++row) {
      for (size_t axis = 0; axis < 3; ++axis) rows[(row * 4) + axis] = axes[axis][row];
      rows[(row * 4) + 3] = object.place[row];
    }
    return rows;
  }
  [[nodiscard]] static place_card::Vector MiddleOf(const Object& object, UINT mesh) {
    const place_card::Box box = BoxOf(mesh, object.bend);
    const place_card::Rows rows = RowsOf(object);
    place_card::Vector middle = {};
    for (size_t row = 0; row < 3; ++row) {
      middle[row] = rows[(row * 4) + 3];
      for (size_t axis = 0; axis < 3; ++axis) middle[row] += double{rows[(row * 4) + axis]} * (double{box.low[axis]} + box.high[axis]) * 0.5;
    }
    return middle;
  }

  std::vector<Thing> things;
  std::map<std::pair<UINT, float>, Mesh> meshes;
  uint64_t asked = 0;
  uint64_t unsure = 0;

 private:
  std::map<Key, size_t> by_key_;
  Vector traced_ = {};
  uint32_t sceneless_ = 0;  // presents since the last that drew the scene
};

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
    device_.native->CreateShaderResourceView(Texture(4, 4, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE).Get(), nullptr, mask_.GetAddressOf());
    bridge.ray_tracing = true;
    bridge.width = TARGET_SIZE;
    bridge.height = TARGET_SIZE;
    bridge.input_width = TARGET_SIZE;
    bridge.input_height = TARGET_SIZE;
    bridge.rt_vertices.texture = Texture(twattila::dlaa_bridge::RT_TRANSFER_WIDTH, 1024, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
    device_.native->CreateShaderResourceView(bridge.rt_vertices.texture.Get(), nullptr, bridge.rt_vertices.srv.GetAddressOf());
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
    judge = {};
    shadow_reach = 1e9f;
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
        .clip_relative = true,
    };
    unreal_ = style >= UE_421;
    scene_buffer_ = style >= UE_423;
    static constexpr places::Engine TEST_SCATTER = {.metres = 0.01f, .other_constants = true, .scatter_shader = 1};
    host.object_engine = (scene_buffer_ ? &TEST_SCATTER : (unreal_ ? &places::UNREAL_4_21 : &places::CRYENGINE));
    host.boxes_shader = __rt_object_boxes;
    host.keep_placed = true;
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
    vertex_buffers_.clear();
    if (unreal_) {
      std::vector<Vector> all;
      for (UINT mesh = 0; mesh < MESHES; ++mesh) {
        const auto corners = MeshCorners(mesh);
        vertex_buffers_.push_back(Buffer(corners.data(), CORNERS * 12, D3D11_BIND_VERTEX_BUFFER));
        all.insert(all.end(), corners.begin(), corners.end());
      }
      vertex_buffers_.push_back(Buffer(all.data(), all.size() * 12, D3D11_BIND_VERTEX_BUFFER));  // by_base
    } else {
      vertex_buffers_.push_back(Buffer(AllCorners().data(), (SECTION_VERTEX + CORNERS) * 12, D3D11_BIND_VERTEX_BUFFER));
    }
    std::vector<uint16_t> indices(SECTION_INDEX + CORNERS);
    std::iota(indices.begin(), indices.begin() + CORNERS, uint16_t{0});
    std::iota(indices.begin() + SECTION_INDEX, indices.end(), uint16_t{SECTION_VERTEX});
    index_buffer_ = Buffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
    other_indices_ = Buffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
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
    if (object.constants && unreal_) pool_.push_back(std::move(object.constants));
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
  void Forget() {
    judge = {};
    {
      const std::unique_lock lock(core::internal::runtime.mutex);
      core::internal::ForgetScene();
    }
    twattila::dlaa_bridge::ResetScene();
    test_scene.never_listed = planted == FAULT_NOT_LISTED;
    test_scene.listed_while_placed = planted == FAULT_WHILE_PLACED;
  }

  // How the add-on reads a stream output before it writes the same place again: a copy for the processor (a plant's facts, the particle
  // lights), a copy on the card (a left out mesh's corners), a compute shader (the soldiers' batch). None of them waits here.
  enum Read { COPY_STAGING, COPY_CARD, COMPUTE, READS };
  static constexpr UINT READ_SLOTS = 4;
  using Corners4 = std::array<std::array<float, 4>, CORNERS>;
  // The first mesh's corners in the capture buffer, as they are now, into `slot`.
  void ReadCapture(Read how, UINT slot) {
    if (!slot_views_[0]) {
      const auto make = [&](const D3D11_BUFFER_DESC& desc, ComPtr<ID3D11Buffer>* buffer) { CHECK(SUCCEEDED(device_.native->CreateBuffer(&desc, nullptr, buffer->GetAddressOf()))); };
      make({.ByteWidth = READ_SLOTS * sizeof(Corners4), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ}, &slots_staging_);
      make({.ByteWidth = READ_SLOTS * sizeof(Corners4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS}, &slots_card_);
      for (UINT index = 0; index < READ_SLOTS; ++index) {
        D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
        desc.Buffer = {.FirstElement = index * CORNERS, .NumElements = CORNERS};
        CHECK(SUCCEEDED(device_.native->CreateUnorderedAccessView(slots_card_.Get(), &desc, slot_views_[index].GetAddressOf())));
      }
      const auto code = Compile("read_output", "cs_5_0");
      CHECK(SUCCEEDED(device_.native->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, read_output_.GetAddressOf())));
    }
    const auto& objects_of = core::internal::runtime.objects;
    if (how == COMPUTE) {
      ID3D11ShaderResourceView* no_view = nullptr;
      ID3D11UnorderedAccessView* no_output = nullptr;
      context_->CSSetShader(read_output_.Get(), nullptr, 0);
      context_->CSSetShaderResources(0, 1, objects_of.captured_srv.GetAddressOf());
      context_->CSSetUnorderedAccessViews(0, 1, slot_views_[slot].GetAddressOf(), nullptr);
      context_->Dispatch(1, 1, 1);
      context_->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
      context_->CSSetShaderResources(0, 1, &no_view);
      return;
    }
    const D3D11_BOX range = {.left = 0, .top = 0, .front = 0, .right = sizeof(Corners4), .bottom = 1, .back = 1};
    context_->CopySubresourceRegion((how == COPY_CARD ? slots_card_ : slots_staging_).Get(), 0, slot * sizeof(Corners4), 0, 0, objects_of.captured.Get(), 0, &range);
  }
  // What the reads found; waits for the card.
  [[nodiscard]] std::array<Corners4, READ_SLOTS> TakeReads(Read how) {
    if (how != COPY_STAGING) {
      context_->CopyResource(slots_staging_.Get(), slots_card_.Get());
    }
    std::array<Corners4, READ_SLOTS> found = {};
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context_->Map(slots_staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped))) std::exit(2);
    for (size_t slot = 0; slot < found.size(); ++slot) std::memcpy(&found[slot], static_cast<const uint8_t*>(mapped.pData) + (slot * sizeof(Corners4)), sizeof(Corners4));
    context_->Unmap(slots_staging_.Get(), 0);
    return found;
  }

  // Whether the last frame's rays have object `index` whole.
  [[nodiscard]] bool Holds(size_t index) const {
    Scene scene(twattila::dlaa_bridge::SceneTriangles());
    return std::ranges::all_of(Triangles(objects[index], objects[index].mesh), [&](const TestScene::Triangle& triangle) { return scene.Take(triangle); });
  }
  [[nodiscard]] static size_t SceneSize() { return twattila::dlaa_bridge::SceneTriangles().size(); }

  // The game draws what reaches into the view, boxes `size` times as large.
  void DrawInView(double size) {
    const place_card::View view = {.rows = ViewProjection(eye, yaw)};
    for (Object& object : objects) object.drawn = object.exists && Meets(Judge::BoxOf(object.mesh, object.bend), Judge::RowsOf(object), view, size);
  }

  // The vertex buffer's bytes written again as the meshes are now, with ReShade's event.
  void WriteCorners(size_t first, size_t bytes) {
    const auto corners = AllCorners();
    const size_t end = std::min(corners.size() * 12, (bytes == SIZE_MAX ? bytes : first + bytes));
    const D3D11_BOX box = {.left = static_cast<UINT>(first), .top = 0, .front = 0, .right = static_cast<UINT>(end), .bottom = 1, .back = 1};
    context_->UpdateSubresource(vertex_buffers_[0].Get(), 0, &box, reinterpret_cast<const uint8_t*>(corners.data()) + first, 0, 0);
    core::internal::OnIndexWrite(&device_, {reinterpret_cast<uint64_t>(vertex_buffers_[0].Get())}, first, end - first, core::internal::INDEX_UPDATE);
  }
  // The game writes into Unreal's buffer of `mesh` (ReShade's event alone: the bytes come with Freed).
  void Rewritten(UINT mesh) {
    core::internal::OnIndexWrite(&device_, {reinterpret_cast<uint64_t>(vertex_buffers_[mesh].Get())}, 0, CORNERS * 12, core::internal::INDEX_UPDATE);
  }
  // The same with the bytes, as the mesh is now.
  void Reshaped(UINT mesh) {
    context_->UpdateSubresource(vertex_buffers_[mesh].Get(), 0, nullptr, MeshCorners(mesh).data(), 0, 0);
    Rewritten(mesh);
  }
  // Unreal's buffer of `mesh` is destroyed, and another made at its address holds what the mesh is now. What nobody draws of the old one
  // goes with it [OURS OP-340: a mesh is told by its buffers' addresses].
  void Freed(UINT mesh) {
    core::internal::OnDestroyMeshBuffer(&device_, {reinterpret_cast<uint64_t>(vertex_buffers_[mesh].Get())});
    context_->UpdateSubresource(vertex_buffers_[mesh].Get(), 0, nullptr, MeshCorners(mesh).data(), 0, 0);
    judge.Erase([&](const Judge::Thing& thing) { return thing.mesh == mesh; });
    std::erase_if(judge.meshes, [&](const auto& entry) { return entry.first.first == mesh; });
  }

  // The game writes the leaves' mask (ReShade's event alone).
  void MaskWritten() {
    ComPtr<ID3D11Resource> texture;
    mask_->GetResource(texture.GetAddressOf());
    twattila::hit_textures::pages.Written(texture.Get());
  }

  Counts Frame() {
    const uint64_t now = core::internal::runtime.frame;
    expected_.clear();
    const Matrix full = ViewProjection(eye, yaw);
    const Matrix zero = ViewProjection({}, yaw);
    camera_ = {.view_projection = full, .inverse_view_projection = Inverse(full), .position = eye};
    camera_.relative_inverse = core::RelativeInverse(camera_);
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
    for (size_t at = 0; at < draws.size();) {
      size_t joined = 1;
      const auto same = [&](const Object& other) { return other.mesh == objects[draws[at]].mesh && other.bend == objects[draws[at]].bend; };
      while (style_ == UE_JOINED && at + joined < draws.size() && same(objects[draws[at + joined]])) ++joined;
      Object& object = objects[draws[at]];
      Bind(&object, at);
      action::CommandContext<action::DrawIndexedArguments> command = {
          .cmd_list = &cmd_list_, .arguments = {.index_count = CORNERS, .instance_count = static_cast<uint32_t>(joined) * object.run, .first_index = (object.mesh == SECTION ? SECTION_INDEX : 0u),
                                              .vertex_offset = static_cast<int32_t>((by_base && object.mesh != SECTION) ? object.mesh * CORNERS : 0u)}};
      const size_t moving = (object.moves ? 1 : 0);
      context_->VSSetShader(vertex_shaders_[moving].Get(), nullptr, 0);
      core::SceneShader shader = {.hash = hashes_[moving], .dynamic = object.every_frame};
      shader.every_draw = every_draw && object.every_frame;
      static const core::MaskTransform MASK = [] {
        core::MaskTransform mask;
        mask.registers = {{.slot = 3, .index = 0}};
        return mask;
      }();
      if (object.material != 0) {
        shader.mask_transform = &MASK;
        context_->PSSetConstantBuffers(3, 1, materials_[object.material - 1].GetAddressOf());
      }
      static const core::MaskLimit CUT_OFF = core::LimitAt(0.4f);
      if (object.cut_out) CutOut(&shader, &CUT_OFF);
      if (object.clipped) {
        shader.clip_cut_outs = true;
        context_->PSSetShaderResources(0, 1, mask_.GetAddressOf());
      }
      const uint32_t read = core::internal::runtime.object_report.read;
      if (object.stray != 0) {
        action::CommandContext<action::DrawArguments> plain = {.cmd_list = &cmd_list_, .arguments = {.vertex_count = CORNERS, .instance_count = 1}};
        context_->IASetIndexBuffer((object.stray == 1 ? index_buffer_ : other_indices_).Get(), DXGI_FORMAT_R16_UINT, 0);
        core::internal::Capture(plain, shader);
        context_->IASetIndexBuffer(index_buffer_.Get(), DXGI_FORMAT_R16_UINT, 0);
      } else {
        for (uint32_t pass = 0; pass < object.passes; ++pass) core::internal::Capture(command, shader);
      }
      const uint32_t things = core::internal::runtime.object_report.read - read;
      CHECK(things == 0 || things == joined * object.passes);
      for (size_t instance = 0; instance < joined; ++instance) {
        const size_t index = draws[at + instance];
        if (things != 0) {
          judge.Draw(index, objects[index], objects[index].mesh, now);
        }
        // Not read (yet): the frame's alone.
        if (strict || things == 0) Expect(index);
      }
      at += joined;
    }
    const bool shadows_drawn = !unreal_ && DrawShadows(now);
    Counts counts;
    if (traced) {
#ifndef STREAMS_PARENT
      core::internal::runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
#endif
      // The stand-in never takes the masks' pages: the scene goes to it, the trace doesn't count (rt_core.hpp Trace).
      const bool counts_as_traced = !test_scene.refuse && (!twattila::hit_textures::pages.MasksOnTheirWay() || core::internal::TracedLately());
      CHECK(core::Trace(context_, nullptr, camera_) == counts_as_traced);
      judge.Trace(full, eye, now, !test_scene.refuse);
      if (!test_scene.refuse) {
        counts = Compare(now);
      }
    }
    judge.EndFrame(!draws.empty() || shadows_drawn);
    last = counts;
    for (Object& object : objects) object.moves = false;
    context_->ClearState();
    // Not by the clock: on a busy PC a new scene comes over a second after the last one, a missed load to kept_casters::SceneReturn.
    core::internal::runtime.scene_tick = GetTickCount64();
    core::Update(SETTINGS);
    if (masks_there) {
      core::internal::runtime.masks_wait = false;
    }
    // The game's present submits the frame. Without it a frame that came to no trace and the next one are one submission, and of two stream outputs
    // to one place in it the first one's corners stayed in half of B24's rounds (NVIDIA 595.79, RTX 5090): a mesh stood where the eye had been.
    if (presents && planted != FAULT_NO_PRESENT) {
      context_->Flush();
    }
    ++frame_;
    return counts;
  }

  std::vector<Object> objects;
  std::vector<size_t> order;
  Vector eye = {0.f, -30.f, 6.f};
  float yaw = 0.f;
  std::string missing_names;
  std::string extra_names;  // since they were told last
  Judge judge;
  Counts last;
  bool traced = true;
  bool masks_there = false;  // after a frame without leaves: the traces count although no helper takes the masks
  bool presents = true;  // false: the next frame goes into the same submission
  bool strict = false;  // the scene is what was drawn, no more: the judge isn't asked
  bool by_base = false;  // the meshes of one vertex buffer by the draw's base vertex alone
  bool every_draw = false;  // the host says SceneShader::every_draw of what is captured every frame
  float shadow_reach = 1e9f;  // metres from the eye that the shadow maps reach
  UINT unread_mesh = UINT32_MAX;  // its things' constants aren't known

  ComPtr<ID3D11Buffer> Dynamic(UINT bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = bind, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
    return Made(desc, reshade::api::memory_heap::cpu_to_gpu);
  }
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
      std::array<reshade::api::input_element, 2> described = {{
          {.semantic = semantic, .semantic_index = 0, .buffer_binding = 0},
          {.semantic = semantic, .semantic_index = 13, .buffer_binding = 1, .instance_step_rate = (unreal_ ? 1u : 0u)},
      }};
      const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = count, .data = described.data()};
      places::internal::OnInitPipeline(&device_, {}, 1, &subobject, {reinterpret_cast<uint64_t>(layout.Get())});
    }
  }
  ComPtr<ID3D11Buffer> Buffer(const void* data, size_t bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device_.native->CreateBuffer(&desc, &initial, buffer.GetAddressOf()))) std::exit(2);
    return buffer;
  }
  ComPtr<ID3D11Buffer> Loose(UINT bytes, UINT bind = D3D11_BIND_CONSTANT_BUFFER) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    return Made(desc, reshade::api::memory_heap::gpu_only);
  }
  ComPtr<ID3D11Buffer> Made(const D3D11_BUFFER_DESC& desc, reshade::api::memory_heap heap) {
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device_.native->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()))) std::exit(2);
    const auto usage = ((desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0 ? reshade::api::resource_usage::constant_buffer : reshade::api::resource_usage::vertex_buffer);
    // The one that was at its address before is gone.
    places::internal::OnDestroyResource(&device_, {reinterpret_cast<uint64_t>(buffer.Get())});
    places::internal::OnInitResource(&device_, reshade::api::resource_desc(desc.ByteWidth, heap, usage), nullptr, usage, {reinterpret_cast<uint64_t>(buffer.Get())});
    return buffer;
  }
  ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, UINT bind) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind};
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device_.native->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))) std::exit(2);
    return texture;
  }
 public:
  // As the game writes it, with ReShade's events.
  void Write(ID3D11Buffer* buffer, const void* data, size_t bytes) {
    [[maybe_unused]] const reshade::api::resource handle = {reinterpret_cast<uint64_t>(buffer)};
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    if (desc.Usage == D3D11_USAGE_DEFAULT) {
      std::vector<std::byte> all(desc.ByteWidth);
      std::memcpy(all.data(), data, std::min<size_t>(bytes, all.size()));
      places::internal::OnUpdateBuffer(&device_, all.data(), handle, 0, all.size());
      context_->UpdateSubresource(buffer, 0, nullptr, all.data(), 0, 0);
      return;
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context_->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) std::exit(2);
    places::internal::OnMapBuffer(&device_, handle, 0, UINT64_MAX, reshade::api::map_access::write_discard, &mapped.pData);
    std::memcpy(mapped.pData, data, bytes);
    places::internal::OnUnmapBuffer(&device_, handle);
    context_->Unmap(buffer, 0);
  }

 private:
  // The rays' triangles, each taken once.
  class Scene {
   public:
    explicit Scene(std::vector<TestScene::Triangle> triangles) : triangles_(std::move(triangles)), taken_(triangles_.size()) {
      std::ranges::sort(triangles_, {}, [](const TestScene::Triangle& triangle) { return triangle[0][0]; });
    }
    bool Take(const TestScene::Triangle& triangle) {
      constexpr float ROOM = 0.005f;
      const auto first = std::ranges::lower_bound(triangles_, triangle[0][0] - ROOM, {}, [](const TestScene::Triangle& other) { return other[0][0]; });
      for (size_t index = first - triangles_.begin(); index < triangles_.size() && triangles_[index][0][0] <= triangle[0][0] + ROOM; ++index) {
        if (taken_[index]) continue;
        bool same = true;
        for (size_t value = 0; value < 9 && same; ++value) same = std::abs(triangle[value / 3][value % 3] - triangles_[index][value / 3][value % 3]) < ROOM;
        if (!same) continue;
        taken_[index] = true;
        return true;
      }
      return false;
    }
    [[nodiscard]] std::vector<TestScene::Triangle> Left() const {
      std::vector<TestScene::Triangle> left;
      for (size_t index = 0; index < triangles_.size(); ++index) {
        if (!taken_[index]) left.push_back(triangles_[index]);
      }
      return left;
    }

   private:
    std::vector<TestScene::Triangle> triangles_;
    std::vector<bool> taken_;
  };
  static std::vector<Vector> MeshCorners(UINT mesh) {
    std::vector<Vector> corners;
    for (UINT corner = 0; corner < CORNERS; ++corner) {
      corners.push_back(Corner(mesh, corner));
      for (float& value : corners.back()) value *= 100.f;
    }
    return corners;
  }
  static std::vector<Vector> AllCorners() {
    std::vector<Vector> corners(SECTION_VERTEX + CORNERS);
    for (UINT mesh = 0; mesh < MESHES; ++mesh) {
      for (UINT corner = 0; corner < CORNERS; ++corner) corners[(mesh == SECTION ? SECTION_VERTEX : mesh * CORNERS) + corner] = Corner(mesh, corner);
    }
    return corners;
  }
  static std::vector<TestScene::Triangle> Triangles(const Object& object, UINT mesh) {
    const auto axes = Axes(object);
    std::vector<TestScene::Triangle> triangles(TRIANGLES);
    for (UINT corner = 0; corner < CORNERS; ++corner) {
      Vector local = Corner(mesh, corner);
      local[2] += object.bend;
      for (size_t axis = 0; axis < 3; ++axis) {
        triangles[corner / 3][corner % 3][axis] = (axes[0][axis] * local[0]) + (axes[1][axis] * local[1]) + (axes[2][axis] * local[2]) + object.place[axis];
      }
    }
    // No ray meets one without an area.
    std::erase_if(triangles, [](const TestScene::Triangle& triangle) { return triangle[0] == triangle[1] && triangle[0] == triangle[2]; });
    return triangles;
  }
  void Expect(size_t index) {
    if (!objects[index].sky && std::ranges::find(expected_, index) == expected_.end()) expected_.push_back(index);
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
    places::Scattered(context_, groups, true);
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
    if (object->mesh == unread_mesh) {
      places::internal::contents.at(reinterpret_cast<uint64_t>(own)).valid = false;
      object->written = false;
    }
    return own;
  }

  void CutOut(core::SceneShader* shader, const core::MaskLimit* limit) {
    shader->foliage = true;
    shader->mask_slot = 0;
    shader->mask_limit = limit;
    context_->PSSetShaderResources(0, 1, mask_.GetAddressOf());
  }

  // The casters into each shadow map, from a light above the scene. Whether there were any.
  bool DrawShadows(uint64_t now) {
    bool drawn = false;
    std::array<std::array<float, 4>, 14> light = {};
    const Matrix matrix = ViewProjection({4.f, -90.f, 40.f}, 0.3f);
    std::memcpy(light[0].data(), matrix.data(), sizeof(matrix));
    Write(light_view_.Get(), light.data(), sizeof(light));
    context_->IASetInputLayout(shadow_layout_.Get());
    for (UINT map = 0; map < 2; ++map) {
      for (size_t index = 0; index < objects.size(); ++index) {
        Object& object = objects[index];
        if (!object.exists || !object.casts || std::hypot(object.place[0] - eye[0], object.place[1] - eye[1]) > shadow_reach) continue;
        const UINT stride = 12;
        const UINT offset = object.mesh * CORNERS * 12;
        const std::array<ID3D11Buffer*, 3> buffers = {nullptr, CryConstants(&object, {}), light_view_.Get()};
        context_->IASetVertexBuffers(0, 1, vertex_buffers_[0].GetAddressOf(), &stride, &offset);
        context_->VSSetConstantBuffers(0, 3, buffers.data());
        context_->VSSetShader(shadow_shader_.Get(), nullptr, 0);
        context_->PSSetShader(nullptr, nullptr, 0);
        context_->OMSetRenderTargets(0, nullptr, shadow_maps_[map].Get());
        core::SceneShader shader = {.hash = shadow_hash_, .dynamic = object.every_frame};
        shader.cascade_keep = __rt_outside_view;
        static const core::MaskLimit CUT_OFF = core::LimitAt(0.5f);
        if (object.cut_out) CutOut(&shader, &CUT_OFF);
        action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list_, .arguments = {.index_count = CORNERS, .instance_count = 1}};
        const uint32_t read = core::internal::runtime.object_report.read;
        drawn = true;
        core::internal::Capture(command, shader);
        const bool thing = core::internal::runtime.object_report.read != read;
        CHECK(thing == !object.every_frame);  // whatever the picture shows: nothing, or known still things alone (B22)
        if (thing) judge.Draw(index, object, object.mesh, now);
        if (strict) Expect(index);
      }
    }
    return drawn;
  }

  void Bind(Object* object, size_t draw) {
    const UINT mesh_offset = ((unreal_ || by_base || object->mesh == SECTION) ? 0u : object->mesh * CORNERS * 12);
    ID3D11Buffer* const vertices = vertex_buffers_[unreal_ ? (by_base ? MESHES : object->mesh) : 0].Get();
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

  // The rays' scene against the judge's list and what was captured for the frame alone.
  Counts Compare(uint64_t now) {
    Counts counts = {.still = test_scene.still_captures, .moving = test_scene.moving_triangles};
    Scene scene(twattila::dlaa_bridge::SceneTriangles());
    const auto look = [&](const Object& object, UINT mesh, bool drawn) {
      uint32_t missing = 0;
      for (const auto& triangle : Triangles(object, mesh)) missing += scene.Take(triangle) ? 0 : 1;
      if (missing == 0) return;
      counts.missing += missing;
      counts.drawn_missing += drawn ? missing : 0;
      if (missing_names.find(object.name) == std::string::npos) missing_names += (missing_names.empty() ? "" : ", ") + std::string(object.name);
    };
    for (const size_t index : expected_) {
      for (uint32_t instance = 0; instance < objects[index].run; ++instance) look(objects[index], objects[index].mesh, true);
    }
    if (!strict) {
      for (const auto& thing : judge.things) {
        if (!thing.unsure) look(thing.as, thing.mesh, thing.seen == now);
      }
      judge.Erase([&](const Judge::Thing& thing) {
        if (!thing.unsure) return false;
        const auto triangles = Triangles(thing.as, thing.mesh);
        Scene trial = scene;
        if (!std::ranges::all_of(triangles, [&](const TestScene::Triangle& triangle) { return trial.Take(triangle); })) return true;
        scene = std::move(trial);
        return false;
      });
    }
    const auto left = scene.Left();
    counts.extra = static_cast<uint32_t>(left.size());
    // By the thing it lies nearest to.
    for (const auto& triangle : left) {
      const auto distance = [&](const Object& object) { return std::hypot(triangle[0][0] - object.place[0], triangle[0][1] - object.place[1], triangle[0][2] - object.place[2]); };
      const std::string name = std::ranges::min_element(objects, {}, distance)->name;
      if (extra_names.find(name) == std::string::npos) extra_names += (extra_names.empty() ? "; more than there should be at: " : ", ") + name;
    }
    return counts;
  }

  static inline const core::Settings SETTINGS = {.sun_shadows = true, .casters_out_of_view = true, .debug_log = true, .keep_seen_casters = true};
  static inline core::Camera camera_;
  mock::Device device_;
  mock::CommandList cmd_list_;
  ID3D11DeviceContext* context_ = nullptr;
  Style style_ = CRY_OWN;
  bool marked_ = false;
  bool unreal_ = false;
  bool scene_buffer_ = false;
  uint64_t frame_ = 0;
  std::vector<size_t> expected_;  // of the frame alone
  std::array<uint32_t, 2> hashes_ = {};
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
  ComPtr<ID3D11Buffer> other_indices_;
  ComPtr<ID3D11ShaderResourceView> mask_;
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
  // ReadCapture's.
  ComPtr<ID3D11Buffer> slots_staging_;
  ComPtr<ID3D11Buffer> slots_card_;
  std::array<ComPtr<ID3D11UnorderedAccessView>, READ_SLOTS> slot_views_;
  ComPtr<ID3D11ComputeShader> read_output_;
};

using Triangles = std::vector<TestScene::Triangle>;

struct Worst {
  uint32_t missing = 0;
  uint32_t extra = 0;
  uint32_t drawn_missing = 0;
  uint32_t bad = 0;
  uint32_t still = 0;
  uint32_t frames = 0;
};
Worst Run(Game* game, uint32_t count, const auto& each) {
  Worst worst;
  for (uint32_t index = 0; index < count; ++index) {
    each(index);
    const Counts counts = game->Frame();
    worst.missing = std::max(worst.missing, counts.missing);
    worst.extra = std::max(worst.extra, counts.extra);
    worst.drawn_missing = std::max(worst.drawn_missing, counts.drawn_missing);
    worst.bad += (counts.missing != 0 || counts.extra != 0 || counts.drawn_missing != 0) ? 1 : 0;
    worst.still += counts.still;
    ++worst.frames;
  }
  return worst;
}
Worst Stand(Game* game, uint32_t count) { return Run(game, count, [](uint32_t) {}); }
// Judged: the scene is the judge's list, and holds all that was drawn.
void Tell(Game* game, const char* bar, const std::string& what, const Worst& worst, bool pass = true) {
  const bool good = pass && worst.bad == 0;
  std::printf("%-4s %s %s: %u frames, %u wrong; missing %u, extra %u, drawn and missing %u triangles at most; %u meshes captured%s%s%s\n", bar, good ? "PASS" : "FAIL", what.c_str(), worst.frames,
              worst.bad, worst.missing, worst.extra, worst.drawn_missing, worst.still, game->missing_names.empty() ? "" : "; missing: ", game->missing_names.c_str(), game->extra_names.c_str());
  game->missing_names.clear();
  game->extra_names.clear();
  failures += good ? 0 : 1;
}
void Begin(Game* game, Style style) {
  game->Begin(style, false);
  game->eye = {0.f, -30.f, 1.f};
  game->yaw = 0.f;
  game->traced = true;
  game->strict = false;
  game->missing_names.clear();
  game->extra_names.clear();
}

// B1, B2: random frames.
void Random(Game* game, Style style, uint32_t frames) {
  Begin(game, style);
  std::mt19937 random(2752 + style);
  const auto uniform = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
  game->shadow_reach = 40.f;
  const bool cry = style < UE_421;
  const auto add = [&] {
    game->Add({.name = "a thing", .mesh = static_cast<UINT>(random() % 6), .place = {game->eye[0] + uniform(-45.f, 45.f), game->eye[1] + uniform(-45.f, 45.f), uniform(-3.f, 5.f)},
               .turn = uniform(-3.f, 3.f), .scale = uniform(0.5f, 2.f), .bend = (cry ? 0.f : static_cast<float>(random() % 3) * 0.7f), .casts = cry && random() % 2 == 0});
  };
  for (int index = 0; index < 40; ++index) add();
  std::vector<int> walks(MAX_OBJECTS);
  std::vector<Vector> steps(MAX_OBJECTS);
  float turning = 0.f;
  uint32_t untraced = 0;
  uint32_t refused = 0;
  Worst worst = Run(game, frames, [&](uint32_t frame) {
    if (random() % 12 == 0 && game->objects.size() + 1 < MAX_OBJECTS) add();
    std::vector<size_t> here;
    for (size_t index = 0; index < game->objects.size(); ++index) {
      if (game->objects[index].exists) here.push_back(index);
    }
    if (here.size() > 45) game->Remove(here[random() % here.size()]);
    if (random() % 6 == 0) {
      const size_t index = here[random() % here.size()];
      walks[index] = 1 + static_cast<int>(random() % 30);
      steps[index] = {uniform(-0.3f, 0.3f), uniform(-0.3f, 0.3f), 0.f};
      if (random() % 8 == 0) steps[index] = {uniform(-4.f, 4.f), uniform(-4.f, 4.f), 0.f};  // farther than one frame finds it
    }
    for (const size_t index : here) {
      if (!game->objects[index].exists || walks[index] == 0) continue;
      --walks[index];
      game->Move(index, steps[index], uniform(-0.05f, 0.05f));
    }
    if (random() % 40 == 0) turning = uniform(-0.15f, 0.15f);
    if (random() % 60 == 0) turning = 0.f;
    game->yaw += turning;
    if (random() % 150 == 0) game->yaw += 3.1415927f;
    if (random() % 3 != 0) {
      game->eye[0] += uniform(-0.2f, 0.25f);
      game->eye[1] += uniform(-0.2f, 0.25f);
    }
    if (random() % 200 == 0) game->eye[0] += uniform(5.f, 30.f);
    if (random() % 5 == 0) std::ranges::shuffle(game->order, random);
    game->traced = frame < 3 || random() % 30 != 0;
    test_scene.refuse = frame >= 3 && random() % 30 == 0;
    untraced += game->traced ? 0 : 1;
    refused += test_scene.refuse ? 1 : 0;
    game->DrawInView(1.02);
  });
  test_scene.refuse = false;
  game->traced = true;
  const Judge& judge = game->judge;
  const bool few = judge.unsure * 100 <= judge.asked;
  Tell(game, "B2", std::string(NAMES[style]) + ", random frames (" + std::to_string(untraced) + " not traced, " + std::to_string(refused) + " refused; " + std::to_string(judge.things.size())
                       + " things at the end, " + std::to_string(judge.unsure) + " of " + std::to_string(judge.asked) + " box answers on the edge)",
       worst, few && judge.asked > 1000);
}

// B3: out of view for long; then gone in view.
void OutOfView(Game* game, Style style, uint32_t frames) {
  Begin(game, style);
  const size_t wall = game->Add({.name = "a wall", .mesh = 1, .place = {4.f, 0.f, 0.f}});
  game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
  const size_t behind = game->Add({.name = "a column behind", .mesh = 0, .place = {0.f, -60.f, 0.f}, .drawn = false});
  Worst worst = Stand(game, 4);
  worst.still = 0;
  const Worst away = Run(game, frames, [&](uint32_t) {
    game->yaw = 3.1415927f;
    game->objects[behind].drawn = true;
    game->objects[wall].drawn = game->objects[wall + 1].drawn = false;
  });
  const bool there = game->Holds(wall) && game->Holds(wall + 1);
  Tell(game, "B3", std::string(NAMES[style]) + ", two things out of view, " + (there ? "there" : "GONE"), away, there);
  game->Remove(wall);
  const Worst back = Run(game, 1, [&](uint32_t) {
    game->yaw = 0.f;
    game->objects[wall + 1].drawn = true;
    game->objects[behind].drawn = false;
  });
  Tell(game, "B3", "one of them was taken away meanwhile: gone in the first frame that sees its place", back, !game->Holds(wall));
}

// B4: a cut, and a look back.
void Cut(Game* game) {
  for (const bool jump : {true, false}) {
    Begin(game, CRY_ONE);
    for (int index = 0; index < 12; ++index) {
      game->Add({.name = "a thing", .mesh = static_cast<UINT>(index % 4), .place = {static_cast<float>(index % 4) * 5.f - 8.f, (index < 6 ? 0.f : -60.f), 0.f}, .turn = static_cast<float>(index)});
    }
    Run(game, 4, [&](uint32_t) { game->DrawInView(1.0); });
    Run(game, 4, [&](uint32_t frame) { game->yaw = 3.1415927f; game->DrawInView(1.0); });
    if (jump) game->eye[0] += 4.f;
    const Worst worst = Run(game, 3, [&](uint32_t) {
      game->yaw = 0.f;
      game->DrawInView(1.0);
    });
    uint32_t unseen = 0;
    for (size_t index = 0; index < game->objects.size(); ++index) unseen += (!game->objects[index].drawn && game->Holds(index)) ? 1 : 0;
    Tell(game, "B4", jump ? "a jump of 4 m: what is unseen goes" : "a look back: all stay", worst, jump ? unseen == 0 : unseen == 6);
  }
}

// B5: 10,000 things.
void Most(Game* game) {
  struct Case {
    int things;
    int drawn;
    bool stay;
  };
  for (const auto& [things, drawn, stay] : {Case{10'000, 100, false}, Case{9'999, 100, true}, Case{9'300, 2'300, true}}) {
    Begin(game, CRY_OWN);
    for (int index = 0; index < things; ++index) {
      const float side = (index < drawn ? 1.f : -1.f);
      game->Add({.name = "one of many", .mesh = static_cast<UINT>(index % 5), .place = {(static_cast<float>(index % 100) - 50.f) * 3.f, -30.f + (side * (300.f + (static_cast<float>(index / 100) * 3.f))), 0.f}});
    }
    Worst worst = Stand(game, 3);
    const Worst after = Run(game, 1, [&](uint32_t) {
      for (int index = drawn; index < things; ++index) game->objects[index].drawn = false;
    });
    const size_t left = game->judge.things.size();
    Tell(game, "B5", std::to_string(things) + " things, " + std::to_string(drawn) + " drawn: " + std::to_string(left) + " left", after, worst.bad == 0 && left == static_cast<size_t>(stay ? things : drawn));
  }
  // The same limit in a frame that asks for no trace.
  Begin(game, CRY_OWN);
  for (int index = 0; index < 10'000; ++index) {
    game->Add({.name = "one of many", .mesh = static_cast<UINT>(index % 5), .place = {static_cast<float>(index % 100) * 3.f, static_cast<float>(index / 100) * 3.f, 0.f}});
  }
  Stand(game, 3);
  for (size_t index = 100; index < game->objects.size(); ++index) game->objects[index].drawn = false;
  game->traced = false;
  game->Frame();
  game->traced = true;
  const size_t kept = core::internal::runtime.things.Count();
  Tell(game, "B5", "10,000 things, 100 drawn in a frame without a trace: " + std::to_string(kept) + " left", {}, kept == 100);
}

// B6: pieces round one point.
void Ring(Game* game, Style style) {
  for (const float off : {0.f, 300.f}) {
    for (const int pieces : {16, 100}) {
      Begin(game, style);
      game->eye = {off, off, 1.f};
      for (int index = 0; index < pieces; ++index) {
        // The ring's mesh stands 50 m from its point.
        game->Add({.name = "a piece", .mesh = (pieces == 100 ? 8u : 1u), .place = {off, off, 0.f}, .turn = 6.2831853f * static_cast<float>(index) / static_cast<float>(pieces), .drawn = false});
      }
      if (pieces == 16) {
        // Beside it: they stand within a step of each other. Columns all round the camera: 30 frames without a draw are a loading screen.
        game->eye[1] -= 30.f;
        for (int index = 0; index < 8; ++index) {
          const float angle = 0.7853982f * static_cast<float>(index);
          game->Add({.name = "a column", .mesh = 0, .place = {game->eye[0] + (20.f * std::sin(angle)), game->eye[1] + (20.f * std::cos(angle)), 0.f}, .drawn = false});
        }
      }
      const Worst worst = Run(game, 150, [&](uint32_t frame) {
        game->yaw = 0.0838f * static_cast<float>(frame < 75 ? frame : 150 - frame);
        game->DrawInView(1.0);
      });
      uint32_t there = 0;
      for (size_t index = 0; index < game->objects.size(); ++index) there += game->Holds(index) ? 1 : 0;
      Tell(game, "B6", std::string(NAMES[style]) + ", " + std::to_string(pieces) + " pieces round a point " + std::to_string(static_cast<int>(off)) + " m off, once round and back: " + std::to_string(there) + " there",
           worst, there == game->objects.size() && game->SceneSize() == game->objects.size() * TRIANGLES);
    }
  }
}

// B7 (R12): a mesh's last thing goes, also while the helper refuses, and out of view.
void LastGoes(Game* game) {
  for (const bool refused : {false, true}) {
    Begin(game, CRY_ONE);
    game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
    const size_t lamp = game->Add({.name = "a lamp alone of its mesh", .mesh = 4, .place = {4.f, 0.f, 0.f}});
    Worst worst = Stand(game, 5);
    game->Remove(lamp);
    test_scene.refuse = refused;
    if (refused) Stand(game, 20);
    test_scene.refuse = false;
    const Worst after = Stand(game, 20);
    Tell(game, "B7", refused ? "a mesh's last thing goes while the helper refuses" : "a mesh's last thing goes", after, worst.bad == 0 && !game->Holds(lamp));
  }
  // It moved when it was seen last, and the view turns away: the list lets it go, and the helper brings no place of its own back.
  Begin(game, CRY_ONE);
  const size_t crate = game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
  const size_t cart = game->Add({.name = "a cart alone of its mesh", .mesh = 4, .place = {4.f, 0.f, 0.f}});
  const size_t behind = game->Add({.name = "a column behind", .mesh = 0, .place = {0.f, -60.f, 0.f}, .drawn = false});
  Worst worst = Stand(game, 5);
  worst.bad += Run(game, 3, [&](uint32_t) { game->Move(cart, {0.1f, 0.f, 0.f}, 0.f); }).bad;
  const Worst away = Run(game, 20, [&](uint32_t) {
    game->yaw = 3.1415927f;
    game->objects[crate].drawn = game->objects[cart].drawn = false;
    game->objects[behind].drawn = true;
  });
  Tell(game, "B7", "a mesh's last thing goes out of view as it moves", away, worst.bad == 0 && game->Holds(crate) && !game->Holds(cart));
}

// B8: the view test in C++ against the built rt_kept_view, in rt_place.
void ViewTest() {
  using namespace place_card;
  Card& card = twattila::dlaa_bridge::test_card->card;
  std::mt19937 random(8);
  const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
  std::vector<Mesh> meshes(200);
  std::vector<std::vector<std::array<float, 4>>> corners;
  for (uint32_t index = 0; index < meshes.size(); ++index) {
    meshes[index].record = index;
    for (size_t axis = 0; axis < 3; ++axis) {
      const double half = std::exp(uniform(std::log(0.02), std::log(40.0)));
      const double middle = uniform(-30.0, 30.0);
      meshes[index].box.low[axis] = static_cast<float>(middle - half);
      meshes[index].box.high[axis] = static_cast<float>(middle + half);
    }
    corners.push_back(Corners(meshes[index].box));
  }
  twattila::dlaa_bridge::ResetScene();
  card.Build(meshes, corners, twattila::dlaa_bridge::test_card->boxes.Get());
  uint32_t frame = 100;
  size_t asked = 0;
  size_t in_view = 0;
  size_t edge = 0;
  size_t wrong = 0;
  for (size_t round = 0; round < 500; ++round) {
    const place_card::Vector at = {uniform(-4000.0, 4000.0), uniform(2.0, 200.0), uniform(-4000.0, 4000.0)};
    const double yaw = uniform(-3.1, 3.1);
    const double pitch = uniform(-1.2, 0.6);
    const double tan_half_up = uniform(0.2, 0.6);
    const double near_plane = (round % 2 == 0 ? 1.0 : 0.3);
    const bool far_first = round % 4 >= 2;
    const double far_plane = (round % 3 == 0 ? 600.0 : 8000.0);
    const bool endless = round % 5 < 2;
    View view = MakeView(at, yaw, pitch, tan_half_up, 16.0 / 9.0, near_plane, far_plane, far_first);
    if (endless) {
      // Without a far plane: depth 1 - near / w, or near / w.
      for (size_t column = 0; column < 4; ++column) view.rows[8 + column] = (far_first ? 0.f : view.rows[12 + column]);
      view.rows[11] += static_cast<float>(far_first ? near_plane : -near_plane);
    }
    const place_card::Vector forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const place_card::Vector right = {std::cos(yaw), 0.0, -std::sin(yaw)};
    std::vector<Draw> draws(meshes.size());
    for (size_t index = 0; index < meshes.size(); ++index) {
      const double depth = (random() % 4 == 0 ? uniform(-60.0, 30.0) : uniform(1.0, 900.0));
      const double wide = (std::abs(depth) * tan_half_up * 16.0 / 9.0 * uniform(-1.5, 1.5)) + uniform(-40.0, 40.0);
      place_card::Vector p = Along(Along(at, forward, depth), right, wide);
      p[1] += (std::abs(depth) * tan_half_up * uniform(-1.5, 1.5)) + uniform(-40.0, 40.0);
      draws[index] = {.mesh = &meshes[index], .places = {Place(p[0], p[1], p[2], uniform(-3.1, 3.1), uniform(0.5, 2.0))}};
    }
    ID3D12PipelineState* const kernel = twattila::dlaa_bridge::test_card->place.Get();
    card.Frame(kernel, frame, draws, nullptr, 1, OWN_MOTION);
    const std::vector<Desc> before = card.Scene();
    card.Frame(kernel, frame + 5, {}, &view, FOREVER, OWN_MOTION);
    std::map<uint32_t, uint32_t> stayed;
    for (const Desc& desc : card.Scene()) ++stayed[desc.Record()];
    frame += 10;
    const places::View ours(view.rows);
    for (const Desc& desc : before) {
      const place_card::Box& box = meshes[desc.Record()].box;
      places::Rows rows = {};
      std::ranges::copy(desc.rows, rows.begin());
      const bool holds = ours.Holds({.low = box.low, .high = box.high, .any_corner = true}, rows);
      const bool gone = !stayed.contains(desc.Record());
      ++asked;
      in_view += gone ? 1 : 0;
      if (holds == gone) continue;
      // On the edge: where the exact answer changes when the box grows and shrinks by 0.1 %, or by as much as the wrong one of the two float sums
      // may be off (both do the same; each compiler joins products and sums its own way). To first order, in half steps u = 2^-24, the view's
      // rows at right angles, r, u, d its axes:
      // - a cross product's component is off by 2 u of its two lengths, the determinant (a dot product with one) by 2 sqrt(3) + 3 < 6.5 u;
      // - the camera out of three crosses times three offsets (each offset the camera's way along an axis, together at most sqrt(3) c for a camera
      //   c from the origin): (2 cross + 1 product + 2 sums) sqrt(3) + 6.5 determinant + 1 division < 16.2 u c a component;
      // - the box's middle less the camera: 5 sums and a product, 6 u of c + d (d: from the camera to the box's far end). Together < 22.2 u (c + d)
      //   a component, sqrt(3) times that in all; along a separating axis a dot product, 3 sqrt(3) u d, and the box's reach, < 16 u d;
      // - a side's bound, 0 by right, is an edge of the view times the side's normal times the far distance f. The edge (1, 1.07 and 0.6 along
      //   the axes at the widest view, length 1.58) is off by (2 cross + 2 sums) sqrt(3) 2.67 + 7.5 x 1.58 < 30.4 u, the normal by 1.6 u, their
      //   dot product by 3 sqrt(3) 1.58 < 8.3 u: 40.3 u f. Without a far plane f is the 1,000 km of the code: 2.4 m at most (b8_error: 0.2 m seen).
      // Not counted: the far plane's own place when the depth is 1 there (1 - slope cancels), and crossed edges, whose axis is up to 3.2 times
      // too short: a difference by them stays red.
      constexpr double HALF_STEP = 0.5 * std::numeric_limits<float>::epsilon();
      const double end = std::sqrt(3.0) * 2.0 * 70.0;  // B8's boxes reach 70 m from their origin on an axis, twice as large at most
      const double way = std::hypot(at[0], at[1], at[2]) + std::hypot(desc.rows[3] - at[0], desc.rows[7] - at[1], desc.rows[11] - at[2]) + end;
      const double steps = HALF_STEP * ((((22.2 * std::sqrt(3.0)) + 21.2) * way) + (40.3 * (endless ? 1e6 : far_plane)));
      double half = std::numeric_limits<double>::max();
      for (size_t axis = 0; axis < 3; ++axis) half = std::min(half, (double{box.high[axis]} - box.low[axis]) * 0.5 * std::hypot(desc.rows[axis], desc.rows[4 + axis], desc.rows[8 + axis]));
      const double room = std::max(0.001, steps / half);
      if (Meets(box, desc.rows, view, 1.0 + room) != Meets(box, desc.rows, view, std::max(1.0 - room, 0.0))) {
        ++edge;
      } else {
        ++wrong;
      }
    }
  }
  const bool pass = wrong == 0 && asked >= 99'000 && in_view > 10'000 && asked - in_view > 10'000 && edge * 1000 <= asked;
  std::printf("B8   %s the view test of the add-on and the helper's: %zu of %zu answers differ, %zu more on the edge; %zu in view\n", pass ? "PASS" : "FAIL", wrong, asked, edge, in_view);
  failures += pass ? 0 : 1;
  twattila::dlaa_bridge::ResetScene();
}

// B9: a mesh whose first copy is tiny.
void Tiny(Game* game, Style style) {
  for (const float scale : {0.f, 0.0002f, 0.001f, 0.01f, 0.05f}) {
    for (const uint32_t alone : {1u, 4u}) {
      Begin(game, style);
      game->strict = true;
      game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
      game->Add({.name = "a tiny one", .mesh = 5, .place = {40.f, 40.f, 0.f}, .scale = scale});
      Worst worst = Stand(game, alone);
      for (int index = 0; index < 5; ++index) game->Add({.name = "one as it should be", .mesh = 5, .place = {static_cast<float>(index) * 4.f, 5.f, 0.f}, .turn = static_cast<float>(index)});
      const Worst after = Stand(game, 5);
      worst.bad += after.bad;
      Tell(game, "B9", std::string(NAMES[style]) + ", the first copy " + std::to_string(scale) + " times as large, " + std::to_string(alone) + " frames before the others", after, worst.bad == 0);
    }
  }
}

// B10, R11: a buffer written again, or gone and taken again.
void Written(Game* game) {
  const auto scene = [&] {
    Begin(game, CRY_ONE);
    game->strict = true;
    for (UINT mesh = 0; mesh < 6; ++mesh) game->Add({.name = "a thing", .mesh = mesh, .place = {static_cast<float>(mesh) * 4.f - 10.f, 0.f, 0.f}});
    game->Add({.name = "a second section", .mesh = SECTION, .place = {0.f, 8.f, 0.f}});
    Stand(game, 4);
  };
  struct Case {
    const char* what;
    UINT mesh;
    size_t first;
    size_t bytes;
    uint32_t captures;
  };
  for (const Case& each : {Case{"whole", 0, 0, SIZE_MAX, 7}, Case{"the first mesh's corners", 0, 0, CORNERS * 12, 2}, Case{"half of the first mesh's", 0, CORNERS * 6, CORNERS * 6, 2},
                           Case{"bytes past every corner but the second section's", SECTION, SECTION_VERTEX * 12, CORNERS * 12, 7}}) {
    scene();
    mesh_shift[each.mesh] = 0.4f;
    shift_from = (each.mesh == SECTION ? 0u : static_cast<UINT>(each.first / 12));
    game->WriteCorners(each.first, each.bytes);
    const Worst worst = Stand(game, 4);
    // Up to 65,536 corners from a mesh's first on may be its own: what lies behind one counts as its. The second section starts with the first mesh.
    Tell(game, "B10", std::string("the vertex buffer written again, ") + each.what, worst, worst.still == each.captures);
    mesh_shift = {};
    shift_from = 0;
  }
  // A write among the 65,536 corners from a mesh's first on, or into its own: what is unseen of it stays, in its new shape.
  scene();
  game->strict = false;  // more than is drawn: the twin
  const size_t twin = game->Add({.name = "a crate's twin behind the camera", .mesh = 1, .place = {0.f, -64.f, 0.f}});
  Stand(game, 4);
  game->objects[twin].drawn = false;
  Stand(game, 4);
  mesh_shift[SECTION] = 0.4f;
  game->WriteCorners(SECTION_VERTEX * 12, CORNERS * 12);
  const Worst beside = Stand(game, 4);
  Tell(game, "B10", "the vertex buffer written behind a mesh whose twin is unseen: the twin stays", beside, game->Holds(twin));
  mesh_shift = {};
  // The same while the frame's room is full: the six it was written beside stand there, the section in its shape before.
  scene();
  mesh_shift[SECTION] = 0.4f;
  game->WriteCorners(SECTION_VERTEX * 12, CORNERS * 12);
  const Worst full = Run(game, 3, [](uint32_t) { core::internal::runtime.mesh_budget.room = 0; });
  const Worst after = Stand(game, 4);
  Tell(game, "B10", "the same while the frame's room is full: each stands in its shape before", after,
       full.missing == TRIANGLES && full.extra == TRIANGLES && full.still == 0 && after.still == 7);
  mesh_shift = {};
  constexpr size_t CRATE = 3;
  const auto taken_again = [&] {
    mesh_shift = {};
    Begin(game, UE_421);
    game->strict = true;
    for (int index = 0; index < 3; ++index) game->Add({.name = "an old barrel", .mesh = 4, .place = {static_cast<float>(index) * 4.f - 8.f, 6.f, 0.f}});
    game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
    Stand(game, 6);
    for (size_t index = 0; index < CRATE; ++index) game->Remove(index);
    mesh_shift[4] = 0.4f;
    game->Freed(4);
    game->Add({.name = "a new thing at the barrels' addresses", .mesh = 4, .place = {8.f, 9.f, 0.f}});
  };
  taken_again();
  const Worst worst = Stand(game, 10);
  Tell(game, "B10", "a mesh's buffer gone, another's at its address", worst, worst.still == 1);
  // No room for new meshes in the frame: the new thing is missing, never there in the old one's shape.
  const auto no_room = [](uint32_t) { core::internal::runtime.mesh_budget.room = 0; };
  taken_again();
  const Worst waits = Run(game, 3, no_room);
  const Worst comes = Stand(game, 6);
  Tell(game, "B10", "the same while the frame's room is full", comes, waits.extra == 0 && waits.missing == TRIANGLES && comes.still == 1);
  // Then the view turns away: the crate stays, and nothing in the old shape where the new thing stood.
  const auto away = [&](uint32_t frame) {
    no_room(frame);
    game->yaw = 3.1415927f;
    for (Object& object : game->objects) object.drawn = false;
  };
  taken_again();
  Run(game, 3, no_room);
  Run(game, 3, away);
  Tell(game, "B10", "it waits until the view turns away", {}, game->SceneSize() == TRIANGLES && game->Holds(CRATE));
  taken_again();
  test_scene.refuse = true;
  Stand(game, 2);
  test_scene.refuse = false;
  Run(game, 3, away);
  Tell(game, "B10", "its captures are refused until the view turns away", {}, game->SceneSize() == TRIANGLES && game->Holds(CRATE));
  mesh_shift = {};
  // Written, then gone before it is drawn again: another mesh is at its address, and nothing of the old one stays in the new one's shape.
  Begin(game, UE_421);
  game->strict = false;
  game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
  const size_t barrel = game->Add({.name = "an old barrel", .mesh = 4, .place = {4.f, 6.f, 0.f}});
  const size_t barrel_behind = game->Add({.name = "an old barrel behind the camera", .mesh = 4, .place = {0.f, -64.f, 0.f}});
  Stand(game, 4);
  game->objects[barrel_behind].drawn = false;
  Stand(game, 4);
  const bool stood = game->Holds(barrel_behind);
  game->Remove(barrel);
  mesh_shift[4] = 0.4f;
  game->Rewritten(4);
  game->Freed(4);
  game->Add({.name = "a new thing at the barrels' address", .mesh = 4, .place = {8.f, 9.f, 0.f}});
  const Worst replaced = Stand(game, 4);
  Tell(game, "B10", "a mesh's buffer written, then gone, another's at its address: its unseen thing goes", replaced, stood && !game->Holds(barrel_behind));
  mesh_shift = {};
  // A new mesh's first requests are refused, and one of its two things isn't drawn any more in the frame that is taken.
  Begin(game, CRY_ONE);
  game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
  Stand(game, 4);
  game->Add({.name = "a wall", .mesh = 1, .place = {4.f, 0.f, 0.f}});
  const size_t behind = game->Add({.name = "its twin behind the camera", .mesh = 1, .place = {0.f, -64.f, 0.f}});
  test_scene.refuse = true;
  Stand(game, 2);
  test_scene.refuse = false;
  game->objects[behind].drawn = false;
  const Worst taken = Stand(game, 4);
  Tell(game, "B10", "a mesh's first requests are refused, its twin is out of view then: it stays", taken, game->Holds(behind));
  // Written again while the requests are refused: the unseen twin stays all the same.
  scene();
  const size_t unseen = game->Add({.name = "a crate's twin behind the camera", .mesh = 1, .place = {0.f, -64.f, 0.f}});
  Stand(game, 4);
  game->objects[unseen].drawn = false;
  Stand(game, 4);
  mesh_shift[SECTION] = 0.4f;
  game->WriteCorners(SECTION_VERTEX * 12, CORNERS * 12);
  test_scene.refuse = true;
  Stand(game, 2);
  test_scene.refuse = false;
  for (Object& object : game->objects) object.drawn = object.drawn && object.mesh != 1;
  Stand(game, 1);
  Tell(game, "B10", "the same write, its captures refused: the twin stays", {}, game->Holds(unseen));
  mesh_shift = {};
  // A leaf's mask written (KeepMasks finds it within 64 frames): the same mesh, captured again, its unseen twin stays. With the masks there, and
  // while they are on their way to the helper, whose traces take the scene and don't count.
  for (const bool there : {true, false}) {
    Begin(game, CRY_ONE);
    game->masks_there = there;
    game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
    Stand(game, 4);
    game->Add({.name = "a bush", .mesh = 1, .place = {4.f, 0.f, 0.f}, .cut_out = true});
    const size_t bush_behind = game->Add({.name = "its twin behind the camera", .mesh = 1, .place = {0.f, -64.f, 0.f}, .cut_out = true});
    Stand(game, 4);
    game->objects[bush_behind].drawn = false;
    Stand(game, 4);
    const std::string traces = (there ? "" : " (traces that don't count)");
    const auto all_as_said = [&] { return game->Holds(bush_behind) && (core::internal::runtime.traced_frame + 1 == core::internal::runtime.frame) == there; };
    const bool held = all_as_said();
    game->MaskWritten();
    const Worst masked = Stand(game, 70);
    Tell(game, "B10", "a bush's mask written: captured again, its unseen twin stays" + traces, masked, held && masked.still == 1 && all_as_said());
    game->MaskWritten();
    const Worst bush_waits = Run(game, 70, no_room);
    const Worst bush_comes = Stand(game, 4);
    Tell(game, "B10", "the same while the frame's room is full: both stand there" + traces, bush_comes, bush_waits.bad == 0 && bush_waits.still == 0 && bush_comes.still == 1 && all_as_said());
  }
  game->masks_there = false;
}

// B11: matrices that can't be read.
void Unread(Game* game) {
  Begin(game, CRY_ONE);
  game->strict = true;
  game->unread_mesh = 1;
  game->Add({.name = "a wall", .mesh = 1, .place = {-4.f, 0.f, 0.f}});
  game->Add({.name = "a second wall", .mesh = 1, .place = {4.f, 0.f, 0.f}});
  game->Add({.name = "a crate", .mesh = 2, .place = {0.f, 4.f, 0.f}});
  const Worst worst = Stand(game, 10);
  game->unread_mesh = UINT32_MAX;
  Tell(game, "B11", "two walls whose matrix can't be read, a crate whose can", worst);

  // Two meshes over one range of indices and one stream, told apart by the draw's base vertex alone.
  for (const Style style : {CRY_OWN, UE_421}) {
    Begin(game, style);
    game->strict = true;
    game->by_base = true;
    game->Add({.name = "a wall", .mesh = 1, .place = {-4.f, 0.f, 0.f}});
    game->Add({.name = "a crate over the same indices", .mesh = 2, .place = {0.f, 4.f, 0.f}});
    const Worst based = Stand(game, 10);
    game->by_base = false;
    Tell(game, "B11", std::string(NAMES[style]) + ", two meshes by their base vertex alone", based, based.still == 2);
  }

  // Without indices: the index buffer that an earlier draw left bound is no part of the mesh.
  Begin(game, CRY_OWN);
  game->strict = true;
  game->Add({.name = "a wall without indices", .mesh = 1, .place = {-4.f, 0.f, 0.f}, .stray = 1});
  game->Add({.name = "a second one behind another draw's index buffer", .mesh = 1, .place = {4.f, 0.f, 0.f}, .stray = 2});
  const Worst unindexed = Stand(game, 10);
  Tell(game, "B11", "two walls drawn without indices, two index buffers still bound: one mesh", unindexed, unindexed.still == 1);

  // A run of instances without rows: told by its buffers, the helper keeps it for 300 frames.
  Begin(game, CRY_OWN);
  game->strict = true;
  game->Add({.name = "a crate", .mesh = 2, .place = {0.f, 4.f, 0.f}});
  const size_t run = game->Add({.name = "a run of two", .mesh = 1, .place = {-4.f, 0.f, 0.f}, .run = 2});
  game->Add({.name = "a second run of two", .mesh = 1, .place = {4.f, 0.f, 0.f}, .run = 2});
  const Worst runs = Stand(game, 10);
  const uint32_t made = runs.still;
  game->objects[run].drawn = false;
  game->Frame();
  Tell(game, "B11", "two runs of instances without rows beside a crate, kept while undrawn", runs, made == 3 && game->Holds(run));
}

// I: what is captured every frame, two soldiers and two flags of one mesh each and a soldier that the shadow maps alone draw: each in once,
// however many passes and maps draw it.
void EveryFrame(Game* game, Style style) {
  Begin(game, style);
  game->strict = true;
  const std::string name = NAMES[style];
  game->Add({.name = "a crate", .mesh = 2, .place = {0.f, 2.f, 0.f}});
  std::vector<size_t> walking = {game->Add({.name = "a soldier", .mesh = 3, .place = {3.f, 5.f, 0.f}, .every_frame = true}),
                                 game->Add({.name = "a second soldier", .mesh = 3, .place = {5.f, 5.f, 0.f}, .every_frame = true})};
  const std::array<size_t, 2> waving = {game->Add({.name = "a flag", .mesh = 5, .place = {9.f, 14.f, 0.f}, .every_frame = true}),
                                        game->Add({.name = "a second flag", .mesh = 5, .place = {11.f, 14.f, 0.f}, .every_frame = true})};
  uint32_t triangles = 4 * TRIANGLES;
  if (style < UE_421) {
    walking.push_back(game->Add({.name = "a soldier behind the camera", .mesh = 4, .place = {0.f, -64.f, 0.f}, .drawn = false, .casts = true, .every_frame = true}));
    triangles += TRIANGLES;
  }
  const auto judged = [&](const char* what, uint32_t frames, const auto& each) {
    bool as_drawn = true;
    const Worst worst = Run(game, frames, [&](uint32_t frame) {
      as_drawn = as_drawn && (frame == 0 || (game->last.moving == triangles && game->last.still == 0));
      each();
    });
    Tell(game, "I", name + ", captured every frame: " + what, worst, as_drawn);
  };
  Stand(game, 6);
  judged("soldiers walk, flags wave, the camera moves", 12, [&] {
    for (const size_t index : walking) game->Move(index, {0.1f, 0.05f, 0.f}, 0.03f);
    for (const size_t index : waving) game->Bend(index, 0.03f);
    game->eye[0] += 0.1f;
  });
  Stand(game, 3);  // Unreal 4.23's rows come back
  for (Object& object : game->objects) object.passes = 2;
  judged("each drawn in two passes", 6, [] {});
  game->every_draw = true;
  judged("the host says every_draw of them", 6, [] {});
  game->every_draw = false;
}

// R3: Unreal 4.23's whole read-back that never comes. R8: more rows than a row of the texture holds. R9: another level. R10: mapped, not written.
void ReaderB(Game* game) {
  Begin(game, UE_423);
  game->strict = true;
  for (int index = 0; index < 6; ++index) game->Add({.name = "a thing", .mesh = static_cast<UINT>(index % 3), .place = {static_cast<float>(index) * 4.f - 10.f, 0.f, 0.f}});
  Stand(game, 1);
  places::ReleaseReadbacks();
  Stand(game, 8);
  const Worst later = Stand(game, 10);
  Tell(game, "B12", "R3 a read-back that never comes: asked again, nothing captured each frame", later, game->last.moving == 0);

  Begin(game, CRY_ONE);
  for (int index = 0; index < 2600; ++index) {
    game->Add({.name = "one of many", .mesh = static_cast<UINT>(index % 3), .place = {static_cast<float>(index % 60) * 4.f, static_cast<float>(index / 60) * 4.f, 0.f}});
  }
  Tell(game, "B12", "R8 2,600 things of 3 meshes", Stand(game, 4));

  Begin(game, UE_421);
  for (int index = 0; index < 6; ++index) game->Add({.name = "a thing", .mesh = static_cast<UINT>(index % 3), .place = {static_cast<float>(index) * 4.f - 10.f, 0.f, 0.f}});
  Stand(game, 5);
  game->Forget();
  game->strict = true;
  // Where the camera stood, looking the other way: no jump and no look at the old level's places takes its things, the reset alone does.
  for (Object& object : game->objects) {
    object.place[1] -= 60.f;
    object.written = false;
  }
  game->yaw = 3.1415927f;
  Tell(game, "B12", "R9 the scene forgotten, another level", Stand(game, 10));

  const auto buffer = game->Dynamic(256, D3D11_BIND_CONSTANT_BUFFER);
  std::array<float, 64> values = {1.f};
  game->Write(buffer.Get(), values.data(), sizeof(values));
  const reshade::api::resource handle = {reinterpret_cast<uint64_t>(buffer.Get())};
  void* mapping = values.data();
  places::internal::OnMapBuffer(nullptr, handle, 0, UINT64_MAX, reshade::api::map_access::write_discard, &mapping);
  const bool mapped_known = places::internal::contents.at(handle.handle).valid;
  places::internal::OnUnmapBuffer(nullptr, handle);
  const bool written_known = places::internal::contents.at(handle.handle).valid;
  const bool pass = !mapped_known && written_known;
  std::printf("B12  %s R10 a buffer mapped and not yet written isn't known, written it is\n", pass ? "PASS" : "FAIL");
  failures += pass ? 0 : 1;
}

// B13: a shape that changes. B20: forty shapes round one point.
void Shapes(Game* game) {
  // The end of a spline and its tangent, bent to the left and to the right: two signs apart.
  const auto spline = [](float side) {
    const std::array<float, 8> registers = {380.f, side * 60.f, 5.f, 0.f, 350.f, side * 180.f, 0.f, 0.f};
    auto& content = places::internal::contents[1];
    content.bytes.resize(sizeof(registers));
    std::memcpy(content.bytes.data(), registers.data(), sizeof(registers));
    content.valid = true;
    auto* const buffer = reinterpret_cast<ID3D11Buffer*>(uintptr_t{1});
    return places::MixConstant(places::MixConstant(0, buffer, 0), buffer, 16);
  };
  Tell(game, "B13", "two splines that bend to either side are two shapes", {}, spline(1.f) != spline(-1.f));
  places::internal::contents.erase(1);
  Begin(game, UE_421);
  game->strict = true;
  game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
  const size_t flag = game->Add({.name = "a flag", .mesh = 5, .place = {4.f, 0.f, 0.f}});
  Stand(game, 5);
  const Worst waves = Run(game, 50, [&](uint32_t) { game->Bend(flag, 0.03f); });
  Tell(game, "B13", "a shape that changes for 50 frames", waves, waves.still <= 2);
  const Worst hangs = Stand(game, 20);
  Tell(game, "B13", "then stands: captured once", hangs, hangs.still == 1);

  for (const int order : {0, 1, 2}) {
    Begin(game, UE_421);
    std::mt19937 random(20);
    game->eye = {0.f, -40.f, 0.f};
    for (int index = 0; index < 40; ++index) game->Add({.name = "a segment", .mesh = 1, .place = {0.f, 0.f, 0.f}, .bend = static_cast<float>(index) * 4.f, .drawn = false});
    const Worst along = Run(game, 260, [&](uint32_t frame) {
      game->eye[2] = 1.2f * static_cast<float>(frame < 130 ? frame : 260 - frame);
      std::ranges::sort(game->order, {}, [&](size_t index) { return std::abs(game->objects[index].bend - game->eye[2]); });
      if (order == 1) std::ranges::reverse(game->order);
      if (order == 2) std::ranges::shuffle(game->order, random);
      game->DrawInView(1.0);
    });
    uint32_t there = 0;
    for (size_t index = 0; index < game->objects.size(); ++index) there += game->Holds(index) ? 1 : 0;
    Tell(game, "B20", std::string("forty shapes on one point, the view goes along and back, drawn ") + std::array{"near first", "far first", "in any order"}[order] + ": " + std::to_string(there) + " there", along,
         there == 40);
  }
}

// B14, B22: the shadow maps' draws.
void Shadows(Game* game, Style style) {
  Begin(game, style);
  const std::string name = NAMES[style];
  game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}, .casts = true});
  const Worst both = Stand(game, 6);
  Tell(game, "B14", name + ", the view and the shadow maps draw one mesh: once", both, both.still == 1 && game->SceneSize() == TRIANGLES);
  const size_t house = game->Add({.name = "a house", .mesh = 0, .place = {4.f, 5.f, 0.f}, .casts = true});
  const size_t roof = game->Add({.name = "its roof", .mesh = 1, .place = {4.f, 5.f, 0.f}, .drawn = false, .casts = true});
  Worst worst = Stand(game, 6);
  bool there = game->Holds(house) && game->Holds(roof);
  worst.bad += Run(game, 6, [&](uint32_t) {
    game->yaw = 3.1415927f;
    game->objects[house].drawn = game->objects[0].drawn = false;
    if (game->objects.size() == 3) game->Add({.name = "a column behind", .mesh = 4, .place = {0.f, -60.f, 0.f}});
  }).bad;
  there = there && game->Holds(house) && game->Holds(roof);
  Tell(game, "B14", name + ", a roof drawn by the shadow maps alone, in view and out", worst, there);
  // A fence cut out by its mask: the picture's cut-off comes from another shader than the shadow maps'.
  Begin(game, style);
  game->Add({.name = "a fence", .mesh = 1, .place = {4.f, 5.f, 0.f}, .casts = true, .cut_out = true});
  const Worst fence = Stand(game, 6);
  Tell(game, "B14", name + ", a fence stands once", fence, fence.still == 1 && game->SceneSize() == TRIANGLES);
  // First by the shadow maps, then the view looks at one of them: no mesh is captured again.
  for (const bool cut_out : {false, true}) {
    for (const bool kept_map : {false, true}) {
      Begin(game, style);
      game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
      const size_t behind = game->Add({.name = "a wall behind", .mesh = 1, .place = {0.f, -60.f, 0.f}, .drawn = false, .casts = true, .cut_out = cut_out});
      const size_t aside = game->Add({.name = "a wall aside", .mesh = 1, .place = {-300.f, -60.f, 0.f}, .drawn = false, .casts = true, .cut_out = cut_out});
      worst = Stand(game, 5);
      game->objects[aside].casts = !kept_map;
      const Worst turned = Run(game, 6, [&](uint32_t) {
        game->yaw = 3.1415927f;
        game->objects[0].drawn = false;
        game->objects[behind].drawn = true;
      });
      Tell(game, "B14", name + (cut_out ? ", cut out by a mask," : ",") + " a mesh of the shadow maps comes into view" + (kept_map ? ", its other thing isn't drawn any more" : "") + ": each of its things once",
           turned, worst.bad == 0 && turned.still == 0 && game->Holds(aside) && game->SceneSize() == 3 * TRIANGLES);
    }
  }

  Begin(game, style);
  game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
  Stand(game, 5);
  const size_t caster = game->Add({.name = "a new caster behind the camera", .mesh = 5, .place = {0.f, -60.f, 0.f}, .drawn = false, .casts = true});
  const Worst first = Stand(game, 1);
  Tell(game, "B22", name + ", a new caster while the picture shows known still things alone", first, game->Holds(caster));
}

// B17: what is captured when nothing of a mesh changes.
void Once(Game* game, Style style) {
  Begin(game, style);
  std::mt19937 random(17);
  for (int index = 0; index < 30; ++index) {
    game->Add({.name = "a thing", .mesh = static_cast<UINT>(index % 5), .place = {static_cast<float>(index % 6) * 5.f - 14.f, static_cast<float>(index / 6) * 5.f, 0.f}, .turn = static_cast<float>(index)});
  }
  Worst first = Stand(game, 8);
  const Worst worst = Run(game, 60, [&](uint32_t frame) {
    game->eye[0] += 0.1f;
    game->yaw += 0.01f;
    std::ranges::shuffle(game->order, random);
    for (Object& object : game->objects) object.drawn = random() % 3 != 0;
    if (style < UE_423) game->Move(frame % 30, {0.1f, 0.f, 0.f}, 0.1f);
  });
  Tell(game, "B17", std::string(NAMES[style]) + ", only the camera, the order, the drawn set and places change", worst, first.bad == 0 && worst.still == 0);
}

// B19: a sky and a hut, whose captures say RT_INSTANCED in clip space.
void Skies(Game* game) {
  Begin(game, UE_421);
  game->strict = true;
  game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
  game->Add({.name = "a hut", .mesh = 7, .place = {0.f, 0.f, 0.f}, .scale = 6.f});
  const Worst without = Stand(game, 5);
  core::internal::runtime.object_report = {};
  core::internal::runtime.new_static_time = GetTickCount64();  // the log's ten seconds start now
  const size_t sky = game->Add({.name = "a sky", .mesh = 6, .place = {0.f, -30.f, 1.f}, .scale = 9000.f});
  game->objects[sky].sky = true;
  const Worst with = Stand(game, 5);
  Tell(game, "B19", "a sky's capture is emptied and counted, a hut's isn't", with, without.bad == 0 && core::internal::runtime.object_report.emptied == 1);
}

// B21: the triangles of the list's meshes fill the room.
void FullRoom(Game* game) {
  Begin(game, CRY_ONE);
  for (int index = 0; index < 12; ++index) {
    game->Add({.name = "a thing", .mesh = static_cast<UINT>(index % 4), .place = {static_cast<float>(index % 4) * 5.f - 8.f, (index < 6 ? 0.f : -60.f), 0.f}, .turn = static_cast<float>(index)});
  }
  Run(game, 4, [&](uint32_t) { game->DrawInView(1.0); });
  Run(game, 4, [&](uint32_t) {
    game->yaw = 3.1415927f;
    game->DrawInView(1.0);
  });
  const size_t before = core::internal::runtime.things.Count();
  size_t drawn = 0;
  for (const Object& object : game->objects) drawn += object.drawn ? 1 : 0;
  for (auto& [key, seen] : core::internal::runtime.known) {
    seen.triangles = 2'000'000;
  }
  game->strict = true;  // the judge has no such room
  size_t left = before;
  for (int frame = 0; frame < 70 && left == before; ++frame) {
    game->Frame();
    left = core::internal::runtime.things.Count();
  }
  const bool pass = before == 12 && left == drawn && drawn != 0;
  std::printf("B21  %s the list's meshes over 6 million triangles: %zu things, then %zu, %zu drawn\n", pass ? "PASS" : "FAIL", before, left, drawn);
  failures += pass ? 0 : 1;
}

// B23: a view that shows nothing for a while, and one that shows nothing for as long as a loading screen.
void Sceneless(Game* game, Style style) {
  for (const uint32_t presents : {29u, 30u}) {
    Begin(game, style);
    const size_t wall = game->Add({.name = "a wall", .mesh = 1, .place = {4.f, 0.f, 0.f}});
    game->Add({.name = "a crate", .mesh = 2, .place = {-4.f, 0.f, 0.f}});
    const size_t behind = game->Add({.name = "a column behind", .mesh = 0, .place = {0.f, -60.f, 0.f}, .drawn = false});
    Worst worst = Stand(game, 5);
    worst.bad += Run(game, presents, [&](uint32_t) {
      game->yaw = 3.1415927f;
      game->objects[wall].drawn = game->objects[wall + 1].drawn = false;
    }).bad;
    game->objects[behind].drawn = true;
    const Worst after = Stand(game, 3);
    Tell(game, "B23", std::string(NAMES[style]) + ", nothing drawn for " + std::to_string(presents) + " presents: what stood out of view is " + (presents < 30 ? "there" : "gone"), after,
         worst.bad == 0 && game->Holds(wall) == (presents < 30));
  }
}

// B24: a new mesh is captured in a frame that comes to no trace and, from an eye that went on, in the next one, at the same place in the buffer.
void NoTrace(Game* game, Style style) {
  Begin(game, style);
  game->Add({.name = "a cart", .mesh = 3, .place = {1.875f, 0.f, 0.f}, .turn = 0.117f});
  Stand(game, 8);  // Unreal 4.23's numbers and rows are known by then
  Worst worst;
  for (uint32_t round = 0; round < 200; ++round) {
    game->Forget();
    game->traced = false;
    Stand(game, 1);
    game->traced = true;
    const float step = ((round & 1) != 0 ? 0.08f : -0.08f);
    const Worst traced = Run(game, 1, [&](uint32_t) {
      game->eye[0] += step;
      game->eye[1] += step;
    });
    worst.missing = std::max(worst.missing, traced.missing);
    worst.extra = std::max(worst.extra, traced.extra);
    worst.drawn_missing = std::max(worst.drawn_missing, traced.drawn_missing);
    worst.bad += traced.bad;
    worst.still += traced.still;
    ++worst.frames;
  }
  Tell(game, "B24", std::string(NAMES[style]) + ", captured in a frame without a trace, then 11 cm on in one with it", worst, worst.still == worst.frames);
}

// B25: B24's captures with no present between them: four in a row to one place, each from the other of two eyes and each read before the next
// one, then one that is traced. Each read has the corners of its own frame, the scene those of the last: what a game does to one place inside
// a submission (D3D11.3 functional spec 4.2: the results are those of the order of the calls). Without a read between them it is B24's fault
// 104: told, not judged, so that a row that passes says how often the card would have failed it.
void ReadBetween(Game* game, Style style) {
  constexpr std::array<const char*, Game::READS> BETWEEN = {"a copy for the processor", "a copy on the card", "a compute shader's read"};
  Begin(game, style);
  game->Add({.name = "a cart", .mesh = 3, .place = {1.875f, 0.f, 0.f}, .turn = 0.117f});
  Stand(game, 8);
  const Vector middle = game->eye;
  const auto stand = [&](uint32_t frame) {
    const float step = ((frame & 1) != 0 ? 0.08f : 0.f);
    game->eye = {middle[0] + step, middle[1] + step, middle[2]};
  };
  // One round: the reads of its frames without a trace, then its traced frame.
  const auto round = [&](int read, bool alone, Worst* worst) {
    game->Forget();
    game->traced = false;
    game->presents = alone;
    for (uint32_t frame = 0; frame < Game::READ_SLOTS; ++frame) {
      stand(frame);
      game->Frame();
      if (read < Game::READS) {
        game->ReadCapture(static_cast<Game::Read>(read), (planted == FAULT_OTHER_READ && !alone) ? (frame + 1) % Game::READ_SLOTS : frame);
      }
      if (alone) game->TakeReads(static_cast<Game::Read>(read));
    }
    game->traced = true;
    const Worst traced = Run(game, 1, [&](uint32_t) { stand(0); });
    game->presents = true;
    if (worst != nullptr) {
      worst->missing = std::max(worst->missing, traced.missing);
      worst->extra = std::max(worst->extra, traced.extra);
      worst->drawn_missing = std::max(worst->drawn_missing, traced.drawn_missing);
      worst->bad += traced.bad;
      worst->still += traced.still;
      ++worst->frames;
    }
  };
  // Each read's truth: the same with the card waited for after every frame.
  round(Game::COPY_STAGING, true, nullptr);
  const auto truth = game->TakeReads(Game::COPY_STAGING);
  CHECK(truth[0] == truth[2] && truth[1] == truth[3]);
  CHECK(truth[0] != truth[1]);
  for (int read = 0; read <= Game::READS; ++read) {
    Worst worst;
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < 200; ++index) {
      round(read, false, &worst);
      if (read == Game::READS) continue;
      const auto found = game->TakeReads(static_cast<Game::Read>(read));
      for (size_t slot = 0; slot < found.size(); ++slot) wrong += (found[slot] == truth[slot] ? 0 : 1);
    }
    if (read == Game::READS) {
      std::printf("B25  told: %s, captures to one place with nothing between them: %u of %u traced frames wrong\n", NAMES[style], worst.bad, worst.frames);
      game->missing_names.clear();
      game->extra_names.clear();
    } else {
      Tell(game, "B25", std::string(NAMES[style]) + ", captures to one place in one submission, between them " + BETWEEN[read] + ": " + std::to_string(wrong) + " of "
           + std::to_string(worst.frames * Game::READ_SLOTS) + " reads wrong", worst, wrong == 0 && worst.still == worst.frames);
    }
  }
}

// L: one mesh with two materials whose masks are scaled otherwise: their UVs are captured with the mesh, so each has its own.
void Materials(Game* game) {
  Begin(game, UE_421);
  game->strict = true;
  game->Add({.name = "a fence", .mesh = 1, .place = {-3.f, 5.f, 0.f}, .material = 1});
  game->Add({.name = "a second fence", .mesh = 1, .place = {3.f, 5.f, 0.f}, .material = 1});
  const size_t other = game->Add({.name = "a fence of another material", .mesh = 1, .place = {6.f, 5.f, 0.f}, .material = 2});
  const Worst first = Stand(game, 4);
  Tell(game, "L", "one mesh, two materials", first, first.still == 2);
  const Worst moved = Run(game, 4, [&](uint32_t frame) { if (frame == 0) game->Move(other, {0.f, 0.3f, 0.f}, 0.f); });
  Tell(game, "L", "one is moved", moved, moved.still == 0);
  const Worst changed = Run(game, 4, [&](uint32_t frame) { if (frame == 0) game->WriteMaterial(2, 3.f); });
  Tell(game, "L", "a material changes", changed, changed.still == 1);
}

// B16: jobs that say nothing of a list: rt_place writes the same bytes as the one before RT_PLACE_LISTED.
// B26: a still mesh cut out by its pixel shader's mask. Leaf Micromaps are off, as a full room of theirs: no reason to capture it solid, which
// it would then stay. The mock's pixel shader has no hash.
void Clipped(Game* game) {
  static constexpr std::array<core::PixelMask, 1> MASKS = {{{.pixel_shader = 0, .slot = 0}}};
  Begin(game, CRY_ONE);
  core::internal::cut_out_masks = MASKS;
  game->masks_there = true;
  game->Add({.name = "a grille", .mesh = 1, .place = {4.f, 0.f, 0.f}, .clipped = true});
  const Worst worst = Stand(game, 6);
  const auto holed = std::ranges::count_if(core::internal::runtime.known, [](const auto& entry) { return entry.second.mask.word != 0; });
  Tell(game, "B26", "a grille first drawn without room for moving leaves keeps its holes", worst, worst.still == 1 && holed == 1);
  core::internal::cut_out_masks = {};
  game->masks_there = false;
}

void OldPlaces() {
  using namespace place_card;
  Card& card = twattila::dlaa_bridge::test_card->card;
  const auto before = card.Pipeline(PLACE_BASE);
  std::vector<std::vector<uint8_t>> lists[2];
  for (size_t arm = 0; arm < 2; ++arm) {
    std::mt19937 random(16);
    const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
    std::vector<Mesh> meshes(60);
    std::vector<std::vector<std::array<float, 4>>> corners;
    for (uint32_t index = 0; index < meshes.size(); ++index) {
      meshes[index].record = index;
      meshes[index].box = {.low = {-2.f, 0.f, -1.f}, .high = {2.f, 4.f, 1.f}};
      meshes[index].build = Place(uniform(-50.0, 50.0), 0.0, uniform(-50.0, 50.0), uniform(-3.0, 3.0), 1.0);
      corners.push_back(Captured(Corners(meshes[index].box), meshes[index].build));
    }
    twattila::dlaa_bridge::ResetScene();
    card.Build(meshes, corners, twattila::dlaa_bridge::test_card->boxes.Get());
    std::vector<std::vector<Rows>> town(meshes.size());
    for (auto& places_of : town) {
      for (int index = 0; index < 5; ++index) places_of.push_back(Place(uniform(-80.0, 80.0), 0.0, uniform(-80.0, 80.0), uniform(-3.0, 3.0), 1.0));
    }
    for (uint32_t frame = 1; frame <= 1200; ++frame) {
      const View view = MakeView({0.0, 3.0, 0.0}, frame * 0.02, 0.0, 0.6, 1.8, 0.5, 2000.0);
      std::vector<Draw> draws;
      for (size_t mesh = 0; mesh < meshes.size(); ++mesh) {
        if (random() % 4 == 0) continue;
        Draw draw = {.mesh = &meshes[mesh], .bits = DRAWN | (random() % 3 == 0 ? WHOLE : 0u) | (random() % 9 == 0 ? (MOVING_NOW | MOVED) : 0u), .job_flags = std::array{0u, 1u, 2u, 4u, 16u}[random() % 5]};
        for (const Rows& place : town[mesh]) {
          if (random() % 3 != 0) draw.places.push_back(place);
        }
        draws.push_back(std::move(draw));
      }
      card.Frame(arm == 0 ? before.Get() : twattila::dlaa_bridge::test_card->place.Get(), frame, draws, &view, frame % 100 == 0 ? 1 : (frame < 600 ? 300 : FOREVER), frame < 600 ? 0 : OWN_MOTION);
      const std::vector<Desc> scene = card.Scene();
      std::vector<uint8_t> bytes(scene.size() * sizeof(Desc));
      std::memcpy(bytes.data(), scene.data(), bytes.size());
      lists[arm].push_back(std::move(bytes));
    }
  }
  size_t differ = 0;
  size_t instances = 0;
  for (size_t frame = 0; frame < lists[0].size(); ++frame) {
    differ += lists[0][frame] != lists[1][frame] ? 1 : 0;
    instances += lists[0][frame].size() / sizeof(Desc);
  }
  const bool pass = differ == 0 && instances > 100'000;
  std::printf("B16  %s rt_place without a list against the one before: %zu of %zu frames differ, %zu instances\n", pass ? "PASS" : "FAIL", differ, lists[0].size(), instances);
  failures += pass ? 0 : 1;
  twattila::dlaa_bridge::ResetScene();
}

// B27 (R-3017): the helper has no room for a still mesh: it is told so `late` traces later (tw_rays_stand_in.hpp TestRoom) and captures the
// mesh again when there is. streams.cpp's S27 has the rest of these with Total War's rows, where what is unseen goes for room.
void NoRoom(Game* game) {
  using twattila::dlaa_bridge::RtCapture;
  using twattila::dlaa_bridge::TestRoom;
  constexpr UINT MESH = 1;
  constexpr float SHIFT = 0.4f;
  TestRoom& room = test_scene.room;
  const auto begin = [&](Style style, uint32_t late) {
    mesh_shift = {};
    Begin(game, style);
    game->strict = true;
    room.on = true;
    room.records = 1000;
    room.triangles.free = {{0u, 100'000u}};
    room.corners.free = {{0u, 100'000u}};
    room.answer_late = late;
    for (UINT mesh = 0; mesh < 3; ++mesh) game->Add({.name = "a thing", .mesh = mesh, .place = {static_cast<float>(mesh) * 4.f - 6.f, 0.f, 0.f}});
    Stand(game, 5);
  };
  // The next `count` captures of a still mesh are refused.
  const auto refuse = [&](uint32_t count) {
    room.refuse = [left = count](const RtCapture&) mutable { return left != 0 && left-- != 0; };
  };
  // Whether the rays have thing `index` with its mesh as it was before the write.
  const auto holds_old = [&](size_t index, UINT mesh) {
    mesh_shift[mesh] = 0.f;
    const bool there = game->Holds(index);
    mesh_shift[mesh] = SHIFT;
    return there;
  };
  const auto tell = [&](const std::string& what, bool pass) {
    std::printf("B27  %s %s; %zu refused\n", pass ? "PASS" : "FAIL", what.c_str(), room.refused.size());
    failures += pass ? 0 : 1;
    game->missing_names.clear();
    game->extra_names.clear();
  };
  for (const uint32_t late : {1u, 3u, 16u}) {
    const std::string told = ", the answer " + std::to_string(late) + " traces late";
    for (const Style style : {CRY_ONE, UE_421, UE_423}) {
      // 1, and with a request that the helper refuses behind the grant (asked_frame taken back). 2: it isn't drawn in the frame after that,
      // so the next plan has to grant it again.
      for (const int lost : {0, 1, 2}) {
        begin(style, late);
        refuse(1);
        const size_t thing = game->Add({.name = "a new thing", .mesh = 3, .place = {8.f, 0.f, 0.f}});
        uint32_t came = 0;
        uint32_t traces = 0;
        for (uint32_t frame = 1; frame <= late + 8 && came == 0; ++frame) {
          test_scene.refuse = lost != 0 && traces == late;  // the frame of the grant
          game->objects[thing].drawn = lost != 2 || traces != late + 1;
          traces += test_scene.refuse ? 0 : 1;
          game->Frame();
          if (test_scene.refuse) {
            traces += 1;
            continue;
          }
          came = game->Holds(thing) ? frame : 0;
        }
        test_scene.refuse = false;
        Stand(game, 2);
        tell(std::string("1 ") + NAMES[style] + ", a new mesh refused once" + (lost != 0 ? ", its second request taken by nobody" : "") + (lost == 2 ? ", then not drawn for a frame" : "") + told + ": there in frame " + std::to_string(came),
             came != 0 && came <= late + (lost != 0 ? 5u : 3u) && room.refused.size() == 1 && game->Holds(thing) && game->last.missing == 0);
      }
    }
    // 1b: the second request taken by nobody, and the thing out of view until the told room is full: it still waits, nothing is sent past the list.
    if (late < twattila::kept_casters::UNSEEN_FRAMES) {
      begin(UE_421, late);
      refuse(1);
      const size_t thing = game->Add({.name = "a new thing", .mesh = 3, .place = {8.f, 0.f, 0.f}});
      Stand(game, late);
      test_scene.refuse = true;  // the frame of the grant
      game->Frame();
      test_scene.refuse = false;
      room.records = 0;
      game->objects[thing].drawn = false;
      Stand(game, late);
      game->objects[thing].drawn = true;
      Stand(game, 4);
      const bool waits = room.refused.size() == 1 && !game->Holds(thing);
      room.records = 1000;
      Stand(game, late + 3);
      tell("1b a request taken by nobody, then out of view while the room fills" + told, waits && room.refused.size() == 1 && game->Holds(thing));
    }
    // 2: a rewritten mesh refused three times.
    begin(UE_421, late);
    refuse(3);
    mesh_shift[2] = SHIFT;
    game->Reshaped(2);
    uint32_t neither = 0;
    uint32_t both = 0;
    bool was_new = false;
    bool back = false;
    for (uint32_t frame = 0; frame < (late * 4) + 16; ++frame) {
      game->Frame();
      const bool is_new = game->Holds(2);
      const bool is_old = holds_old(2, 2);
      neither += (!is_new && !is_old) ? 1 : 0;
      both += (is_new && is_old) ? 1 : 0;
      back = back || (was_new && !is_new);
      was_new = is_new;
    }
    tell("2 a rewritten mesh" + told + ": " + std::to_string(neither) + " frames without it, " + std::to_string(both) + " with both shapes", neither == 0 && both == 0 && was_new && !back && room.refused.size() == 3);
    // 3: another mesh at the address.
    begin(UE_421, late);
    refuse(1);
    mesh_shift[MESH] = SHIFT;
    game->Freed(MESH);
    uint32_t old_ones = 0;
    uint32_t came = 0;
    for (uint32_t frame = 1; frame <= late + 6; ++frame) {
      game->Frame();
      old_ones += holds_old(MESH, MESH) ? 1 : 0;
      came = (came == 0 && game->Holds(MESH)) ? frame : came;
    }
    tell("3 another mesh at the address" + told + ": the old one there in " + std::to_string(old_ones) + " frames, the new one in frame " + std::to_string(came), old_ones == 0 && came != 0 && came <= late + 3);
    // 4: written (or new) and refused, gone, captured again with room; then the first answer comes. A new one stood nowhere: taken for the
    // second capture's, its answer would have it captured a third time.
    for (const bool fresh : {false, true}) {
      begin(UE_421, late);
      refuse(1);
      const UINT mesh = (fresh ? 3u : MESH);
      size_t thing = MESH;
      if (fresh) {
        thing = game->Add({.name = "a new thing", .mesh = mesh, .place = {8.f, 0.f, 0.f}});
      } else {
        game->Rewritten(mesh);
      }
      game->Frame();
      const size_t refused = room.refused.size();
      mesh_shift[mesh] = SHIFT;
      game->Freed(mesh);
      uint32_t without = 0;
      uint32_t still = 0;
      for (uint32_t frame = 0; frame < late + 8; ++frame) {
        game->Frame();
        without += game->Holds(thing) ? 0 : 1;
        still += game->last.still;
      }
      if (late >= 3) {
        tell(std::string("4 ") + (fresh ? "a new one " : "") + "captured again with room before the first answer" + told + ": " + std::to_string(without) + " frames without it, " + std::to_string(still) + " captures",
             refused == 1 && without == 0 && still == 1);
      }
    }
    // 4b: written again instead: the second capture stands over the same mesh's old shape, as the refused one did.
    if (late >= 3) {
      begin(UE_421, late);
      refuse(1);
      game->Rewritten(MESH);
      game->Frame();
      const size_t refused = room.refused.size();
      game->Rewritten(MESH);
      uint32_t without = 0;
      uint32_t still = 0;
      for (uint32_t frame = 0; frame < late + 8; ++frame) {
        game->Frame();
        without += game->Holds(MESH) ? 0 : 1;
        still += game->last.still;
      }
      tell("4b written again with room before the first answer" + told + ": " + std::to_string(without) + " frames without it, " + std::to_string(still) + " captures",
           refused == 1 && without == 0 && still == 1);
    }
    // 10: one refused, then a new level.
    begin(UE_421, late);
    room.records = 0;
    game->Add({.name = "a new thing", .mesh = 3, .place = {8.f, 0.f, 0.f}});
    game->Frame();
    begin(UE_421, late);
    const size_t thing = game->Add({.name = "a new thing", .mesh = 4, .place = {8.f, 0.f, 0.f}});
    game->Frame();
    tell("10 one refused, then a new level" + told, game->Holds(thing) && room.refused.empty() && room.let_go.empty());
  }
  mesh_shift = {};
  test_scene.room = {};
}

}  // namespace

// tests.exe [bar ...]: B2, B3 ... L; none: all but B18. fault <n>: the planted fault n (faults.py's build).
int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  std::vector<std::string_view> bars;
  for (int index = 1; index < argc; ++index) {
    if (std::string_view(argv[index]) == "fault" && index + 1 < argc) {
      const int fault = std::atoi(argv[++index]);
#ifdef PLANTED
      tw_fault = fault;
#endif
      planted = fault;
      continue;
    }
    bars.emplace_back(argv[index]);
  }
  twattila::dlaa_bridge::StartCard(planted == FAULT_CLAIMED ? std::span<const BYTE>(PLACE_CLAIMED) : std::span<const BYTE>(PLACE), KEPT_BOXES);
  static Game game;
  if (!game.Start()) return 2;
  const auto asked = [&](std::string_view bar) { return bars.empty() || std::ranges::find(bars, bar) != bars.end(); };
  const uint32_t frames = (planted != 0 ? 400 : 2000);
  if (asked("B2")) {
    for (int style = 0; style < STYLES; ++style) Random(&game, static_cast<Style>(style), frames);
  }
  if (asked("B3")) {
    OutOfView(&game, CRY_ONE, planted != 0 ? 400 : 5000);
    OutOfView(&game, UE_421, planted != 0 ? 400 : 5000);
  }
  if (asked("B4")) Cut(&game);
  if (asked("B5")) Most(&game);
  if (asked("B6")) {
    for (const Style style : {CRY_ONE, UE_421}) Ring(&game, style);
  }
  if (asked("B7")) LastGoes(&game);
  if (asked("B8")) ViewTest();
  if (asked("B9")) {
    for (const Style style : {CRY_ONE, UE_421}) Tiny(&game, style);
  }
  if (asked("B10")) Written(&game);
  if (asked("B11")) Unread(&game);
  if (asked("I")) {
    for (int style = 0; style < STYLES; ++style) EveryFrame(&game, static_cast<Style>(style));
  }
  if (asked("B12")) ReaderB(&game);
  if (asked("B13") || asked("B20")) Shapes(&game);
  if (asked("B14") || asked("B22")) {
    for (const Style style : {CRY_OWN, CRY_ONE, CRY_POOL}) Shadows(&game, style);
  }
  if (asked("B16")) OldPlaces();
  if (asked("B17")) {
    for (const Style style : {CRY_OWN, CRY_ONE, CRY_POOL, UE_421}) Once(&game, style);
  }
  if (asked("B19")) Skies(&game);
  if (asked("B21")) FullRoom(&game);
  if (asked("B23")) {
    for (const Style style : {CRY_ONE, UE_421}) Sceneless(&game, style);
  }
  if (asked("B24")) {
    for (int style = 0; style < STYLES; ++style) NoTrace(&game, static_cast<Style>(style));
  }
  if (asked("B25")) {
    for (int style = 0; style < STYLES; ++style) ReadBetween(&game, static_cast<Style>(style));
  }
  if (asked("B26")) Clipped(&game);
  if (asked("B27")) NoRoom(&game);
  if (asked("L")) Materials(&game);
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), failures == 0 ? 0 : 1);  // the two devices' own ends are not judged
}
