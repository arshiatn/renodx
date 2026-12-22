/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * What the rays have of the game's scene and what they take the place of (ray_tracing.hpp), on the graphics card with the
 * add-on's own callbacks and the game's shaders from the shader dump. Bars, set before the first run:
 * 1. Moving equipment: 40 frames of prepass and velocity pass, a shield (5 cm a frame, in the velocity pass) and a tent. The
 *    scene as rt_core keeps it (a still mesh where it was first captured, a dynamic one where it is drawn): the shield where it
 *    is in every frame, never a still copy of it; the tent captured once, still, one frame late. A position buffer the
 *    velocity pass drew long ago (more than rt_core remembers) starts anew.
 *    Planted fault: the rule before (dynamic: bones or a compute-written buffer only): the shield 1 m off or more at the end.
 * 2. Tiled cut-outs: the five prepass shaders of the camp's traces are in the scene, masked, with their register; and
 *    CF081D1C drawn over an alpha ramp (4 tiles, its dither averaged over its 5 steps) against the rays' cut (the UV times
 *    the register as this add-on's rt_vertices writes it, Host::leaf_cutoff): the same side in 98 % of the columns.
 *    Planted faults: Host::mask_uv_scales off (all five left out); the UV as it comes in (below 90 %); the helper's own cut-off 0.5
 *    and 0.3333 (below 94 %).
 * 3. Reflections: at each of the four qualities the game's pass is left out and its target holds the traced reflections.
 *    Planted fault: the list before (E36ED33E alone) misses three.
 * 4. Capsule shadows: the sun's compute pass and its tiles' draw left out while the rays shadow the sun, a torch's tiles never;
 *    neither without the rays' shadows (their row off, or not traced for more than 30 frames).
 * 5. Path-Traced Ambient's sky: given to the paths only where a sky light pass that can leave Unreal's out drew lately.
 *    Planted fault: the rule before gives it always.
 * 6. Volumetric Fog in the third fog shader (6F6AF864): SDR and slider 1 the game's picture (1e-4), slider 0 the game's picture
 *    without its volume (1e-4). Control: the game's shader itself does not go there (0.05 off).
 * Built and run by test/tw_expeditions_unit/run.ps1; -Tests rays_scene (-Extra N: part N alone).
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "../addon.cpp"
#include "./reshade_mocks.hpp"

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return false; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

namespace {

namespace rays = expeditionsrome::dlss::ray_tracing;
namespace core = twattila::rt_scene::internal;
namespace action = renodx::utils::command_action;
using Microsoft::WRL::ComPtr;
using Float4 = std::array<float, 4>;
using DrawContext = action::CommandContext<action::DrawArguments>;
using DispatchContext = action::CommandContext<action::DispatchArguments>;
constexpr UINT WIDTH = 1024;
constexpr UINT HEIGHT = 64;

constexpr char VERTEX_SHADER[] = R"(
struct Output { float4 position : SV_Position; float4 uv : TEXCOORD0; };
Output main(uint id : SV_VertexID) {
  Output output;
  output.uv = float4((id << 1) & 2, id & 2, 0.f, 0.f);
  output.position = float4((output.uv.xy * float2(2.f, -2.f)) + float2(-1.f, 1.f), 0.f, 1.f);
  return output;
})";
constexpr char FOG_VERTEX_SHADER[] = R"(
struct Output { float4 uv : TEXCOORD0; float3 ray : TEXCOORD1; float4 position : SV_Position; };
Output main(uint id : SV_VertexID) {
  Output output;
  output.uv = float4((id << 1) & 2, id & 2, 0.f, 0.f);
  output.ray = float3(1.f, output.uv.x - 0.5f, 0.2f * (output.uv.y - 0.5f));
  output.position = float4((output.uv.xy * float2(2.f, -2.f)) + float2(-1.f, 1.f), 0.f, 1.f);
  return output;
})";

mock::Device device;
mock::CommandList command_list;
std::filesystem::path dump;

ID3D11Device* Native() { return device.native.Get(); }
ID3D11DeviceContext* Context() { return command_list.native.Get(); }

void Check(HRESULT result) {
  if (FAILED(result)) throw std::runtime_error(std::format("Direct3D failed: {:08X}", static_cast<uint32_t>(result)));
}

std::vector<uint8_t> Game(const std::string& name) {
  std::ifstream file(dump / name, std::ios::binary);
  if (!file) throw std::runtime_error("no " + (dump / name).string());
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

ComPtr<ID3D11PixelShader> PixelShader(std::span<const uint8_t> code) {
  ComPtr<ID3D11PixelShader> shader;
  Check(Native()->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()));
  return shader;
}

