/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// B16: Total War's rigid draws (an object's rows in the draw's second stream) through rt_core.hpp before and after the list of things
// (Host::object_engine, which no Total War game sets): what goes to the helper each frame, and the scene its own shaders make of it, word
// for word the same. One source, two programs: object_streams.exe over this tree's rt_core.hpp, object_streams_base.exe (STREAMS_BASE) over
// the one before (shaders.py BASE, given by the compiler's file overlay).
//   placed    rows_shader: a mesh is captured once, its instances placed from the stream (dynamic, packed anew each frame);
//   dynamic   no rows_shader, the same stream: captured every frame;
//   still     no rows_shader, a stream that is never written again: each object is a mesh of its own.
// Each form twice, 300 frames of things that come, go and (not `still`) move, the camera turning and walking: once with one object of each
// mesh, once with several. The logs must be equal but for `still, several`: there the short key asks for all streams now (one line of
// the brief, wanted), and before it took a second building for the first one. The program before must show that fault, the one of now no
// missing triangle anywhere: so the fault in the old code is this test's planted one.
// RT_NEW_MESH and a dynamic capture's things (RtCapture::instances) are not in the logs: the program before knows neither.
// object_streams_base.exe <its log>      object_streams.exe <its log> <the other's log>
// S27, still meshes that wait for room in the helper: object_streams.exe rooms [fault <n>] (WaitForRoom).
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
#include <format>
#include <fstream>
#include <map>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "kept_boxes.h"
#include "place.h"

#include "test/tw_device.hpp"
#include "test/tw_rays_stand_in.hpp"

namespace twattila::dlaa_bridge {
inline bool LogScene(ID3D11DeviceContext* context, const TraceRequest& request);
}  // namespace twattila::dlaa_bridge
#define Prepare PrepareForTest
#define TraceScene LogScene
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
using twattila::dlaa_bridge::RtCapture;
using twattila::dlaa_bridge::TestRoom;
using twattila::dlaa_bridge::TestScene;

extern "C" __declspec(dllexport) const char* const NAME = "Object streams test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  if (level <= 2) std::printf("log: %s\n", message);
}
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, reshade::api::effect_runtime*, const char*, const char*, char*, size_t*) { return false; }

namespace {

#define NEED(x) do { if (!(x)) { std::printf("SETUP FAILED line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

enum Form { PLACED, DYNAMIC, STILL, FORMS };
constexpr std::array<const char*, FORMS> NAMES = {"placed", "dynamic", "still"};
constexpr UINT TARGET_SIZE = 64;
constexpr UINT CORNERS = 18;
constexpr UINT MESHES = 8;
constexpr UINT ROOM_MESHES = 1024;  // S27's: a buffer of its own
constexpr UINT SEVERAL = 4;  // of a mesh
constexpr UINT FRAMES = 300;
constexpr UINT ROW_BYTES = sizeof(place_card::Rows);

constexpr const char* SHADERS = R"(
cbuffer View : register(b0) { float4 view[4]; }
float3 Stood(float3 position, float4 rows[3]) { return float3(dot(rows[0], float4(position, 1.f)), dot(rows[1], float4(position, 1.f)), dot(rows[2], float4(position, 1.f))); }
float4 game(float3 position : POSITION, float4 rows[3] : ROW) : SV_Position {
  const float4 world = float4(Stood(position, rows), 1.f);
  return float4(dot(view[0], world), dot(view[1], world), dot(view[2], world), dot(view[3], world));
}
void capture(float3 position : POSITION, float4 rows[3] : ROW, out float4 clip : SV_Position, out float4 world : TEXCOORD0) {
  clip = 0.f;
  world = float4(Stood(position, rows), 1.f);
}
void placed(float3 position : POSITION, float4 rows[3] : ROW, out float4 clip : SV_Position, out float4 placed[4] : TEXCOORD0) {
  clip = 0.f;
  placed[0] = rows[0];
  placed[1] = rows[1];
  placed[2] = rows[2];
  placed[3] = float4(position, 1.f);
}
float4 pixel() : SV_Target { return 1.f; }
)";

std::vector<std::string> sent;        // a line a frame
bool log_scenes = true;
std::map<uint64_t, size_t> key_names;  // a key is made of addresses: told by the order of its first use

uint64_t Hash(const void* data, size_t bytes) {
  uint64_t hash = 14695981039346656037ull;
  for (size_t index = 0; index < bytes; ++index) hash = (hash ^ static_cast<const uint8_t*>(data)[index]) * 1099511628211ull;
  return hash;
}

}  // namespace

