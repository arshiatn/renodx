/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reflection pass of tw_ssr_nvidia and tw_ssr_amd: their scenes (scene.cs), the game's bindings around its draw, and the
// add-on's hooks called as addon.cpp and command_action call them. Included once, by the test's one source.
#pragma once

#define RENODX_TW_TRACED_GI_FORM  // as the 64-bit add-on
#include <windows.h>

#include <d3d11_1.h>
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
#include <functional>
#include <iterator>
#include <map>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_ssr_shared.hpp"
#include "src/games/twattila/shared.h"
#include "src/games/twattila/ssr_nvidia.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

namespace {
int log_lines = 0;
std::multimap<reshade::addon_event, void*> events;  // what a header's Install asks ReShade for
}

extern "C" __declspec(dllexport) const char* const NAME = "Screen-space reflections test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  ++log_lines;
  std::printf("  log: %s\n", message);
}
extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event event, void* callback) { events.emplace(event, callback); }
extern "C" __declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event event, void* callback) {
  std::erase_if(events, [&](const auto& asked) { return asked.first == event && asked.second == callback; });
}

namespace {

using Microsoft::WRL::ComPtr;
using tw_ssr_test::Must;
namespace nv = twattila::ssr_nvidia;
namespace history = twattila::frame_history;
using Matrix = std::array<std::array<float, 4>, 4>;  // row vectors, as the game's mul(v, M)

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr float SCALE_X = 0.883f;
constexpr float SCALE_Y = 1.57f;

int failures = 0;
std::string repo_root;
std::string reference_folder;
std::string game_folder;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
struct TestDevice : mock::Device {
  reshade::api::resource get_resource_from_view(reshade::api::resource_view view) const override {
    ComPtr<ID3D11Resource> of;
    reinterpret_cast<ID3D11View*>(view.handle)->GetResource(of.GetAddressOf());
    return {reinterpret_cast<uint64_t>(of.Get())};
  }
};
TestDevice mock_device;
mock::CommandList commands;

bool Bar(bool passed, bool must_fail, const std::string& text) {
  const bool good = passed != must_fail;
  std::printf("%s %s%s\n", good ? "PASS" : "FAIL", must_fail ? "arm " : "", text.c_str());
  failures += good ? 0 : 1;
  return good;
}

std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    std::printf("FAIL setup: no %s\n", path.c_str());
    std::exit(1);
  }
  return {std::istreambuf_iterator<char>(file), {}};
}

// A shader of this tree, compiled here; `change`: text found exactly once and what stands there instead; `files`: the text of
// includes by the name they are asked for by, in place of the files; `optimized`: false, the compiler without its optimizer.
ComPtr<ID3DBlob> Compile(const std::string& path, const char* profile, const std::vector<std::pair<std::string, std::string>>& change = {},
                         const std::map<std::string, std::string>& files = {}, bool optimized = true) {
  const std::vector<char> bytes = ReadFile(repo_root + "/" + path);
  std::string text(bytes.begin(), bytes.end());
  for (const auto& [from, to] : change) {
    const size_t at = text.find(from);
    if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) {
      std::printf("FAIL setup: '%s' not once in %s\n", from.c_str(), path.c_str());
      std::exit(1);
    }
    text.replace(at, from.size(), to);
  }
  tw_ssr_test::RelativeInclude include(std::filesystem::path(repo_root + "/" + path).parent_path(), files);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT result = D3DCompile(text.data(), text.size(), path.c_str(), nullptr, &include, "main", profile,
                                    (optimized ? D3DCOMPILE_OPTIMIZATION_LEVEL3 : D3DCOMPILE_SKIP_OPTIMIZATION) | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0,
                                    code.GetAddressOf(), errors.GetAddressOf());
  if (FAILED(result) && errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
  Must(result, path.c_str());
  return code;
}

ComPtr<ID3D11ComputeShader> Compute(const void* code, size_t bytes) {
  ComPtr<ID3D11ComputeShader> shader;
  Must(device->CreateComputeShader(code, bytes, nullptr, shader.GetAddressOf()), "a compute shader");
  return shader;
}

