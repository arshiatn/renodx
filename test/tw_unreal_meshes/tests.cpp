/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Unreal's instanced meshes in the rays (unreal_meshes.hpp, rt_core.hpp Host::unreal), on the card with the games' own vertex shaders:
// the real InstallScene, Update, Capture, Trace and rt_vertices, a stand-in helper that takes every request and gives what was sent
// (captures, placements, the drawn list, the flags) to the real rt_place and rt_kept_boxes (place_card.hpp).
// The shaders run with a view whose clip space is centimetres, so where they put a corner is read back without a loss.
// Bars (written before any run) and the planted fault that must fail each; `test_fault` ones only in the exe over shaders.py's rt_core.hpp:
//   A1  the ten instanced shaders both games draw in their recorded frames (DRAWN), streamed at two times and with two wind buffers: moved = Moves(). 287D5CA8, A02B0464 and
//       0030EDDC still, the others moving. Fault: the time alone (the three SpeedTree ones).
//   A2  64 turned and scaled instances of each of them, the wind blowing and the first instance hidden while its mesh is taken: the
//       still copy by its rows = the game's own corners with the wind's strength at 0, at most 1 mm; its UV = the game's own times its
//       material's scale, at most 1/4096, two scales and a clip-space draw's third in one frame. Faults: the start a row off; origin and
//       transform swapped; the first instance's pose for the rest pose; the UV read at the vertex's own number; two scales swapped.
//   A3  two groups of one mesh with one count: each instance once; counts N, N + 1, N: each once. Faults: the start taken as 0; captured
//       as drawn (the add-on before): the second group never captured.
//   A4  two levels of detail through a fade in 200 steps, the camera walking, standing, turning: exactly one in each step. Faults: both
//       sides of the half kept; none near the half; the turn of 4 frames left in (test_fault 1).
//   A5  the frame a mesh is new: its capture has no instances, all of them are placed in that frame. Fault: a frame late (test_fault 2).
//   A10 an instance with a zero matrix and one with a NaN: not in the scene, the others unchanged. Fault: the test left out.
//   CUT what is out of the view and not drawn: kept by a turn of 60 degrees and by a way of 2.9 m, gone after 3.1 m [NV: dxvk-remix
//       rtx_camera.cpp:126-128]. Faults: 25 m (test_fault 3); a turn that counts (test_fault 4).
//   B11 placed groups (one of seven, one of a single instance) beside two things told by their matrix (Host::object_engine, object_places.hpp),
//       in one request: each once where it stands; out of view and not drawn both kinds stay; a thing not drawn in view goes alone; a cut
//       takes all; a frame without the bridge's textures (it could not make them) isn't traced. Fault: a group of one taken by its object's matrix (test_fault 6).
//   S1  the game's shaders, views, constants (with their ranges) and stream targets are back after each Capture. Fault: b12 and b13
//       put back without their ranges (test_fault 5).
// tests.exe <folder with the games' .cso files>...
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "test/tw_device.hpp"

#ifdef UNREAL_FAULTS
inline int test_fault = 0;
#endif
#include "src/games/twattila/rt_core.hpp"
#include "test/tw_kept_casters/place_card.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

#include <embed/rt_object_boxes.h>
#include <embed/rt_unreal_rest.h>
#include <embed/rt_unreal_rows.h>

#include "kept_boxes.h"
#include "place.h"
#include "rest_pose_fault.h"
#include "rows_both_fault.h"
#include "rows_none_fault.h"
#include "rows_start_fault.h"
#include "rows_zero_fault.h"
#include "vertices_id_fault.h"
#include "vertices_swap_fault.h"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace meshes = twattila::unreal_meshes;
namespace places = twattila::object_places;
namespace action = renodx::utils::command_action;

extern "C" __declspec(dllexport) const char* const NAME = "Unreal meshes test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace {

#define REQUIRE(x) do { if (!(x)) { std::printf("SETUP FAILED line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

int failures = 0;
void Bar(const char* name, bool pass, const std::string& note) {
  std::printf("%-4s %s. %s\n", name, pass ? "PASS" : "FAIL", note.c_str());
  failures += pass ? 0 : 1;
}
void Fault(const char* name, bool caught, const std::string& note) {
  std::printf("%-4s fault %s. %s\n", name, caught ? "caught" : "NOT CAUGHT", note.c_str());
  failures += caught ? 0 : 1;
}

using Vector = std::array<double, 3>;
using Float4 = std::array<float, 4>;
constexpr UINT TRIANGLES = 60;  // a mesh
constexpr UINT MESHES = 4;      // in one index buffer
constexpr UINT VERTICES = 64;
constexpr UINT GROUP = 64;
constexpr UINT STREAM_STRIDE = 24;
constexpr UINT TEXTURE_HEIGHT = 32;
constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 36;
constexpr Vector PRE_VIEW = {-123.0, 45.0, 67.0};  // centimetres
constexpr float LARGEST = std::numeric_limits<float>::max();

// Unreal 4.21's vertex shader of a thing with a matrix of its own: Primitive's rows 0-2 its axes, 3 its place; the View's row 62 to the camera.
constexpr const char* THING_SHADER = R"(
cbuffer View : register(b0) { float4 view[137]; }
cbuffer Primitive : register(b1) { float4 primitive[35]; }
float4 main(float3 position : ATTRIBUTE0) : SV_Position {
  const float3 seen = (position.x * primitive[0].xyz + position.y * primitive[1].xyz + position.z * primitive[2].xyz) + (primitive[3].xyz + view[62].xyz);
  return seen.x * view[0] + seen.y * view[1] + seen.z * view[2] + view[3];
}
)";

// A shader the games draw, its View's row with the time, and its material's constants (row, channel) that hold the wind's strength.
struct Drawn {
  uint32_t hash = 0;
  uint32_t time_row = 0;
  bool moves = false;
  std::array<std::array<uint8_t, 2>, 2> strengths = {};
};
constexpr uint32_t TALES = 132;
constexpr uint32_t EXPEDITIONS = 136;
constexpr std::array<Drawn, 10> DRAWN = {{
    {0x72BAE6C7, TALES, true, {{{13, 3}, {15, 0}}}},
    {0x287D5CA8, TALES, false},
    {0x344F8ACF, TALES, true, {{{10, 0}, {10, 0}}}},
    {0xD9086A0C, TALES, true, {{{14, 3}, {16, 0}}}},
    {0x0D0E72AE, TALES, true, {{{14, 3}, {16, 0}}}},
    {0xC5E14300, TALES, true, {{{14, 2}, {14, 2}}}},
    {0xF74B890F, TALES, true, {{{14, 1}, {14, 1}}}},
    {0xA02B0464, TALES, false},
    {0xECF71494, EXPEDITIONS, true, {{{0, 0}, {0, 0}}}},
    {0x0030EDDC, EXPEDITIONS, false},
}};

struct Program {
  Drawn drawn;
  uint32_t hash = 0;
  std::vector<uint8_t> code;
  const meshes::Layout* layout = nullptr;
  std::array<UINT, 14> constant_rows = {};
  std::vector<UINT> buffers;
  std::vector<UINT> textures;
  bool uv = false;  // TEXCOORD0 is written
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11GeometryShader> output;
  ComPtr<ID3D11InputLayout> input;
};

// Where an instance stands, as the game's buffers hold it, in centimetres: the images of its axes, its origin.
struct Instance {
  std::array<Float4, 3> transform = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}};
  Float4 origin = {};
};

// b0's rows before the start: which distances from two camera places show a level, and how far a fade from one to the other is.
struct Fade {
  float near_end = -LARGEST;
  float far_end = LARGEST;
  float alpha = 0.f;
  std::array<Vector, 2> cameras = {};
  float hidden = 1.f;  // shown: an instance marked hidden (its first row's w 256)
};

std::atomic<bool> helper_stop = false;