inline bool twattila::dlaa_bridge::LogScene(ID3D11DeviceContext* context, const TraceRequest& request) {
  if (!log_scenes) return TraceSceneForTest(context, request);
  const auto name = [](uint64_t key) { return key_names.try_emplace(key, key_names.size()).first->second; };
  // RT_SCENE_LIGHT_BITS: said to helpers of bridge 109 and before alone, by the rt_core.hpp before; nothing reads it now.
  std::string line = std::format("flags {:X} {:X} kept {} captures", request.flags, request.scene_flags & ~RT_SCENE_LIGHT_BITS, request.kept_frames);
  for (const RtCapture& capture : request.captures) {
    line += std::format(" {}:{}+{},{:X},{}", name(capture.key), capture.first_vertex, capture.vertex_count, capture.flags & ~RT_NEW_MESH,
                        (capture.flags & RT_INSTANCED) != 0 ? capture.instances : 0u);
  }
  line += " placements";
  for (const RtPlacement& placement : request.placements) line += std::format(" {}:{}+{},{:X}", name(placement.key), placement.first_vertex, placement.instances, placement.flags);
  line += " drawn";
  for (const uint64_t key : request.drawn) line += std::format(" {}", name(key));
  line += std::format(" compact {} sets {}", request.compact.size(), request.new_sets.size());
  if (!TraceSceneForTest(context, request)) return false;
  // Both in an order of their own: the stand-in's is that of the keys, which are made of addresses.
  std::vector<TestScene::Triangle> triangles = SceneTriangles();
  std::ranges::sort(triangles);
  std::vector<place_card::Desc> instances = test_scene.instances;
  std::ranges::sort(instances, [](const place_card::Desc& first, const place_card::Desc& second) { return std::memcmp(&first, &second, sizeof(first)) < 0; });
  line += std::format(" scene {} {:016X} {} {:016X}", instances.size(), Hash(instances.data(), instances.size() * sizeof(place_card::Desc)), triangles.size(),
                      Hash(triangles.data(), triangles.size() * sizeof(TestScene::Triangle)));
  sent.push_back(std::move(line));
  return true;
}