ComPtr<ID3D11ComputeShader> Compute(const ComPtr<ID3DBlob>& code) { return Compute(code->GetBufferPointer(), code->GetBufferSize()); }

ComPtr<ID3D11PixelShader> Pixel(const void* code, size_t bytes) {
  ComPtr<ID3D11PixelShader> shader;
  Must(device->CreatePixelShader(code, bytes, nullptr, shader.GetAddressOf()), "a pixel shader");
  return shader;
}

// A gloss as its map stores it, of what the map's sRGB view reads there (the G-buffer's), and the way back.
double StoredGloss(double gloss) { return (gloss <= 0.0031308) ? (12.92 * gloss) : ((1.055 * std::pow(gloss, 1. / 2.4)) - 0.055); }
double ReadGloss(double stored) { return (stored <= 0.04045) ? (stored / 12.92) : std::pow((stored + 0.055) / 1.055, 2.4); }

struct Surface {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11RenderTargetView> rtv;
};

Surface MakeSurface(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* data = nullptr, UINT texel = 0) {
  Surface made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .BindFlags = bind | D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = width * texel};
  Must(device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, made.texture.GetAddressOf()), "a texture");
  Must(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.srv.GetAddressOf()), "a view");
  if ((bind & D3D11_BIND_UNORDERED_ACCESS) != 0u) Must(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.uav.GetAddressOf()), "a storage view");
  if ((bind & D3D11_BIND_RENDER_TARGET) != 0u) Must(device->CreateRenderTargetView(made.texture.Get(), nullptr, made.rtv.GetAddressOf()), "a target view");
  return made;
}

// A W x H texture of one value.
template <typename T>
Surface Filled(DXGI_FORMAT format, const T& texel) {
  return MakeSurface(W, H, format, 0, std::vector<T>(size_t{W} * H, texel).data(), sizeof(T));
}

Surface Storage(UINT width, UINT height, DXGI_FORMAT format) { return MakeSurface(width, height, format, D3D11_BIND_UNORDERED_ACCESS); }

template <typename T>
ComPtr<ID3D11Buffer> Constants(const T& data) {
  std::vector<uint8_t> bytes((sizeof(T) + 15) / 16 * 16);
  std::memcpy(bytes.data(), &data, sizeof(T));
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = bytes.data()};
  ComPtr<ID3D11Buffer> buffer;
  Must(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "constants");
  return buffer;
}

