/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * What the rays make of the game's alpha-tested draws (ray_tracing.hpp SceneDraw, rt_core.hpp Capture), on the graphics card with the
 * add-on's own callbacks and the game's depth shaders from the shader dump. One picture of 8 frames: a tree's leaf (3644C26B), a soldier or
 * a prop (0DD60617) and the ground's masked tiles (88F88E91) over one index range and one weight map, their holes in its green channel, in
 * its blue one, in none. Bars, set before the first run:
 * 1. The leaf is alpha-tested and lets light through (RT_FOLIAGE without RT_SOLID_CUT_OUT); the soldier is alpha-tested and lets none through.
 * 2. Each tile with holes is cut by its own channel, kept below 0.6667, two frames after its first draw at the latest frame 4; until then,
 *    and always without holes, it is there as a solid (never left out).
 * 3. The tiles' cluster sets are three: solid, green, blue. With the leaf's and the soldier's: five.
 * 4. The lists of leaves go by each shader's own uses, not by its first material's name: in Tales of Arise 63075590 (first name: a particle;
 *    trees in 89 of 133 uses) is one, E276AFBB (a fish) is not; both games' lists are sorted, as the search in them needs.
 * CONTROL: with an empty list of leaves the soldier is a leaf again, and the tile waits outside the scene as leaves do.
 * Built and run by test/tw_expeditions_unit/run.ps1; -Tests cut_outs.
 */

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "../../talesofarise/leaf_pixel_shaders.hpp"
#include "../addon.cpp"
#include "./reshade_mocks.hpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

namespace {

namespace rays = expeditionsrome::dlss::ray_tracing;
namespace core = twattila::rt_scene::internal;
namespace bridge = twattila::dlaa_bridge;
namespace action = renodx::utils::command_action;
using Microsoft::WRL::ComPtr;
constexpr UINT WIDTH = 256;
constexpr UINT HEIGHT = 64;
constexpr uint32_t VERTEX_HASH = 0x746E05B2;

constexpr char VERTEX_SHADER[] = R"(
struct Output { float4 position : SV_Position; float4 uv0 : TEXCOORD0; float4 uv1 : TEXCOORD1; };
Output main(float4 position : ATTRIBUTE0, uint number : ATTRIBUTE13) {
  Output output;
  output.position = float4(position.xyz + float3(number, 0.f, 0.f), 1.f);
  output.uv0 = position.xyxy;
  output.uv1 = position.xyxy;
  return output;
})";

mock::Device device;
mock::CommandList command_list;

void Check(HRESULT result) {
  if (FAILED(result)) throw std::runtime_error(std::format("Direct3D failed: {:08X}", static_cast<uint32_t>(result)));
}

ComPtr<ID3D11Buffer> Buffer(UINT bind, const void* data, size_t bytes, D3D11_USAGE usage = D3D11_USAGE_DEFAULT) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = usage, .BindFlags = bind,
                                  .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? static_cast<UINT>(D3D11_CPU_ACCESS_WRITE) : 0u)};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Check(device.native->CreateBuffer(&desc, &initial, buffer.GetAddressOf()));
  return buffer;
}

// What a draw left in the scene.
struct Captured {
  bool in = false;
  uint32_t flags = 0;
  uint32_t mask = 0;
  float cutoff = 0.f;
  [[nodiscard]] bool Leaf() const { return in && (flags & bridge::RT_FOLIAGE) != 0 && (flags & bridge::RT_SOLID_CUT_OUT) == 0; }
  [[nodiscard]] bool SolidCutOut() const { return in && (flags & bridge::RT_FOLIAGE) != 0 && (flags & bridge::RT_SOLID_CUT_OUT) != 0; }
  [[nodiscard]] bool Solid() const { return in && (flags & (bridge::RT_FOLIAGE | bridge::RT_SOLID_CUT_OUT)) == 0; }
  [[nodiscard]] bool CutBy(uint32_t channel) const {
    return SolidCutOut() && ((mask >> bridge::RT_MASK_CHANNEL_SHIFT) & 3u) == channel && (mask & bridge::RT_MASK_KEPT_BELOW) != 0 && std::abs(cutoff - 0.6667f) < 1e-4f;
  }
  [[nodiscard]] std::string Name() const {
    if (!in) return "left out";
    if (Solid()) return "solid";
    return std::format("{} by channel {}{}", Leaf() ? "leaf" : "cut", (mask >> bridge::RT_MASK_CHANNEL_SHIFT) & 3u, (mask & bridge::RT_MASK_KEPT_BELOW) != 0 ? " below" : "");
  }
};

}  // namespace