namespace {

std::array<float, 3> Corner(size_t mesh, size_t corner) {
  const float at = static_cast<float>((mesh * CORNERS) + corner);
  return {std::sin(at * 1.7f) * 0.8f, 0.2f + (0.7f * std::abs(std::sin(at * 0.9f))), std::cos(at * 2.3f) * 0.8f};
}

struct Object {
  size_t mesh = 0;
  double x = 0.0;
  double z = 0.0;
  double turn = 0.0;
  bool drawn = true;
  size_t span = 1;    // S27: so many meshes one behind the other as one
  bool leaf = false;  // S27: cut out by a mask that no page takes
  bool watched = false;  // S27: looked for in the rays though nobody draws it
};

class Game {
 public:
  Game() {
    NEED(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device_.native.GetAddressOf(), nullptr, commands_.native.GetAddressOf())));
    commands_.owner = &device_;
    context_ = commands_.native.Get();
    auto& bridge = twattila::dlaa_bridge::bridge;
    bridge.ray_tracing = true;
    bridge.width = TARGET_SIZE;
    bridge.height = TARGET_SIZE;
    bridge.input_width = TARGET_SIZE;
    bridge.input_height = TARGET_SIZE;
    bridge.rt_vertices.texture = Texture(twattila::dlaa_bridge::RT_TRANSFER_WIDTH, 1024, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
    NEED(SUCCEEDED(device_.native->CreateShaderResourceView(bridge.rt_vertices.texture.Get(), nullptr, bridge.rt_vertices.srv.GetAddressOf())));
    NEED(SUCCEEDED(device_.native->CreateUnorderedAccessView(bridge.rt_vertices.texture.Get(), nullptr, bridge.rt_vertices.uav.GetAddressOf())));
    NEED(SUCCEEDED(device_.native->CreateRenderTargetView(Texture(TARGET_SIZE, TARGET_SIZE, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET).Get(), nullptr, &target_)));
    NEED(SUCCEEDED(device_.native->CreateDepthStencilView(Texture(TARGET_SIZE, TARGET_SIZE, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL).Get(), nullptr, &depth_)));
    const auto game_code = Compile("game", "vs_5_0");
    const auto pixel_code = Compile("pixel", "ps_5_0");
    capture_code_ = Compile("capture", "vs_5_0");
    rows_code_ = Compile("placed", "vs_5_0");
    NEED(SUCCEEDED(device_.native->CreateVertexShader(game_code->GetBufferPointer(), game_code->GetBufferSize(), nullptr, &vertex_shader_)));
    NEED(SUCCEEDED(device_.native->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, &pixel_shader_)));
    const std::array<D3D11_INPUT_ELEMENT_DESC, 4> elements = {{
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"ROW", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"ROW", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"ROW", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    }};
    NEED(SUCCEEDED(device_.native->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), game_code->GetBufferPointer(), game_code->GetBufferSize(), &layout_)));
    std::vector<std::array<float, 3>> corners;
    for (size_t corner = 0; corner < size_t{MESHES} * CORNERS; ++corner) corners.push_back(Corner(corner / CORNERS, corner % CORNERS));
    vertices_ = Buffer(corners.size() * 12, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, corners.data());
    std::vector<uint16_t> indices(size_t{ROOM_MESHES} * CORNERS);
    std::iota(indices.begin(), indices.end(), uint16_t{0});
    indices_ = Buffer(CORNERS * sizeof(uint16_t), D3D11_USAGE_DEFAULT, D3D11_BIND_INDEX_BUFFER, indices.data());
    room_indices_ = Buffer(indices.size() * sizeof(uint16_t), D3D11_USAGE_DEFAULT, D3D11_BIND_INDEX_BUFFER, indices.data());
    corners.clear();
    for (size_t corner = 0; corner < size_t{ROOM_MESHES} * CORNERS; ++corner) corners.push_back(Corner(corner / CORNERS, corner % CORNERS));
    room_vertices_ = Buffer(corners.size() * 12, D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, corners.data());
    // A format without a page (hit_textures.h FamilyOf): a leaf with such a mask stays out of the rays.
    NEED(SUCCEEDED(device_.native->CreateShaderResourceView(Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE).Get(), nullptr, &mask_)));
    view_ = Buffer(64, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, nullptr);
  }

  // A new scene of `form`: nothing known on either side.
  void Begin(Form form, std::vector<Object> all) {
    form_ = form;
    objects = std::move(all);
    there.assign(objects.size(), false);
    leaves_ = false;
    const auto span_of = [](ID3DBlob* blob) { return std::span(static_cast<const uint8_t*>(blob->GetBufferPointer()), blob->GetBufferSize()); };
    shader_[0] = {.hash = 0x5EED0100, .capture_shader = span_of(capture_code_.Get())};
    if (form == PLACED) {
      shader_[0].rows_shader = span_of(rows_code_.Get());
    }
    const std::vector<place_card::Rows> rows = AllRows();
    stream_ = Buffer(rows.size() * ROW_BYTES, (form == STILL ? D3D11_USAGE_DEFAULT : D3D11_USAGE_DYNAMIC), D3D11_BIND_VERTEX_BUFFER, rows.data());
    {
      const std::unique_lock lock(core::internal::runtime.mutex);
      core::internal::ForgetScene();
      core::internal::runtime.objects = {};
      core::internal::scene_shaders = shader_;
      core::internal::clip_captures = false;
      core::internal::world_captures = false;
      core::internal::host = {
          .camera = [](ID3D11Buffer*, core::Camera* found) {
            *found = camera_;
            return true;
          },
          .render_size = [] { return std::array<UINT, 2>{TARGET_SIZE, TARGET_SIZE}; },
          .main_view = [](ID3D11DeviceContext*) { return true; },
          .keep_placed = true,
      };
    }
    twattila::dlaa_bridge::ResetScene();
    key_names.clear();
    core::Update(SETTINGS);
  }

  // The triangles of what is drawn that the rays' scene has not.
  size_t Frame(const place_card::Vector& eye, double yaw) {
    const place_card::View view = place_card::MakeView(eye, yaw, -0.1, 0.6, 1.0, 0.5, 2000.0);
    std::array<double, 16> exact = {};
    std::ranges::copy(view.rows, exact.begin());
    const auto inverse = twattila::frame_history::Inverse(exact);
    NEED(inverse);
    camera_ = {.view_projection = view.rows, .position = {static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2])}};
    std::ranges::transform(*inverse, camera_.inverse_view_projection.begin(), [](double value) { return static_cast<float>(value); });
    context_->UpdateSubresource(view_.Get(), 0, nullptr, view.rows.data(), 0, 0);
    std::vector<size_t> draws;
    for (size_t index = 0; index < objects.size(); ++index) {
      if (objects[index].drawn) draws.push_back(index);
    }
    const std::vector<place_card::Rows> rows = AllRows();
    if (form_ != STILL) {
      // The rows of what is drawn, packed anew.
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      NEED(SUCCEEDED(context_->Map(stream_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)));
      for (size_t at = 0; at < draws.size(); ++at) std::memcpy(static_cast<uint8_t*>(mapped.pData) + (at * ROW_BYTES), rows[draws[at]].data(), ROW_BYTES);
      context_->Unmap(stream_.Get(), 0);
    }
    context_->IASetInputLayout(layout_.Get());
    context_->IASetIndexBuffer((log_scenes ? indices_ : room_indices_).Get(), DXGI_FORMAT_R16_UINT, 0);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, view_.GetAddressOf());
    context_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
    context_->OMSetRenderTargets(1, target_.GetAddressOf(), depth_.Get());
    for (size_t at = 0; at < draws.size(); ++at) {
      const std::array<ID3D11Buffer*, 2> buffers = {(log_scenes ? vertices_ : room_vertices_).Get(), stream_.Get()};
      constexpr std::array<UINT, 2> STRIDES = {12, ROW_BYTES};
      const std::array<UINT, 2> offsets = {static_cast<UINT>(objects[draws[at]].mesh * CORNERS * 12), static_cast<UINT>((form_ == STILL ? draws[at] : at) * ROW_BYTES)};
      context_->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), offsets.data());
      action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &commands_, .arguments = {.index_count = static_cast<uint32_t>(CORNERS * objects[draws[at]].span), .instance_count = 1}};
      // The table's own entry, not a copy: Capture finds the entry's capture shaders by its place in the table.
      core::SceneShader& shader = shader_[0];
      shader.foliage = objects[draws[at]].leaf;
      if (shader.foliage) {
        shader.mask_slot = 0;
        context_->PSSetShaderResources(0, 1, mask_.GetAddressOf());
        leaves_ = true;
      }
      core::internal::Capture(command, shader);
    }
    shader_[0].foliage = false;
#if !defined(STREAMS_BASE) && !defined(STREAMS_PARENT)
    core::internal::runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