ComPtr<ID3D11VertexShader> VertexShader(std::string_view source) {
  ComPtr<ID3DBlob> code;
  Check(D3DCompile(source.data(), source.size(), "rays_scene_vs", nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), nullptr));
  ComPtr<ID3D11VertexShader> shader;
  Check(Native()->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()));
  return shader;
}

ComPtr<ID3D11Buffer> Buffer(UINT bind, std::span<const Float4> rows) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(rows.size_bytes()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = rows.data()};
  ComPtr<ID3D11Buffer> buffer;
  Check(Native()->CreateBuffer(&desc, &initial, buffer.GetAddressOf()));
  return buffer;
}

ComPtr<ID3D11Texture2D> Texture(DXGI_FORMAT format, UINT width, UINT height, UINT bind, const void* texels = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  Check(Native()->CreateTexture2D(&desc, texels != nullptr ? &initial : nullptr, texture.GetAddressOf()));
  return texture;
}

ComPtr<ID3D11ShaderResourceView> Source(ID3D11Resource* resource) {
  ComPtr<ID3D11ShaderResourceView> view;
  Check(Native()->CreateShaderResourceView(resource, nullptr, view.GetAddressOf()));
  return view;
}

ComPtr<ID3D11RenderTargetView> Target(ID3D11Resource* resource) {
  ComPtr<ID3D11RenderTargetView> view;
  Check(Native()->CreateRenderTargetView(resource, nullptr, view.GetAddressOf()));
  return view;
}

std::vector<Float4> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  if (desc.Format != DXGI_FORMAT_R32G32B32A32_FLOAT) throw std::runtime_error("Read: not a float texture");
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Check(Native()->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()));
  Context()->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Check(Context()->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
  std::vector<Float4> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + (size_t{y} * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch),
                size_t{desc.Width} * sizeof(Float4));
  }
  Context()->Unmap(staging.Get(), 0);
  return texels;
}

void Draw(ID3D11VertexShader* vertex, ID3D11PixelShader* pixel, ID3D11Texture2D* target, std::span<ID3D11ShaderResourceView* const> views,
          std::span<ID3D11Buffer* const> constants) {
  const D3D11_SAMPLER_DESC wrap_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                        .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> wrap;
  Check(Native()->CreateSamplerState(&wrap_desc, wrap.GetAddressOf()));
  const std::array<ID3D11SamplerState*, 4> samplers = {wrap.Get(), wrap.Get(), wrap.Get(), wrap.Get()};
  D3D11_TEXTURE2D_DESC desc = {};
  target->GetDesc(&desc);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(desc.Width), .Height = static_cast<float>(desc.Height), .MaxDepth = 1.f};
  const auto view = Target(target);
  Context()->RSSetViewports(1, &viewport);
  Context()->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  Context()->VSSetShader(vertex, nullptr, 0);
  Context()->PSSetShader(pixel, nullptr, 0);
  Context()->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  Context()->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  Context()->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  Context()->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
  Context()->Draw(3, 0);
}

// The add-on's callbacks registered for a game shader (its code's own hash), called as command_action calls them. False: none.
template <typename CommandContext>
bool Invoke(std::span<const uint8_t> code, uint32_t command_type, bool* bypass) {
  CommandContext command = {.cmd_list = &command_list};
  bool found = false;
  *bypass = false;
  action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(
      renodx::utils::hash::ComputeCRC32(code.data(), code.size()), [&](const auto& entry) {
        const auto& [hash, registrations] = entry;
        for (const auto& registration : registrations) {
          if (registration.command_types != command_type) continue;
          action::CallbackResult<CommandContext> result;
          registration.invoke(&command, registration.callback_data, &result);
          found = true;
          *bypass = *bypass || result.bypass;
        }
      });
  return found;
}

struct Part {
  bool passed = true;
  void Expect(bool condition, const std::string& label) {
    if (!condition) std::cout << "  MISSED: " << label << "\n";
    passed = passed && condition;
  }
};