// Level `level` of the texture a view is of.
template <typename T>
std::vector<T> Read(ID3D11View* view, UINT level = 0) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  Must(resource.As(&texture), "a texture");
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Width = std::max(desc.Width >> level, 1u);
  desc.Height = std::max(desc.Height >> level, 1u);
  desc.MipLevels = 1;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "a staging texture");
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.Get(), level, nullptr);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read");
  std::vector<T> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(&texels[size_t{y} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, desc.Width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

float Half(uint16_t half) {
  const int exponent = (half >> 10) & 31;
  const float mantissa = static_cast<float>(half & 1023u);
  const float size = (exponent == 0) ? std::ldexp(mantissa, -24) : std::ldexp(mantissa + 1024.f, exponent - 25);
  return (half & 0x8000u) != 0u ? -size : size;
}

void Dispatch(ID3D11ComputeShader* shader, const std::vector<ID3D11Buffer*>& constants, const std::vector<ID3D11ShaderResourceView*>& views,
              const std::vector<ID3D11UnorderedAccessView*>& outputs, UINT width, UINT height) {
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
  context->CSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  if (!views.empty()) context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  constexpr std::array<ID3D11ShaderResourceView*, 12> NO_VIEWS = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 8> NO_UAVS = {};
  context->CSSetShaderResources(0, 12, NO_VIEWS.data());
  context->CSSetUnorderedAccessViews(0, 8, NO_UAVS.data(), nullptr);
}

// A camera and a scene (scene.cs), the view in the top left of `texture_size` textures.
struct Shot {
  std::string name;
  std::array<UINT, 2> view = {W, H};
  std::array<UINT, 2> textures = {W, H};
  uint32_t kind = 1;
  std::array<float, 3> eye = {0.f, 8.f, 0.f};
  float yaw = 0.f;    // degrees
  float pitch = 5.f;  // down
  float roughness = 0.f;
  bool water = false;
  std::array<float, 2> jitter = {};  // pixels
  float far_plane = 0.f;             // 0: none; the near one is 1
};

Matrix View(const Shot& shot) {
  const float yaw = shot.yaw * std::numbers::pi_v<float> / 180.f;
  const float pitch = shot.pitch * std::numbers::pi_v<float> / 180.f;
  const std::array<float, 3> right = {std::cos(yaw), 0.f, -std::sin(yaw)};
  const std::array<float, 3> forward = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const std::array<float, 3> up = {std::sin(yaw) * std::sin(pitch), std::cos(pitch), std::cos(yaw) * std::sin(pitch)};
  const auto away = [&shot](const std::array<float, 3>& axis) { return -(axis[0] * shot.eye[0] + axis[1] * shot.eye[1] + axis[2] * shot.eye[2]); };
  Matrix view = {};
  for (int row = 0; row < 3; ++row) view[row] = {right[row], up[row], forward[row], 0.f};
  view[3] = {away(right), away(up), away(forward), 1.f};
  return view;
}

// The projection's _m20 and _m21.
std::array<float, 2> Offset(const Shot& shot) { return {2.f * shot.jitter[0] / shot.view[0], 2.f * shot.jitter[1] / shot.view[1]}; }

// The projection's _m22: a depth is it x (1 - 1 / view z).
float DepthAtInfinity(const Shot& shot) { return (shot.far_plane > 0.f) ? (shot.far_plane / (shot.far_plane - 1.f)) : 1.f; }

struct Scene {
  Shot shot;
  Surface normal, depth, light, material, octahedral, roughness, stencil;
  ComPtr<ID3D11Buffer> camera;
};

ComPtr<ID3D11ComputeShader> scene_shader;
DXGI_FORMAT normal_format = DXGI_FORMAT_R32G32B32A32_FLOAT;  // the scenes'

Scene MakeScene(const Shot& shot) {
  context->Flush();  // the last scene's textures go
  Scene scene = {.shot = shot};
  const auto [width, height] = shot.textures;
  scene.normal = Storage(width, height, normal_format);
  scene.depth = Storage(width, height, DXGI_FORMAT_R32_FLOAT);
  scene.light = Storage(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
  scene.material = Storage(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
  scene.octahedral = Storage(width, height, DXGI_FORMAT_R32_UINT);
  scene.roughness = Storage(width, height, DXGI_FORMAT_R32G32_FLOAT);
  scene.stencil = Storage(width, height, DXGI_FORMAT_R8G8_UINT);
  const Matrix view = View(shot);
  const std::array<float, 2> offset = Offset(shot);
  struct {
    std::array<float, 4> projection = {};
    std::array<float, 2> view_size = {};
    uint32_t kind = 0;
    uint32_t cap = 0;
    std::array<float, 4> camera = {};
  } const g1 = {.kind = shot.kind};
  struct {
    Matrix to_world = {};
    std::array<float, 4> lens = {};
    std::array<uint32_t, 2> size = {};
    float roughness = 0.f;
    uint32_t water = 0;
    float depth_at_infinity = 1.f;
  } own = {.lens = {SCALE_X, SCALE_Y, offset[0], offset[1]}, .size = shot.view, .roughness = shot.roughness, .water = shot.water ? 1u : 0u, .depth_at_infinity = DepthAtInfinity(shot)};
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 3; ++column) own.to_world[row][column] = view[column][row];
  }
  own.to_world[3] = {shot.eye[0], shot.eye[1], shot.eye[2], 1.f};
  Dispatch(scene_shader.Get(), {Constants(g1).Get(), Constants(own).Get()}, {},
           {scene.normal.uav.Get(), scene.depth.uav.Get(), scene.light.uav.Get(), scene.material.uav.Get(), scene.octahedral.uav.Get(),
            scene.roughness.uav.Get(), scene.stencil.uav.Get()},
           width, height);

  // The game's camera constants: what these passes read of them.
  std::array<float, 144> camera = {};
  const auto put = [&camera](size_t at, const Matrix& matrix) {
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) camera[at * 4 + column * 4 + row] = matrix[row][column];
    }
  };
  const Matrix projection = {{{SCALE_X, 0.f, 0.f, 0.f}, {0.f, SCALE_Y, 0.f, 0.f}, {offset[0], offset[1], own.depth_at_infinity, 1.f}, {0.f, 0.f, -own.depth_at_infinity, 0.f}}};
  const Matrix inverse_projection = {{{1.f / SCALE_X, 0.f, 0.f, 0.f}, {0.f, 1.f / SCALE_Y, 0.f, 0.f}, {0.f, 0.f, 0.f, -1.f / own.depth_at_infinity}, {-offset[0] / SCALE_X, -offset[1] / SCALE_Y, 1.f, 1.f}}};
  const auto multiply = [](const Matrix& a, const Matrix& b) {
    Matrix product = {};
    for (int row = 0; row < 4; ++row) {
      for (int column = 0; column < 4; ++column) {
        for (int k = 0; k < 4; ++k) product[row][column] += a[row][k] * b[k][column];
      }
    }
    return product;
  };
  std::ranges::copy(shot.eye, camera.begin());
  put(1, view);
  put(5, projection);
  put(9, multiply(view, projection));
  put(13, own.to_world);
  put(17, inverse_projection);
  put(21, multiply(inverse_projection, own.to_world));
  camera[100] = 1.f;
  camera[101] = (shot.far_plane > 0.f) ? shot.far_plane : 13000.f;
  const auto size = [&camera](size_t at, UINT across, UINT down) {
    camera[at] = static_cast<float>(across);
    camera[at + 1] = static_cast<float>(down);
    camera[at + 2] = 1.f / across;
    camera[at + 3] = 1.f / down;
  };
  size(108, width, height);
  size(116, shot.view[0], shot.view[1]);
  scene.camera = Constants(camera);
  return scene;
}