#endif
    // With a mask on its way the scene goes to the helper, too, but the trace doesn't count.
    NEED(core::Trace(context_, nullptr, camera_) || leaves_);
    const std::vector<TestScene::Triangle> scene = twattila::dlaa_bridge::SceneTriangles();
    size_t missing = 0;
    std::vector<size_t> looked;
    for (size_t index = 0; test_scene.read && index < objects.size(); ++index) {
      if (objects[index].drawn || objects[index].watched) looked.push_back(index);
    }
    for (const size_t index : looked) {
      const size_t missing_before = missing;
      for (size_t first = 0; first < CORNERS * objects[index].span; first += 3) {
        TestScene::Triangle wanted;
        for (size_t corner = 0; corner < 3; ++corner) {
          const auto own = Corner(objects[index].mesh, first + corner);
          for (size_t axis = 0; axis < 3; ++axis) {
            const float* row = rows[index].data() + (axis * 4);
            wanted[corner][axis] = (row[0] * own[0]) + (row[1] * own[1]) + (row[2] * own[2]) + row[3];
          }
        }
        missing += std::ranges::any_of(scene, [&](const TestScene::Triangle& other) {
          for (size_t value = 0; value < 9; ++value) {
            if (!(std::abs(other[value / 3][value % 3] - wanted[value / 3][value % 3]) < 0.005f)) return false;
          }
          return true;
        }) ? 0 : 1;
      }
      there[index] = missing == missing_before;
    }
    context_->ClearState();
    // Not by the clock: on a busy PC a new scene comes over a second after the last one, a missed load to kept_casters::SceneReturn.
    core::internal::runtime.scene_tick = GetTickCount64();
    core::Update(SETTINGS);
    return missing;
  }

  std::vector<Object> objects;
  std::vector<bool> there;  // the drawn and the watched ones, whole in the last frame's rays

 private:
  static ComPtr<ID3DBlob> Compile(const char* entry, const char* model) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(SHADERS, std::strlen(SHADERS), nullptr, nullptr, nullptr, entry, model, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
      std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      std::exit(2);
    }
    return code;
  }
  [[nodiscard]] std::vector<place_card::Rows> AllRows() const {
    std::vector<place_card::Rows> rows;
    for (const Object& object : objects) rows.push_back(place_card::Place(object.x, 0.0, object.z, object.turn));
    return rows;
  }
  ComPtr<ID3D11Buffer> Buffer(size_t bytes, D3D11_USAGE usage, UINT bind, const void* data) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = usage, .BindFlags = bind, .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? UINT{D3D11_CPU_ACCESS_WRITE} : 0u)};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    NEED(SUCCEEDED(device_.native->CreateBuffer(&desc, (data != nullptr ? &initial : nullptr), &buffer)));
    return buffer;
  }
  ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, UINT bind) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind};
    ComPtr<ID3D11Texture2D> texture;
    NEED(SUCCEEDED(device_.native->CreateTexture2D(&desc, nullptr, &texture)));
    return texture;
  }

  static inline const core::Settings SETTINGS = {.sun_shadows = true, .casters_out_of_view = true, .debug_log = true, .keep_seen_casters = true};
  static inline core::Camera camera_;
  mock::Device device_;
  mock::CommandList commands_;
  ID3D11DeviceContext* context_ = nullptr;
  Form form_ = PLACED;
  std::array<core::SceneShader, 1> shader_ = {};
  ComPtr<ID3DBlob> capture_code_;
  ComPtr<ID3DBlob> rows_code_;
  ComPtr<ID3D11VertexShader> vertex_shader_;
  ComPtr<ID3D11PixelShader> pixel_shader_;
  ComPtr<ID3D11InputLayout> layout_;
  ComPtr<ID3D11RenderTargetView> target_;
  ComPtr<ID3D11DepthStencilView> depth_;
  ComPtr<ID3D11Buffer> vertices_;
  ComPtr<ID3D11Buffer> indices_;
  ComPtr<ID3D11Buffer> room_vertices_;
  ComPtr<ID3D11Buffer> room_indices_;
  ComPtr<ID3D11ShaderResourceView> mask_;
  bool leaves_ = false;
  ComPtr<ID3D11Buffer> stream_;
  ComPtr<ID3D11Buffer> view_;
};

#ifndef STREAMS_BASE
// S27 (R-3017): a still mesh the helper has no room for waits for it. The stand-in's rooms (TestRoom), the game's things of meshes of their own.
// `late`: how many traces later the helper's answer comes. Of the brief's bars: what was refused is there at most `late` + 2 traces after the
// room told is enough; nothing drawn within 8 frames goes; without room nothing is captured again.
class Rooms {
 public:
  explicit Rooms(Game* game) : game_(game) {}