bool MovingEquipment() {
  Part part;
  const std::vector<Float4> vertices(3);
  const std::array<ComPtr<ID3D11Buffer>, 2> meshes = {Buffer(D3D11_BIND_VERTEX_BUFFER, vertices), Buffer(D3D11_BIND_VERTEX_BUFFER, vertices)};
  const auto depth = Texture(DXGI_FORMAT_D32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_DEPTH_STENCIL);
  const auto velocity = Texture(DXGI_FORMAT_R16G16_UNORM, WIDTH, HEIGHT, D3D11_BIND_RENDER_TARGET);
  const auto scene_colour = Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11DepthStencilView> depth_view;
  Check(Native()->CreateDepthStencilView(depth.Get(), nullptr, depth_view.GetAddressOf()));
  const auto velocity_view = Target(velocity.Get());
  const auto scene_view = Target(scene_colour.Get());
  rays::internal::state.scene_depth = depth.Get();
  const auto draw = [&](size_t mesh, ID3D11RenderTargetView* target, twattila::rt_scene::SceneShader* shader) {
    constexpr UINT STRIDE = 16;
    constexpr UINT OFFSET = 0;
    Context()->PSSetShader(nullptr, nullptr, 0);
    Context()->IASetVertexBuffers(0, 1, meshes[mesh].GetAddressOf(), &STRIDE, &OFFSET);
    Context()->OMSetRenderTargets(target != nullptr ? 1 : 0, &target, depth_view.Get());
    return rays::internal::SceneDraw(Context(), shader);
  };
  struct Kept {
    bool has = false;
    bool still_copy = false;
    double place = 0.0;
    double worst = 0.0;
    int captures = 0;
    int missing = 0;
  };
  std::array<Kept, 2> scene = {};
  Kept before = {};
  for (int frame = 0; frame < 40; ++frame) {
    const std::array<double, 2> places = {0.05 * frame, 7.0};
    for (size_t mesh = 0; mesh < meshes.size(); ++mesh) {
      twattila::rt_scene::SceneShader shader = {.hash = 0x8CE5F452};
      if (!draw(mesh, nullptr, &shader)) {
        ++scene[mesh].missing;
        continue;
      }
      if (shader.dynamic || !scene[mesh].has) {
        scene[mesh].place = places[mesh];
        ++scene[mesh].captures;
      }
      scene[mesh].still_copy = scene[mesh].still_copy || !shader.dynamic;
      scene[mesh].has = true;
      scene[mesh].worst = std::max(scene[mesh].worst, std::abs(scene[mesh].place - places[mesh]));
    }
    // The rule before: this shield has no bones and no compute-written buffer.
    if (!before.has) before = {.has = true, .place = places[0]};
    before.worst = std::max(before.worst, std::abs(before.place - places[0]));
    // The velocity pass draws what moved; the base pass everything.
    twattila::rt_scene::SceneShader shader = {.hash = 0x6E8E2927};
    part.Expect(!draw(0, velocity_view.Get(), &shader), "the velocity pass's draw is no scene draw");
    part.Expect(!draw(1, scene_view.Get(), &shader), "another pass's draw is no scene draw");
    ++rays::internal::state.frame;
  }
  part.Expect(scene[0].worst == 0.0 && !scene[0].still_copy && scene[0].missing == 1, "the shield is where it is, no still copy");
  part.Expect(scene[1].captures == 1 && scene[1].missing == 1 && scene[1].still_copy, "the tent is captured once");
  part.Expect(before.worst >= 1.0, "the rule before is caught");
  rays::internal::state.frame += core::RELEASE_FRAMES + 2;
  twattila::rt_scene::SceneShader shader = {.hash = 0x8CE5F452};
  const bool first = draw(0, nullptr, &shader);
  ++rays::internal::state.frame;
  const bool second = draw(0, nullptr, &shader);
  part.Expect(!first && second && !shader.dynamic, "a buffer not drawn for long starts anew");
  Context()->ClearState();
  std::cout << std::format("1 moving equipment: shield at most {:.2f} m off, {} captures in 40 frames, {} frame late; tent {} capture; the rule before {:.2f} m off\n",
                           scene[0].worst, scene[0].captures, scene[0].missing, scene[1].captures, before.worst);
  return part.passed;
}