class Game {
 public:
  explicit Game(std::span<const std::string> folders) : folders_(folders.begin(), folders.end()) {
    REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device_, nullptr, &context_)));
    proxy_.native = device_;
    commands_.owner = &proxy_;
    commands_.native = context_;
    std::mt19937 random(2744);
    const auto uniform = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
    std::vector<std::array<float, 3>> positions(VERTICES);
    for (auto& position : positions) position = {uniform(-200.f, 200.f), uniform(-200.f, 200.f), uniform(0.f, 800.f)};
    std::vector<uint16_t> indices(size_t{TRIANGLES} * 3 * MESHES);
    for (auto& index : indices) index = static_cast<uint16_t>(random() % VERTICES);
    for (UINT mesh = 0; mesh < MESHES; ++mesh) {
      mesh_indices_.emplace_back(indices.begin() + (mesh * TRIANGLES * 3), indices.begin() + ((mesh + 1) * TRIANGLES * 3));
    }
    vertex_buffer_ = Buffer(positions.data(), positions.size() * 12, D3D11_BIND_VERTEX_BUFFER);
    index_buffer_ = Buffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
    // The shaders' own vertex streams (UV, tangents): under 0.24, so a UV times 2 is under a half (its half float then within 1/4096).
    std::vector<Float4> stream(size_t{VERTICES} * 8);
    for (auto& texel : stream) texel = {uniform(0.01f, 0.24f), uniform(0.01f, 0.24f), uniform(0.01f, 0.24f), uniform(0.01f, 0.24f)};
    stream_ = Typed(stream);
    std::vector<uint32_t> noise(64 * 64);
    for (auto& texel : noise) texel = random();
    const D3D11_TEXTURE2D_DESC noise_desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                                             .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA noise_data = {.pSysMem = noise.data(), .SysMemPitch = 256};
    REQUIRE(SUCCEEDED(device_->CreateTexture2D(&noise_desc, &noise_data, &noise_)));
    REQUIRE(SUCCEEDED(device_->CreateShaderResourceView(noise_.Get(), nullptr, &noise_view_)));
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                             .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = LARGEST};
    REQUIRE(SUCCEEDED(device_->CreateSamplerState(&sampler_desc, &sampler_)));
    const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = {.Count = 1},
                                             .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
    ComPtr<ID3D11Texture2D> depth;
    REQUIRE(SUCCEEDED(device_->CreateTexture2D(&depth_desc, nullptr, &depth)));
    REQUIRE(SUCCEEDED(device_->CreateDepthStencilView(depth.Get(), nullptr, &depth_)));
    for (auto& buffer : constants_) buffer = Buffer(nullptr, 4096, D3D11_BIND_CONSTANT_BUFFER);
    material_ = Buffer(nullptr, 256, D3D11_BIND_CONSTANT_BUFFER);
    StartHelper();
  }
  ~Game() {
    helper_stop.store(true);
    SetEvent(twattila::dlaa_bridge::bridge.request);
    helper_.join();
  }

  // A game's vertex shader as the add-on meets it: by OnInitPipeline.
  Program Load(const Drawn& drawn) {
    const uint32_t hash = drawn.hash;
    Program program = {.drawn = drawn, .hash = hash};
    for (const auto& folder : folders_) {
      std::ifstream file(std::format("{}/0x{:08X}.vs_5_0.cso", folder, hash), std::ios::binary);
      if (!file) continue;
      program.code.assign(std::istreambuf_iterator<char>(file), {});
      break;
    }
    REQUIRE(!program.code.empty());
    program.layout = &layouts_.emplace_back(std::make_unique<meshes::Layout>(meshes::Read(program.code, drawn.time_row))).operator*();
    // What it declares.
    const auto dxbc = twattila::dxbc::Read(program.code);
    for (size_t at = 2; at < dxbc.tokens.size();) {
      const size_t length = twattila::dxbc::Length(dxbc.tokens, at);
      REQUIRE(length != 0);
      const uint32_t opcode = dxbc.tokens[at] & 0x7FF;
      if (opcode == twattila::dxbc::OP_DCL_CONSTANT_BUFFER && dxbc.tokens[at + 2] < program.constant_rows.size()) {
        program.constant_rows[dxbc.tokens[at + 2]] = dxbc.tokens[at + 3];
      } else if (opcode == twattila::dxbc::OP_DCL_RESOURCE) {
        (((dxbc.tokens[at] >> 11) & 0x1F) == 1 ? program.buffers : program.textures).push_back(dxbc.tokens[at + 2]);
      }
      at += length;
    }
    REQUIRE(SUCCEEDED(device_->CreateVertexShader(program.code.data(), program.code.size(), nullptr, &program.shader)));
    ComPtr<ID3D11ShaderReflection> reflection;
    REQUIRE(SUCCEEDED(D3DReflect(program.code.data(), program.code.size(), IID_PPV_ARGS(&reflection))));
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
    for (UINT index = 0; index < desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetInputParameterDesc(index, &parameter);
      if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
      elements.push_back({parameter.SemanticName, parameter.SemanticIndex, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0});
    }
    REQUIRE(SUCCEEDED(device_->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), program.code.data(), program.code.size(), &program.input)));
    std::vector<D3D11_SO_DECLARATION_ENTRY> entries;
    for (UINT index = 0; index < desc.OutputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetOutputParameterDesc(index, &parameter);
      if (std::string_view(parameter.SemanticName) == "TEXCOORD" && parameter.SemanticIndex == 0 && (parameter.Mask & 3) == 3) program.uv = true;
      if (_stricmp(parameter.SemanticName, "SV_POSITION") == 0) {
        entries.push_back({.SemanticName = parameter.SemanticName, .ComponentCount = 4});
      }
    }
    if (program.uv) entries.push_back({.SemanticName = "TEXCOORD", .ComponentCount = 2});
    REQUIRE(SUCCEEDED(device_->CreateGeometryShaderWithStreamOutput(program.code.data(), program.code.size(), entries.data(), static_cast<UINT>(entries.size()), &STREAM_STRIDE,
                                                                    1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &program.output)));
    return program;
  }

  // Told to the add-on as the game's new pipeline (after InstallScene, which sets the host).
  void Tell(const Program& program) {
    unreal_.time_row = program.drawn.time_row;
    const reshade::api::shader_desc desc = {.code = program.code.data(), .code_size = program.code.size()};
    const reshade::api::pipeline_subobject object = {.type = reshade::api::pipeline_subobject_type::vertex_shader, .count = 1, .data = const_cast<reshade::api::shader_desc*>(&desc)};
    core::internal::OnInitPipeline(&proxy_, {}, 1, &object, {reinterpret_cast<uint64_t>(program.shader.Get())});
  }

  void SetInstances(std::span<const Instance> instances) {
    std::vector<Float4> origins;
    std::vector<Float4> transforms;
    for (const Instance& instance : instances) {
      origins.push_back(instance.origin);
      transforms.insert(transforms.end(), instance.transform.begin(), instance.transform.end());
    }
    origins_ = Typed(origins);
    transforms_ = Typed(transforms);
  }

  std::array<Float4, 4> object = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 0.f, 0.f, 1.f}}};
  float time = 3.7f;
  float wind = 0.37f;     // the strength in the material and SpeedTree's
  float wind_seed = 0.f;  // another wind buffer

  // All the game has bound for a draw of `program` whose instances start at `start`.
  void Bind(const Program& program, UINT start, const Fade& fade) {
    std::array<ID3D11Buffer*, 14> bound = {};
    for (UINT slot = 0; slot < program.constant_rows.size(); ++slot) {
      if (program.constant_rows[slot] == 0) continue;
      std::array<Float4, 256> rows = {};
      if (slot == 0) {
        const uint32_t r = program.layout->offset_row;
        rows[r - 6] = {-LARGEST, fade.near_end, fade.far_end, 0.f};
        rows[r - 5] = {-LARGEST, fade.near_end, fade.far_end, 0.f};
        rows[r - 4] = {-1.f, 1.f, 1.f, 0.f};
        for (uint32_t camera = 0; camera < 2; ++camera) {
          for (size_t axis = 0; axis < 3; ++axis) rows[r - 3 + camera][axis] = static_cast<float>(fade.cameras[camera][axis]);
        }
        rows[r - 3][3] = 1.f - fade.alpha;
        rows[r - 2][3] = fade.alpha;
        rows[r - 1] = {0.f, 0.f, fade.hidden, 1.f};
        rows[r] = {std::bit_cast<float>(start), 0.f, 0.f, 0.f};
      } else if (slot == program.layout->view_slot) {
        for (size_t axis = 0; axis < 4; ++axis) rows[axis][axis] = 1.f;
        // PreViewTranslation: 62 in 4.21, 66 in 4.23.
        rows[program.drawn.time_row == TALES ? 62 : 66] = {static_cast<float>(PRE_VIEW[0]), static_cast<float>(PRE_VIEW[1]), static_cast<float>(PRE_VIEW[2]), 0.f};
        rows[program.drawn.time_row] = {0.f, 0.f, time, time};
      } else if (slot == program.layout->object_slot) {
        std::ranges::copy(object, rows.begin());
        rows[9][3] = 1.f;
      } else if (slot == program.layout->wind_slot) {
        for (size_t row = 0; row < program.constant_rows[slot]; ++row) {
          for (size_t channel = 0; channel < 4; ++channel) rows[row][channel] = 0.31f + (0.07f * static_cast<float>(row)) + (0.05f * static_cast<float>(channel)) + (wind_seed * 0.11f);
        }
      } else if (program.constant_rows[slot] == 1) {
        rows[0] = {0.f, std::bit_cast<float>(1u), 0.f, 0.f};  // the UV sets of a vertex
      } else {
        rows.fill({0.37f, 0.37f, 0.37f, 0.37f});
        if (program.drawn.moves) {
          for (const auto& [row, channel] : program.drawn.strengths) rows[row][channel] = wind;
        }
      }
      context_->UpdateSubresource(constants_[slot].Get(), 0, nullptr, rows.data(), 0, 0);
      bound[slot] = constants_[slot].Get();
    }
    std::array<ID3D11ShaderResourceView*, 16> views = {};
    for (const UINT slot : program.buffers) views[slot] = stream_.Get();
    for (const UINT slot : program.textures) views[slot] = noise_view_.Get();
    views[program.layout->origin_slot] = origins_.Get();
    views[program.layout->transform_slot] = transforms_.Get();
    constexpr UINT STRIDE = 12;
    constexpr UINT OFFSET = 0;
    context_->VSSetConstantBuffers(0, static_cast<UINT>(bound.size()), bound.data());
    context_->VSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    const std::array<ID3D11SamplerState*, 2> samplers = {sampler_.Get(), sampler_.Get()};
    context_->VSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    context_->VSSetShader(program.shader.Get(), nullptr, 0);
    context_->IASetInputLayout(program.input.Get());
    context_->IASetVertexBuffers(0, 1, vertex_buffer_.GetAddressOf(), &STRIDE, &OFFSET);
    context_->IASetIndexBuffer(index_buffer_.Get(), DXGI_FORMAT_R16_UINT, 0);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->OMSetRenderTargets(0, nullptr, depth_.Get());
  }

  // The game's own corners of `count` instances, each {x, y, z, w, u, v} (clip space, centimetres).
  std::vector<std::array<float, 6>> Reference(const Program& program, UINT mesh, UINT start, UINT count, const Fade& fade) {
    const UINT corners = TRIANGLES * 3 * count;
    const auto target = Buffer(nullptr, size_t{corners} * STREAM_STRIDE, D3D11_BIND_STREAM_OUTPUT);
    constexpr UINT START = 0;
    Bind(program, start, fade);
    context_->GSSetShader(program.output.Get(), nullptr, 0);
    context_->SOSetTargets(1, target.GetAddressOf(), &START);
    context_->DrawIndexedInstanced(TRIANGLES * 3, count, mesh * TRIANGLES * 3, 0, 0);
    context_->SOSetTargets(0, nullptr, nullptr);
    context_->GSSetShader(nullptr, nullptr, 0);
    std::vector<std::array<float, 6>> read(corners);
    const D3D11_BUFFER_DESC desc = {.ByteWidth = corners * STREAM_STRIDE, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    REQUIRE(SUCCEEDED(device_->CreateBuffer(&desc, nullptr, &staging)));
    context_->CopyResource(staging.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    std::memcpy(read.data(), mapped.pData, desc.ByteWidth);
    context_->Unmap(staging.Get(), 0);
    return read;
  }

  // The game's draw, then the add-on's Capture of it (`scale`: its mask's material scale; none: opaque).
  void Draw(const Program& program, UINT mesh, UINT start, UINT count, const Fade& fade, const meshes::Layout* layout, const std::array<float, 2>* scale = nullptr,
            bool dynamic = false, UINT triangles = TRIANGLES) {
    Bind(program, start, fade);
    // The two places the rows' shader borrows, each with a range of the game's.
    constexpr std::array<UINT, 2> RANGE = {16, 16};
    const std::array<ID3D11Buffer*, 2> ranged = {constants_[12].Get(), constants_[13].Get()};
    ComPtr<ID3D11DeviceContext1> context1;
    REQUIRE(SUCCEEDED(context_.As(&context1)));
    context1->VSSetConstantBuffers1(12, 2, ranged.data(), RANGE.data(), RANGE.data());
    core::SceneShader shader = {.hash = program.hash, .layout = layout, .dynamic = dynamic};
    if (scale != nullptr) {
      shader.foliage = true;
      shader.uv_semantic = "TEXCOORD";
      shader.mask_transform = &scaled_;
      std::array<Float4, 16> rows = {};
      rows[3] = {99.f, (*scale)[0], (*scale)[1], 99.f};
      context_->UpdateSubresource(material_.Get(), 0, nullptr, rows.data(), 0, 0);
      context_->PSSetConstantBuffers(2, 1, material_.GetAddressOf());
      context_->PSSetShaderResources(0, 1, noise_view_.GetAddressOf());
    }
    const auto before = State();
    action::CommandContext<action::DrawIndexedArguments> command = {
        .cmd_list = &commands_, .arguments = {.index_count = triangles * 3, .instance_count = count, .first_index = mesh * TRIANGLES * 3}};
    core::internal::Capture(command, shader);
    state_lost += (State() != before) ? 1 : 0;
  }
  size_t state_lost = 0;

  // A thing with a matrix of its own (B11): `rows` its axes and place in metres. After Install with an engine.
  struct Thing {
    UINT mesh = 0;
    place_card::Rows rows = {};
    ComPtr<ID3D11Buffer> constants;
  };
  Thing MakeThing(UINT mesh, const place_card::Rows& rows) {
    if (!thing_shader_) {
      ComPtr<ID3DBlob> errors;
      REQUIRE(SUCCEEDED(D3DCompile(THING_SHADER, std::strlen(THING_SHADER), nullptr, nullptr, nullptr, "main", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &thing_code_, &errors)));
      REQUIRE(SUCCEEDED(device_->CreateVertexShader(thing_code_->GetBufferPointer(), thing_code_->GetBufferSize(), nullptr, &thing_shader_)));
      const D3D11_INPUT_ELEMENT_DESC element = {"ATTRIBUTE", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
      REQUIRE(SUCCEEDED(device_->CreateInputLayout(&element, 1, thing_code_->GetBufferPointer(), thing_code_->GetBufferSize(), &thing_input_)));
      std::array<Float4, 137> view = {};
      for (size_t axis = 0; axis < 4; ++axis) view[axis][axis] = 1.f;
      view[62] = {static_cast<float>(PRE_VIEW[0]), static_cast<float>(PRE_VIEW[1]), static_cast<float>(PRE_VIEW[2]), 0.f};
      thing_view_ = Buffer(view.data(), sizeof(view), D3D11_BIND_CONSTANT_BUFFER);
    }
    // As the game makes them, with ReShade's events.
    reshade::api::shader_desc code = {.code = thing_code_->GetBufferPointer(), .code_size = thing_code_->GetBufferSize()};
    const reshade::api::pipeline_subobject shader = {.type = reshade::api::pipeline_subobject_type::vertex_shader, .count = 1, .data = &code};
    core::internal::OnInitPipeline(&proxy_, {}, 1, &shader, {reinterpret_cast<uint64_t>(thing_shader_.Get())});
    reshade::api::input_element element = {.semantic = "ATTRIBUTE"};
    const reshade::api::pipeline_subobject input = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = 1, .data = &element};
    places::internal::OnInitPipeline(&proxy_, {}, 1, &input, {reinterpret_cast<uint64_t>(thing_input_.Get())});
    std::array<Float4, 35> primitive = {};
    for (size_t row = 0; row < 3; ++row) {
      for (size_t axis = 0; axis < 3; ++axis) primitive[axis][row] = rows[(row * 4) + axis];
      primitive[3][row] = rows[(row * 4) + 3] * 100.f;
    }
    primitive[3][3] = 1.f;
    Thing thing = {.mesh = mesh, .rows = rows, .constants = Buffer(primitive.data(), sizeof(primitive), D3D11_BIND_CONSTANT_BUFFER)};
    const reshade::api::subresource_data initial = {.data = primitive.data()};
    constexpr auto USAGE = reshade::api::resource_usage::constant_buffer;
    places::internal::OnInitResource(&proxy_, reshade::api::resource_desc(sizeof(primitive), reshade::api::memory_heap::gpu_only, USAGE), &initial, USAGE,
                                     {reinterpret_cast<uint64_t>(thing.constants.Get())});
    return thing;
  }
  void Draw(const Thing& thing) {
    constexpr UINT STRIDE = 12;
    constexpr UINT OFFSET = 0;
    const std::array<ID3D11Buffer*, 2> constants = {thing_view_.Get(), thing.constants.Get()};
    context_->VSSetShader(thing_shader_.Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
    context_->IASetInputLayout(thing_input_.Get());
    context_->IASetVertexBuffers(0, 1, vertex_buffer_.GetAddressOf(), &STRIDE, &OFFSET);
    context_->IASetIndexBuffer(index_buffer_.Get(), DXGI_FORMAT_R16_UINT, 0);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context_->OMSetRenderTargets(0, nullptr, depth_.Get());
    const core::SceneShader shader = {.hash = renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(thing_code_->GetBufferPointer()), thing_code_->GetBufferSize())};
    const auto before = State();
    action::CommandContext<action::DrawIndexedArguments> command = {
        .cmd_list = &commands_, .arguments = {.index_count = TRIANGLES * 3, .instance_count = 1, .first_index = thing.mesh * TRIANGLES * 3}};
    core::internal::Capture(command, shader);
    state_lost += (State() != before) ? 1 : 0;
  }

  // Draw's `scale`: u times cb2[3].y, v times cb2[3].z.
  const twattila::rt_scene::MaskTransform scaled_ = [] {
    twattila::rt_scene::MaskTransform transform;
    transform.registers = {{.slot = 2, .index = 3}};
    transform.steps = {{.operation = decltype(transform)::Operation::CONSTANT, .left = 1}, {.operation = decltype(transform)::Operation::CONSTANT, .left = 2}, {}};
    transform.matrix = {0, 2, 2, 2, 1, 2};
    return transform;
  }();

  // The scene of `unreal`'s add-on from its start: nothing known on either side. `engine`: its other draws are things by their matrix, too.
  void Install(const core::Unreal& unreal, const places::Engine* engine = nullptr) {
    unreal_ = unreal;
    auto& runtime = core::internal::runtime;
    if (installed_) {
      const std::unique_lock lock(runtime.mutex);
      core::internal::ForgetScene();
      runtime.objects = {};
      runtime.traced_frame = 0;
    }
    installed_ = true;
    core::internal::scene_shaders = {};
    core::internal::host = {
        .camera = [](ID3D11Buffer*, core::Camera*) { return true; },
        .render_size = [] { return std::array<UINT, 2>{WIDTH, HEIGHT}; },
        .capture_camera = [](ID3D11DeviceContext*, core::Camera* camera) {
          *camera = {};
          return true;
        },
        .scene_draw = [](ID3D11DeviceContext*, core::SceneShader*) { return false; },
        .leaf_cutoff = 0.3333f,
        .mask_uv_scales = true,
        .object_engine = engine,
        .boxes_shader = (engine != nullptr ? std::span<const uint8_t>(__rt_object_boxes) : std::span<const uint8_t>{}),
        .keep_placed = true,
        .unreal = &unreal_,
        .clip_relative = true,
    };
    // InstallScene's answers for a host with scene_draw and unreal (rt_core.hpp:7404-7415).
    core::internal::clip_captures = true;
    core::internal::world_captures = true;
    places::SetEngine(engine);
    card_.Clear();
    scene_.clear();
    listed_.clear();
    Present();
  }
  void Vertices(std::span<const BYTE> code) {
    auto& shader = core::internal::runtime.objects.vertices_shader;
    REQUIRE(shader);
    REQUIRE(SUCCEEDED(device_->CreateComputeShader(code.data(), code.size(), nullptr, shader.ReleaseAndGetAddressOf())));
  }

  void Present() {
    core::Update({.sun_shadows = true, .keep_seen_casters = true});
    auto& bridge = twattila::dlaa_bridge::bridge;
    auto& runtime = core::internal::runtime;
    const std::unique_lock lock(runtime.mutex);
    runtime.atlas_generation = bridge.rt_atlas_generation;
    runtime.atlas_slices.try_emplace(core::internal::AtlasKey(noise_.Get(), core::SceneShader{}.mask_channel), std::pair{ComPtr<ID3D11Resource>(noise_), 0u});
  }

  // What the add-on sent with this frame's trace, and the scene the helper's rt_place makes of it.
  struct Sent {
    std::vector<twattila::dlaa_bridge::RtCapture> captures;
    std::vector<twattila::dlaa_bridge::RtPlacement> placements;
    std::vector<Float4> texels;
    uint32_t scene_flags = 0;
    std::vector<place_card::Desc> scene;
    std::vector<place_card::Rows> stands;  // as `scene`: where each stands, its transform times its mesh's build rows
  };
  static core::Camera CameraOf(const place_card::View& view, const Vector& position) {
    core::Camera camera = {.view_projection = view.rows,
                           .inverse_view_projection = {0.01f, 0.f, 0.f, static_cast<float>(-0.01 * PRE_VIEW[0]), 0.f, 0.01f, 0.f, static_cast<float>(-0.01 * PRE_VIEW[1]), 0.f, 0.f,
                                                       0.01f, static_cast<float>(-0.01 * PRE_VIEW[2]), 0.f, 0.f, 0.f, 1.f},
                           .position = {static_cast<float>(position[0]), static_cast<float>(position[1]), static_cast<float>(position[2])}};
    camera.relative_inverse = camera.inverse_view_projection;  // the clip space is centimetres, w 1: nothing to divide by
    return camera;
  }
  // As dlaa_bridge's Prepare leaves it when a set of textures could not be made (release_prepared): none there, no size, `ray_tracing` as it was.
  [[nodiscard]] bool TracesWithoutTextures(const place_card::View& view, const Vector& position) {
    auto& bridge = twattila::dlaa_bridge::bridge;
    auto textures = std::exchange(bridge.rt_vertices, {});
    const auto width = std::exchange(bridge.width, 0);
    const bool traced = core::Trace(context_.Get(), nullptr, CameraOf(view, position));
    bridge.rt_vertices = std::move(textures);
    bridge.width = width;
    Present();
    return traced;
  }
  Sent Trace(const place_card::View& view, const Vector& position) {
    auto& runtime = core::internal::runtime;
    core::Trace(context_.Get(), nullptr, CameraOf(view, position));
    {
      const std::unique_lock lock(runtime.mutex);
      REQUIRE(runtime.traced_frame == runtime.frame);
    }
    const auto& shared = *twattila::dlaa_bridge::bridge.shared;
    Sent sent = {.captures = {shared.rt_captures, shared.rt_captures + shared.rt_capture_count},
                 .placements = {shared.rt_placements, shared.rt_placements + shared.rt_placement_count},
                 .texels = std::vector<Float4>(size_t{twattila::dlaa_bridge::RT_TRANSFER_WIDTH} * TEXTURE_HEIGHT),
                 .scene_flags = shared.rt_scene_flags};
    context_->CopyResource(vertices_staging_.Get(), vertices_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context_->Map(vertices_staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    for (UINT row = 0; row < TEXTURE_HEIGHT; ++row) {
      std::memcpy(&sent.texels[size_t{row} * twattila::dlaa_bridge::RT_TRANSFER_WIDTH], static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch),
                  size_t{twattila::dlaa_bridge::RT_TRANSFER_WIDTH} * 16);
    }
    context_->Unmap(vertices_staging_.Get(), 0);
    // The helper: a new mesh's build rows and box, then the placements' instances by the table's bits (rt_d3d12.hpp:14414-14471).
    for (const auto& capture : sent.captures) {
      if ((capture.flags & twattila::dlaa_bridge::RT_INSTANCED) == 0) continue;
      const auto [entry, added] = scene_.try_emplace(capture.key);
      if (added) entry->second.record = static_cast<uint32_t>(scene_.size());
      std::memcpy(entry->second.build.data(), &sent.texels[capture.first_vertex + capture.vertex_count], sizeof(entry->second.build));
      const std::vector<std::vector<Float4>> corners = {{sent.texels.begin() + capture.first_vertex, sent.texels.begin() + capture.first_vertex + capture.vertex_count}};
      card_.Build({&entry->second, 1}, corners, boxes_.Get());
    }
    std::map<uint64_t, place_card::Draw> draws;
    for (UINT index = 0; index < shared.rt_drawn_count; ++index) {
      if (const auto known = scene_.find(shared.rt_drawn[index]); known != scene_.end()) {
        draws[known->first] = {.mesh = &known->second, .bits = place_card::DRAWN};
      }
    }
    for (const auto& placement : sent.placements) {
      const auto known = scene_.find(placement.key);
      if (known == scene_.end()) continue;
      auto& draw = draws.try_emplace(placement.key, place_card::Draw{.mesh = &known->second, .bits = place_card::DRAWN}).first->second;
      if ((placement.flags & twattila::dlaa_bridge::RT_PLACE_WHOLE) != 0) draw.bits |= place_card::WHOLE;
      if ((placement.flags & twattila::dlaa_bridge::RT_PLACE_LISTED) != 0) {
        // As rt_d3d12.hpp has it: no other instance of this mesh, now and later.
        draw.bits |= place_card::MOVING_NOW | place_card::MOVED;
        draw.job_flags |= 64u;
        listed_.insert(known->second.record);
      }
      for (UINT instance = 0; instance < placement.instances; ++instance) {
        std::memcpy(draw.places.emplace_back().data(), &sent.texels[placement.first_vertex + (size_t{instance} * 4)], 48);
      }
    }
    std::vector<place_card::Draw> list;
    for (auto& [key, draw] : draws) list.push_back(std::move(draw));
    // rt_d3d12.hpp:14513-14520.
    const uint32_t recent_frames = ((sent.scene_flags & twattila::dlaa_bridge::RT_SCENE_CAMERA_CUT) != 0) ? 0u : (shared.rt_kept_frames != 0 ? shared.rt_kept_frames : 300u);
    const uint32_t flags = ((sent.scene_flags & twattila::dlaa_bridge::RT_SCENE_OWN_MOTION) != 0) ? place_card::OWN_MOTION : 0u;
    std::map<uint32_t, uint32_t> bits;
    for (const uint32_t record : listed_) bits[record] = place_card::MOVING_NOW;
    card_.Frame(place_.Get(), ++helper_frame_, list, &view, recent_frames, flags, bits);
    sent.scene = card_.Scene();
    for (const place_card::Desc& desc : sent.scene) {
      const auto mesh = std::ranges::find_if(scene_, [&](const auto& entry) { return entry.second.record == desc.Record(); });
      REQUIRE(mesh != scene_.end());
      auto& stands = sent.stands.emplace_back();
      for (size_t row = 0; row < 3; ++row) {
        for (size_t column = 0; column < 4; ++column) {
          float value = (column == 3 ? desc.rows[(row * 4) + 3] : 0.f);
          for (size_t axis = 0; axis < 3; ++axis) value += desc.rows[(row * 4) + axis] * mesh->second.build[(axis * 4) + column];
          stands[(row * 4) + column] = value;
        }
      }
    }
    Present();
    return sent;
  }

  [[nodiscard]] const std::vector<uint16_t>& Indices(UINT mesh) const { return mesh_indices_[mesh]; }

 private:
  ComPtr<ID3D11Buffer> Buffer(const void* data, size_t bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    REQUIRE(SUCCEEDED(device_->CreateBuffer(&desc, data != nullptr ? &initial : nullptr, &buffer)));
    return buffer;
  }
  ComPtr<ID3D11ShaderResourceView> Typed(std::span<const Float4> texels) {
    const auto buffer = Buffer(texels.data(), texels.size_bytes(), D3D11_BIND_SHADER_RESOURCE);
    D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    desc.Buffer.NumElements = static_cast<UINT>(texels.size());
    ComPtr<ID3D11ShaderResourceView> view;
    REQUIRE(SUCCEEDED(device_->CreateShaderResourceView(buffer.Get(), &desc, &view)));
    return view;
  }
  // What a Capture may not leave changed (pointers alone: the references go at once).
  std::vector<void*> State() {
    std::vector<void*> state;
    const auto keep = [&](IUnknown* object) {
      state.push_back(object);
      if (object != nullptr) object->Release();
    };
    ID3D11VertexShader* vertex_shader = nullptr;
    context_->VSGetShader(&vertex_shader, nullptr, nullptr);
    keep(vertex_shader);
    ID3D11GeometryShader* geometry_shader = nullptr;
    context_->GSGetShader(&geometry_shader, nullptr, nullptr);
    keep(geometry_shader);
    std::array<ID3D11Buffer*, 14> constants = {};
    std::array<UINT, 14> firsts = {};
    std::array<UINT, 14> counts = {};
    ComPtr<ID3D11DeviceContext1> context1;
    REQUIRE(SUCCEEDED(context_.As(&context1)));
    context1->VSGetConstantBuffers1(0, static_cast<UINT>(constants.size()), constants.data(), firsts.data(), counts.data());
    for (size_t slot = 0; slot < constants.size(); ++slot) {
      state.push_back(reinterpret_cast<void*>((uintptr_t{firsts[slot]} << 16) | counts[slot]));
    }
    std::ranges::for_each(constants, keep);
    std::array<ID3D11ShaderResourceView*, 16> views = {};
    context_->VSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    std::ranges::for_each(views, keep);
    std::array<ID3D11Buffer*, 4> targets = {};
    context_->SOGetTargets(static_cast<UINT>(targets.size()), targets.data());
    std::ranges::for_each(targets, keep);
    ID3D11InputLayout* input = nullptr;
    context_->IAGetInputLayout(&input);
    keep(input);
    D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    context_->IAGetPrimitiveTopology(&topology);
    state.push_back(reinterpret_cast<void*>(static_cast<uintptr_t>(topology)));
    return state;
  }
  void StartHelper() {
    auto& bridge = twattila::dlaa_bridge::bridge;
    static twattila::dlaa_bridge::Shared shared;
    ComPtr<ID3D11Device5> device5;
    REQUIRE(SUCCEEDED(device_.As(&device5)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
    bridge.shared = &shared;
    shared.ready = 1;
    bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.width = WIDTH;
    bridge.height = HEIGHT;
    bridge.ray_tracing = true;
    D3D11_TEXTURE2D_DESC desc = {.Width = twattila::dlaa_bridge::RT_TRANSFER_WIDTH, .Height = TEXTURE_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                 .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                 .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE};
    REQUIRE(SUCCEEDED(device_->CreateTexture2D(&desc, nullptr, &vertices_)));
    bridge.rt_vertices.texture = vertices_;  // the things' rows are written into it (WriteRows), their boxes read it
    REQUIRE(SUCCEEDED(device_->CreateShaderResourceView(vertices_.Get(), nullptr, bridge.rt_vertices.srv.ReleaseAndGetAddressOf())));
    REQUIRE(SUCCEEDED(device_->CreateUnorderedAccessView(vertices_.Get(), nullptr, bridge.rt_vertices.uav.ReleaseAndGetAddressOf())));
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    REQUIRE(SUCCEEDED(device_->CreateTexture2D(&desc, nullptr, &vertices_staging_)));
    const D3D11_TEXTURE2D_DESC atlas_desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM, .SampleDesc = {.Count = 1},
                                             .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    ComPtr<ID3D11Texture2D> atlas;
    REQUIRE(SUCCEEDED(device_->CreateTexture2D(&atlas_desc, nullptr, &atlas)));
    REQUIRE(SUCCEEDED(device_->CreateUnorderedAccessView(atlas.Get(), nullptr, bridge.rt_atlas.uav.ReleaseAndGetAddressOf())));
    helper_ = std::thread([&bridge] {
      while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0 && !helper_stop.load()) {
        shared.evaluated = 1;
        shared.done_value = shared.value;
        SetEvent(bridge.done);
      }
    });
  }

  std::vector<std::string> folders_;
  std::vector<std::unique_ptr<meshes::Layout>> layouts_;
  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  mock::Device proxy_;
  mock::CommandList commands_;
  std::vector<std::vector<uint16_t>> mesh_indices_;
  ComPtr<ID3D11Buffer> vertex_buffer_;
  ComPtr<ID3D11Buffer> index_buffer_;
  ComPtr<ID3D11ShaderResourceView> stream_;
  ComPtr<ID3D11ShaderResourceView> origins_;
  ComPtr<ID3D11ShaderResourceView> transforms_;
  ComPtr<ID3D11Texture2D> noise_;
  ComPtr<ID3D11ShaderResourceView> noise_view_;
  ComPtr<ID3D11SamplerState> sampler_;
  ComPtr<ID3D11DepthStencilView> depth_;
  std::array<ComPtr<ID3D11Buffer>, 14> constants_;
  ComPtr<ID3D11Buffer> material_;
  ComPtr<ID3D11Texture2D> vertices_;
  ComPtr<ID3D11Texture2D> vertices_staging_;
  std::thread helper_;
  core::Unreal unreal_ = {};
  bool installed_ = false;
  place_card::Card card_;
  ComPtr<ID3D12PipelineState> place_ = card_.Pipeline(PLACE);
  ComPtr<ID3D12PipelineState> boxes_ = card_.Pipeline(KEPT_BOXES);
  std::map<uint64_t, place_card::Mesh> scene_;
  std::set<uint32_t> listed_;  // records of RT_PLACE_LISTED meshes
  ComPtr<ID3DBlob> thing_code_;
  ComPtr<ID3D11VertexShader> thing_shader_;
  ComPtr<ID3D11InputLayout> thing_input_;
  ComPtr<ID3D11Buffer> thing_view_;
  uint32_t helper_frame_ = 1000;
};

// Unreal's view: 0.1 m near, no far plane.
place_card::View Endless(const Vector& at, double yaw) {
  place_card::View view = place_card::MakeView(at, yaw * 3.14159265358979 / 180.0, 0.0, 0.4, 16.0 / 9.0, 1.0, 5000.0);
  view.rows[8] = view.rows[9] = view.rows[10] = 0.f;
  view.rows[11] = 0.1f;
  return view;
}

double Distance(const Vector& a, const Vector& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// How often the scene has an instance within 1 cm of `place` (metres).
size_t CopiesAt(const std::vector<place_card::Desc>& scene, const Vector& place) {
  return static_cast<size_t>(std::ranges::count_if(scene, [&](const place_card::Desc& desc) { return Distance({desc.rows[3], desc.rows[7], desc.rows[11]}, place) < 0.01; }));
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc >= 2);
  // A call the mock doesn't know ends the test with its name, not in Windows' error report.
  std::set_terminate([] {
    try {
      if (const auto thrown = std::current_exception()) std::rethrow_exception(thrown);
    } catch (const std::exception& error) {
      std::printf("SETUP FAILED: %s\n", error.what());
    }
    std::_Exit(3);
  });
  const std::vector<std::string> folders(argv + 1, argv + argc);
  Game game(folders);
  const Vector eye = {0.0, 2.0, 0.0};
  const auto ahead = Endless(eye, 0.0);
  std::mt19937 random(921);
  const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
  // Turned and scaled, up to 60 m apart, in view of `ahead`; the first is marked hidden.
  const auto scattered = [&](size_t count) {
    std::vector<Instance> instances(count);
    for (size_t index = 0; index < count; ++index) {
      const double yaw = uniform(-3.1, 3.1);
      const double roll = uniform(-0.4, 0.4);
      const Vector scale = {uniform(0.5, 1.8), uniform(0.5, 1.8), uniform(0.5, 1.8)};
      const std::array<Vector, 3> axes = {{{std::cos(yaw), std::sin(yaw), 0.0},
                                           {-std::sin(yaw) * std::cos(roll), std::cos(yaw) * std::cos(roll), std::sin(roll)},
                                           {std::sin(yaw) * std::sin(roll), -std::cos(yaw) * std::sin(roll), std::cos(roll)}}};
      for (size_t axis = 0; axis < 3; ++axis) {
        for (size_t row = 0; row < 3; ++row) instances[index].transform[axis][row] = static_cast<float>(axes[axis][row] * scale[axis]);
      }
      instances[index].transform[0][3] = (index == 0) ? 256.f : 0.f;
      instances[index].origin = {static_cast<float>(uniform(-3000.0, 3000.0)), static_cast<float>(uniform(-3000.0, 3000.0)), static_cast<float>(uniform(0.0, 300.0)), 0.5f};
    }
    return instances;
  };
  const core::Unreal unreal = {.time_row = TALES, .rest_shader = __rt_unreal_rest, .rows_shader = __rt_unreal_rows};
  std::vector<Program> programs;
  for (const Drawn& drawn : DRAWN) programs.push_back(game.Load(drawn));
  const Program& grass = programs[0];
  const Program& rock = programs[1];
  const Program& tree = programs[2];
  // Turned about its up axis, and what was its up axis is the scene's y.
  const std::array<Float4, 4> turned = {{{0.8f, 0.f, 0.6f, 0.f}, {-0.6f, 0.f, 0.8f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {150.f, -40.f, 6000.f, 1.f}}};
  const std::array<Float4, 4> plain = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 1.f}}};

  // 20 in a row, 1 m apart, 30 m ahead.
  auto field = scattered(20);
  for (size_t index = 0; index < field.size(); ++index) {
    field[index].transform[0][3] = 0.f;
    field[index].origin = {-900.f + (100.f * static_cast<float>(index)), 3000.f, 0.f, 0.5f};
  }
  std::vector<Vector> field_places;  // under `plain`: y up
  for (const Instance& instance : field) field_places.push_back({instance.origin[0] * 0.01, instance.origin[2] * 0.01, instance.origin[1] * 0.01});
#ifndef UNREAL_FAULTS
  // A1.
  {
    game.SetInstances(std::vector<Instance>(4));
    game.object = plain;
    std::string wrong;
    std::string wrong_by_time;
    for (const Program& program : programs) {
      const uint32_t hash = program.hash;
      game.time = 3.7f;
      game.wind_seed = 0.f;
      const auto first = game.Reference(program, 0, 0, 1, {});
      game.time = 4.9f;
      const auto later = game.Reference(program, 0, 0, 1, {});
      game.time = 3.7f;
      game.wind_seed = 1.f;
      const auto other_wind = game.Reference(program, 0, 0, 1, {});
      double moved = 0.0;
      double size = 0.0;
      bool finite = true;
      for (size_t corner = 0; corner < first.size(); ++corner) {
        const auto place = [&](const auto& stream) { return Vector{stream[corner][0], stream[corner][1], stream[corner][2]}; };
        moved = std::max({moved, Distance(place(first), place(later)), Distance(place(first), place(other_wind))});
        size = std::max(size, Distance(place(first), place(std::vector(1 + corner, first[0]))));
        finite = finite && std::isfinite(first[corner][0]) && std::isfinite(later[corner][0]) && std::isfinite(other_wind[corner][0]);
      }
      std::printf("A1   %08X: moved %.4f cm, its size %.1f cm; time %d, wind slot %d\n", hash, moved, size, program.layout->reads_time, program.layout->wind_slot);
      if ((moved > 0.0) != program.layout->Moves() || program.layout->Moves() != program.drawn.moves || !finite || size < 100.0) wrong += std::format(" {:08X}", hash);
      if ((moved > 0.0) != program.layout->reads_time) wrong_by_time += std::format(" {:08X}", hash);
    }
    game.wind_seed = 0.f;
    Bar("A1", wrong.empty(), std::format("{} shaders; wrong:{}", programs.size(), wrong.empty() ? " none" : wrong));
    Fault("A1", wrong_by_time == " 344F8ACF C5E14300 F74B890F", "by the time alone wrong:" + wrong_by_time);
  }

  // A2, places.
  struct Placed {
    double worst = 0.0;  // millimetres
    size_t there = 0;
    size_t copies = 0;
  };
  const Fade marked = {.hidden = 0.f};
  const auto placed = [&](const Program& program, const core::Unreal& host, const meshes::Layout& layout, UINT start) {
    game.object = turned;
    game.Install(host);
    game.Tell(program);
    game.wind = 0.f;
    const auto reference = game.Reference(program, 1, start, GROUP, marked);
    game.wind = 0.37f;
    game.Draw(program, 1, start, GROUP, marked, &layout);
    const auto sent = game.Trace(ahead, eye);
    Placed result = {.copies = sent.scene.size()};
    if (sent.captures.empty()) return result;
    const auto& capture = sent.captures[0];
    for (size_t instance = 1; instance < GROUP; ++instance) {
      // The nearest of the scene's instances: the furthest of its corners.
      double nearest = 1e30;
      for (const auto& desc : sent.scene) {
        double furthest = 0.0;
        for (size_t corner = 0; corner < size_t{TRIANGLES} * 3 && furthest < nearest; ++corner) {
          const auto& own = sent.texels[capture.first_vertex + corner];
          const auto& game_corner = reference[(instance * TRIANGLES * 3) + corner];
          Vector ours = {};
          Vector theirs = {};
          for (size_t row = 0; row < 3; ++row) {
            ours[row] = (double{desc.rows[row * 4]} * own[0]) + (double{desc.rows[(row * 4) + 1]} * own[1]) + (double{desc.rows[(row * 4) + 2]} * own[2]) + desc.rows[(row * 4) + 3];
            theirs[row] = (game_corner[row] - PRE_VIEW[row]) * 0.01;
          }
          furthest = std::max(furthest, std::isfinite(own[0]) ? Distance(ours, theirs) * 1000.0 : 1e30);
        }
        nearest = std::min(nearest, furthest);
      }
      result.worst = std::max(result.worst, nearest);
      result.there += (nearest <= 1.0) ? 1 : 0;
    }
    return result;
  };
  // Of every group its first is hidden.
  {
    auto instances = scattered(GROUP * 3);
    for (size_t first = 0; first < instances.size(); first += GROUP) instances[first].transform[0][3] = 256.f;
    game.SetInstances(instances);
  }
  for (const Program& program : programs) {
    REQUIRE(program.layout->Placed());
    const Placed ours = placed(program, unreal, *program.layout, GROUP);
    Bar("A2", ours.there == GROUP - 1 && ours.copies == GROUP - 1 && ours.worst <= 1.0,
        std::format("{:08X} (start's row {}): {} of {} instances, {} copies, worst corner {:.4f} mm", program.hash, program.layout->offset_row, ours.there, GROUP - 1, ours.copies, ours.worst));
  }
  {
    meshes::Layout off = *rock.layout;
    ++off.offset_row;
    const Placed by_row = placed(rock, unreal, off, GROUP);
    Fault("A2", by_row.there < GROUP - 1, std::format("the start a row off: {} of {}", by_row.there, GROUP - 1));
    meshes::Layout swapped = *rock.layout;
    ++swapped.origin_slot;
    const Placed by_slot = placed(rock, unreal, swapped, GROUP);
    Fault("A2", by_slot.there < GROUP - 1, std::format("the transform's buffer for the origin's: {} of {}", by_slot.there, GROUP - 1));
    core::Unreal posed = unreal;
    posed.rest_shader = REST_POSE_FAULT;
    const Placed by_pose = placed(rock, posed, *rock.layout, GROUP);
    Fault("A2", by_pose.there < GROUP - 1, std::format("the first instance's pose: {} of {}", by_pose.there, GROUP - 1));
  }

  // A2, UV: two still copies with a scale each, a clip-space draw with a third.
  const auto uv_wrong = [&](std::span<const BYTE> kernel) {
    game.object = turned;
    game.Install(unreal);
    game.Tell(grass);
    // A frame before: the add-on's objects made.
    game.Draw(grass, 3, GROUP, GROUP, marked, grass.layout);
    game.Trace(ahead, eye);
    if (!kernel.empty()) game.Vertices(kernel);
    const std::array<std::array<float, 2>, 3> scales = {{{2.f, 1.5f}, {0.5f, 0.75f}, {1.25f, 1.75f}}};
    std::array<std::vector<std::array<float, 6>>, 3> references;
    for (UINT mesh = 0; mesh < 3; ++mesh) references[mesh] = game.Reference(grass, mesh, GROUP, 1, marked);
    game.Draw(grass, 2, GROUP, 1, {}, nullptr, &scales[2], true);
    game.Draw(grass, 0, GROUP, GROUP, marked, grass.layout, &scales[0]);
    game.Draw(grass, 1, GROUP, GROUP, marked, grass.layout, &scales[1]);
    const auto sent = game.Trace(ahead, eye);
    if (sent.captures.size() != 3) return std::pair{sent.captures.size(), 1e30};
    double worst = 0.0;
    for (size_t capture = 0; capture < 3; ++capture) {
      const size_t mesh = (capture == 0) ? 2 : (capture - 1);
      for (size_t corner = 0; corner < size_t{TRIANGLES} * 3; ++corner) {
        const auto packed = std::bit_cast<uint32_t>(sent.texels[sent.captures[capture].first_vertex + corner][3]);
        for (size_t axis = 0; axis < 2; ++axis) {
          const uint32_t half = (packed >> (16 * axis)) & 0xFFFF;
          const double value = std::ldexp(static_cast<double>((half & 1023) + (((half >> 10) & 31) != 0 ? 1024 : 0)), static_cast<int>(std::max((half >> 10) & 31, 1u)) - 25);
          worst = std::max(worst, std::abs(value - (double{references[mesh][corner][4 + axis]} * scales[mesh][axis])));
        }
      }
    }
    return std::pair{sent.captures.size(), worst};
  };
  REQUIRE(grass.uv);
  const auto [uv_captures, uv_worst] = uv_wrong({});
  Bar("A2", uv_captures == 3 && uv_worst <= 1.0 / 4096.0, std::format("UV: {} captures, worst {:.7f} (bar {:.7f})", uv_captures, uv_worst, 1.0 / 4096.0));
  const double by_id = uv_wrong(VERTICES_ID_FAULT).second;
  Fault("A2", by_id > 1.0 / 4096.0, std::format("the UV read at the vertex's own number: {:.4f}", by_id));
  const double by_swap = uv_wrong(VERTICES_SWAP_FAULT).second;
  Fault("A2", by_swap > 1.0 / 4096.0, std::format("two scales swapped: {:.4f}", by_swap));

  // A3: the instances of [start, start + count) once each.
  const auto each_once = [&](const std::vector<place_card::Desc>& scene, size_t first, size_t count) {
    bool once = scene.size() == count;
    for (size_t index = first; index < first + count; ++index) once = once && CopiesAt(scene, field_places[index]) == 1;
    return once;
  };
  const auto groups = [&](const core::Unreal& host) {
    game.object = plain;
    game.SetInstances(field);
    game.Install(host);
    game.Tell(rock);
    bool once = true;
    for (int frame = 0; frame < 12; ++frame) {
      game.Draw(rock, 0, 0, 7, {}, rock.layout);
      game.Draw(rock, 0, 7, 7, {}, rock.layout);
      once = each_once(game.Trace(ahead, eye).scene, 0, 14) && once;
    }
    return once;
  };
  const auto counts = [&](const core::Unreal& host) {
    game.object = plain;
    game.SetInstances(field);
    game.Install(host);
    game.Tell(rock);
    std::string copies;
    bool once = true;
    size_t captures = 0;
    for (const UINT count : {7u, 7u, 7u, 8u, 8u, 8u, 7u}) {
      game.Draw(rock, 0, 0, count, {}, rock.layout);
      const auto sent = game.Trace(ahead, eye);
      captures += sent.captures.size();
      copies += std::format(" {}", sent.scene.size());
      // One that left the picture's draws alone: gone within rt_place's 8 frames of a mesh placed in part.
      once = once && (count == 8 || copies.size() < 8 ? each_once(sent.scene, 0, count) : true);
    }
    for (int frame = 0; frame < 9; ++frame) {
      game.Draw(rock, 0, 0, 7, {}, rock.layout);
      const auto sent = game.Trace(ahead, eye);
      captures += sent.captures.size();
      if (frame == 8) once = once && each_once(sent.scene, 0, 7);
    }
    return std::tuple{once, captures, copies};
  };
  const auto [counts_once, counts_captures, counts_copies] = counts(unreal);
  Bar("A3", groups(unreal) && counts_once && counts_captures == 1, std::format("two groups of 7 in 12 frames; counts 7, 8, 7: copies{}, {} capture", counts_copies, counts_captures));
  core::Unreal at_zero = unreal;
  at_zero.rows_shader = ROWS_START_FAULT;
  Fault("A3", !groups(at_zero), "the start taken as 0");
  {
    game.object = plain;
    game.SetInstances(field);
    game.Install(unreal);
    game.Tell(rock);
    game.Draw(rock, 0, 0, 7, {}, nullptr);
    game.Draw(rock, 0, 7, 7, {}, nullptr);
    const size_t captured = game.Trace(ahead, eye).captures.size();
    Fault("A3", captured == 1, std::format("captured as drawn: {} of 2 groups", captured));
  }

  // A10.
  const auto broken = [&](const core::Unreal& host) {
    auto instances = field;
    for (auto& row : instances[3].transform) row = {};
    instances[5].transform[1][1] = std::numeric_limits<float>::quiet_NaN();
    game.object = plain;
    game.SetInstances(instances);
    game.Install(host);
    game.Tell(rock);
    game.Draw(rock, 0, 0, 7, {}, rock.layout);
    const auto sent = game.Trace(ahead, eye);
    bool others = true;
    for (const size_t index : {0, 1, 2, 4, 6}) others = others && CopiesAt(sent.scene, field_places[index]) == 1;
    return std::pair{others, sent.scene.size()};
  };
  const auto [others, left] = broken(unreal);
  Bar("A10", others && left == 5, std::format("{} of 5 left, the others {}", left, others ? "unchanged" : "CHANGED"));
  core::Unreal unchecked = unreal;
  unchecked.rows_shader = ROWS_ZERO_FAULT;
  const size_t left_unchecked = broken(unchecked).second;
  Fault("A10", left_unchecked != 5, std::format("the test left out: {} left", left_unchecked));
#endif

  // A4: a tree 30 m away; the level's end at 30 m, one camera place nearer, one farther, the fade from one to the other in 200 steps.
  enum Way : uint8_t { WALKING, STANDING, TURNING };
  const auto levels = [&](const core::Unreal& host, Way way) {
    std::vector<Instance> one(1);
    one[0].origin = {0.f, 3000.f, 0.f, 0.f};
    game.object = plain;
    game.SetInstances(one);
    game.Install(host);
    game.Tell(rock);
    size_t wrong = 0;
    for (int step = 0; step <= 200; ++step) {
      Fade fine = {.near_end = -LARGEST, .far_end = 3000.f, .alpha = static_cast<float>(step) / 200.f, .cameras = {{{0.0, 0.0, 100.0}, {0.0, 0.0, -100.0}}}};
      Fade coarse = fine;
      coarse.near_end = 3000.f;
      coarse.far_end = LARGEST;
      game.Draw(rock, 0, 0, 1, fine, rock.layout);
      // Another triangle count, as real levels: the turn of 4 frames is by the draw's key, the same turn for both would hide its fault.
      game.Draw(rock, 1, 0, 1, coarse, rock.layout, nullptr, false, TRIANGLES - 1);
      const Vector at = {0.0, 2.0, (way == WALKING) ? -0.01 * step : 0.0};
      const auto sent = game.Trace(Endless(at, (way == TURNING) ? -10.0 + (0.1 * step) : 0.0), at);
      wrong += (CopiesAt(sent.scene, {0.0, 0.0, 30.0}) != 1 || sent.scene.size() != 1) ? 1 : 0;
    }
    return wrong;
  };
  // CUT: a rock drawn once ahead, then neither in view nor drawn, the camera turned by `turn` degrees and moved by `way` metres.
  const auto kept = [&](double turn, double way) {
    game.object = plain;
    game.SetInstances(field);
    game.Install(unreal);
    game.Tell(rock);
    for (int frame = 0; frame < 3; ++frame) {
      game.Draw(rock, 0, 9, 1, {}, rock.layout);
      game.Trace(ahead, eye);
    }
    // Out of the view by the turn; the way goes along x, in two halves of one frame.
    const Vector there = {eye[0] + way, eye[1], eye[2]};
    game.Trace(Endless(there, turn), there);
    return game.Trace(Endless(there, turn), there).scene.size();
  };
  // B11: rocks 0 to 6 as one group and rock 9 as a group of one, two things of a third mesh between them. What was wrong first (empty: nothing).
  const auto beside = [&]() -> std::string {
    game.object = plain;
    game.SetInstances(field);
    game.Install(unreal, &places::UNREAL_4_21);
    game.Tell(rock);
    const std::array<Game::Thing, 2> things = {game.MakeThing(2, place_card::Place(-6.0, 2.0, 20.0)), game.MakeThing(2, place_card::Place(6.0, 0.5, 25.0, 0.6, 1.3))};
    const auto wrong = [&](const Game::Sent& sent, const char* when, bool rocks, std::array<size_t, 2> expected) {
      std::string note;
      for (const size_t index : {0, 1, 2, 3, 4, 5, 6, 9}) {
        if (const size_t copies = CopiesAt(sent.scene, field_places[index]); copies != (rocks ? 1u : 0u)) note += std::format(" rock {} x{}", index, copies);
      }
      for (size_t index = 0; index < things.size(); ++index) {
        const auto copies = static_cast<size_t>(std::ranges::count_if(sent.stands, [&](const place_card::Rows& stands) {
          for (size_t value = 0; value < stands.size(); ++value) {
            if (!(std::abs(stands[value] - things[index].rows[value]) < 0.002f)) return false;
          }
          return true;
        }));
        if (copies != expected[index]) note += std::format(" thing {} x{}", index, copies);
      }
      if (const size_t all = (rocks ? 8 : 0) + expected[0] + expected[1]; sent.scene.size() != all) note += std::format(" {} instances for {}", sent.scene.size(), all);
      return note.empty() ? note : when + (":" + note);
    };
    const auto rocks = [&] {
      game.Draw(rock, 0, 0, 7, {}, rock.layout);
      game.Draw(rock, 1, 9, 1, {}, rock.layout);
    };
    for (int frame = 0; frame < 6; ++frame) {
      rocks();
      for (const auto& thing : things) game.Draw(thing);
      const auto sent = game.Trace(ahead, eye);
      if (frame == 0 && sent.captures.size() != 3) return std::format("{} captures for 3 meshes", sent.captures.size());
      if (frame != 0 && !sent.captures.empty()) return std::format("frame {}: captured again", frame);
      if (std::string note = wrong(sent, "all drawn", true, {1, 1}); !note.empty()) return note;
    }
    for (int frame = 0; frame < 3; ++frame) {
      if (std::string note = wrong(game.Trace(Endless(eye, 60.0), eye), "turned away", true, {1, 1}); !note.empty()) return note;
    }
    rocks();
    game.Draw(things[0]);
    if (std::string note = wrong(game.Trace(ahead, eye), "one thing not drawn in view", true, {1, 0}); !note.empty()) return note;
    const Vector there = {eye[0] + 3.1, eye[1], eye[2]};
    game.Trace(Endless(there, 60.0), there);
    if (std::string note = wrong(game.Trace(Endless(there, 60.0), there), "after a cut", false, {0, 0}); !note.empty()) return note;
    game.Install(unreal, &places::UNREAL_4_21);
    game.Tell(rock);
    rocks();
    for (const auto& thing : things) game.Draw(thing);
    return (game.TracesWithoutTextures(ahead, eye) ? "traced without the bridge's textures" : "");
  };
#ifndef UNREAL_FAULTS
  {
    const std::string note = beside();
    Bar("B11", note.empty(), note.empty() ? "a group of 7, a group of 1 and two things in one request: each once, kept out of view, gone in view and at a cut; without the bridge's textures no trace" : note);
  }
  const std::array<size_t, 3> wrong_steps = {levels(unreal, WALKING), levels(unreal, STANDING), levels(unreal, TURNING)};
  Bar("A4", wrong_steps == std::array<size_t, 3>{}, std::format("steps without exactly one level: walking {}, standing {}, turning {} of 201", wrong_steps[0], wrong_steps[1], wrong_steps[2]));
  core::Unreal both = unreal;
  both.rows_shader = ROWS_BOTH_FAULT;
  Fault("A4", levels(both, STANDING) != 0, "both sides of the half kept");
  core::Unreal none = unreal;
  none.rows_shader = ROWS_NONE_FAULT;
  Fault("A4", levels(none, STANDING) != 0, "none near the half");
  const size_t turned_away = kept(60.0, 0.0);
  const size_t near_way = kept(60.0, 2.9);
  const size_t far_way = kept(60.0, 3.1);
  Bar("CUT", turned_away == 1 && near_way == 1 && far_way == 0, std::format("60 degrees {}, and 2.9 m {}, and 3.1 m {}", turned_away, near_way, far_way));
#else
  test_fault = 1;
  const std::array<size_t, 2> turn_steps = {levels(unreal, STANDING), levels(unreal, TURNING)};
  Fault("A4", turn_steps[0] != 0 && turn_steps[1] != 0, std::format("the turn of 4 frames: standing {}, turning {} of 201 steps wrong", turn_steps[0], turn_steps[1]));
  test_fault = 3;
  Fault("CUT", kept(60.0, 3.1) == 1, "a cut from 25 m on");
  test_fault = 4;
  Fault("CUT", kept(60.0, 0.0) == 0, "a cut by a turn");
  test_fault = 5;
  const size_t lost_before = game.state_lost;
  kept(60.0, 0.0);
  Fault("S1", game.state_lost != lost_before, std::format("b12 and b13 without their ranges: {} captures left another state", game.state_lost - lost_before));
  game.state_lost = lost_before;
  test_fault = 6;
  const std::string taken = beside();
  Fault("B11", !taken.empty(), "a group of one taken by its object's matrix: " + taken);
  test_fault = 2;
#endif
  // A5.
  {
    std::vector<Instance> row(7);
    for (size_t index = 0; index < row.size(); ++index) row[index].origin = {-300.f + (100.f * static_cast<float>(index)), 3000.f, 0.f, 0.f};
    game.object = plain;
    game.SetInstances(row);
    game.Install(unreal);
    game.Tell(tree);
    game.Draw(tree, 2, 0, 7, {}, tree.layout);
    const auto sent = game.Trace(ahead, eye);
    size_t right = 0;
    for (const Instance& instance : row) right += CopiesAt(sent.scene, {instance.origin[0] * 0.01, 0.0, 30.0}) == 1 ? 1 : 0;
    const bool first_frame = sent.captures.size() == 1 && sent.captures[0].instances == 0 && sent.placements.size() == 1 && right == 7;
    const std::string note = std::format("{} capture with {} instances, {} placement, {} of 7 there", sent.captures.size(), sent.captures.empty() ? 99u : sent.captures[0].instances,
                                         sent.placements.size(), right);
#ifdef UNREAL_FAULTS
    Fault("A5", !first_frame, "placed a frame late: " + note);
#else
    Bar("A5", first_frame, note);
#endif
  }
  Bar("S1", game.state_lost == 0, std::format("{} captures left another state", game.state_lost));
  std::printf("%s\n", failures == 0 ? "ALL PASS" : std::format("{} FAILED", failures).c_str());
  return failures == 0 ? 0 : 1;
}