  // `things`: spans of meshes one behind the other, all undrawn; enough room for `records` meshes and `triangles`.
  void Begin(const std::vector<size_t>& spans, uint32_t records, uint32_t triangles, uint32_t late, uint64_t structures = UINT64_MAX) {
    std::vector<Object> objects;
    size_t mesh = 0;
    for (const size_t span : spans) {
      objects.push_back({.mesh = mesh, .x = static_cast<double>(objects.size() % 32) * 3.0, .z = 20.0 + (static_cast<double>(objects.size() / 32) * 3.0), .drawn = false, .span = span});
      mesh += span;
    }
    NEED(mesh <= ROOM_MESHES);
    game_->Begin(PLACED, std::move(objects));
    TestRoom& room = test_scene.room;
    room.on = true;
    room.records = records;
    room.triangles.free = {{0u, triangles}};
    room.corners.free = {{0u, 1u << 20}};
    room.structures = structures;
    room.answer_late = late;
    trace = 0;
    came_.assign(game_->objects.size(), 0);
    lost = 0;
  }
  // One frame; notes when each thing first was in the rays, and whether one that stood there and is drawn left them.
  void Frame() {
    game_->Frame({0.0, 3.0, 0.0}, 0.0);
    ++trace;
    if (!test_scene.read) return;
    for (size_t index = 0; index < came_.size(); ++index) {
      if (game_->there[index]) {
        came_[index] = (came_[index] == 0 ? trace : came_[index]);
      } else if (game_->objects[index].drawn && came_[index] != 0) {
        ++lost;
        came_[index] = 0;
      }
    }
  }
  void Stand(uint32_t frames) {
    for (uint32_t index = 0; index < frames; ++index) Frame();
  }
  void Draw(size_t first, size_t count, bool drawn = true) {
    for (size_t index = first; index < first + count; ++index) game_->objects[index].drawn = drawn;
  }
  // The last trace in which one of them came (UINT32_MAX: one is missing), and the first.
  [[nodiscard]] uint32_t Last(size_t first, size_t count) const {
    uint32_t last = 0;
    for (size_t index = first; index < first + count; ++index) last = std::max(last, came_[index] == 0 ? UINT32_MAX : came_[index]);
    return last;
  }
  [[nodiscard]] uint32_t First(size_t first, size_t count) const {
    uint32_t earliest = UINT32_MAX;
    for (size_t index = first; index < first + count; ++index) earliest = std::min(earliest, came_[index] == 0 ? UINT32_MAX : came_[index]);
    return earliest;
  }
  void Tell(const char* cell, const std::string& what, bool pass) {
    std::printf("S27  %s %s: %s; %zu refused, %zu let go, %u that stood were missing\n", pass ? "PASS" : "FAIL", cell, what.c_str(), test_scene.room.refused.size(), test_scene.room.let_go.size(), lost);
    failures += pass ? 0 : 1;
  }
  [[nodiscard]] bool OldestWent(size_t most) const {
    // Those that stand were all drawn later than each that went, and none that went within 8 frames.
    uint64_t newest = 0;
    for (const TestRoom::LetGo& mesh : test_scene.room.let_go) {
      newest = std::max(newest, mesh.drawn);
      if (mesh.drawn + twattila::kept_casters::UNSEEN_FRAMES >= mesh.trace) return false;
    }
    return test_scene.room.let_go.size() <= most && std::ranges::none_of(test_scene.still, [&](const auto& entry) { return entry.second.drawn <= newest; });
  }

  uint32_t trace = 0;
  uint32_t lost = 0;
  int failures = 0;

 private:
  Game* game_;
  std::vector<uint32_t> came_;
};

// Refuses the next `count` still captures.
auto RefuseNext(uint32_t count) {
  return [left = count](const RtCapture&) mutable { return left != 0 && left-- != 0; };
}