bool TiledCutOuts(ID3D11VertexShader* vertex) {
  Part part;
  const std::array<const char*, 5> names = {"0x2E7005B4.ps_5_0.cso", "0xCF081D1C.ps_5_0.cso", "0x318F9937.ps_5_0.cso", "0x47F0D2EF.ps_5_0.cso",
                                            "0x42CD0278.ps_5_0.cso"};
  uint32_t left_out_before = 0;
  twattila::rt_scene::SceneShader drawn;
  for (const char* name : names) {
    const auto code = Game(name);
    const auto shader = PixelShader(code);
    core::pixel_coverage[reinterpret_cast<uint64_t>(shader.Get())] = core::ClassifyCoverage(code);
    Context()->PSSetShader(shader.Get(), nullptr, 0);
    twattila::rt_scene::SceneShader found;
    core::host = rays::HOST;
    const bool in = twattila::rt_scene::SceneCoverage(Context(), &found);
    part.Expect(in && found.foliage && found.uv_scale_slot != twattila::rt_scene::NO_UV_SCALE && found.alpha_cutoff == rays::HOST.leaf_cutoff,
                std::string(name) + " is in the scene as a tiled mask");
    core::host.mask_uv_scales = false;
    twattila::rt_scene::SceneShader before;
    left_out_before += static_cast<uint32_t>(!twattila::rt_scene::SceneCoverage(Context(), &before));
    core::host = rays::HOST;
    if (std::string_view(name).starts_with("0xCF081D1C")) drawn = found;
    Context()->ClearState();
  }
  part.Expect(left_out_before == names.size(), "without Host::mask_uv_scales all five are left out");

  // The game's coverage of each column: its dither's five steps, 64 rows of its noise (here even, 0 to 1).
  constexpr float TILES = 4.f;
  constexpr UINT STEPS = 5;
  std::vector<std::array<uint8_t, 4>> ramp(256);
  for (size_t index = 0; index < ramp.size(); ++index) ramp[index] = {255, 255, 255, static_cast<uint8_t>(index)};
  std::vector<float> noise(size_t{64} * 64);
  for (size_t index = 0; index < noise.size(); ++index) noise[index] = (static_cast<float>(index) + 0.5f) / static_cast<float>(noise.size());
  std::mt19937 random(12u);
  std::ranges::shuffle(noise, random);
  const auto mask = Texture(DXGI_FORMAT_R8G8B8A8_UNORM, 256, 1, D3D11_BIND_SHADER_RESOURCE, ramp.data(), 1024);
  const auto noise_texture = Texture(DXGI_FORMAT_R32_FLOAT, 64, 64, D3D11_BIND_SHADER_RESOURCE, noise.data(), 256);
  const auto mask_view = Source(mask.Get());
  const auto noise_view = Source(noise_texture.Get());
  const auto shader = PixelShader(Game("0xCF081D1C.ps_5_0.cso"));
  const std::array<Float4, 1> fade = {};
  std::array<Float4, 2> material = {};
  material[1] = {TILES, 1.f, 0.f, 0.f};
  const auto fade_buffer = Buffer(D3D11_BIND_CONSTANT_BUFFER, fade);
  const auto material_buffer = Buffer(D3D11_BIND_CONSTANT_BUFFER, material);
  std::vector<double> coverage(WIDTH);
  for (UINT step = 0; step < STEPS; ++step) {
    std::array<Float4, 147> view = {};
    view[146][0] = static_cast<float>(step);
    const auto view_buffer = Buffer(D3D11_BIND_CONSTANT_BUFFER, view);
    const auto target = Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_RENDER_TARGET);
    constexpr Float4 WHITE = {1.f, 1.f, 1.f, 1.f};
    Context()->ClearRenderTargetView(Target(target.Get()).Get(), WHITE.data());
    const std::array<ID3D11ShaderResourceView*, 2> views = {mask_view.Get(), noise_view.Get()};
    const std::array<ID3D11Buffer*, 3> constants = {view_buffer.Get(), fade_buffer.Get(), material_buffer.Get()};
    Draw(vertex, shader.Get(), target.Get(), views, constants);
    Context()->ClearState();
    const auto texels = Read(target.Get());
    for (size_t index = 0; index < texels.size(); ++index) coverage[index % WIDTH] += (1.0 - texels[index][0]) / (HEIGHT * STEPS);
  }
  // The rays' UV: this add-on's rt_vertices on the columns' centres, with the shader's register as SceneCoverage gives it.
  std::vector<float> uv(WIDTH);
  {
    std::vector<Float4> positions(WIDTH, Float4{0.f, 0.f, 0.5f, 1.f});
    std::vector<std::array<float, 2>> uvs(WIDTH);
    for (UINT column = 0; column < WIDTH; ++column) uvs[column] = {(static_cast<float>(column) + 0.5f) / WIDTH, 0.5f};
    const std::array<std::array<uint32_t, 4>, 1> ranges = {{{0, WIDTH, drawn.uv_scale_components & 3u, drawn.uv_scale_components >> 2}}};
    const std::array<Float4, 1> registers = {material[drawn.uv_scale_register]};
    const auto typed = [](const void* data, UINT bytes, DXGI_FORMAT format, UINT elements) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
      ComPtr<ID3D11Buffer> buffer;
      Check(Native()->CreateBuffer(&desc, &initial, buffer.GetAddressOf()));
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
      view_desc.Buffer.NumElements = elements;
      ComPtr<ID3D11ShaderResourceView> view;
      Check(Native()->CreateShaderResourceView(buffer.Get(), &view_desc, view.GetAddressOf()));
      return view;
    };
    const auto position_view = typed(positions.data(), WIDTH * 16, DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH);
    const auto uv_view = typed(uvs.data(), WIDTH * 8, DXGI_FORMAT_R32G32_FLOAT, WIDTH);
    const auto range_view = typed(ranges.data(), 16, DXGI_FORMAT_R32G32B32A32_UINT, 1);
    const auto register_view = typed(registers.data(), 16, DXGI_FORMAT_R32G32B32A32_FLOAT, 1);
    struct VertexConstants {
      std::array<uint32_t, 4> counts = {WIDTH, WIDTH, 1u, 0u};
      std::array<float, 16> inverse_view_projection = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
      std::array<uint32_t, 4> world_part = {0u, 1u, 0u, 0u};
    } values;
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA constants_data = {.pSysMem = &values};
    ComPtr<ID3D11Buffer> constants;
    Check(Native()->CreateBuffer(&constants_desc, &constants_data, constants.GetAddressOf()));
    const auto written = Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, 1, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> output;
    Check(Native()->CreateUnorderedAccessView(written.Get(), nullptr, output.GetAddressOf()));
    ComPtr<ID3D11ComputeShader> compute;
    Check(Native()->CreateComputeShader(__rt_vertices.data(), __rt_vertices.size(), nullptr, compute.GetAddressOf()));
    const std::array<ID3D11ShaderResourceView*, 4> views = {position_view.Get(), uv_view.Get(), range_view.Get(), register_view.Get()};
    Context()->CSSetShader(compute.Get(), nullptr, 0);
    Context()->CSSetShaderResources(0, 4, views.data());
    Context()->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    Context()->CSSetUnorderedAccessViews(0, 1, output.GetAddressOf(), nullptr);
    Context()->Dispatch(WIDTH / 256, 1, 1);
    Context()->ClearState();
    const auto texels = Read(written.Get());
    for (UINT column = 0; column < WIDTH; ++column) {
      // The UV's two halves in w: u the lower one.
      const uint32_t half = std::bit_cast<uint32_t>(texels[column][3]) & 0xFFFFu;
      const int exponent = static_cast<int>((half >> 10) & 31u);
      uv[column] = (exponent == 0) ? std::ldexp(static_cast<float>(half & 1023u), -24)
                                   : std::ldexp(1.f + (static_cast<float>(half & 1023u) / 1024.f), exponent - 15);
    }
  }
  const auto agree = [&](bool scaled, float cutoff) {
    uint32_t same = 0;
    for (UINT column = 0; column < WIDTH; ++column) {
      const float u = scaled ? uv[column] : (static_cast<float>(column) + 0.5f) / WIDTH;
      const auto texel = static_cast<size_t>((u - std::floor(u)) * 256.f);
      const float alpha = static_cast<float>(ramp[std::min<size_t>(texel, 255)][3]) / 255.f;
      same += static_cast<uint32_t>((alpha >= cutoff) == (coverage[column] >= 0.5));
    }
    return static_cast<double>(same) / WIDTH;
  };
  const double ours = agree(true, rays::HOST.leaf_cutoff);
  const double untiled = agree(false, rays::HOST.leaf_cutoff);
  const double helper = agree(true, 0.5f);
  const double tales = agree(true, 0.3333f);
  part.Expect(ours >= 0.98, "the rays' cut is the game's");
  part.Expect(untiled < 0.90, "the UV as it comes in is caught");
  part.Expect(helper < 0.94 && tales < 0.94, "the other cut-offs are caught");
  std::cout << std::format("2 tiled cut-outs: 5 of 5 in the scene (before: {} left out); the same side as the game in {:.1f} % of the columns; UV untiled {:.1f} %, cut-off 0.5 "
                           "{:.1f} %, 0.3333 {:.1f} %\n",
                           left_out_before, ours * 100.0, untiled * 100.0, helper * 100.0, tales * 100.0);
  return part.passed;
}