ComPtr<ID3D11VertexShader> triangle;
ComPtr<ID3D11SamplerState> point_clamp;
ComPtr<ID3D11SamplerState> linear_clamp;
ComPtr<ID3D11ShaderResourceView> white;
ComPtr<ID3D11ShaderResourceView> cube;
ComPtr<ID3D11Buffer> injected;
// What a test changes of the pass's inputs, for a while: the sun on the map (0: the map is black), the game's ambient occlusion (null: 1), its
// sampler of the cube (null: linear), our shader of the pass, more bindings before the draw; its reflectance (null: 1).
std::array<float, 3> sun = {};
std::array<float, 3> deep_sea = {1.f, 1.f, 1.f};  // what stands for the map's plain white: the light of a white floor, but in S13
ComPtr<ID3D11ShaderResourceView> game_occlusion;
ComPtr<ID3D11ShaderResourceView> rays_occlusion;  // what ao_readers.hpp puts in its place for the draw alone; null: nothing
bool held_too_early = false;                      // planted: the blurs get the view of before that
ComPtr<ID3D11SamplerState> sky_sampler;
ComPtr<ID3D11PixelShader> planted_pass;
std::function<void()> before_draw;
ComPtr<ID3D11ShaderResourceView> game_colour;

// The sky the passes read of the game's cube (sky_filter.hpp), until the next one or the method's end.
ID3D11ShaderResourceView* Filtered(ID3D11ShaderResourceView* of) { return twattila::sky_filter::Ready(context.Get(), device.Get(), of, linear_clamp.Get()); }

