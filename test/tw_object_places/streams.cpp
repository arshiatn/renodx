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
// object_streams_base.exe <its log>      object_streams.exe <its log> <the other's log>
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
#include "src/games/twattila/rt_core.hpp"
#undef TraceScene
#undef Prepare

#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;
using twattila::dlaa_bridge::test_scene;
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
std::map<uint64_t, size_t> key_names;  // a key is made of addresses: told by the order of its first use

uint64_t Hash(const void* data, size_t bytes) {
  uint64_t hash = 14695981039346656037ull;
  for (size_t index = 0; index < bytes; ++index) hash = (hash ^ static_cast<const uint8_t*>(data)[index]) * 1099511628211ull;
  return hash;
}

}  // namespace

inline bool twattila::dlaa_bridge::LogScene(ID3D11DeviceContext* context, const TraceRequest& request) {
  const auto name = [](uint64_t key) { return key_names.try_emplace(key, key_names.size()).first->second; };
  std::string line = std::format("flags {:X} {:X} kept {} captures", request.flags, request.scene_flags, request.kept_frames);
  for (const RtCapture& capture : request.captures) {
    line += std::format(" {}:{}+{},{:X},{}", name(capture.key), capture.first_vertex, capture.vertex_count, capture.flags, capture.instances);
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
    std::array<uint16_t, CORNERS> indices = {};
    std::iota(indices.begin(), indices.end(), uint16_t{0});
    indices_ = Buffer(sizeof(indices), D3D11_USAGE_DEFAULT, D3D11_BIND_INDEX_BUFFER, indices.data());
    view_ = Buffer(64, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, nullptr);
  }

  // A new scene of `form`: nothing known on either side.
  void Begin(Form form, std::vector<Object> all) {
    form_ = form;
    objects = std::move(all);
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
    context_->IASetIndexBuffer(indices_.Get(), DXGI_FORMAT_R16_UINT, 0);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->VSSetShader(vertex_shader_.Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, view_.GetAddressOf());
    context_->PSSetShader(pixel_shader_.Get(), nullptr, 0);
    context_->OMSetRenderTargets(1, target_.GetAddressOf(), depth_.Get());
    for (size_t at = 0; at < draws.size(); ++at) {
      const std::array<ID3D11Buffer*, 2> buffers = {vertices_.Get(), stream_.Get()};
      constexpr std::array<UINT, 2> STRIDES = {12, ROW_BYTES};
      const std::array<UINT, 2> offsets = {static_cast<UINT>(objects[draws[at]].mesh * CORNERS * 12), static_cast<UINT>((form_ == STILL ? draws[at] : at) * ROW_BYTES)};
      context_->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), offsets.data());
      action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &commands_, .arguments = {.index_count = CORNERS, .instance_count = 1}};
      core::internal::Capture(command, shader_[0]);
    }
#ifndef STREAMS_BASE
    core::internal::runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
#endif
    NEED(core::Trace(context_, nullptr, camera_));
    const std::vector<TestScene::Triangle> scene = twattila::dlaa_bridge::SceneTriangles();
    size_t missing = 0;
    for (const size_t index : draws) {
      for (size_t first = 0; first < CORNERS; first += 3) {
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
    }
    context_->ClearState();
    // Not by the clock: on a busy PC a new scene comes over a second after the last one, a missed load to kept_casters::SceneReturn.
    core::internal::runtime.scene_tick = GetTickCount64();
    core::Update(SETTINGS);
    return missing;
  }

  std::vector<Object> objects;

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
  ComPtr<ID3D11Buffer> stream_;
  ComPtr<ID3D11Buffer> view_;
};

}  // namespace

int main(int argc, char** argv) {
  NEED(argc >= 2);
#ifdef STREAMS_BASE
  constexpr bool BEFORE = true;
#else
  constexpr bool BEFORE = false;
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
