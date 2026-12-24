// R-2815 S1: NVIDIA's screen-space reflections in Attila (ssr_nvidia.hpp and its shaders), on the graphics card at 3840 x
// 2160, by the add-on's own host code (its hooks around this build's ssr01 / ssr00 and the game's blurs, called as
// addon.cpp and command_action call them). NVIDIA's own march and blur (RTXPT's intro sample, reference.py) are the truth
// of ours. Bars, written before the first run:
// P0 the pyramid: every level the largest of 2 x 2 of the level before, on the processor, bit for bit; 3840 x 2160,
//    1921 x 1079, 3840 x 1600.
// P1 the march against hers (both start off the surface, as her sample's other bounces), over the same pyramid, normals and light: another hit pixel (or one shows something, the other
//    not) on at most 0.1 % of all pixels and 0.3 % of those either shows something on; of the rest, confidence within 2e-3 on
//    99 % of the shown and 99.9 % of all, weight within 1e-3 of its size on 99 % of the shown. Where hers against hers compiled
//    without the optimizer is itself off on more (rounding alone, x 50, of far hits' 1 / depth): 1.1 x that share, and the 99 % for
//    the hits less than 30 times as far away as their ray's start. Three cameras, full and half
//    size, roughness 0 / 0.1 / 0.4 / 0.8, four frames; a turned camera; water; waves (P8's). A cell under 1 % shown is void.
// P1j the same with DLSS's jitter in the projection (hers with it in her two projection lines); and a mirror floor before a
//    wall: the hit within 1 pixel of the exact reflection for 99.9 % of what meets the wall.
// P2 the chain against her blur, level by level on its own input: within 1e-4 of its size (at least 1), light x 1 and x 64;
//    the host's own chain the same within its format (2e-3).
// P3 the second blur, full and half size, 100 % and 67 %, no ray tracing objects: over a chain whose levels are numbered and
//    ramped, 16 roughnesses (1 - the gloss as its texture stores it: R-3030) and water: the level roughness x last (half size:
//    one less, at least 0) within 0.02, the ramp
//    within half a texel of 1 / width of its level, the factor the pass's own without its occlusion within 1 %; with no
//    confidence both blurs byte for byte the game's shaders; half size: what the pass leaves out (the sky) as without the chain.
// P5 20 switches on and off, a new size, the device's end: no reference of ours left on the device; a chain that can not be
//    made: the game's march, one log line, no try again until the row is switched. The game's bindings as they were.
// P6 Ray Reconstruction's distance: within 0.5 % of the true length on 99 % of the hits 20 to 60 m away, whatever its roughness
//    guide (over 10000 of them from 0.25 on); 65504 where the confidence is under 0.01. What the pass does not draw (here the
//    sky, given a guide of either kind): 65504 under 0.25, 0 from there on. Full and half size. Water: the same with the bed's
//    guide (1) under it.
// P8 no false hit beside the start: flat water to 600 m with waves in its normal: at most 1 % of its rays end within 2 pixels.
// P9 the shine at a hit, in closed form: the light with it less the light without = the cube's colour x the pass's factor x the
//    specular colour within 1e-3 of its size on 99.9 %; the same bits without it where the stencil is 3.
// Must fail, each printed as "arm": P1 the ray's depth at the cell's near edge; P3 the pass's occlusion on the reflection, the
// gloss as the G-buffer holds it for the stored one (roughness 1 - w);
// P6 the march's lengths left out from 0.25 on, 65504 without a ray at every roughness; P8 the start on the surface (over 20 %);
// P9 the specular colour left out.
// tests.exe <repo root> <reference.py's out folder> <the game's .cso folder> [time]
// time: no bar; the GPU time of the three passes and their shares (a report, beside whatever else runs).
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
#include <numbers>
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
}

extern "C" __declspec(dllexport) const char* const NAME = "NVIDIA screen-space reflections test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  ++log_lines;
  std::printf("  log: %s\n", message);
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
mock::Device mock_device;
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