int wmain(int argc, wchar_t** argv) {
  try {
    if (argc < 2) throw std::runtime_error("the add-on's source folder as the first argument");
    const auto dump = std::filesystem::path(argv[1]) / "../../../bin/cmd_Decompiler-1.3.16/dump_shaders_Expeditions_rome/all_shaders_";
    std::cout << std::unitbuf;
    command_list.owner = &device;
    Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.native.GetAddressOf(), nullptr,
                            command_list.native.GetAddressOf()));
    auto* const context = command_list.native.Get();
    bool passed = true;
    const auto expect = [&](bool condition, const std::string& label) {
      if (!condition) {
        std::cout << "  MISSED: " << label << "\n";
      }
      passed = passed && condition;
    };

    const auto& tales_leaves = talesofarise::dlss::ray_tracing::LEAF_PIXEL_SHADERS;
    expect(std::ranges::is_sorted(tales_leaves) && std::ranges::is_sorted(rays::LEAF_PIXEL_SHADERS), "both lists of leaves are sorted");
    expect(std::ranges::binary_search(tales_leaves, 0x63075590u) && !std::ranges::binary_search(tales_leaves, 0xE276AFBBu), "Tales: trees by a particle's name are leaves, a fish is none");

    ComPtr<ID3DBlob> code;
    Check(D3DCompile(VERTEX_SHADER, sizeof(VERTEX_SHADER) - 1, "cut_outs_vs", nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), nullptr));
    const auto* const code_bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    ComPtr<ID3D11VertexShader> vertex_shader;
    Check(device.native->CreateVertexShader(code_bytes, code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf()));
    const std::array<D3D11_INPUT_ELEMENT_DESC, 2> elements = {{
        {.SemanticName = "ATTRIBUTE", .SemanticIndex = 0, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .InputSlot = 0},
        {.SemanticName = "ATTRIBUTE", .SemanticIndex = 13, .Format = DXGI_FORMAT_R32_UINT, .InputSlot = 1, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1},
    }};
    ComPtr<ID3D11InputLayout> layout;
    Check(device.native->CreateInputLayout(elements.data(), 2, code_bytes, code->GetBufferSize(), layout.GetAddressOf()));
    core::game_code[VERTEX_HASH].assign(code_bytes, code_bytes + code->GetBufferSize());

    const auto shared = std::make_unique<bridge::Shared>();
    std::array<uint8_t, 16> cluster_data = {};
    shared->rt_compact_ok = 1;
    bridge::bridge.shared = shared.get();
    bridge::bridge.cluster_data = cluster_data.data();
    bridge::bridge.ray_tracing = true;
    bridge::bridge.width = WIDTH;
    bridge::bridge.height = HEIGHT;
    auto& runtime = core::runtime;
    auto& state = rays::internal::state;
    core::clip_captures = true;
    state.render_size = {WIDTH, HEIGHT};
    runtime.settings.sun_shadows = true;

    const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = {.Count = 1},
                                             .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
    ComPtr<ID3D11Texture2D> depth;
    ComPtr<ID3D11DepthStencilView> depth_view;
    Check(device.native->CreateTexture2D(&depth_desc, nullptr, depth.GetAddressOf()));
    Check(device.native->CreateDepthStencilView(depth.Get(), nullptr, depth_view.GetAddressOf()));
    state.scene_depth = depth.Get();
    const D3D11_TEXTURE2D_DESC mask_desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .SampleDesc = {.Count = 1},
                                            .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> mask;
    ComPtr<ID3D11ShaderResourceView> mask_view;
    Check(device.native->CreateTexture2D(&mask_desc, nullptr, mask.GetAddressOf()));
    Check(device.native->CreateShaderResourceView(mask.Get(), nullptr, mask_view.GetAddressOf()));

    constexpr std::array<std::array<float, 4>, 3> VERTICES = {{{0, 0, 0, 1}, {1, 0, 0, 1}, {0, 1, 0, 1}}};
    constexpr std::array<uint16_t, 4> INDICES = {0, 1, 2, 0};
    constexpr std::array<uint32_t, 256> NUMBERS = {};
    const auto positions = Buffer(D3D11_BIND_VERTEX_BUFFER, VERTICES.data(), sizeof(VERTICES));
    const auto indices = Buffer(D3D11_BIND_INDEX_BUFFER, INDICES.data(), sizeof(INDICES));
    const auto numbers = Buffer(D3D11_BIND_VERTEX_BUFFER, NUMBERS.data(), sizeof(NUMBERS), D3D11_USAGE_DYNAMIC);  // Unreal's pool: every frame captured
    // The constants: the masks' own shaders read a scale and an opacity of 1; the tiles' register 26 names the holes' channel.
    std::vector<std::array<float, 4>> ones(192, {1.f, 1.f, 1.f, 1.f});
    const auto plain = Buffer(D3D11_BIND_CONSTANT_BUFFER, ones.data(), ones.size() * 16);
    const auto tile = [&](std::array<float, 4> channel) {
      ones[26] = channel;
      return Buffer(D3D11_BIND_CONSTANT_BUFFER, ones.data(), ones.size() * 16);
    };

    struct Drawn {
      const char* name;
      const char* file;
      ComPtr<ID3D11Buffer> constants;
      ComPtr<ID3D11PixelShader> shader;
      std::vector<Captured> frames;
    };
    enum : size_t { LEAF, SOLDIER, GREEN, BLUE, WHOLE };
    std::array<Drawn, 5> drawn = {{
        {.name = "a tree's leaf", .file = "0x3644C26B.ps_5_0.cso", .constants = plain},
        {.name = "a soldier", .file = "0x0DD60617.ps_5_0.cso", .constants = plain},
        {.name = "a tile, green", .file = "0x88F88E91.ps_5_0.cso", .constants = tile({0.f, 1.f, 0.f, 0.f})},
        {.name = "a tile, blue", .file = "0x88F88E91.ps_5_0.cso", .constants = tile({0.f, 0.f, 1.f, 0.f})},
        {.name = "a tile, no hole", .file = "0x88F88E91.ps_5_0.cso", .constants = tile({0.f, 0.f, 0.f, 0.f})},
    }};
    for (const bool listed : {true, false}) {
      core::host = rays::HOST;
      if (!listed) {
        core::host.leaf_pixel_shaders = {};
      }
      runtime.limit_reads.clear();
      runtime.cluster_meshes.clear();
      for (Drawn& draw : drawn) {
        std::ifstream file(dump / draw.file, std::ios::binary);
        if (!file) throw std::runtime_error("no " + (dump / draw.file).string());
        const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        Check(device.native->CreatePixelShader(bytes.data(), bytes.size(), nullptr, draw.shader.ReleaseAndGetAddressOf()));
        const reshade::api::shader_desc shader_code = {.code = bytes.data(), .code_size = bytes.size()};
        const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1,
                                                            .data = const_cast<reshade::api::shader_desc*>(&shader_code)};
        core::OnInitPipeline(&device, {}, 1, &subobject, {reinterpret_cast<uint64_t>(draw.shader.Get())});
        draw.frames.clear();
      }
      for (uint32_t frame = 0; frame < 8; ++frame) {
        ++state.frame;
        ++runtime.frame;
        runtime.captured_vertices = 0;
        runtime.dynamic_vertices = runtime.dynamic_triangles = runtime.dynamic_clusters = 0;
        runtime.unit_vertices = runtime.unit_triangles = runtime.unit_clusters = 0;
        runtime.traced_frame = runtime.frame - 1;
        for (Drawn& draw : drawn) {
          runtime.captured_keys.clear();
          runtime.captures.clear();
          runtime.masks.clear();
          runtime.compact.clear();
          runtime.compact_cutoffs.clear();
          const std::array<ID3D11Buffer*, 2> streams = {positions.Get(), numbers.Get()};
          constexpr std::array<UINT, 2> STRIDES = {16, 4};
          constexpr std::array<UINT, 2> OFFSETS = {0, 0};
          context->IASetInputLayout(layout.Get());
          context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
          context->IASetVertexBuffers(0, 2, streams.data(), STRIDES.data(), OFFSETS.data());
          context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
          context->VSSetShader(vertex_shader.Get(), nullptr, 0);
          context->PSSetShader(draw.shader.Get(), nullptr, 0);
          const std::array<ID3D11ShaderResourceView*, 3> views = {mask_view.Get(), mask_view.Get(), mask_view.Get()};
          const std::array<ID3D11Buffer*, 3> constants = {draw.constants.Get(), draw.constants.Get(), draw.constants.Get()};
          context->PSSetShaderResources(0, 3, views.data());
          context->PSSetConstantBuffers(0, 3, constants.data());
          context->OMSetRenderTargets(0, nullptr, depth_view.Get());
          twattila::rt_scene::SceneShader shader = {.hash = VERTEX_HASH};
          action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &command_list, .arguments = {.index_count = 3, .instance_count = 1}};
          if (rays::internal::SceneDraw(context, &shader)) core::Capture(command, shader);
          Captured captured;
          if (!runtime.captures.empty()) {
            const auto& cut = runtime.masks.back();
            captured = {.in = true, .flags = runtime.captures.back().flags, .mask = cut.word, .cutoff = cut.cutoff};
          } else if (!runtime.compact.empty()) {
            captured = {.in = true, .flags = runtime.compact.back().flags, .mask = runtime.compact.back().slice, .cutoff = runtime.compact_cutoffs.back()};
          }
          draw.frames.push_back(captured);
          context->ClearState();
        }
        context->Flush();
        Sleep(20);
      }
      const size_t sets = runtime.cluster_meshes.size();
      std::cout << (listed ? "The add-on's leaves\n" : "CONTROL: an empty list of leaves\n");
      for (const Drawn& draw : drawn) {
        std::cout << std::format("  {:16}", draw.name);
        for (const Captured& captured : draw.frames) std::cout << " | " << captured.Name();
        std::cout << "\n";
      }
      std::cout << "  cluster sets: " << sets << "\n";
      const Captured& leaf = drawn[LEAF].frames.back();
      const Captured& soldier = drawn[SOLDIER].frames.back();
      if (!listed) {
        expect(leaf.Leaf() && soldier.Leaf(), "control: without the list a soldier is a leaf");
        expect(!drawn[GREEN].frames.front().in && !drawn[WHOLE].frames.back().in, "control: a tile that is a leaf is left out without its mask");
        continue;
      }
      expect(leaf.Leaf(), "the leaf lets light through");
      expect(soldier.SolidCutOut(), "the soldier is cut out and lets none through");
      for (const auto& [index, channel] : {std::pair{GREEN, 1u}, std::pair{BLUE, 2u}}) {
        const auto& frames = drawn[index].frames;
        expect(std::ranges::all_of(frames, [&](const Captured& captured) { return captured.Solid() || captured.CutBy(channel); }), std::string(drawn[index].name) + ": solid or cut by its own channel");
        expect(frames.front().Solid(), std::string(drawn[index].name) + ": there from its first frame");
        expect(std::ranges::all_of(frames | std::views::drop(4), [&](const Captured& captured) { return captured.CutBy(channel); }), std::string(drawn[index].name) + ": its holes are there");
      }
      expect(std::ranges::all_of(drawn[WHOLE].frames, &Captured::Solid), "a tile without holes is solid");
      expect(sets == 5, "a cluster set for each channel of the ground");
    }
    bridge::bridge.shared = nullptr;
    bridge::bridge.cluster_data = nullptr;
    if (!passed) throw std::runtime_error("a bar is missed (above)");
    std::cout << "PASS cut_outs\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL cut_outs: " << error.what() << '\n';
    return 1;
  }
}