bool Reflections() {
  Part part;
  auto& bridge = twattila::dlaa_bridge::bridge;
  constexpr Float4 TRACED = {0.25f, 0.5f, 0.75f, 1.f};
  const std::vector<Float4> texels(size_t{WIDTH} * HEIGHT, TRACED);
  bridge.rt_reflection.texture = Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_SHADER_RESOURCE, texels.data(), WIDTH * 16);
  bridge.rt_reflection.srv = Source(bridge.rt_reflection.texture.Get());
  core::runtime.settings.reflections = true;
  core::runtime.frame = core::runtime.traced_frame = core::runtime.reflected_frame = 5;
  core::runtime.reflected = true;
  rays::internal::state.settings.reflections = true;
  rays::internal::state.render_size = {WIDTH, HEIGHT};
  if (!rays::internal::PrepareDevice(Native())) throw std::runtime_error("the add-on's shaders could not be made");
  uint32_t replaced = 0;
  uint32_t missed_before = 0;
  for (const char* name : {"0x4CCD02E0.ps_5_0.cso", "0xE36ED33E.ps_5_0.cso", "0x6C3D599C.ps_5_0.cso", "0xE2036976.ps_5_0.cso"}) {
    const auto target = Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_RENDER_TARGET);
    const auto view = Target(target.Get());
    constexpr Float4 GAME = {9.f, 9.f, 9.f, 0.f};
    Context()->ClearRenderTargetView(view.Get(), GAME.data());
    Context()->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
    bool bypass = false;
    const bool registered = Invoke<DrawContext>(Game(name), action::COMMAND_TYPE_DRAW, &bypass);
    Context()->ClearState();
    const auto picture = Read(target.Get());
    const bool traced = std::ranges::all_of(picture, [&](const Float4& texel) {
      return std::abs(texel[0] - TRACED[0]) < 1e-3f && std::abs(texel[1] - TRACED[1]) < 1e-3f && std::abs(texel[2] - TRACED[2]) < 1e-3f;
    });
    part.Expect(registered && bypass && traced, std::string(name) + " replaced by the traced reflections");
    replaced += static_cast<uint32_t>(registered && bypass && traced);
    missed_before += static_cast<uint32_t>(std::string_view(name) != "0xE36ED33E.ps_5_0.cso");
  }
  part.Expect(missed_before == 3, "the list before misses three");
  std::cout << "3 reflections: " << replaced << " of 4 qualities replaced (the list before: " << 4 - missed_before << ")\n";
  return part.passed;
}