// A shader of this tree, compiled here; `change`: text found exactly once and what stands there instead.
ComPtr<ID3DBlob> Compile(const std::string& path, const char* profile, const std::vector<std::pair<std::string, std::string>>& change = {}) {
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
  tw_ssr_test::RelativeInclude include(std::filesystem::path(repo_root + "/" + path).parent_path());
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT result = D3DCompile(text.data(), text.size(), path.c_str(), nullptr, &include, "main", profile,
                                    D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0,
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
  constexpr std::array<ID3D11ShaderResourceView*, 8> NO_VIEWS = {};
  constexpr std::array<ID3D11UnorderedAccessView*, 8> NO_UAVS = {};
  context->CSSetShaderResources(0, 8, NO_VIEWS.data());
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

struct Scene {
  Shot shot;
  Surface normal, depth, light, material, octahedral, roughness, stencil;
  ComPtr<ID3D11Buffer> camera;
};

ComPtr<ID3D11ComputeShader> scene_shader;

Scene MakeScene(const Shot& shot) {
  context->Flush();  // the last scene's textures go
  Scene scene = {.shot = shot};
  const auto [width, height] = shot.textures;
  scene.normal = Storage(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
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
  } own = {.lens = {SCALE_X, SCALE_Y, offset[0], offset[1]}, .size = shot.view, .roughness = shot.roughness, .water = shot.water ? 1u : 0u};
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
  const Matrix projection = {{{SCALE_X, 0.f, 0.f, 0.f}, {0.f, SCALE_Y, 0.f, 0.f}, {offset[0], offset[1], 1.f, 1.f}, {0.f, 0.f, -1.f, 0.f}}};
  const Matrix inverse_projection = {{{1.f / SCALE_X, 0.f, 0.f, 0.f}, {0.f, 1.f / SCALE_Y, 0.f, 0.f}, {0.f, 0.f, 0.f, -1.f}, {-offset[0] / SCALE_X, -offset[1] / SCALE_Y, 1.f, 1.f}}};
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
  camera[101] = 13000.f;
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
  pass.view = {(scene.shot.view[0] + by - 1) / by, (scene.shot.view[1] + by - 1) / by};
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
  const std::array<ID3D11RenderTargetView*, 2> targets = {pass.reflection.rtv.Get(), pass.parameters.rtv.Get()};
  context->OMSetRenderTargets(2, targets.data(), nullptr);
  BindTriangle(pass.view);
  const std::array<ID3D11ShaderResourceView*, 10> views = {
      scene.normal.srv.Get(), white.Get(), scene.material.srv.Get(), scene.depth.srv.Get(), cube.Get(),
      white.Get(), scene.light.srv.Get(), white.Get(), scene.stencil.srv.Get(), white.Get()};
  context->PSSetShaderResources(0, 10, views.data());
  const ComPtr<ID3D11Buffer> lighting = Constants(std::array<float, 48>{0.f, 0.f, -1.f});
  const std::array<ID3D11Buffer*, 3> buffers = {scene.camera.Get(), lighting.Get(), pass.constants.Get()};
  context->PSSetConstantBuffers(0, 3, buffers.data());
  context->PSSetConstantBuffers(13, 1, injected.GetAddressOf());
  std::array<ID3D11SamplerState*, 8> samplers = {};
  for (UINT slot = 0; slot < 8; ++slot) samplers[slot] = ((slot >= 2 && slot <= 5) ? point_clamp : linear_clamp).Get();
  context->PSSetSamplers(0, 8, samplers.data());
}

void Unbind() {
  constexpr std::array<ID3D11ShaderResourceView*, 52> NONE = {};
  context->PSSetShaderResources(0, 52, NONE.data());
  context->OMSetRenderTargets(0, nullptr, nullptr);
}

void SetRenderSize(const Shot& shot) {
  history::render_width.store(shot.view[0]);
  history::render_height.store(shot.view[1]);
}

// One frame's reflection pass through the hooks. True: NVIDIA's.
bool DrawReflections(const Scene& scene, const Pass& pass, bool half_size, ID3D11UnorderedAccessView* distance = nullptr,
                     ID3D11ShaderResourceView* guide = nullptr) {
  static const auto FULL = Pixel(__0x47D75349.data(), __0x47D75349.size());
  static const auto HALF = Pixel(__0x66006BEA.data(), __0x66006BEA.size());
  SetRenderSize(scene.shot);
  BindReflectionPass(scene, pass);
  context->PSSetShader((half_size ? HALF : FULL).Get(), nullptr, 0);
  const bool ours = nv::OnReflectionDraw(&commands, distance != nullptr);
  context->Draw(3, 0);
  nv::OnReflectionDrawn(&commands, distance, guide, false);
  return ours;
}

// What the march adds the environment at a hit from: the pass's reflectance (in w), cube, map and stencil, its b1 and b2. Null: none
// added (no stencil), as the cells that read the hit's pixel out of the light need it.
struct Shine {
  ID3D11ShaderResourceView* colour = nullptr;
  ID3D11ShaderResourceView* environment = nullptr;
  ID3D11ShaderResourceView* terrain = nullptr;
  ID3D11ShaderResourceView* stencil = nullptr;
  ID3D11Buffer* lighting = nullptr;
  ID3D11Buffer* parameters = nullptr;
};

// The add-on's march shader alone, into 32-bit textures; `shader`: ours or a changed one.
void March(const Scene& scene, ID3D11ComputeShader* shader, bool half_size, uint32_t frame, const Surface& light, const Surface& length,
           const Shine& shine = {}) {
  const auto view = scene.shot.view;
  const UINT by = half_size ? 2 : 1;
  const nv::internal::MarchSettings settings = {.view_size = view, .chain_size = {(view[0] + by - 1) / by, (view[1] + by - 1) / by},
                                                .buffers_scale = 1.f / by, .frame = frame, .steps = 512, .top_level = 11};
  context->CSSetSamplers(0, 1, linear_clamp.GetAddressOf());
  Dispatch(shader, {scene.camera.Get(), Constants(settings).Get(), shine.lighting, shine.parameters},
           {scene.normal.srv.Get(), nv::internal::runtime.objects.pyramid.view.Get(), scene.light.srv.Get(), scene.material.srv.Get(),
            shine.colour, shine.environment, shine.terrain, shine.stencil},
           {light.uav.Get(), length.uav.Get()}, settings.chain_size[0], settings.chain_size[1]);
}

// NVIDIA's own (reference.py), over the same pyramid.
void HerMarch(const Scene& scene, ID3D11ComputeShader* shader, uint32_t frame, const Surface& light) {
  const Matrix view = View(scene.shot);
  const auto offset = Offset(scene.shot);
  struct {
    std::array<std::array<float, 4>, 3> view_rows = {};
    std::array<float, 4> projection = {};
    std::array<float, 4> screen = {};
    std::array<uint32_t, 4> march = {};
    uint32_t frame = 0;
  } push = {.projection = {1.f / SCALE_X, 1.f / SCALE_Y, 1.f, offset[0]},
            .screen = {static_cast<float>(scene.shot.view[0]), static_cast<float>(scene.shot.view[1]), 0.f, offset[1]},
            .march = {512u, 0u, 0u, 11u},
            .frame = frame};
  const std::array<float, 3> diagonal = {SCALE_X, SCALE_Y, 0.f};
  for (int row = 0; row < 3; ++row) push.view_rows[row] = {view[row][0], view[row][1], view[row][2], diagonal[row]};
  const std::array<ID3D11SamplerState*, 2> samplers = {linear_clamp.Get(), point_clamp.Get()};
  context->CSSetSamplers(0, 2, samplers.data());
  const auto& pyramid = nv::internal::runtime.objects.pyramid;
  Dispatch(shader, {Constants(push).Get()},
           {pyramid.view.Get(), pyramid.level_views[0].Get(), scene.octahedral.srv.Get(), scene.roughness.srv.Get(), scene.light.srv.Get()},
           {light.uav.Get()}, scene.shot.view[0], scene.shot.view[1]);
}

constexpr char MARCH[] = "src/games/twattila/ssr_nvidia.cs_5_0.hlsl";

enum Count { ALL, SHOWN, OTHER, CONFIDENCE, WEIGHT, SURFACE, SURE, CONFIDENCE_NEAR, COUNTS };

std::array<uint32_t, COUNTS> Compare(const Scene& scene, const Surface& ours, const Surface& hers, bool half_size) {
  static const auto SHADER = Compute(Compile("test/tw_ssr_nvidia/compare.cs_5_0.hlsl", "cs_5_0"));
  const auto view = scene.shot.view;
  const UINT by = half_size ? 2 : 1;
  struct {
    std::array<uint32_t, 2> view = {};
    std::array<uint32_t, 2> texels = {};
    float scale = 1.f;
  } const settings = {.view = view, .texels = {(view[0] + by - 1) / by, (view[1] + by - 1) / by}, .scale = 1.f / by};
  D3D11_BUFFER_DESC desc = {.ByteWidth = COUNTS * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  std::array<uint32_t, COUNTS> counts = {};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = counts.data()};
  ComPtr<ID3D11Buffer> buffer;
  Must(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "the counts");
  const D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                     .Buffer = {.NumElements = COUNTS, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  ComPtr<ID3D11UnorderedAccessView> uav;
  Must(device->CreateUnorderedAccessView(buffer.Get(), &uav_desc, uav.GetAddressOf()), "the counts' view");
  Dispatch(SHADER.Get(), {Constants(settings).Get()}, {ours.srv.Get(), hers.srv.Get(), scene.depth.srv.Get()}, {uav.Get()}, settings.texels[0], settings.texels[1]);
  desc = {.ByteWidth = COUNTS * 4, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  Must(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()), "a staging buffer");
  context->CopyResource(staging.Get(), buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the counts");
  std::memcpy(counts.data(), mapped.pData, sizeof(counts));
  context->Unmap(staging.Get(), 0);
  return counts;
}

// `confidence_off`: the most of the shown whose confidence may be off.
bool JudgeMarch(const std::array<uint32_t, COUNTS>& counts, bool must_fail, const std::string& name, double confidence_off = 0.01) {
  const double all = counts[ALL];
  const double shown = std::max(counts[SHOWN], 1u);
  const std::string text = std::format("{}: {:.1f} % shown; another hit {:.4f} % of all, {:.4f} % of the shown; confidence off {:.4f} % (at most {:.4f} %; hits near enough {:.4f} %), weight off {:.4f} %", name,
                                       100. * counts[SHOWN] / all, 100. * counts[OTHER] / all, 100. * counts[OTHER] / shown,
                                       100. * counts[CONFIDENCE] / shown, 100. * confidence_off, 100. * counts[CONFIDENCE_NEAR] / shown,
                                       100. * counts[WEIGHT] / shown);
  if (counts[SHOWN] < 0.01 * all) {
    std::printf("VOID %s\n", text.c_str());
    ++failures;
    return false;
  }
  return Bar(counts[OTHER] <= 0.001 * all && counts[OTHER] <= 0.003 * shown && counts[CONFIDENCE] <= confidence_off * shown
                 && counts[CONFIDENCE_NEAR] <= 0.01 * shown && counts[CONFIDENCE] <= 0.001 * all
                 && counts[WEIGHT] <= 0.01 * shown,
             must_fail, text);
}

void NewFrame() { nv::Update(true, 1.f); }

void TestPyramid() {
  for (const std::array<UINT, 2> size : {std::array<UINT, 2>{W, H}, {1921, 1079}, {3840, 1600}}) {
    const Scene scene = MakeScene({.name = "pyramid", .view = size, .textures = size});
    const Pass pass = MakePass(scene, false);
    NewFrame();
    if (!DrawReflections(scene, pass, false)) {
      Bar(false, false, "P0 the hook made nothing");
      return;
    }
    const auto& pyramid = nv::internal::runtime.objects.pyramid;
    const auto depth = Read<float>(scene.depth.srv.Get());
    std::vector<float> before(depth.size());
    std::ranges::transform(depth, before.begin(), [](float value) { return value < 1.f ? 1.f - value : 0.f; });
    size_t different = 0;
    size_t texels = 0;
    size_t surfaces = 0;
    std::array<UINT, 2> before_size = size;
    for (UINT level = 0; level < pyramid.level_views.size(); ++level) {
      const std::array<UINT, 2> level_size = {std::max(size[0] >> level, 1u), std::max(size[1] >> level, 1u)};
      std::vector<float> expected(size_t{level_size[0]} * level_size[1]);
      if (level == 0) {
        expected = before;
        surfaces = static_cast<size_t>(std::ranges::count_if(before, [](float value) { return value > 0.f; }));
      } else {
        for (UINT y = 0; y < level_size[1]; ++y) {
          for (UINT x = 0; x < level_size[0]; ++x) {
            float nearest = 0.f;
            for (UINT k = 0; k < 4; ++k) {
              const UINT from_x = x * 2 + (k & 1);
              const UINT from_y = y * 2 + (k >> 1);
              if (from_x < before_size[0] && from_y < before_size[1]) nearest = std::max(nearest, before[size_t{from_y} * before_size[0] + from_x]);
            }
            expected[size_t{y} * level_size[0] + x] = nearest;
          }
        }
      }
      const auto made = Read<float>(pyramid.view.Get(), level);
      for (size_t index = 0; index < expected.size(); ++index) different += (std::bit_cast<uint32_t>(made[index]) != std::bit_cast<uint32_t>(expected[index])) ? 1 : 0;
      texels += expected.size();
      before = std::move(expected);
      before_size = level_size;
    }
    Bar(different == 0 && surfaces != 0 && before_size == std::array<UINT, 2>{1, 1}, false,
        std::format("P0 pyramid {} x {}, {} levels: {} of {} texels differ", size[0], size[1], pyramid.level_views.size(), different, texels));
  }
}

void TestMarch() {
  const auto ours = Compute(__ssr_nvidia.data(), __ssr_nvidia.size());
  const auto near_edge = Compute(Compile("src/games/twattila/ssr_nvidia.cs_5_0.hlsl", "cs_5_0", {{"cell_end / line_length", "way / line_length"}}));
  const auto load = [](const char* name) {
    const auto code = ReadFile(reference_folder + "/" + name);
    return Compute(code.data(), code.size());
  };
  const auto hers = load("hers.cso");
  const auto hers_jitter = load("hers_jitter.cso");
  const auto hers_strict = load("hers_strict.cso");
  const Surface our_light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface her_light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface strict_light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, H, DXGI_FORMAT_R32G32_FLOAT);
  std::vector<Shot> shots;
  for (const float roughness : {0.f, 0.1f, 0.4f, 0.8f}) {
    shots.push_back({.name = "eye 1.5 m", .eye = {0.f, 1.5f, 0.f}, .pitch = 4.f, .roughness = roughness});
    shots.push_back({.name = "eye 8 m", .eye = {0.f, 8.f, 0.f}, .pitch = 5.f, .roughness = roughness});
    shots.push_back({.name = "eye 20 m", .eye = {0.f, 20.f, 0.f}, .pitch = 10.f, .roughness = roughness});
  }
  shots.push_back({.name = "eye 8 m, turned 30 degrees", .eye = {-40.f, 8.f, 0.f}, .yaw = 30.f, .roughness = 0.1f});
  shots.push_back({.name = "eye 8 m, water", .roughness = 0.6f, .water = true});
  shots.push_back({.name = "eye 8 m, jitter", .roughness = 0.1f, .jitter = {0.4f, -0.3f}});
  shots.push_back({.name = "eye 8 m, jitter", .roughness = 0.4f, .jitter = {0.4f, -0.3f}});
  shots.push_back({.name = "waves", .kind = 3, .eye = {0.f, 10.f, 0.f}, .roughness = 0.6f, .water = true});
  for (const Shot& shot : shots) {
    const Scene scene = MakeScene(shot);
    NewFrame();
    DrawReflections(scene, MakePass(scene, false), false);  // the pyramid
    const bool jittered = shot.jitter != std::array<float, 2>{};
    std::array<std::array<uint32_t, COUNTS>, 2> sums = {};
    std::array<uint32_t, COUNTS> strict = {};  // hers against hers without the optimizer
    for (uint32_t frame = 0; frame < 4; ++frame) {
      HerMarch(scene, (jittered ? hers_jitter : hers).Get(), frame, her_light);
      if (!jittered) {
        HerMarch(scene, hers_strict.Get(), frame, strict_light);
        const auto counts = Compare(scene, strict_light, her_light, false);
        for (size_t index = 0; index < COUNTS; ++index) strict[index] += counts[index];
      }
      for (const bool half_size : {false, true}) {
        March(scene, ours.Get(), half_size, frame, our_light, length);
        const auto counts = Compare(scene, our_light, her_light, half_size);
        for (size_t index = 0; index < COUNTS; ++index) sums[half_size ? 1 : 0][index] += counts[index];
      }
    }
    for (const bool half_size : {false, true}) {
      JudgeMarch(sums[half_size ? 1 : 0], false,
                 std::format("{} {}, roughness {:.1f}, {} size, 4 frames", jittered ? "P1j" : "P1", shot.name, shot.roughness, half_size ? "half" : "full"),
                 std::max(0.01, 1.1 * strict[CONFIDENCE] / std::max(strict[SHOWN], 1u)));
    }
    if ((shot.kind == 3 || shot.name == "eye 1.5 m") && shot.roughness >= 0.4f) {
      // Reports: what one float step of the ray's start on the screen alone moves, ours against ours; hers against hers with
      // that and one of its depth, and against her march compiled without the optimizer.
      const auto aside = Compute(Compile(MARCH, "cs_5_0", {{"const float2 start_uv = ScreenPlace(start);", "const float2 start_uv = ScreenPlace(start) + 6e-8f;"}}));
      std::array<uint32_t, COUNTS> sum = {};
      for (uint32_t frame = 0; frame < 4; ++frame) {
        March(scene, ours.Get(), false, frame, our_light, length);
        March(scene, aside.Get(), false, frame, her_light, length);
        const auto counts = Compare(scene, our_light, her_light, false);
        for (size_t index = 0; index < COUNTS; ++index) sum[index] += counts[index];
      }
      std::printf("REPORT P1 %s, roughness %.1f, ours against ours with the start one float step aside: another hit %.4f %% of the shown, confidence off %.4f %%\n",
                  shot.name.c_str(), shot.roughness, 100. * sum[OTHER] / std::max(sum[SHOWN], 1u), 100. * sum[CONFIDENCE] / std::max(sum[SHOWN], 1u));
      for (const char* arm : {"hers_aside", "hers_strict"}) {
        const auto other = load((std::string(arm) + ".cso").c_str());
        sum = {};
        for (uint32_t frame = 0; frame < 4; ++frame) {
          HerMarch(scene, hers.Get(), frame, her_light);
          HerMarch(scene, other.Get(), frame, our_light);
          const auto counts = Compare(scene, our_light, her_light, false);
          for (size_t index = 0; index < COUNTS; ++index) sum[index] += counts[index];
        }
        std::printf("REPORT P1 %s, roughness %.1f, hers against %s: another hit %.4f %% of the shown, confidence off %.4f %%\n", shot.name.c_str(), shot.roughness,
                    arm, 100. * sum[OTHER] / std::max(sum[SHOWN], 1u), 100. * sum[CONFIDENCE] / std::max(sum[SHOWN], 1u));
      }
    }
    if (shot.name == "eye 8 m" && shot.roughness == 0.1f) {
      March(scene, near_edge.Get(), false, 3, our_light, length);
      JudgeMarch(Compare(scene, our_light, her_light, false), true, "P1 the ray's depth at the cell's near edge");
    }
  }

  // The mirror floor (y 0) before the wall (z 60): the exact reflection on the screen.
  const Shot shot = {.name = "mirror", .kind = 2, .eye = {0.f, 10.f, 0.f}, .pitch = 5.f, .roughness = 0.1f, .jitter = {0.4f, -0.3f}};
  const Scene scene = MakeScene(shot);
  NewFrame();
  DrawReflections(scene, MakePass(scene, false), false);
  const auto mirror = Compute(Compile("src/games/twattila/ssr_nvidia.cs_5_0.hlsl", "cs_5_0",
                                      {{"HalfVector(to_eye, normal, max(roughness * roughness, 1e-3f), random)", "normal"}}));
  March(scene, mirror.Get(), false, 0, our_light, length);
  const auto light = Read<std::array<float, 4>>(our_light.srv.Get());
  const auto depth = Read<float>(scene.depth.srv.Get());
  const Matrix view = View(shot);
  const auto offset = Offset(shot);
  size_t meets = 0;
  size_t found = 0;
  size_t near_enough = 0;
  double worst = 0.;
  for (UINT y = 0; y < H; ++y) {
    for (UINT x = 0; x < W; ++x) {
      const size_t index = size_t{y} * W + x;
      if (depth[index] >= 1.f) continue;
      // The view ray, its floor point and the wall's point the mirrored ray meets.
      const std::array<double, 3> along = {((x + 0.5) / W * 2. - 1. - offset[0]) / SCALE_X, (1. - (y + 0.5) / H * 2. - offset[1]) / SCALE_Y, 1.};
      std::array<double, 3> direction = {};
      for (int k = 0; k < 3; ++k) direction[k] = along[0] * view[k][0] + along[1] * view[k][1] + along[2] * view[k][2];
      if (direction[1] >= 0.) continue;
      const double way = -10. / direction[1];
      const double lift = 0.001 * way * std::hypot(direction[0], direction[1], direction[2]);  // the ray's start off the floor
      const double floor_z = way * direction[2];
      if (floor_z >= 60.) continue;
      const double further = (60. - floor_z) / direction[2];
      const std::array<double, 3> hit = {(way + further) * direction[0], lift - further * direction[1] - 10., 60.};  // from the eye
      if (hit[1] + 10. > 40.) continue;
      std::array<double, 3> seen = {};
      for (int k = 0; k < 3; ++k) seen[k] = hit[0] * view[0][k] + hit[1] * view[1][k] + hit[2] * view[2][k];
      const double hit_x = ((seen[0] * SCALE_X / seen[2] + offset[0]) * 0.5 + 0.5) * W;
      const double hit_y = (0.5 - (seen[1] * SCALE_Y / seen[2] + offset[1]) * 0.5) * H;
      if (seen[2] <= 0. || hit_x < 1. || hit_x > W - 1. || hit_y < 1. || hit_y > H - 1.) continue;
      ++meets;
      if (light[index][3] <= 0.f || light[index][2] <= 0.f) continue;
      ++found;
      const double apart = std::max(std::abs(light[index][0] / light[index][2] - 0.5 - hit_x), std::abs(light[index][1] / light[index][2] - 0.5 - hit_y));
      worst = std::max(worst, apart);
      near_enough += (apart <= 1.) ? 1 : 0;
    }
  }
  Bar(meets > 100000 && found >= 0.99 * meets && near_enough >= 0.999 * found, false,
      std::format("P1j mirror floor before a wall: {} of {} rays found it, {:.4f} % within a pixel of the exact reflection, the worst {:.2f}", found, meets,
                  100. * near_enough / std::max<size_t>(found, 1), worst));
}

void TestChain() {
  const auto code = ReadFile(reference_folder + "/hers_blur.cso");
  const auto hers = Compute(code.data(), code.size());
  const auto ours = Compute(__ssr_nvidia_blur.data(), __ssr_nvidia_blur.size());
  const auto blur = [&](ID3D11ComputeShader* shader, bool her_own, ID3D11ShaderResourceView* source, UINT source_width, UINT source_height, const Surface& out,
                        UINT width, UINT height) {
    const auto constants = Constants(std::array<uint32_t, 8>{source_width, source_height, width, height});
    context->CSSetSamplers(0, 1, linear_clamp.GetAddressOf());
    Dispatch(shader, {her_own ? constants.Get() : nullptr}, {source}, {out.uav.Get()}, width, height);
  };
  const Scene scene = MakeScene({.name = "chain", .roughness = 0.4f});
  NewFrame();
  DrawReflections(scene, MakePass(scene, false), false);
  const auto& chain = nv::internal::runtime.objects.chain;
  const UINT levels = static_cast<UINT>(chain.level_views.size());
  // Level 0: the march's own confidence, light of all sizes.
  std::vector<std::array<uint16_t, 4>> marched = Read<std::array<uint16_t, 4>>(chain.view.Get(), 0);
  for (const float brightness : {1.f, 64.f}) {
    std::vector<std::array<float, 4>> first(marched.size());
    for (size_t index = 0; index < first.size(); ++index) {
      uint32_t noise = static_cast<uint32_t>(index) * 2654435761u;
      for (int k = 0; k < 3; ++k) {
        noise = (noise ^ (noise >> 15)) * 2246822519u;
        first[index][k] = static_cast<float>(noise >> 8) / 16777216.f * brightness;
      }
      first[index][3] = Half(marched[index][3]);
    }
    Surface our_level = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, first.data(), 16);
    double worst = 0.;
    size_t lit = 0;
    for (UINT level = 1; level < levels; ++level) {
      const UINT width = std::max(W >> level, 1u);
      const UINT height = std::max(H >> level, 1u);
      const Surface next = Storage(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const Surface truth = Storage(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
      blur(ours.Get(), false, our_level.srv.Get(), 0, 0, next, width, height);
      blur(hers.Get(), true, our_level.srv.Get(), std::max(W >> (level - 1), 1u), std::max(H >> (level - 1), 1u), truth, width, height);
      const auto a = Read<std::array<float, 4>>(next.srv.Get());
      const auto b = Read<std::array<float, 4>>(truth.srv.Get());
      for (size_t index = 0; index < a.size(); ++index) {
        lit += (b[index][3] > 0.f) ? 1 : 0;
        for (int k = 0; k < 4; ++k) worst = std::max(worst, std::abs(double{a[index][k]} - b[index][k]) / std::max(std::abs(b[index][k]), 1.f));
      }
      our_level = next;
    }
    Bar(worst <= 1e-4 && lit > 100000, false, std::format("P2 {} blurs against hers, light x {:.0f}: the worst {:.2e} of its size, {} texels lit", levels - 1, brightness, worst, lit));
  }
  double worst = 0.;
  for (UINT level = 1; level < levels; ++level) {
    const UINT width = std::max(W >> level, 1u);
    const UINT height = std::max(H >> level, 1u);
    const Surface truth = Storage(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
    blur(hers.Get(), true, chain.level_views[level - 1].Get(), std::max(W >> (level - 1), 1u), std::max(H >> (level - 1), 1u), truth, width, height);
    const auto a = Read<std::array<uint16_t, 4>>(chain.view.Get(), level);
    const auto b = Read<std::array<float, 4>>(truth.srv.Get());
    for (size_t index = 0; index < a.size(); ++index) {
      for (int k = 0; k < 4; ++k) worst = std::max(worst, std::abs(double{Half(a[index][k])} - b[index][k]) / std::max(std::abs(b[index][k]), 1.f));
    }
  }
  Bar(worst <= 2e-3, false, std::format("P2 the host's own chain against her blur: the worst {:.2e} of its size", worst));
}

// What command_action gives a blur's callback.
struct BlurContext {
  reshade::api::command_list* cmd_list = nullptr;
  uint32_t matched_shader_hash = 0;
};

void TestBlurs() {
  constexpr int BANDS = 17;  // 16 roughnesses, then water
  const auto game = [](const char* hash) {
    const auto code = ReadFile(game_folder + "/" + hash + ".ps_4_0.cso");
    return Pixel(code.data(), code.size());
  };
  const std::array<ComPtr<ID3D11PixelShader>, 3> game_blurs = {game("0xAEA114D4"), game("0xEAF8F13B"), game("0x81D33CEF")};
  for (const bool half_size : {false, true}) {
    for (const std::array<UINT, 2> view : {std::array<UINT, 2>{W, H}, {2572, 1447}}) {
      const std::string where = std::format("{} size at {:.0f} %", half_size ? "half" : "full", 100. * view[0] / W);
      const Scene scene = MakeScene({.name = "blurs", .view = view, .kind = 2, .yaw = 50.f, .roughness = 0.4f});
      const auto stencil = Read<std::array<uint8_t, 2>>(scene.stencil.srv.Get());
      const Pass pass = MakePass(scene, half_size);
      NewFrame();
      DrawReflections(scene, pass, half_size);
      auto& objects = nv::internal::runtime.objects;

      // The G-buffer the blurs read: a band a roughness, noise in the normals and the specular colour; the pass's targets: noise.
      std::vector<uint32_t> normal(size_t{W} * H), colour(size_t{W} * H), material(size_t{W} * H);
      const auto band_of = [&](UINT y) { return std::min(static_cast<int>(y * BANDS / view[1]), BANDS - 1); };
      const auto gloss_of = [](int band) { return static_cast<uint32_t>(std::lround(255. * ReadGloss(1. - (band / 15.)))); };  // roughness about band / 15
      uint32_t noise = 1;
      const auto next = [&noise] { return (noise = noise * 1664525u + 1013904223u) >> 24; };
      for (UINT y = 0; y < H; ++y) {
        const int band = band_of(y);
        for (UINT x = 0; x < W; ++x) {
          const size_t index = size_t{y} * W + x;
          const uint32_t gloss = (band == BANDS - 1) ? 100u : gloss_of(band);
          normal[index] = (118u + next() % 20u) | ((240u + next() % 15u) << 8) | ((118u + next() % 20u) << 16) | (gloss << 24);
          colour[index] = 0x20808080u;
          material[index] = (100u + next() % 100u) | ((100u + next() % 100u) << 8) | ((100u + next() % 100u) << 16) | (((band == BANDS - 1) ? 4u : 0u) << 24);
        }
      }
      const Surface gbuffer_normal = MakeSurface(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, 0, normal.data(), 4);
      const Surface gbuffer_colour = MakeSurface(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, 0, colour.data(), 4);
      const Surface gbuffer_material = MakeSurface(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, 0, material.data(), 4);
      const UINT by = half_size ? 2 : 1;
      std::vector<std::array<float, 4>> environment(size_t{W / by} * (H / by));
      for (auto& texel : environment) texel = {next() / 64.f, next() / 64.f, next() / 64.f, 1.f};
      const Surface pass_light = MakeSurface(W / by, H / by, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, environment.data(), 16);
      // Its x the blur's width, its y the factor 0.8 with an occlusion of 0.3 (half size: the occlusion alone).
      constexpr float FACTOR = 0.8f;
      constexpr float OCCLUSION = 0.3f;
      std::vector<std::array<float, 2>> width_factor(environment.size());
      for (auto& texel : width_factor) texel = {next() / 255.f, half_size ? OCCLUSION : (FACTOR * OCCLUSION)};
      const Surface pass_parameters = MakeSurface(W / by, H / by, DXGI_FORMAT_R32G32_FLOAT, 0, width_factor.data(), 8);
      if (!half_size) {
        constexpr FLOAT MARK[4] = {FACTOR, 1.f};
        context->ClearRenderTargetView(objects.mark_rtv.Get(), MARK);
      }
      // The chain: level number, a ramp, 1; its confidence.
      const auto fill_chain = [&](float confidence) {
        ComPtr<ID3D11Resource> texture;
        objects.chain.view->GetResource(texture.GetAddressOf());
        const auto to_half = [](float value) {
          if (value == 0.f) return uint16_t{0};
          int exponent = 0;
          const float mantissa = std::frexp(value, &exponent);
          return static_cast<uint16_t>(((exponent + 14) << 10) + static_cast<int>(std::lround(mantissa * 2048.f)) - 1024);
        };
        for (UINT level = 0; level < objects.chain.level_views.size(); ++level) {
          const UINT width = std::max(objects.chain.size[0] >> level, 1u);
          const UINT height = std::max(objects.chain.size[1] >> level, 1u);
          std::vector<std::array<uint16_t, 4>> texels(size_t{width} * height);
          for (size_t index = 0; index < texels.size(); ++index) {
            texels[index] = {to_half(static_cast<float>(level)), to_half((index % width + 0.5f) / width), to_half(1.f), to_half(confidence)};
          }
          context->UpdateSubresource(texture.Get(), level, nullptr, texels.data(), width * 8, 0);
        }
      };
      struct {
        int32_t flags = 0;
        float min_normal_dot = 0.98f;
        float min_depth = 0.5f;
        float buffers_scale = 1.f;
      } const blur_constants = {.buffers_scale = 1.f / by};
      const auto constants = Constants(blur_constants);
      // One blur draw with the game's shader bound: `hooked` through OnBlurDraw.
      const auto draw = [&](int index, bool hooked, const Surface& target, std::array<UINT, 2> size) {
        context->ClearRenderTargetView(target.rtv.Get(), std::array<FLOAT, 4>{}.data());
        context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
        BindTriangle(size);
        std::array<ID3D11ShaderResourceView*, 6> views = {};
        if (index == 0) views = {gbuffer_normal.srv.Get(), pass_light.srv.Get(), pass_parameters.srv.Get()};
        if (index == 1) views = {gbuffer_normal.srv.Get(), gbuffer_material.srv.Get(), pass_light.srv.Get(), pass_parameters.srv.Get()};
        if (index == 2) views = {gbuffer_normal.srv.Get(), gbuffer_colour.srv.Get(), gbuffer_material.srv.Get(), scene.depth.srv.Get(), pass_light.srv.Get(), pass_parameters.srv.Get()};
        context->PSSetShaderResources(0, 6, views.data());
        std::array<ID3D11SamplerState*, 6> samplers = {};
        for (UINT slot = 0; slot < 6; ++slot) samplers[slot] = ((slot >= static_cast<UINT>(index == 0 ? 1 : (index == 1 ? 2 : 4))) ? linear_clamp : point_clamp).Get();
        context->PSSetSamplers(0, 6, samplers.data());
        const std::array<ID3D11Buffer*, 2> buffers = {scene.camera.Get(), constants.Get()};
        context->PSSetConstantBuffers(0, 2, buffers.data());
        context->PSSetConstantBuffers(13, 1, injected.GetAddressOf());
        context->PSSetShader(game_blurs[index].Get(), nullptr, 0);
        BlurContext command = {.cmd_list = &commands, .matched_shader_hash = nv::BLUR_SHADERS[index]};
        bool taken = false;
        if (hooked) {
          const auto result = nv::internal::OnBlurDraw(command);
          taken = result.finalize_callback != nullptr;
          context->Draw(3, 0);
          if (taken) result.finalize_callback(command, nullptr);
          ComPtr<ID3D11PixelShader> bound;
          context->PSGetShader(bound.GetAddressOf(), nullptr, nullptr);
          std::array<ID3D11ShaderResourceView*, 4> left = {};
          context->PSGetShaderResources(47, 4, left.data());
          const bool clean = std::ranges::all_of(left, [](const auto* resource) { return resource == nullptr; }) && bound == game_blurs[index];
          for (auto* resource : left) {
            if (resource != nullptr) resource->Release();
          }
          if (!taken || !clean) Bar(false, false, std::format("P3 {}: blur {} through the hook (taken {}, the game's bindings back {})", where, index, taken, clean));
        } else {
          context->Draw(3, 0);
        }
        Unbind();
      };
      const Surface small_a = MakeSurface(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
      const Surface small_b = MakeSurface(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
      const Surface exact = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
      const int second = half_size ? 2 : 1;
      fill_chain(0.f);
      for (const int index : {0, second}) {
        const std::array<UINT, 2> size = (index == 0) ? pass.view : view;
        draw(index, true, small_a, size);
        draw(index, false, small_b, size);
        const auto a = Read<uint32_t>(small_a.srv.Get());
        const auto b = Read<uint32_t>(small_b.srv.Get());
        size_t different = 0;
        size_t lit = 0;
        for (size_t texel = 0; texel < a.size(); ++texel) {
          different += (a[texel] != b[texel]) ? 1 : 0;
          lit += (b[texel] != 0u) ? 1 : 0;
        }
        Bar(different == 0 && lit > size_t{size[0]} * size[1] / 2, false, std::format("P3 {}: blur {} without confidence: {} pixels differ from the game's shader, {} lit", where, index == 0 ? "x" : "y", different, lit));
      }

      const auto judge = [&](bool must_fail, const std::string& name) {
        fill_chain(0.f);
        draw(second, true, exact, view);
        const auto without = Read<std::array<float, 4>>(exact.srv.Get());
        fill_chain(1.f);
        draw(second, true, exact, view);
        const auto with = Read<std::array<float, 4>>(exact.srv.Get());
        const UINT last = static_cast<UINT>(std::bit_width(std::max(view[0], view[1]))) - 1;
        double worst_level = 0.;
        double worst_ramp = 0.;
        double worst_factor = 0.;
        std::array<size_t, BANDS> judged = {};
        size_t left_out = 0;
        size_t left_out_changed = 0;
        for (UINT y = 0; y < view[1]; ++y) {
          const int band = band_of(y);
          const float roughness = (band == BANDS - 1) ? 0.0300061f : static_cast<float>(1. - StoredGloss(gloss_of(band) / 255.));
          const double level = std::clamp(double{roughness} * last - (half_size ? 1. : 0.), 0., static_cast<double>(objects.chain.level_views.size() - 1));
          const double texel = 1. / std::max(objects.chain.size[0] >> static_cast<UINT>(std::ceil(level)), 1u);
          for (UINT x = 0; x < view[0]; ++x) {
            const size_t index = size_t{y} * W + x;
            const auto& value = with[index];
            if (half_size && stencil[index][1] != 1u) {
              ++left_out;
              left_out_changed += (value != without[index]) ? 1 : 0;
              continue;
            }
            const std::array<float, 3> specular = {(material[index] & 255u) / 255.f, ((material[index] >> 8) & 255u) / 255.f, ((material[index] >> 16) & 255u) / 255.f};
            const double factor = value[2] / specular[2];
            if (factor <= 0.) continue;
            ++judged[band];
            worst_level = std::max(worst_level, std::abs(value[0] / specular[0] / factor - level));
            worst_ramp = std::max(worst_ramp, std::max(std::abs(value[1] / specular[1] / factor - (x + 0.5) / view[0]) - texel * 0.5, 0.));
            if (!half_size) worst_factor = std::max(worst_factor, std::abs(factor / FACTOR - 1.));
          }
        }
        // Half size: the pass's factor from the game's own shader over a white environment, x its occlusion.
        if (half_size) {
          std::vector<std::array<float, 4>> ones(environment.size(), {1.f, 1.f, 1.f, 1.f});
          const Surface kept = pass_light;
          context->UpdateSubresource(pass_light.texture.Get(), 0, nullptr, ones.data(), (W / by) * 16, 0);
          draw(second, false, exact, view);
          context->UpdateSubresource(pass_light.texture.Get(), 0, nullptr, environment.data(), (W / by) * 16, 0);
          const auto game_factor = Read<std::array<float, 4>>(exact.srv.Get());
          for (UINT y = 0; y < view[1]; ++y) {
            for (UINT x = 0; x < view[0]; ++x) {
              const size_t index = size_t{y} * W + x;
              if (game_factor[index][2] > 0.f && stencil[index][1] == 1u) worst_factor = std::max(worst_factor, std::abs(with[index][2] * OCCLUSION / game_factor[index][2] - 1.));
            }
          }
        }
        // Lit by both; the ramp is flat within half a texel of the picture's sides, which the texel's half allows.
        Bar(worst_level <= 0.02 && worst_ramp <= 1e-3 && worst_factor <= 0.01 && std::ranges::min(judged) > 1000 && left_out_changed == 0
                && (left_out > 10000) == half_size && with != without, must_fail,
            std::format("P3 {}{}: 16 roughnesses and water: level off by {:.4f}, place by {:.5f} past half a texel, factor by {:.4f}; {} pixels a roughness at least; {} of {} the pass leaves out changed", where, name, worst_level, worst_ramp, worst_factor,
                        std::ranges::min(judged), left_out_changed, left_out));
      };
      judge(false, "");
      if (view[0] == W) {
        const auto ours = objects.game_blurs[second];
        const auto planted = half_size ? Compile("src/games/twattila/shaders/reflections_blur_y_half_0x81D33CEF.ps_4_0.hlsl", "ps_4_0", {{"chain.rgb * (fresnel * r2.xyz)", "chain.rgb * (r3.y * fresnel * r2.xyz)"}})
                                       : Compile("src/games/twattila/shaders/reflections_blur_y_0xEAF8F13B.ps_4_0.hlsl", "ps_4_0", {{"chain.rgb * (mark.x * r2.xyz)", "chain.rgb * (r3.y * r2.xyz)"}});
        objects.game_blurs[second] = Pixel(planted->GetBufferPointer(), planted->GetBufferSize());
        judge(true, ", the pass's occlusion on the reflection");
        const std::string call = half_size ? "SsrNvidiaRoughness(gbuffer_channel_1_sampler.Load(int3(v0.xy, 0)).w, material)"
                                           : "SsrNvidiaRoughness(gbuffer_channel_1_sampler.Load(pixel).w, gbuffer_channel_3_sampler.Load(pixel).w)";
        const std::string gloss = half_size ? "gbuffer_channel_1_sampler.Load(int3(v0.xy, 0)).w" : "gbuffer_channel_1_sampler.Load(pixel).w";
        const std::string marks = half_size ? "material" : "gbuffer_channel_3_sampler.Load(pixel).w";
        const auto decoded = Compile(half_size ? "src/games/twattila/shaders/reflections_blur_y_half_0x81D33CEF.ps_4_0.hlsl" : "src/games/twattila/shaders/reflections_blur_y_0xEAF8F13B.ps_4_0.hlsl",
                                     "ps_4_0", {{call, "(SsrNvidiaWater(" + marks + ") ? SSR_NVIDIA_WATER_ROUGHNESS : (1.f - " + gloss + "))"}});
        objects.game_blurs[second] = Pixel(decoded->GetBufferPointer(), decoded->GetBufferSize());
        judge(true, ", the gloss as the G-buffer holds it");
        objects.game_blurs[second] = ours;
      }
    }
  }
}

// ID3D11Device::CreateTexture2D, failing for what `refused` says.
using CreateTexture = HRESULT(__stdcall*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
CreateTexture real_create = nullptr;
bool refuse = false;
int refused = 0;
HRESULT __stdcall RefusingCreate(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
  if (refuse && desc->Format == DXGI_FORMAT_R16G16B16A16_FLOAT && desc->MipLevels > 1) {
    ++refused;
    return E_OUTOFMEMORY;
  }
  return real_create(self, desc, data, texture);
}

ULONG References(IUnknown* object) {
  object->AddRef();
  return object->Release();
}

void TestLife() {
  const Scene scene = MakeScene({.name = "life", .roughness = 0.1f});
  const Pass pass = MakePass(scene, false);
  const Pass half_pass = MakePass(scene, true);
  const Scene small_scene = MakeScene({.name = "life", .view = {2560, 1440}, .textures = {2560, 1440}, .roughness = 0.1f});
  const Pass small_pass = MakePass(small_scene, false);
  NewFrame();
  DrawReflections(scene, pass, false);
  Unbind();
  nv::Update(false, 1.f);
  context->ClearState();
  context->Flush();
  const ULONG before = References(device.Get());
  bool all_ours = true;
  bool none_off = true;
  bool bindings = true;
  for (int turn = 0; turn < 20; ++turn) {
    NewFrame();
    all_ours = DrawReflections(scene, (turn % 2 == 0) ? pass : half_pass, turn % 2 != 0) && all_ours;
    // The game's two targets back, ours not left.
    std::array<ID3D11RenderTargetView*, 3> targets = {};
    context->OMGetRenderTargets(3, targets.data(), nullptr);
    const Pass& drawn = (turn % 2 == 0) ? pass : half_pass;
    bindings = bindings && targets[0] == drawn.reflection.rtv.Get() && targets[1] == drawn.parameters.rtv.Get() && targets[2] == nullptr;
    for (auto* target : targets) {
      if (target != nullptr) target->Release();
    }
    std::array<ID3D11ShaderResourceView*, 8> compute_views = {};
    context->CSGetShaderResources(0, 8, compute_views.data());
    for (auto* view : compute_views) {
      bindings = bindings && view == nullptr;
      if (view != nullptr) view->Release();
    }
    Unbind();
    nv::Update(false, 1.f);
    none_off = !DrawReflections(scene, pass, false) && none_off;
    Unbind();
  }
  context->ClearState();
  context->Flush();
  Bar(all_ours && none_off && bindings && References(device.Get()) == before, false,
      std::format("P5 20 switches: on every time {}, off every time {}, the game's bindings back {}, references on the device {} before, {} after", all_ours, none_off, bindings, before, References(device.Get())));

  NewFrame();
  const bool large = DrawReflections(scene, pass, false);
  Unbind();
  NewFrame();
  const bool small_one = DrawReflections(small_scene, small_pass, false) && nv::internal::runtime.objects.chain.size == std::array<UINT, 2>{2560, 1440}
                         && nv::internal::runtime.objects.pyramid.size == std::array<UINT, 2>{2560, 1440} && nv::internal::runtime.objects.mark_size == std::array<UINT, 2>{2560, 1440};
  Unbind();
  Bar(large && small_one, false, "P5 a new size: every texture of ours has it");
  for (uint32_t frame = 0; frame <= nv::internal::IDLE_FRAMES; ++frame) NewFrame();
  const auto& objects = nv::internal::runtime.objects;
  const bool gone = !objects.pyramid.view && !objects.chain.view && !objects.lengths.view && !objects.mark_rtv && !objects.mark_view;
  const bool again_small = DrawReflections(small_scene, small_pass, false);
  const bool both = again_small && DrawReflections(scene, pass, false) && objects.chain.size == std::array<UINT, 2>{W, H};
  Unbind();
  Bar(gone && again_small && both, false, std::format("P5 {} frames without a pass: the textures gone {}, made again {}; a second view's pass in one frame gets its own chain {}", nv::internal::IDLE_FRAMES, gone, again_small, both));
  nv::OnDestroyDevice(&mock_device);
  context->ClearState();
  context->Flush();
  Bar(References(device.Get()) == before && !nv::internal::runtime.objects.device, false, "P5 the device's end: nothing of ours left on it");

  auto** table = *reinterpret_cast<void***>(device.Get());
  constexpr size_t CREATE_TEXTURE_2D = 5;  // ID3D11DeviceVtbl
  DWORD protection = 0;
  Must(VirtualProtect(&table[CREATE_TEXTURE_2D], sizeof(void*), PAGE_READWRITE, &protection) ? S_OK : E_FAIL, "the device's table");
  real_create = reinterpret_cast<CreateTexture>(table[CREATE_TEXTURE_2D]);
  table[CREATE_TEXTURE_2D] = reinterpret_cast<void*>(&RefusingCreate);
  refuse = true;
  const int lines = log_lines;
  bool any = false;
  for (int frame = 0; frame < 3; ++frame) {
    NewFrame();
    any = DrawReflections(scene, pass, false) || any;
    Unbind();
  }
  const int tries = refused;
  refuse = false;
  NewFrame();
  const bool stays = !DrawReflections(scene, pass, false);
  Unbind();
  nv::Update(false, 1.f);
  NewFrame();
  const bool again = DrawReflections(scene, pass, false);
  Unbind();
  table[CREATE_TEXTURE_2D] = reinterpret_cast<void*>(real_create);
  VirtualProtect(&table[CREATE_TEXTURE_2D], sizeof(void*), protection, &protection);
  Bar(!any && tries == 1 && log_lines == lines + 1 && stays && again, false,
      std::format("P5 a chain that can not be made: ours never drawn {}, {} try, {} log line, stays off {}, back after the row's switch {}", !any, tries, log_lines - lines, stays, again));
}

void TestDistance(bool water) {
  const Shot shot = {.name = "distance", .kind = 2, .eye = {0.f, 10.f, 0.f}, .yaw = 7.f, .pitch = 5.f, .roughness = 0.1f, .water = water};
  const Scene scene = MakeScene(shot);
  const auto depth = Read<float>(scene.depth.srv.Get());
  const Surface distance = Storage(W, H, DXGI_FORMAT_R16_FLOAT);
  const Surface light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, H, DXGI_FORMAT_R32G32_FLOAT);
  // Ray Reconstruction's roughness guide: 0.1 in the left half, 0.3 in the right; water: 1, the bed's.
  std::vector<float> guide(size_t{W} * H);
  for (size_t index = 0; index < guide.size(); ++index) guide[index] = water ? ((depth[index] < 1.f) ? 1.f : 0.f) : ((index % W < W / 2) ? 0.1f : 0.3f);
  const Surface guide_texture = MakeSurface(W, H, DXGI_FORMAT_R32_FLOAT, 0, guide.data(), 4);
  const auto ours = Compute(__ssr_nvidia.data(), __ssr_nvidia.size());
  const Matrix view = View(shot);
  for (const bool half_size : {false, true}) {
    const auto judge = [&](bool must_fail, const char* name) {
      NewFrame();
      DrawReflections(scene, MakePass(scene, half_size), half_size, distance.uav.Get(), guide_texture.srv.Get());
      Unbind();
      // Which pixel this frame's march hit: the same march into 32 bits.
      March(scene, ours.Get(), half_size, nv::internal::runtime.frame, light, length);
      const auto written = Read<uint16_t>(distance.srv.Get());
      const auto hits = Read<std::array<float, 4>>(light.srv.Get());
      // The world place under a pixel's centre: floor, wall or nothing.
      const auto place = [&](double x, double y, std::array<double, 3>* found) {
        const std::array<double, 3> along = {(x / W * 2. - 1.) / SCALE_X, (1. - y / H * 2.) / SCALE_Y, 1.};
        std::array<double, 3> direction = {};
        for (int k = 0; k < 3; ++k) direction[k] = along[0] * view[k][0] + along[1] * view[k][1] + along[2] * view[k][2];
        const double wall = 60. / direction[2];
        double way = wall;
        bool floor_met = false;
        if (direction[1] < 0. && -10. / direction[1] < wall) {
          way = -10. / direction[1];
          floor_met = true;
        }
        *found = {way * direction[0], way * direction[1], way * direction[2]};
        return floor_met ? 1 : 2;
      };
      size_t judged = 0;
      size_t good = 0;
      size_t judged_rough = 0;
      size_t rough = 0;
      size_t rough_zero = 0;
      size_t nothing = 0;
      size_t nothing_far = 0;
      double worst = 0.;
      const UINT by = half_size ? 2 : 1;
      for (UINT y = 0; y < H; ++y) {
        for (UINT x = 0; x < W; ++x) {
          const size_t index = size_t{y} * W + x;
          const float value = Half(written[index]);
          const bool rough_guide = guide[index] >= 0.25f;
          if (depth[index] >= 1.f && rough_guide) {
            ++rough;
            rough_zero += (value == 0.f) ? 1 : 0;
            continue;
          }
          if (half_size && depth[index] < 1.f && (x % 2 != ((y / 2) & 1u) || y % 2 != ((x / 2) & 1u))) continue;  // a texel's own pixel alone
          const auto& hit = hits[size_t{y / by} * W + x / by];
          if (depth[index] >= 1.f || hit[3] < 0.01f) {
            if (depth[index] < 1.f && std::abs(hit[3] - 0.01f) < 1e-4f) continue;
            ++nothing;
            nothing_far += (value == 65504.f) ? 1 : 0;
            continue;
          }
          if (hit[2] <= 0.f) continue;
          std::array<double, 3> from = {};
          std::array<double, 3> to = {};
          if (place(x + 0.5, y + 0.5, &from) != 1 || place(hit[0] / hit[2] - 0.5, hit[1] / hit[2] - 0.5, &to) != 2) continue;
          const double truth = std::sqrt((to[0] - from[0]) * (to[0] - from[0]) + (to[1] - from[1]) * (to[1] - from[1]) + (to[2] - from[2]) * (to[2] - from[2]));
          if (truth < 20. || truth > 60.) continue;
          ++judged;
          judged_rough += rough_guide ? 1 : 0;
          const double apart = std::abs(value / truth - 1.);
          good += (apart <= 0.005) ? 1 : 0;
          worst = std::max(worst, apart);
        }
      }
      Bar(judged > 10000 && judged_rough > 10000 && good >= 0.99 * judged && (rough > 10000) != water && rough == rough_zero && nothing > 10000 && nothing == nothing_far, must_fail,
          std::format("P6 {}distance, {} size{}: {:.3f} % of {} hits 20 to 60 m away within 0.5 % (the worst {:.2f} %), {} of them rough; 0 on {} of {} rough pixels without a ray; 65504 on {} of {} without a hit", water ? "water over a rough bed, " : "",
                      half_size ? "half" : "full", name, 100. * good / std::max<size_t>(judged, 1), judged, 100. * worst, judged_rough, rough_zero, rough, nothing_far, nothing));
    };
    judge(false, "");
    if (water) continue;
    auto& shader = nv::internal::runtime.objects.hit_distance;
    const auto shipped = shader;
    const std::pair<std::string, std::string> nvidia = {"cbuffer camera_VS_PS : register(b0)", "#define SSR_NVIDIA\ncbuffer camera_VS_PS : register(b0)"};  // as ssr_rr_hits_nvidia.cs
    const std::string length_text = "(hit.y >= 0.01f) ? min(hit.x, SKY_HIT_DISTANCE) : SKY_HIT_DISTANCE";
    shader = Compute(Compile("src/games/twattila/ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", {nvidia, {length_text, "(t_roughness.Load(int3(pixel, 0)) >= 0.25f) ? 0.f : (" + length_text + ")"}}));
    judge(true, ", the march's lengths left out from 0.25 on");
    shader = Compute(Compile("src/games/twattila/ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", {nvidia, {"RrHitDistanceWithoutRay(t_roughness.Load(int3(pixel, 0)))", "SKY_HIT_DISTANCE"}}));
    judge(true, ", 65504 without a ray at every roughness");
    shader = shipped;
  }
}

// Without the shine the light is the hit pixel's number + 1 and 1, x the weight.
void TestNearHits() {
  const Scene scene = MakeScene({.name = "waves", .kind = 3, .eye = {0.f, 10.f, 0.f}, .water = true});
  NewFrame();
  DrawReflections(scene, MakePass(scene, false), false);
  Unbind();
  const Surface light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, H, DXGI_FORMAT_R32G32_FLOAT);
  const auto depth = Read<float>(scene.depth.srv.Get());
  const auto normal = Read<std::array<float, 4>>(scene.normal.srv.Get());
  for (const bool on_surface : {false, true}) {
    const auto shader = on_surface ? Compute(Compile(MARCH, "cs_5_0", {{"max(1e-3f * length(surface), 1e-4f)", "0.f"}})) : Compute(__ssr_nvidia.data(), __ssr_nvidia.size());
    March(scene, shader.Get(), false, 0, light, length);
    const auto hits = Read<std::array<float, 4>>(light.srv.Get());
    size_t water = 0;
    size_t met = 0;
    size_t beside = 0;
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        const size_t index = size_t{y} * W + x;
        if (depth[index] >= 1.f || normal[index][1] <= 0.75f) continue;  // the sky, the wall
        ++water;
        const auto& hit = hits[index];
        if (hit[3] <= 0.f || hit[2] <= 0.f) continue;
        ++met;
        beside += (std::abs(hit[0] / hit[2] - 1.f - x) < 2.5f && std::abs(hit[1] / hit[2] - 1.f - y) < 2.5f) ? 1 : 0;
      }
    }
    const double share = 100. * beside / std::max<size_t>(water, 1);
    Bar(water > 1000000 && (on_surface ? (share <= 20.) : (share <= 1.)), on_surface,
        std::format("P8 waves, the ray's start {} the surface: {:.3f} % of {} water pixels' rays end within 2 pixels, {:.3f} % on anything", on_surface ? "on" : "off", share, water, 100. * met / std::max<size_t>(water, 1)));
  }
}

void TestShine() {
  // A mirror floor before a wall, turned: the wall seen flat, where the pass's factor rises.
  const Shot shot = {.name = "shine", .kind = 2, .eye = {0.f, 10.f, 0.f}, .yaw = 60.f, .pitch = 5.f, .roughness = 0.1f};
  const Scene scene = MakeScene(shot);
  const Pass pass = MakePass(scene, false);
  NewFrame();
  DrawReflections(scene, pass, false);
  Unbind();
  constexpr std::array<float, 4> REFLECTANCE = {0.f, 0.f, 0.f, 0.005f};
  constexpr std::array<float, 4> SPECULAR = {0.25f, 0.5f, 0.75f, 0.f};
  constexpr std::array<double, 3> CUBE = {0.4, 0.6, 0.9};  // MakeShared
  const Surface colour = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, REFLECTANCE);
  Scene shiny = scene;
  shiny.light = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, std::array<float, 4>{1.f, 1.f, 1.f, 1.f});
  shiny.material = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, SPECULAR);
  const Surface skin = Filled(DXGI_FORMAT_R8G8_UINT, std::array<uint8_t, 2>{0, 3});
  const ComPtr<ID3D11Buffer> lighting = Constants(std::array<float, 48>{0.f, 0.f, -1.f});
  const Surface light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, H, DXGI_FORMAT_R32G32_FLOAT);
  const std::pair<std::string, std::string> mirror = {"HalfVector(to_eye, normal, max(roughness * roughness, 1e-3f), random)", "normal"};
  const auto shader = Compute(Compile(MARCH, "cs_5_0", {mirror}));
  const auto grey = Compute(Compile(MARCH, "cs_5_0", {mirror, {"* t_material.Load(int3(hit_pixel, 0)).rgb;", "* 1.f;"}}));
  const auto run = [&](ID3D11ComputeShader* march, ID3D11ShaderResourceView* stencil) {
    March(shiny, march, false, 0, light, length,
          {.colour = colour.srv.Get(), .environment = cube.Get(), .terrain = white.Get(), .stencil = stencil, .lighting = lighting.Get(), .parameters = pass.constants.Get()});
    return Read<std::array<float, 4>>(light.srv.Get());
  };
  const auto bare = run(shader.Get(), nullptr);
  const auto skins = run(shader.Get(), skin.srv.Get());
  const size_t skin_different = static_cast<size_t>(std::ranges::count_if(std::views::iota(size_t{0}, bare.size()), [&](size_t index) { return std::memcmp(&bare[index], &skins[index], sizeof(bare[index])) != 0; }));
  const Matrix view = View(shot);
  for (const bool planted : {false, true}) {
    const auto lit = run((planted ? grey : shader).Get(), scene.stencil.srv.Get());
    size_t judged = 0;
    size_t good = 0;
    double least = 1e9;
    double most = 0.;
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        const size_t index = size_t{y} * W + x;
        if (bare[index][3] <= 0.f || bare[index][2] <= 1e-3f) continue;
        const std::array<double, 3> along = {((x + 0.5) / W * 2. - 1.) / SCALE_X, (1. - (y + 0.5) / H * 2.) / SCALE_Y, 1.};
        std::array<double, 3> ray = {};
        for (int k = 0; k < 3; ++k) ray[k] = along[0] * view[k][0] + along[1] * view[k][1] + along[2] * view[k][2];
        const double size = std::hypot(ray[0], ray[1], ray[2]);
        if (ray[1] >= 0. || -10. / ray[1] * ray[2] >= 60.) continue;  // the floor's alone
        // Mirrored on the floor (y up), then met by the wall (its normal -z): the ray and its mirrored one differ in z.
        const double facing = std::max((ray[0] * ray[0] + ray[1] * ray[1] - ray[2] * ray[2]) / (size * size), 0.);
        const double rise = std::sqrt(std::cos(1.53938043 * (1. - ReadGloss(0.9)))) * std::pow(facing, 10.);  // the game's own takes 1 - w
        const double factor = 0.005 + (0.3 - 0.005) * rise;
        least = std::min(least, factor);
        most = std::max(most, factor);
        bool close = true;
        for (int k = 0; k < 3; ++k) {
          const double expected = CUBE[k] * factor * SPECULAR[k];
          // The lit picture is 1, so what a float of 1 leaves of the shine counts too.
          close = close && std::abs(lit[index][k] / static_cast<double>(bare[index][k]) - 1. - expected) <= 1e-3 * expected + 2.5e-7;
        }
        ++judged;
        good += close ? 1 : 0;
      }
    }
    Bar(judged > 100000 && most > 10. * least && good >= 0.999 * judged && skin_different == 0, planted,
        std::format("P9 the shine at {} hits on a wall{}: {:.4f} % as the closed form, its factor {:.4f} to {:.4f}; skin: {} pixels other than without", judged, planted ? ", the specular colour left out" : "", 100. * good / std::max<size_t>(judged, 1), least, most, skin_different));
  }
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