void MakeShared() {
  constexpr char SOURCE[] = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }";
  ComPtr<ID3DBlob> code;
  Must(D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, code.GetAddressOf(), nullptr), "the triangle");
  Must(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, triangle.GetAddressOf()), "the triangle");
  D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                             .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  Must(device->CreateSamplerState(&desc, point_clamp.GetAddressOf()), "a sampler");
  desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  Must(device->CreateSamplerState(&desc, linear_clamp.GetAddressOf()), "a sampler");
  constexpr uint32_t WHITE = 0xFFFFFFFFu;
  white = MakeSurface(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, &WHITE, 4).srv;
  constexpr std::array<float, 4> SKY = {0.4f, 0.6f, 0.9f, 1.f};
  const D3D11_TEXTURE2D_DESC cube_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                          .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {};
  faces.fill({.pSysMem = SKY.data(), .SysMemPitch = 16});
  ComPtr<ID3D11Texture2D> texture;
  Must(device->CreateTexture2D(&cube_desc, faces.data(), texture.GetAddressOf()), "the cube");
  Must(device->CreateShaderResourceView(texture.Get(), nullptr, cube.GetAddressOf()), "the cube's view");
  ShaderInjectData data = {};
  data.ssr_hierarchical = 1.f;
  data.units_per_metre = 1.f;
  data.ssr_quality = 1.f;
  data.effects_share = 1.f;
  data.reflection_occlusion = 1.f;
  injected = Constants(data);
  scene_shader = Compute(Compile("test/tw_ssr_nvidia/scene.cs_5_0.hlsl", "cs_5_0"));
}

// The game's two reflection targets for a scene.
struct Pass {
  Surface reflection, parameters;
  ComPtr<ID3D11Buffer> constants;
  std::array<UINT, 2> view = {};
};

