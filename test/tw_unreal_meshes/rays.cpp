/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Tales of Arise's rays inside the game (talesofarise_dlss/rt_shadows.hpp): the real Capture and Trace on the card, two groups of one
// instanced mesh (0x287D5CA8) with one count, their starts in b0, which is another buffer for each of them every frame.
// Bars (written before any run) and their planted faults (test_fault, over shaders.py's rt_shadows.hpp and ray_tracing.hpp):
//   A9  2 captures in 100 frames, and both groups in the scene in every frame after the first one that knows b0's uploads.
//       Faults: b0's address in the key (test_fault 1: the add-on before); no start in the key (test_fault 2).
//   A11 the helper's rays (talesofarise/ray_tracing.hpp SceneDraw): the same two groups drawn by a shader whose instances can't be placed
//       (0x018B5C30: a masked draw's; none of DEPTH_SHADERS is one). Not in the scene in frame 0 (their uploads came before the mirror watched b0),
//       then in with two different key families, the same two in every later frame. Faults: b0's address for the start (test_fault 3);
//       in the scene though the start isn't known (test_fault 4).
// rays.exe <folder with the game's .cso files>...
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "test/tw_device.hpp"

inline int test_fault = 0;
#include "src/games/talesofarise_dlss/rt_shadows.hpp"
#include "src/games/talesofarise/ray_tracing.hpp"

using Microsoft::WRL::ComPtr;
namespace rays = talesofarise::rt_shadows;
namespace constants = talesofarise::dlss::constants;

extern "C" __declspec(dllexport) const char* const NAME = "Tales rays test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
}

namespace {

#define REQUIRE(x) do { if (!(x)) { std::printf("SETUP FAILED line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

constexpr uint32_t INSTANCED = 0x287D5CA8;
constexpr uint32_t UNPLACED = 0x018B5C30;
constexpr UINT VERTICES = 180;
constexpr UINT FRAMES = 100;
constexpr UINT START_BUFFERS = 5;
constexpr UINT START_ROWS = 16;

}  // namespace