void Report() {
  const auto from_surface = Compute(Compile(MARCH, "cs_5_0", {{"max(1e-3f * length(surface), 1e-4f)", "0.f"}}));
  const auto march = Compute(__ssr_nvidia.data(), __ssr_nvidia.size());
  const auto code = ReadFile(reference_folder + "/hers.cso");
  const auto hers = Compute(code.data(), code.size());
  const Surface light = Storage(W, 2176, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface her_light = Storage(W, 2176, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, 2176, DXGI_FORMAT_R32G32_FLOAT);
  for (const float roughness : {0.03f, 0.4f, 0.8f}) {
    const Scene scene = MakeScene({.name = "time", .roughness = roughness});
    for (const bool half_size : {false, true}) {
      const Pass pass = MakePass(scene, half_size);
      SetRenderSize(scene.shot);
      const double whole = Milliseconds([&] {
        NewFrame();
        BindReflectionPass(scene, pass);
        nv::OnReflectionDraw(&commands, false);
        nv::OnReflectionDrawn(&commands, nullptr, nullptr, false);
      });
      const double alone = Milliseconds([&] { March(scene, march.Get(), half_size, 1, light, length); });
      const ComPtr<ID3D11Buffer> lighting = Constants(std::array<float, 48>{0.f, 0.f, -1.f});
      const double shining = Milliseconds([&] {
        March(scene, march.Get(), half_size, 1, light, length,
              {.colour = white.Get(), .environment = cube.Get(), .terrain = white.Get(), .stencil = scene.stencil.srv.Get(), .lighting = lighting.Get(), .parameters = pass.constants.Get()});
      });
      const double on_surface = Milliseconds([&] { March(scene, from_surface.Get(), half_size, 1, light, length); });
      const auto& chain = nv::internal::runtime.objects.chain;
      double bytes = 0.;
      for (UINT level = 0; level < chain.level_views.size(); ++level) {
        bytes += 8. * std::max(chain.size[0] >> level, 1u) * std::max(chain.size[1] >> level, 1u) + 4. * std::max(W >> level, 1u) * std::max(H >> level, 1u);
      }
      if (!half_size) bytes += 4. * W * H;
      Unbind();
      std::printf("COST roughness %.2f, %s size: pyramid + march + blurs %.3f ms, the march alone from the surface %.3f ms, off it %.3f ms, with the shine %.3f ms, %.0f MB\n", roughness, half_size ? "half" : "full", whole, on_surface, alone, shining, bytes / 1048576.);
    }
  }
  // The rows an odd level loses: 2160 against 2176 lines, and what the march is sure of.
  for (const UINT lines : {2160u, 2176u}) {
    for (const float height : {1.5f, 8.f, 40.f}) {
      const Scene scene = MakeScene({.name = "loss", .view = {W, lines}, .textures = {W, lines}, .eye = {0.f, height, 0.f}, .pitch = height > 30.f ? 20.f : 5.f, .roughness = 0.03f});
      NewFrame();
      DrawReflections(scene, MakePass(scene, false), false);
      Unbind();
      March(scene, march.Get(), false, 1, light, length);
      HerMarch(scene, hers.Get(), 1, her_light);
      const auto counts = Compare(scene, light, her_light, false);
      std::printf("SHARE %u lines, eye %.1f m: of the surfaces %.3f %% have a hit, %.3f %% one at a confidence over 0.5\n", lines, height,
                  100. * counts[SHOWN] / counts[SURFACE], 100. * counts[SURE] / counts[SURFACE]);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("FAIL setup: tests.exe <repo root> <reference folder> <the game's .cso folder> [time]\n");
    return 1;
  }
  repo_root = argv[1];
  reference_folder = argv[2];
  game_folder = argv[3];
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  mock_device.native = device;
  commands.owner = &mock_device;
  commands.native = context;
  nv::blur_codes = {__0xAEA114D4, __0xEAF8F13B, __0x81D33CEF};
  MakeShared();
  if (argc > 4 && std::string(argv[4]) == "time") {
    Report();
    return 0;
  }
  TestPyramid();
  TestMarch();
  TestChain();
  TestBlurs();
  TestLife();
  TestNearHits();
  TestShine();
  TestDistance(false);
  TestDistance(true);
  std::printf("SSR NVIDIA: %s (%d), device %s, peak private %.2f GB\n", failures == 0 ? "ALL PASSED" : "FAILED", failures,
              device->GetDeviceRemovedReason() == S_OK ? "alive" : "LOST", tw_test::PrivateGb(true));
  return failures;
}