int WaitForRoom(Game* game) {
  Rooms rooms(game);
  TestRoom& room = test_scene.room;
  const auto ones = [](size_t count) { return std::vector<size_t>(count, 1); };

  for (const uint32_t late : {1u, 3u, 16u}) {
    // 1: a new mesh refused once.
    rooms.Begin(ones(4), 100, 10'000, late);
    rooms.Draw(0, 3);
    rooms.Stand(5);
    room.refuse = RefuseNext(1);
    rooms.Draw(3, 1);
    const uint32_t asked = rooms.trace + 1;
    rooms.Stand(late + 8);
    rooms.Tell("1", std::format("a new mesh refused once, the answer {} traces late: there {} traces after", late, rooms.Last(3, 1) - asked),
               rooms.Last(3, 1) <= asked + late + 2 && room.refused.size() == 1 && rooms.lost == 0);
    // 6: 300 meshes refused in one trace.
    rooms.Begin(ones(303), 1000, 100'000, late);
    rooms.Draw(0, 3);
    rooms.Stand(5);
    room.refuse = RefuseNext(300);
    rooms.Draw(3, 300);
    const uint32_t asked_all = rooms.trace + 1;
    rooms.Stand(late + 8);
    rooms.Tell("6", std::format("300 meshes refused in one trace, the answer {} traces late: all there {} traces after", late, rooms.Last(3, 300) - asked_all),
               rooms.Last(3, 300) <= asked_all + late + 2 && room.refused.size() == 300 && rooms.lost == 0);
  }
  // 2: the masks of three were written (KeepMasks marks them so) and there is no room: they stand as they were until there is.
  const auto rewritten = [] {
    const std::unique_lock lock(core::internal::runtime.mutex);
    for (auto& seen : std::views::values(core::internal::runtime.known)) {
      seen.gone = true;
      seen.captured_again = false;
      seen.reshaped = true;
    }
  };
  {
    constexpr uint32_t LATE = 3;
    rooms.Begin(ones(3), 100, 10'000, LATE);
    rooms.Draw(0, 3);
    rooms.Stand(5);
    room.records = 0;
    rewritten();
    rooms.Stand(30);
    const size_t refused = room.refused.size();
    const uint32_t lost = rooms.lost;
    room.records = 100;
    rooms.Stand(LATE + 5);
    const bool anew = std::ranges::none_of(std::views::values(core::internal::runtime.known), &core::internal::Runtime::Known::gone);
    rooms.Tell("2", std::format("three rewritten, no room for 30 traces: {} times missing", lost), refused == 3 && lost == 0 && rooms.lost == 0 && anew);
  }
  // 2: the same while a new one waits: they stand behind it, then all come.
  rooms.Begin(ones(5), 4, 10'000, 3);
  rooms.Draw(0, 4);
  rooms.Stand(5);
  rooms.Draw(4, 1);
  rooms.Stand(6);
  rewritten();
  rooms.Stand(30);
  const bool stand = rooms.lost == 0 && rooms.First(4, 1) == UINT32_MAX;
  room.records += 5;
  rooms.Stand(12);
  rooms.Tell("2", "four rewritten ones wait behind a new one", stand && rooms.lost == 0 && rooms.Last(0, 5) != UINT32_MAX && room.refused.size() == 1);
#ifndef STREAMS_PARENT
  // 8 and 10: captured once more over itself and refused. 8: it stands as it was. 10: nothing stands, its first capture was refused, too.
  for (const bool stands : {true, false}) {
    rooms.Begin(ones(3), 100, 10'000, 3);
    rooms.Draw(0, 3);
    rooms.Stand(5);
    auto& [key, seen] = *core::internal::runtime.known.begin();
    const uint64_t asked = key;
    const uint32_t triangles = seen.triangles;
    seen.triangles_before = triangles;
    seen.triangles = triangles * 2;
    room.answers.back().refused.push_back({.key = asked, .frame = seen.captured_frame, .stands = (stands ? 1u : 0u)});
    if (!stands) {
      test_scene.still.erase(asked);
      room.Leave(asked, test_scene.frame, room.answers.back().frame);
    }
    rooms.Stand(12);
    const auto known = core::internal::runtime.known.find(asked);
    const bool there = std::ranges::all_of(game->there, [](bool one) { return one; });
    rooms.Tell(stands ? "8" : "10", stands ? "captured once more, refused: it stands as it was" : "captured once more, refused, nothing stands: it comes again",
               there && known != core::internal::runtime.known.end() && known->second.triangles == triangles && rooms.lost == (stands ? 0u : 1u));
  }
#endif
  // 6: the room comes in parts: the longest waiting first.
  rooms.Begin(ones(93), 3, 100'000, 3);
  rooms.Draw(0, 3);
  rooms.Stand(5);
  for (size_t batch = 0; batch < 3; ++batch) {
    rooms.Draw(3 + (batch * 30), 30);
    rooms.Stand(1);
  }
  rooms.Stand(6);
  for (int part = 0; part < 9; ++part) {
    room.records += 10;
    rooms.Stand(8);
  }
  rooms.Tell("6", "the room comes in nine parts: the first 30, then the next, then the last",
             rooms.Last(3, 90) != UINT32_MAX && rooms.Last(3, 30) <= rooms.First(33, 30) && rooms.Last(33, 30) <= rooms.First(63, 30) && rooms.lost == 0);

  // 7: no room for 10,000 traces, all in view.
  for (const bool structures : {false, true}) {
    constexpr uint32_t LATE = 3;
    rooms.Begin(ones(4), 100, (structures ? 10'000 : 3 * (CORNERS / 3)), LATE, (structures ? uint64_t{3 * (CORNERS / 3)} : UINT64_MAX));
    rooms.Draw(0, 3);
    rooms.Stand(5);
    rooms.Draw(3, 1);
    rooms.Stand(LATE + 3);
    test_scene.read = false;
    uint32_t captures = 0;
    uint32_t before = 0;
    bool one_on_its_way = true;
    for (uint32_t frame = 0; frame < 10'000; ++frame) {
      rooms.Frame();
      captures += test_scene.still_captures;
      if (test_scene.still_captures != 0) {
        one_on_its_way = one_on_its_way && test_scene.still_captures == 1 && (before == 0 || rooms.trace - before >= LATE);
        before = rooms.trace;
      }
    }
    test_scene.read = true;
    rooms.Tell("7", std::format("{} for 10,000 traces: {} captures", structures ? "no memory for a structure" : "no room", captures),
               (structures ? one_on_its_way && captures != 0 : captures == 0) && room.let_go.empty());
  }

  // 9 a: a full room, each unseen mesh last seen in a frame of its own: the oldest go, no more than was missing.
  // 9 c: the same without memory for the structures, one waits, then 20 [ROM2].
  const auto unseen = [&](uint32_t records, uint32_t late, uint64_t structures) {
    rooms.Begin(ones(63), records, 100'000, late, structures);
    for (size_t index = 0; index < 40; ++index) {
      rooms.Draw(index, 40 - index);
      rooms.Frame();
      rooms.Draw(index, 1, false);
    }
    rooms.Stand(20);
  };
  unseen(40, 3, UINT64_MAX);
  rooms.Draw(40, 4);
  uint32_t from = rooms.trace;
  rooms.Stand(30);
  rooms.Tell("9a", std::format("a full room, 4 new, 40 unseen: there {} traces after", rooms.Last(40, 4) - from), rooms.Last(40, 4) <= from + 20 && room.let_go.size() == 4 && rooms.OldestWent(4));
  for (const size_t count : {size_t{1}, size_t{20}}) {
    unseen(1000, 3, uint64_t{40} * (CORNERS / 3));
    rooms.Draw(40, count);
    from = rooms.trace;
    // One try after the other: each may take its answer, a cut and the structure's way back.
    rooms.Stand(static_cast<uint32_t>(60 + (count * 20)));
    rooms.Tell("9c", std::format("no memory for structures, {} new: there {} traces after", count, rooms.Last(40, count) - from),
               rooms.Last(40, count) != UINT32_MAX && rooms.OldestWent(count + 1));
  }
  // 9 b: all in view at the refusal, a part turned away later.
  rooms.Begin(ones(44), 40, 100'000, 3);
  rooms.Draw(0, 40);
  rooms.Stand(5);
  rooms.Draw(40, 4);
  rooms.Stand(40);
  const bool waited = rooms.First(40, 4) == UINT32_MAX && room.let_go.empty();
  rooms.Draw(0, 10, false);
  from = rooms.trace;
  rooms.Stand(40);
  rooms.Tell("9b", std::format("all in view, 10 turned away later: there {} traces after", rooms.Last(40, 4) - from),
             waited && rooms.Last(40, 4) <= from + twattila::kept_casters::UNSEEN_FRAMES + 20 && rooms.OldestWent(10) && rooms.lost == 0);
  // 9 d: a large one refused, 30 small ones a frame, all stay in view until the room is full.
  {
    constexpr uint32_t LATE = 6;
    std::vector<size_t> spans = ones(3);
    spans.push_back(100);
    spans.insert(spans.end(), 600, 1);
    rooms.Begin(spans, 2000, 3000, LATE);
    rooms.Draw(0, 3);
    rooms.Stand(5);
    room.refuse = RefuseNext(1);
    rooms.Draw(3, 1);
    rooms.Stand(1);
    const uint64_t first = test_scene.frame;
    for (size_t frame = 0; frame < 20; ++frame) {
      rooms.Draw(4 + (frame * 30), 30);
      rooms.Frame();
    }
    rooms.Stand(30);
    const auto late_ones = std::ranges::count_if(room.refused, [&](const TestRoom::Refused& mesh) { return mesh.trace >= first + LATE + 2; });
    const auto in = test_scene.still.size();
    rooms.Tell("9d", std::format("a large one refused, 30 small ones a frame: {} refused later than the answer, {} meshes in", late_ones, in), late_ones == 0 && in > 300 && rooms.lost == 0);
  }
  // 9 e: no memory for structures; the first in the list turns away, the next one has a mask without a page, one behind it could come in.
  {
    constexpr uint32_t LATE = 3;
    rooms.Begin(ones(6), 1000, 100'000, LATE, uint64_t{3} * (CORNERS / 3));
    rooms.Draw(0, 3);
    rooms.Stand(5);
    game->objects[4].leaf = true;
    for (size_t index = 3; index < 6; ++index) {
      rooms.Draw(index, 1);
      rooms.Stand(LATE + 1);
    }
    // Its own try would end the shortage for all three.
    rooms.Draw(3, 1, false);
    room.structures += uint64_t{3} * (CORNERS / 3);
    from = rooms.trace;
    rooms.Stand(6 * LATE * 2);
    rooms.Tell("9e", std::format("the first in the list can't come: the other one there {} traces after the room", rooms.Last(5, 1) - from),
               rooms.Last(5, 1) <= from + (6 * LATE * 2) && rooms.First(4, 1) == UINT32_MAX && rooms.lost == 0);
  }
  // 9 f: the pool in pieces of two small ones, a large one that never fits, the camera goes on: 6 new small ones a frame.
  {
    std::vector<size_t> spans = {50};
    spans.insert(spans.end(), 360, 1);
    rooms.Begin(spans, 2000, 1, 3);
    room.triangles.free.clear();
    for (uint32_t piece = 0; piece < 300; ++piece) room.triangles.free[piece * 20] = 2 * (CORNERS / 3);
    rooms.Draw(0, 1);
    rooms.Stand(6);
    std::vector<uint32_t> first_drawn(361, 0);
    for (size_t frame = 0; frame < 60; ++frame) {
      if (frame >= 10) rooms.Draw(1 + ((frame - 10) * 6), 6, false);
      rooms.Draw(1 + (frame * 6), 6);
      std::fill_n(first_drawn.begin() + 1 + static_cast<ptrdiff_t>(frame * 6), 6, rooms.trace + 1);
      rooms.Frame();
    }
    rooms.Frame();  // the last six come one trace later, too
    uint32_t slowest = 0;
    for (size_t index = 1; index < first_drawn.size(); ++index) {
      const uint32_t came = rooms.Last(index, 1);
      slowest = std::max(slowest, came == UINT32_MAX ? came : came - first_drawn[index]);
    }
    rooms.Tell("9f", std::format("the pool in pieces, a large one waits: a small one is in {} traces late at most", slowest), slowest <= 1 && rooms.First(0, 1) == UINT32_MAX && room.refused.size() == 1 && rooms.lost == 0);
  }
  // 9 g: the room is full of what is in view, a mesh waits. One of the meshes in view also stands behind the camera: that one stays.
  rooms.Begin(ones(5), 3, 10'000, 3);
  game->objects[3].mesh = 0;
  game->objects[3].z = -60.0;
  rooms.Draw(0, 4);
  rooms.Stand(12);
  rooms.Draw(3, 1, false);
  game->objects[3].watched = true;
  rooms.Stand(12);
  const bool stood = game->there[3];
  rooms.Draw(4, 1);
  rooms.Stand(40);
  rooms.Tell("9g", std::format("one waits, all else in view: the one behind the camera {}", game->there[3] ? "stays" : "is gone"),
             stood && game->there[3] && rooms.First(4, 1) == UINT32_MAX && room.let_go.empty() && rooms.lost == 0);
  // 10: one refused, then a new level: its new mesh is captured in its first frame, and nothing is let go for the old one's.
  unseen(40, 3, UINT64_MAX);
  rooms.Draw(40, 4);
  rooms.Stand(4);
  rooms.Begin(ones(5), 100, 10'000, 3);
  rooms.Draw(0, 5);
  rooms.Stand(1);
  const bool at_once = rooms.Last(0, 5) == 1;
  rooms.Draw(0, 4, false);
  rooms.Stand(400);
  rooms.Tell("10", "one waits, then a new level", at_once && room.let_go.empty() && test_scene.still.size() == 5 && room.refused.empty());
  test_scene.room = {};
  return rooms.failures;
}
#endif

}  // namespace

int main(int argc, char** argv) {
  NEED(argc >= 2);
#ifdef STREAMS_BASE
  constexpr bool BEFORE = true;
#else
  constexpr bool BEFORE = false;
  if (std::string(argv[1]) == "rooms") {
#ifdef PLANTED
    tw_fault = (argc >= 4 ? std::atoi(argv[3]) : 0);
#endif
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    log_scenes = false;
    twattila::dlaa_bridge::StartCard(PLACE, KEPT_BOXES);
    static Game game;
    const int failures = WaitForRoom(&game);
    std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), failures == 0 ? 0 : 1);
  }
  NEED(argc >= 3);
#endif
  std::vector<std::string> before;
  if (!BEFORE) {
    std::ifstream file(argv[2]);
    for (std::string line; std::getline(file, line);) before.push_back(line);
    NEED(before.size() == size_t{FORMS} * 2 * FRAMES);
  }
  twattila::dlaa_bridge::StartCard(PLACE, KEPT_BOXES);
  static Game game;
  int failures = 0;
  for (int form = 0; form < FORMS; ++form) {
    for (const bool several : {false, true}) {
      std::mt19937 random(16);
      const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
      std::vector<Object> objects;
      for (size_t index = 0; index < size_t{MESHES} * (several ? SEVERAL : 1u); ++index) {
        // The first of each mesh alone at first: only then was the second taken for it.
        objects.push_back({.mesh = index % MESHES, .x = uniform(-25.0, 25.0), .z = uniform(-25.0, 25.0), .turn = uniform(-3.0, 3.0), .drawn = index < MESHES});
      }
      game.Begin(static_cast<Form>(form), std::move(objects));
      const size_t first_line = sent.size();
      size_t missing = 0;
      for (UINT frame = 0; frame < FRAMES; ++frame) {
        for (Object& object : game.objects) {
          if (frame > 5 && random() % 16 == 0) {
            object.drawn = !object.drawn;
          }
          if (form != STILL && random() % 40 == 0) {
            object.x += uniform(-0.4, 0.4);
            object.turn += uniform(-0.2, 0.2);
          }
        }
        missing += game.Frame({0.02 * frame, 3.0, -0.01 * frame}, 0.03 * frame);
      }
      NEED(sent.size() == first_line + FRAMES);
      const bool short_key_fault = form == STILL && several;
      size_t differ = 0;
      size_t first_differs = FRAMES;
      for (size_t frame = 0; !BEFORE && frame < FRAMES; ++frame) {
        if (sent[first_line + frame] == before[first_line + frame]) continue;
        ++differ;
        first_differs = std::min(first_differs, frame);
      }
      const bool pass = (BEFORE ? (missing != 0) == short_key_fault : missing == 0 && (differ != 0) == short_key_fault);
      failures += pass ? 0 : 1;
      std::printf("B16  %s Total War's rigid draws, %s, %s: %zu triangles missing in %u frames%s", pass ? "PASS" : "FAIL", NAMES[form], several ? "several of a mesh" : "one of a mesh", missing, FRAMES,
                  BEFORE ? " (before)\n" : "");
      if (!BEFORE) {
        std::printf(", %zu frames differ from before%s\n", differ, short_key_fault ? " (wanted: a second building was taken for the first)" : "");
        if (differ != 0) std::printf("  frame %zu before: %s\n  frame %zu now:    %s\n", first_differs, before[first_line + first_differs].c_str(), first_differs, sent[first_line + first_differs].c_str());
      }
    }
  }
  {
    std::ofstream file(argv[1], std::ios::binary);
    for (const std::string& line : sent) file << line << '\n';
  }
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), failures == 0 ? 0 : 1);  // the two devices' own ends are not judged
}