bool CapsuleShadows() {
  Part part;
  const auto sun = Game("0xFC2FB49F.cs_5_0.cso");
  const auto torch = Game("0x5825A4C5.cs_5_0.cso");
  const auto tiles = Game("0xFE1C7B9B.vs_5_0.cso");
  auto& state = rays::internal::state;
  struct Case {
    const char* name;
    bool row;
    uint64_t frames_ago;
    bool left_out;
  };
  for (const Case& test : {Case{"rays' sun shadows on", true, 1, true}, Case{"row off", false, 1, false}, Case{"not traced for 40 frames", true, 40, false}}) {
    state.settings.sun_shadows = test.row;
    state.shadowed_frame = state.frame - test.frames_ago;
    bool compute = false;
    bool draw = false;
    bool torch_compute = false;
    bool torch_draw = false;
    const bool registered = Invoke<DispatchContext>(sun, action::COMMAND_TYPE_DISPATCH, &compute) && Invoke<DrawContext>(tiles, action::COMMAND_TYPE_DRAW, &draw);
    Invoke<DispatchContext>(torch, action::COMMAND_TYPE_DISPATCH, &torch_compute);
    Invoke<DrawContext>(tiles, action::COMMAND_TYPE_DRAW, &torch_draw);
    part.Expect(registered && compute == test.left_out && draw == test.left_out && !torch_compute && !torch_draw, test.name);
    std::cout << "4 capsule shadows, " << test.name << ": sun " << (compute && draw ? "left out" : "drawn") << ", torch "
              << (torch_compute || torch_draw ? "LEFT OUT" : "drawn") << "\n";
  }
  return part.passed;
}