Pass MakePass(const Scene& scene, bool half_size) {
  Pass pass;
  const auto [width, height] = scene.shot.textures;
  const UINT by = half_size ? 2 : 1;
  pass.reflection = MakeSurface(width / by, height / by, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
  pass.parameters = MakeSurface(width / by, height / by, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET);
  pass.view = {scene.shot.view[0] / by, scene.shot.view[1] / by};  // rounded down, as the game's viewport is (anti_aliasing.hpp ScaledLength)
  // The recorded frame's b2 (as test/tw_water_guides).
  pass.constants = Constants(std::array<float, 24>{0.f, 1.f, 20.f, 0.f, 0.4f, 1.f, 0.9f, 1.f, 0.1f, 0.996f, 0.99f, 0.f,
                                                   2.f, 5.f, 0.06f, 0.f, 0.5f, 0.5f, 28672.f, -28672.f, half_size ? 0.5f : 1.f, 0.f, 0.f, 0.f});
  return pass;
}

void BindTriangle(std::array<UINT, 2> view) {
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(view[0]), .Height = static_cast<float>(view[1]), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(triangle.Get(), nullptr, 0);
}

void BindReflectionPass(const Scene& scene, const Pass& pass) {
  // No rays: rt_core.hpp BindReflections takes the last draw's flags off b10 before every draw.
  constexpr ID3D11Buffer* NO_FLAGS = nullptr;
  context->PSSetConstantBuffers(nv::internal::FLAGS_SLOT, 1, &NO_FLAGS);
  const std::array<ID3D11RenderTargetView*, 2> targets = {pass.reflection.rtv.Get(), pass.parameters.rtv.Get()};
  context->OMSetRenderTargets(2, targets.data(), nullptr);
  BindTriangle(pass.view);
  const std::array<ID3D11ShaderResourceView*, 10> views = {
      scene.normal.srv.Get(), (game_colour ? game_colour : white).Get(), scene.material.srv.Get(), scene.depth.srv.Get(), cube.Get(),
      white.Get(), scene.light.srv.Get(), (game_occlusion ? game_occlusion : white).Get(), scene.stencil.srv.Get(), white.Get()};
  context->PSSetShaderResources(0, 10, views.data());
  std::array<float, 48> lights = {0.f, 0.f, -1.f, 0.f, sun[0], sun[1], sun[2]};
  std::ranges::copy(deep_sea, lights.begin() + 32);
  const ComPtr<ID3D11Buffer> lighting = Constants(lights);
  const std::array<ID3D11Buffer*, 3> buffers = {scene.camera.Get(), lighting.Get(), pass.constants.Get()};
  context->PSSetConstantBuffers(0, 3, buffers.data());
  context->PSSetConstantBuffers(13, 1, injected.GetAddressOf());
  std::array<ID3D11SamplerState*, 8> samplers = {};
  for (UINT slot = 0; slot < 8; ++slot) samplers[slot] = ((slot >= 2 && slot <= 5) ? point_clamp : linear_clamp).Get();
  if (sky_sampler) samplers[0] = sky_sampler.Get();
  context->PSSetSamplers(0, 8, samplers.data());
  if (before_draw) before_draw();
}

void Unbind() {
  constexpr std::array<ID3D11ShaderResourceView*, 56> NONE = {};
  context->PSSetShaderResources(0, 56, NONE.data());
  context->OMSetRenderTargets(0, nullptr, nullptr);
}

void SetRenderSize(const Shot& shot) {
  history::render_width.store(shot.view[0]);
  history::render_height.store(shot.view[1]);
}

// One frame's reflection pass through the hooks. True: the row's method drew.
bool DrawReflections(const Scene& scene, const Pass& pass, bool half_size, ID3D11UnorderedAccessView* distance = nullptr,
                     ID3D11ShaderResourceView* guide = nullptr) {
  static const auto FULL = Pixel(__0x47D75349.data(), __0x47D75349.size());
  static const auto HALF = Pixel(__0x66006BEA.data(), __0x66006BEA.size());
  SetRenderSize(scene.shot);
  BindReflectionPass(scene, pass);
  context->PSSetShader((planted_pass ? planted_pass : (half_size ? HALF : FULL)).Get(), nullptr, 0);
  const bool ours = nv::OnReflectionDraw(&commands, distance != nullptr);
  auto* const games = (game_occlusion ? game_occlusion : white).Get();
  if (rays_occlusion) context->PSSetShaderResources(7, 1, rays_occlusion.GetAddressOf());
  context->Draw(3, 0);
  nv::OnReflectionDrawn(&commands, distance, guide, false);
  if (rays_occlusion) context->PSSetShaderResources(7, 1, &games);
  if (held_too_early) nv::internal::runtime.occlusion_views[1] = games;
  return ours;
}

nv::Method method = nv::Method::NVIDIA;  // the test's
twattila::ssr_amd::Settings amd_settings;
bool nvidia_shine = false;  // Shine on Rough Surfaces at NVIDIA

void NewFrame() { nv::Update(method, 1.f, amd_settings, nvidia_shine); }

void Off() { nv::Update(nv::Method::GAME, 1.f); }

// ReShade's event to all that asked for it. True: one of them keeps the game's call back.
template <reshade::addon_event EVENT, typename... Arguments>
bool Fire(Arguments&&... arguments) {
  bool stopped = false;
  const auto [first, last] = events.equal_range(EVENT);
  for (auto asked = first; asked != last; ++asked) {
    stopped = reinterpret_cast<typename reshade::addon_event_traits<EVENT>::decl>(asked->second)(arguments...) || stopped;
  }
  return stopped;
}

// What command_action gives a blur's callback.
struct BlurContext {
  reshade::api::command_list* cmd_list = nullptr;
  uint32_t matched_shader_hash = 0;
};

ULONG References(IUnknown* object) {
  object->AddRef();
  return object->Release();
}

// GPU milliseconds of `work`, the median of 21.
double Milliseconds(const std::function<void()>& work) {
  std::vector<double> times;
  for (int turn = 0; turn < 24; ++turn) {
    std::array<ComPtr<ID3D11Query>, 3> queries;
    for (size_t index = 0; index < queries.size(); ++index) {
      const D3D11_QUERY_DESC desc = {.Query = (index == 0) ? D3D11_QUERY_TIMESTAMP_DISJOINT : D3D11_QUERY_TIMESTAMP};
      Must(device->CreateQuery(&desc, queries[index].GetAddressOf()), "a query");
    }
    context->Begin(queries[0].Get());
    context->End(queries[1].Get());
    work();
    context->End(queries[2].Get());
    context->End(queries[0].Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    std::array<UINT64, 2> ticks = {};
    while (context->GetData(queries[0].Get(), &clock, sizeof(clock), 0) != S_OK) Sleep(0);
    for (size_t index = 0; index < 2; ++index) {
      while (context->GetData(queries[index + 1].Get(), &ticks[index], sizeof(UINT64), 0) != S_OK) Sleep(0);
    }
    if (turn >= 3 && !clock.Disjoint) times.push_back(1000. * static_cast<double>(ticks[1] - ticks[0]) / static_cast<double>(clock.Frequency));
  }
  std::ranges::sort(times);
  return times.empty() ? 0. : times[times.size() / 2];
}

}  // namespace