int main(int argc, char** argv) {
  const auto game_code = [&](uint32_t hash) {
    std::vector<uint8_t> read;
    for (int folder = 1; folder < argc && read.empty(); ++folder) {
      std::ifstream file(std::format("{}/0x{:08X}.vs_5_0.cso", argv[folder], hash), std::ios::binary);
      read.assign(std::istreambuf_iterator<char>(file), {});
    }
    REQUIRE(!read.empty());
    return read;
  };
  const std::vector<uint8_t> code = game_code(INSTANCED);
  twattila::unreal_meshes::Note(INSTANCED, code, rays::VIEW_TIME);
  const uint32_t start_row = twattila::unreal_meshes::Find(INSTANCED)->offset_row;
  REQUIRE(start_row != 0 && start_row < START_ROWS);

  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  const auto buffer = [&](UINT rows) {
    ComPtr<ID3D11Buffer> made;
    const std::vector<std::array<float, 4>> data = [&] {
      std::vector<std::array<float, 4>> values(rows);
      // Every matrix of the View and of the shadow the passes read: one to one.
      for (const UINT first : {0u, 28u, 44u}) {
        for (UINT row = 0; row < 4 && first + row < rows; ++row) values[first + row][row] = 1.f;
      }
      return values;
    }();
    const D3D11_BUFFER_DESC desc = {.ByteWidth = rows * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data.data()};
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, made.GetAddressOf())));
    return made;
  };
  // The View's size differs from b0's: the constant mirror tells buffers apart by it.
  const auto view = buffer(200);
  const auto shadow = buffer(64);
  std::array<ComPtr<ID3D11Buffer>, START_BUFFERS> starts;
  for (auto& start : starts) start = buffer(START_ROWS);

  // The prepass's depth, all at the far plane: no ray leaves a pixel.
  constexpr UINT SIZE = 64;
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_TYPELESS, .SampleDesc = {.Count = 1},
                                           .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_target;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  const D3D11_SHADER_RESOURCE_VIEW_DESC read_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, depth.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth.Get(), &target_desc, depth_target.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(depth.Get(), &read_desc, depth_view.GetAddressOf())));
  context->ClearDepthStencilView(depth_target.Get(), D3D11_CLEAR_DEPTH, 0.f, 0);

  // Stands for the game's shader: its place comes from the start alone.
  const std::string source = std::format(
      "cbuffer B : register(b0) {{ float4 rows[{}]; }}\n"
      "float4 main(uint id : SV_VertexID) : SV_Position {{ return float4(asuint(rows[{}].x) + (id % 3 == 1), id / 3 + (id % 3 == 2), 5.f, 1.f); }}\n",
      START_ROWS, start_row);
  ComPtr<ID3DBlob> compiled;
  ComPtr<ID3D11VertexShader> shader;
  REQUIRE(SUCCEEDED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, compiled.GetAddressOf(), nullptr)));
  REQUIRE(SUCCEEDED(device->CreateVertexShader(compiled->GetBufferPointer(), compiled->GetBufferSize(), nullptr, shader.GetAddressOf())));

  struct Result {
    size_t captures = 0;
    size_t meshes = 0;
    UINT first_frame = 0;   // with a capture: the first group's upload came before the mirror watched b0
    UINT frames_short = 0;  // of those after it: not both groups in
  };
  const auto play = [&](int fault) {
    test_fault = fault;
    rays::enabled = true;
    rays::sun_softness = 0.f;
    Result result;
    auto& state = rays::internal::state;
    for (UINT frame = 0; frame < FRAMES; ++frame) {
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(shader.Get(), nullptr, 0);
      context->VSSetConstantBuffers(1, 1, view.GetAddressOf());
      context->OMSetRenderTargets(0, nullptr, depth_target.Get());
      for (UINT group = 0; group < 2; ++group) {
        std::array<std::array<uint32_t, 4>, START_ROWS> rows = {};
        rows[start_row][0] = group * 7;
        ID3D11Buffer* start = starts[(frame + (group * 2)) % START_BUFFERS].Get();
        context->UpdateSubresource(start, 0, nullptr, rows.data(), 0, 0);
        constants::internal::OnUpdateBufferRegion(nullptr, rows.data(), {reinterpret_cast<uint64_t>(start)}, 0, UINT64_MAX);
        context->VSSetConstantBuffers(0, 1, &start);
        context->Draw(VERTICES, 0);
        rays::Capture(context.Get(), INSTANCED, 0, std::array<uint32_t, 5>{VERTICES, 1, 0, 0, 0}, VERTICES, [&] { return std::optional(code); },
                      [&] { context->Draw(VERTICES, 0); });
      }
      const bool known = result.captures != 0;
      result.captures += state.captures.size();
      if (!known && result.captures != 0) result.first_frame = frame;
      context->OMSetRenderTargets(0, nullptr, nullptr);
      context->CSSetShaderResources(0, 1, depth_view.GetAddressOf());
      std::array<ID3D11Buffer*, 2> buffers = {shadow.Get(), view.Get()};
      context->CSSetConstantBuffers(0, 2, buffers.data());
      if (!rays::Trace(context.Get())) {
        std::printf("SETUP FAILED: no trace in frame %u: %s\n", frame, state.status.c_str());
        std::exit(2);
      }
      ID3D11ShaderResourceView* none = nullptr;
      context->CSSetShaderResources(0, 1, &none);
      rays::Unbind(context.Get());
      const size_t drawn = std::ranges::count_if(state.gpu.meshes, [&](const auto& mesh) { return mesh.second.drawn_frame == state.frame; });
      result.frames_short += (known && drawn != 2) ? 1 : 0;
      rays::OnPresent(context.Get());
    }
    result.meshes = state.gpu.meshes.size();
    rays::Release();
    return result;
  };

  int failures = 0;
  const Result real = play(0);
  // Frame 0 has no scene depth yet, frame 1 the first group without a known upload: a later first capture is a fault, not a start.
  const bool pass = real.captures == 2 && real.meshes == 2 && real.frames_short == 0 && real.first_frame <= 1;
  std::printf("A9   %s. two groups in %u frames: %zu captures, %zu in the scene, %u frames without both after frame %u\n", pass ? "PASS" : "FAIL", FRAMES, real.captures, real.meshes, real.frames_short, real.first_frame);
  failures += pass ? 0 : 1;
  for (const auto& [fault, name] : {std::pair{1, "b0's address in the key"}, std::pair{2, "no start in the key"}}) {
    const Result wrong = play(fault);
    const bool caught = wrong.captures != 2 || wrong.meshes != 2 || wrong.frames_short != 0;
    std::printf("A9   fault %s. %s: %zu captures, %zu in the scene, %u frames without both\n", caught ? "caught" : "NOT CAUGHT", name, wrong.captures, wrong.meshes, wrong.frames_short);
    failures += caught ? 0 : 1;
  }
  // A11.
  twattila::unreal_meshes::Note(UNPLACED, game_code(UNPLACED), rays::VIEW_TIME);
  const auto* unplaced = twattila::unreal_meshes::Find(UNPLACED);
  REQUIRE(unplaced->offset_row != 0 && !unplaced->Placed());
  const std::string pixel_source = "void main() {}\n";
  ComPtr<ID3DBlob> pixel_code;
  ComPtr<ID3D11PixelShader> pixel_shader;
  REQUIRE(SUCCEEDED(D3DCompile(pixel_source.data(), pixel_source.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, pixel_code.GetAddressOf(), nullptr)));
  REQUIRE(SUCCEEDED(device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, pixel_shader.GetAddressOf())));
  twattila::rt_scene::internal::pixel_coverage[reinterpret_cast<uint64_t>(pixel_shader.Get())] = {.coverage = twattila::rt_scene::internal::Coverage::SOLID};
  talesofarise::dlss::ray_tracing::internal::state.scene_depth = depth.Get();
  std::vector<ComPtr<ID3D11Buffer>> kept_buffers;  // an address is never used twice: the mirror would know it
  struct SceneResult {
    std::array<bool, 2> first = {};
    UINT frames_missing = 0;  // after frame 0: not both groups in
    UINT frames_changed = 0;  // after frame 1: another key family than in frame 1
    bool alike = false;       // the two groups' families in frame 1
  };
  const auto scene_draws = [&](int fault) {
    test_fault = fault;
    // A size of its own each time: not watched yet in its frame 0.
    const UINT buffer_rows = 20 + (4 * static_cast<UINT>(fault));
    std::array<ID3D11Buffer*, START_BUFFERS> group_starts = {};
    for (auto& start : group_starts) start = kept_buffers.emplace_back(buffer(buffer_rows)).Get();
    SceneResult result;
    std::array<uint32_t, 2> families = {};
    for (UINT frame = 0; frame < FRAMES; ++frame) {
      context->PSSetShader(pixel_shader.Get(), nullptr, 0);
      context->OMSetRenderTargets(0, nullptr, depth_target.Get());
      const auto start_of = [&](UINT group) { return group_starts[(frame + (group * 2)) % START_BUFFERS]; };
      for (UINT group = 0; group < 2; ++group) {
        std::vector<std::array<uint32_t, 4>> rows(buffer_rows);
        rows[unplaced->offset_row][0] = group * 7;
        context->UpdateSubresource(start_of(group), 0, nullptr, rows.data(), 0, 0);
        constants::internal::OnUpdateBufferRegion(nullptr, rows.data(), {reinterpret_cast<uint64_t>(start_of(group))}, 0, UINT64_MAX);
      }
      std::array<bool, 2> in_scene = {};
      std::array<uint32_t, 2> seen = {};
      for (UINT group = 0; group < 2; ++group) {
        ID3D11Buffer* start = start_of(group);
        context->VSSetConstantBuffers(0, 1, &start);
        twattila::rt_scene::SceneShader scene_shader = {.hash = UNPLACED};
        in_scene[group] = talesofarise::dlss::ray_tracing::internal::SceneDraw(context.Get(), &scene_shader);
        seen[group] = scene_shader.key_family;
      }
      if (frame == 0) {
        result.first = in_scene;
        continue;
      }
      if (frame == 1) {
        families = seen;
        result.alike = seen[0] == seen[1];
      }
      result.frames_missing += (in_scene[0] && in_scene[1]) ? 0 : 1;
      result.frames_changed += (seen == families) ? 0 : 1;
    }
    context->PSSetShader(nullptr, nullptr, 0);
    return result;
  };
  const auto right = [](const SceneResult& result) {
    return !result.first[0] && !result.first[1] && result.frames_missing == 0 && result.frames_changed == 0 && !result.alike;
  };
  const auto told = [](const SceneResult& result) {
    return std::format("frame 0: {} and {} in the scene; then {} frames without both, {} with other keys, the groups' keys {}", result.first[0], result.first[1],
                       result.frames_missing, result.frames_changed, result.alike ? "alike" : "different");
  };
  const SceneResult scene_real = scene_draws(0);
  std::printf("A11  %s. %s\n", right(scene_real) ? "PASS" : "FAIL", told(scene_real).c_str());
  failures += right(scene_real) ? 0 : 1;
  for (const auto& [fault, name] : {std::pair{3, "b0's address for the start"}, std::pair{4, "in though the start isn't known"}}) {
    const SceneResult wrong = scene_draws(fault);
    std::printf("A11  fault %s. %s: %s\n", right(wrong) ? "NOT CAUGHT" : "caught", name, told(wrong).c_str());
    failures += right(wrong) ? 1 : 0;
  }
  std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