bool PathsSky() {
  Part part;
  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& state = rays::internal::state;
  std::array<Float4, rays::internal::VIEW_ROWS> view = {};
  for (size_t row = 0; row < 4; ++row) view[rays::internal::VIEW_WORLD_TO_CLIP + row][row] = 1.f;
  view[rays::internal::VIEW_LIGHT_OUTPUT_SCALE] = {1.f, 1.f, 1.f, 1.f};
  view[rays::internal::VIEW_SKY_LIGHT_COLOR] = {1.f, 1.f, 1.f, 1.f};
  for (size_t channel = 0; channel < 3; ++channel) view[rays::internal::VIEW_SKY_IRRADIANCE + channel][3] = 0.5f;
  ComPtr<ID3D11DeviceContext1> context1;
  Check(command_list.native.As(&context1));
  const auto brightest = [&] {
    bridge.rt_sun.texture = Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, 1, D3D11_BIND_SHADER_RESOURCE);
    rays::internal::TraceScene(context1.Get(), view, {.toward = {0.f, 0.f, 1.f}, .light = {1.f, 1.f, 1.f, 1.f}}, {}, {.path_ambient = true}, state.frame);
    float light = 0.f;
    const auto texels = Read(bridge.rt_sun.texture.Get());
    for (size_t texel = 3; texel < 9; ++texel) light = std::max(light, texels[texel][0]);
    return light;
  };
  state.sky_light_frame = UINT64_MAX;
  const float unknown = brightest();
  const bool unknown_given = state.sky_given;
  state.sky_light_frame = state.frame - 1;
  const float known = brightest();
  const bool known_given = state.sky_given;
  bridge.rt_sun = {};
  part.Expect(unknown == 0.f && !unknown_given, "no sky for the paths where Unreal's stays");
  part.Expect(known > 0.4f && known_given, "the paths' sky where Unreal's goes");
  std::cout << "5 Path-Traced Ambient's sky: " << known << " with a sky light pass that leaves Unreal's out, " << unknown
            << " with another one (the rule before: " << known << ", the sky twice)\n";
  return part.passed;
}

bool Fog() {
  Part part;
  const auto vertex = VertexShader(FOG_VERTEX_SHADER);
  const auto game = PixelShader(Game("0x6F6AF864.ps_5_0.cso"));
  const auto ours = PixelShader({__0x6F6AF864.data(), __0x6F6AF864.size()});
  const std::vector<Float4> depths(size_t{WIDTH} * HEIGHT, Float4{0.5f, 0.f, 0.f, 0.f});
  const std::vector<Float4> white(size_t{WIDTH} * HEIGHT, Float4{1.f, 1.f, 1.f, 1.f});
  const auto depth = Source(Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_SHADER_RESOURCE, depths.data(), WIDTH * 16).Get());
  const auto shafts = Source(Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_SHADER_RESOURCE, white.data(), WIDTH * 16).Get());
  ComPtr<ID3D11ShaderResourceView> cube;
  {
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
    const std::array<Float4, 6> sides = {{{1.f, 0.2f, 0.2f, 1.f}, {0.2f, 1.f, 0.2f, 1.f}, {0.2f, 0.2f, 1.f, 1.f}, {1.f, 1.f, 0.2f, 1.f}, {0.2f, 1.f, 1.f, 1.f}, {1.f, 0.2f, 1.f, 1.f}}};
    std::array<D3D11_SUBRESOURCE_DATA, 6> data = {};
    for (size_t side = 0; side < 6; ++side) data[side] = {.pSysMem = &sides[side], .SysMemPitch = 16};
    ComPtr<ID3D11Texture2D> texture;
    Check(Native()->CreateTexture2D(&desc, data.data(), texture.GetAddressOf()));
    cube = Source(texture.Get());
  }
  ComPtr<ID3D11ShaderResourceView> volume;
  {
    const D3D11_TEXTURE3D_DESC desc = {.Width = 2, .Height = 2, .Depth = 2, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    std::array<Float4, 8> cells = {};
    for (size_t cell = 0; cell < 8; ++cell) cells[cell] = {0.1f * static_cast<float>(cell), 0.3f, 0.2f, 0.9f - (0.1f * static_cast<float>(cell))};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = cells.data(), .SysMemPitch = 32, .SysMemSlicePitch = 64};
    ComPtr<ID3D11Texture3D> texture;
    Check(Native()->CreateTexture3D(&desc, &data, texture.GetAddressOf()));
    volume = Source(texture.Get());
  }
  std::array<Float4, 186> view = {};
  view[56] = {1.f, 0.f, 0.f, 0.f};
  view[61] = {0.f, 100.f, 0.f, -1.f};  // every pixel 101 units away
  view[63] = {0.f, 0.f, 10.f, 0.f};
  view[129] = {1.f, 1.f, 1.f, 1.f};
  view[183] = {0.f, 0.f, 1.f, 0.f};
  view[184] = {0.01f, 0.f, 0.3f, 0.f};
  view[185] = {1.f / WIDTH, 1.f / HEIGHT, 0.f, 0.f};
  const auto view_buffer = Buffer(D3D11_BIND_CONSTANT_BUFFER, view);
  const std::array<Float4, 1> pass = {};
  const auto pass_buffer = Buffer(D3D11_BIND_CONSTANT_BUFFER, pass);
  const auto draw = [&](ID3D11PixelShader* shader, bool volumetric, float hdr, float slider) {
    std::array<Float4, 8> fog = {};
    fog[0] = {0.002f, 0.01f, 1000.f, 0.f};
    fog[1] = {0.001f, 0.02f, 0.001f, 0.f};
    fog[2] = {0.6f, 0.7f, 0.8f, 0.1f};
    fog[3] = {0.002f, 0.f, 1.f, 0.f};
    fog[6] = {0.f, 1.f, 0.f, 0.f};
    fog[7] = {0.01f, 0.f, 0.f, (volumetric ? 1.f : 0.f)};
    const auto fog_buffer = Buffer(D3D11_BIND_CONSTANT_BUFFER, fog);
    ShaderInjectData injected = {};
    injected.hdr = hdr;
    injected.volumetric_fog = slider;
    std::vector<Float4> rows((sizeof(injected) + 15) / 16);
    std::memcpy(rows.data(), &injected, sizeof(injected));
    const auto injected_buffer = Buffer(D3D11_BIND_CONSTANT_BUFFER, rows);
    Context()->PSSetConstantBuffers(13, 1, injected_buffer.GetAddressOf());
    const auto target = Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_RENDER_TARGET);
    const std::array<ID3D11ShaderResourceView*, 4> views = {depth.Get(), cube.Get(), volume.Get(), shafts.Get()};
    const std::array<ID3D11Buffer*, 3> constants = {pass_buffer.Get(), view_buffer.Get(), fog_buffer.Get()};
    Draw(vertex.Get(), shader, target.Get(), views, constants);
    Context()->ClearState();
    return Read(target.Get());
  };
  const auto apart = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
    double worst = 0.0;
    for (size_t index = 0; index < a.size(); ++index) {
      for (size_t channel = 0; channel < 4; ++channel) {
        const double difference = std::abs(static_cast<double>(a[index][channel]) - b[index][channel]);
        worst = std::isfinite(difference) ? std::max(worst, difference) : 1e9;
      }
    }
    return worst;
  };
  const auto game_fog = draw(game.Get(), true, 1.f, 0.f);
  const auto no_volume = draw(game.Get(), false, 1.f, 0.f);
  const double sdr = apart(draw(ours.Get(), true, 0.f, 0.f), game_fog);
  const double one = apart(draw(ours.Get(), true, 1.f, 1.f), game_fog);
  const double zero = apart(draw(ours.Get(), true, 1.f, 0.f), no_volume);
  const double control = apart(game_fog, no_volume);
  part.Expect(sdr <= 1e-4 && one <= 1e-4, "SDR and slider 1 are the game's picture");
  part.Expect(zero <= 1e-4, "slider 0 takes the volume out");
  part.Expect(control > 0.05, "the game's shader keeps it");
  std::cout << std::format("6 fog 6F6AF864: SDR {:.1e}, slider 1 {:.1e} off the game's; slider 0 {:.1e} off the fog without its volume (the game's shader: {:.2f})\n", sdr, one,
                           zero, control);
  return part.passed;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  try {
    if (argc < 2) throw std::runtime_error("the add-on's source folder as the first argument");
    dump = std::filesystem::path(argv[1]) / "../../../bin/cmd_Decompiler-1.3.16/dump_shaders_Expeditions_rome/all_shaders_";
    const int part = (argc > 2 ? _wtoi(argv[2]) : 0);
    std::cout << std::unitbuf;
    command_list.owner = &device;
    Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.native.GetAddressOf(), nullptr,
                            command_list.native.GetAddressOf()));
    action::internal::shared.RegisterModule();
    rays::Install();
    rays::internal::state.frame = 100;
    const auto vertex = VertexShader(VERTEX_SHADER);
    bool passed = true;
    if (part == 0 || part == 1) passed = MovingEquipment() && passed;
    if (part == 0 || part == 2) passed = TiledCutOuts(vertex.Get()) && passed;
    if (part == 0 || part == 3) passed = Reflections() && passed;
    if (part == 0 || part == 4) passed = CapsuleShadows() && passed;
    if (part == 0 || part == 5) passed = PathsSky() && passed;
    if (part == 0 || part == 6) passed = Fog() && passed;
    if (!passed) throw std::runtime_error("a bar is missed (above)");
    std::cout << "PASS rays_scene\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL rays_scene: " << error.what() << '\n';
    return 1;
  }
}
