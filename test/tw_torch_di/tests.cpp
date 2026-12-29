/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's add-on half (design d_s8_1205.md 5.3 / 5.4 / 5.9; the gates, their bars and controls: README.md):
// src/games/twattila/torch_di.hpp's own code with the add-on's two new shaders (rt_light_surface, rt_di_composite: their
// embedded bytes, built by run.ps1 as CMake builds them) and its point-light shaders' match of a light against the traced
// ones, at 3840 x 2160, on the GPU.
// The mutants (each must FAIL its gate; CONTROL lines) are run.ps1's: torch_di.hpp or a shader with one line edited, the
// C++ ones one copy each in its own namespace, all in this one program.
// W3b, guards, state and C1 draw over a base light of 0.25 (the game's lights before the composite): the composite
// must add to it.
// tests.exe <repository> <the dump's cso folder> [<frame_inputs.py's folder> [<runs>]]; exit 0 when every gate passes and
// every control fails; with <runs> the own passes of that frame are timed instead (TimeFrame), no gate runs.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <numeric>
#include <random>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <embed/shaders.h>

#include "../tw_device.hpp"
#include "src/games/twattila/light_stacks.hpp"
#include "src/games/twattila/torch_di.hpp"
#include "core_mutants.hpp"

extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
// The core's last log line (the checks gate reads which check it names).
std::string last_log;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  std::printf("  log: %s\n", message);
  last_log = message;
}

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr UINT TALL_H = 2400;
constexpr uint32_t SLM_HASH = 0x6426B042;
constexpr uint32_t SKIN_HASH = 0x90981DA1;
constexpr uint32_t SENTINEL = 0xA5A5A5A5u;
constexpr uint32_t MODEL_SLM = 1;
constexpr uint32_t MODEL_SKIN = 3;
// C1's fake helper light (exact in R11G11B10): DI[0] (slm), DI[1] (skinlm).
constexpr std::array<FLOAT, 4> FAKE_SLM = {0.5f, 0.25f, 0.125f, 0.f};
constexpr std::array<FLOAT, 4> FAKE_SKIN = {0.0625f, 0.125f, 0.25f, 0.f};
// The game's lights before the composite (W3b, guards, state, C1): exact in R11G11B10 (exponent 13, mantissa 0).
constexpr std::array<FLOAT, 4> BASE = {0.25f, 0.25f, 0.25f, 0.f};
constexpr uint32_t BASE_WORD = (13u << 6) | ((13u << 6) << 11) | ((13u << 5) << 22);
constexpr std::array<ID3D11Buffer*, 1> NO_BUFFER = {};
// b9's w (rt_local_lights.hlsli RT_LIGHT_WORDS_*) and the mask words of a pixel every light reaches.
constexpr uint32_t WORDS_RATIO = 1;
constexpr uint32_t WORDS_DI = 2;
constexpr std::array<uint32_t, 4> ALL_LIT = {~0u, ~0u, ~0u, ~0u};
// The guards frame's second slm draw: a point-shadowed build.
constexpr uint32_t SHADOWED_SLM_HASH = 0x593989DE;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
// The core's own passes since the last clear (its `mark_pass` names).
std::string marks;
// TimeFrame's timestamps, one before and one after each own pass in their order; null: none are taken.
std::vector<ComPtr<ID3D11Query>>* stamps = nullptr;
struct PassMark {
  explicit PassMark(const char* name) {
    marks += std::string(name) + " ";
    Stamp();
  }
  ~PassMark() { Stamp(); }
  PassMark(const PassMark&) = delete;
  PassMark& operator=(const PassMark&) = delete;
  static void Stamp() {
    if (stamps == nullptr) return;
    constexpr D3D11_QUERY_DESC DESC = {.Query = D3D11_QUERY_TIMESTAMP};
    device->CreateQuery(&DESC, stamps->emplace_back().GetAddressOf());
    context->End(stamps->back().Get());
  }
};

// torch_di.hpp and its mutants (run.ps1's renamed copies): the same calls on each one's own types.
#define TORCH_DI_CORE(Name, ns)                                                                                  \
  struct Name {                                                                                                  \
    using State = twattila::ns::State;                                                                           \
    using SetViews = twattila::ns::SetViews;                                                                     \
    using LightDraw = twattila::ns::LightDraw;                                                                   \
    static bool Asks(const State& state, uint64_t frame) {                                                       \
      return twattila::ns::AskRefusal(state, frame) == twattila::ns::Refusal::NONE;                              \
    }                                                                                                            \
    template <typename RequestDi>                                                                                \
    static bool Draw(State* state, const LightDraw& draw, const SetViews& views, const RequestDi& request_di) { \
      return twattila::ns::OnLightDraw(state, context.Get(), draw, views, request_di,                             \
                                       [](const char* name) { return PassMark(name); });                         \
    }                                                                                                            \
    template <typename RequestDi>                                                                                \
    static bool Sun(State* state, const LightDraw& draw, const SetViews& views, const RequestDi& request_di) {   \
      return twattila::ns::OnSunDraw(state, context.Get(), draw, views, request_di,                               \
                                     [](const char* name) { return PassMark(name); });                           \
    }                                                                                                            \
    static bool SunAsks(const State& state, uint64_t frame) { return twattila::ns::SunAllowed(state, frame); }   \
    static void Release(State* state) { twattila::ns::Release(state); }                                          \
  };
TORCH_DI_CORE(Real, torch_di)
TORCH_DI_MUTANTS(TORCH_DI_CORE)

std::string Format(const char* format, auto... values) {
  char text[512];
  std::snprintf(text, sizeof(text), format, values...);
  return text;
}

ComPtr<ID3D11Texture2D> MakeTexture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* data = nullptr,
                                    UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, texture.GetAddressOf());
  return texture;
}

ComPtr<ID3D11ShaderResourceView> MakeView(ID3D11Texture2D* texture, DXGI_FORMAT format) {
  const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> view;
  if (texture != nullptr) device->CreateShaderResourceView(texture, &desc, view.GetAddressOf());
  return view;
}

// A texture's texels as 32-bit words (rows packed; 4, 8 or 16 bytes a texel).
std::vector<uint32_t> ReadBack(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  const UINT texel_bytes = (desc.Format == DXGI_FORMAT_R32G32B32A32_UINT) ? 16 : ((desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) ? 8 : 4);
  ComPtr<ID3D11Texture2D> staging;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return {};
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::vector<uint32_t> words(size_t(desc.Width) * desc.Height * (texel_bytes / 4));
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(words.data() + size_t(y) * desc.Width * (texel_bytes / 4),
                static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch, size_t(desc.Width) * texel_bytes);
  }
  context->Unmap(staging.Get(), 0);
  return words;
}

// One R11G11B10_FLOAT channel (0 r, 1 g, 2 b) of a texel as a float, and its ULP at the binade of `value`.
constexpr std::array<int, 3> MANTISSA_BITS = {6, 6, 5};
float SmallFloat(uint32_t texel, int channel) {
  const int shift = (channel == 0) ? 0 : ((channel == 1) ? 11 : 22);
  const int mantissa_bits = MANTISSA_BITS[channel];
  const uint32_t bits = texel >> shift;
  const uint32_t mantissa = bits & ((1u << mantissa_bits) - 1u);
  const uint32_t exponent = (bits >> mantissa_bits) & 31u;
  if (exponent == 0) return std::ldexp(float(mantissa), -14 - mantissa_bits);
  if (exponent == 31) return (mantissa != 0) ? NAN : INFINITY;
  return std::ldexp(float((1u << mantissa_bits) | mantissa), int(exponent) - 15 - mantissa_bits);
}
float SmallUlp(float value, int channel) {
  const int binade = (value > 0.f) ? std::max(int(std::floor(std::log2(value))), -14) : -14;
  return std::ldexp(1.f, binade - MANTISSA_BITS[channel]);
}

// A half float's value.
float HalfFloat(uint16_t bits) {
  const int exponent = (bits >> 10) & 31;
  const int mantissa = bits & 1023;
  const float sign = ((bits & 0x8000u) != 0u) ? -1.f : 1.f;
  if (exponent == 31) return (mantissa != 0) ? NAN : sign * INFINITY;
  return sign * ((exponent == 0) ? std::ldexp(float(mantissa), -24) : std::ldexp(float(1024 + mantissa), exponent - 25));
}

// One frame's inputs: the G-buffer channels 1-3 (BGRA8, typeless so an sRGB view exists for M2), the depth-stencil (the
// light draw's: D24 depth in 0.05-0.95, a random 8-bit stencil), the SSAO (R8), the camera and the lights.
struct Scene {
  UINT ds_width = W;
  UINT ds_height = H;
  std::array<std::vector<uint32_t>, 3> channel_words;  // memory order: B | G << 8 | R << 16 | A << 24
  std::vector<uint32_t> depth_words;                   // D24 | S8 << 24
  std::vector<uint8_t> ssao_bytes;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> channel_views;
  ComPtr<ID3D11ShaderResourceView> channel_2_srgb;
  ComPtr<ID3D11Texture2D> depth_stencil;
  ComPtr<ID3D11DepthStencilView> depth_stencil_view;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11ShaderResourceView> ssao_view;
  std::array<float, 64 * 4> camera = {};  // camera_VS_PS c0-c63
  std::array<float, 16 * 4> lights = {};  // light_vs / di_probe: 8 centres + reach, then 8 colours

  [[nodiscard]] uint32_t Stencil(size_t x, size_t y) const { return depth_words[y * ds_width + x] >> 24; }
  // The light surface's word k at a pixel: the channel's RGBA8, r in the low byte; w the stencil & 3, and 0x100 where light goes through:
  // the cloth's three marks and the slm model (material_id.hpp MARK_SHEET), the top bit whatever it is.
  [[nodiscard]] uint32_t Packed(size_t x, size_t y, int k) const {
    if (k == 3) {
      const uint32_t stencil = Stencil(x, y);
      return (stencil & 3u) | ((stencil == 0x71u || stencil == 0xF1u) ? 0x100u : 0u);
    }
    const uint32_t m = channel_words[k][y * W + x];
    return ((m >> 16) & 0xFFu) | (m & 0xFF00u) | ((m & 0xFFu) << 16) | (m & 0xFF000000u);
  }
};

bool MakeScene(uint32_t seed, UINT ds_width, UINT ds_height, Scene* scene) {
  std::mt19937 rng(seed * 7919u + 17u);
  const auto unit = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
  scene->ds_width = ds_width;
  scene->ds_height = ds_height;
  for (int channel = 0; channel < 3; ++channel) {
    auto& words = scene->channel_words[channel];
    words.resize(size_t(W) * H);
    for (uint32_t& word : words) {
      word = rng();
    }
    words[0] = 0u;  // 0 and 255 in every byte somewhere
    words[1] = 0xFFFFFFFFu;
    const auto texture = MakeTexture(W, H, DXGI_FORMAT_B8G8R8A8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, words.data(), W * 4);
    scene->channel_views[channel] = MakeView(texture.Get(), DXGI_FORMAT_B8G8R8A8_UNORM);
    if (channel == 1) scene->channel_2_srgb = MakeView(texture.Get(), DXGI_FORMAT_B8G8R8A8_UNORM_SRGB);
    if (scene->channel_views[channel] == nullptr) return false;
  }
  scene->depth_words.resize(size_t(ds_width) * ds_height);
  for (uint32_t& word : scene->depth_words) {
    const auto depth = static_cast<uint32_t>(unit(0.05f, 0.95f) * 16777215.f);
    word = depth | ((rng() & 0xFFu) << 24);
  }
  // The game's depth-stencil: R24G8_TYPELESS, depth-stencil and shader bound. Filled at creation (UpdateSubresource
  // refuses depth-stencil resources, and a copy may not write one: D3D11.3 5.6.3); read back below to prove it.
  scene->depth_stencil = MakeTexture(ds_width, ds_height, DXGI_FORMAT_R24G8_TYPELESS,
                                     D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, scene->depth_words.data(), ds_width * 4);
  if (scene->depth_stencil == nullptr) return false;
  // As at the light draw (S8-0: `dsv ro d`): depth read-only, stencil writable, its depth plane a pixel shader view.
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT,
                                                  .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
                                                  .Flags = D3D11_DSV_READ_ONLY_DEPTH};
  if (FAILED(device->CreateDepthStencilView(scene->depth_stencil.Get(), &dsv_desc, scene->depth_stencil_view.GetAddressOf()))) {
    return false;
  }
  scene->depth_view = MakeView(scene->depth_stencil.Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  if (ReadBack(scene->depth_stencil.Get()) != scene->depth_words) {
    std::printf("FAIL setup: the depth-stencil's initial data did not land\n");
    return false;
  }
  scene->ssao_bytes.resize(size_t(W) * H);
  for (uint8_t& value : scene->ssao_bytes) {
    value = static_cast<uint8_t>(rng());
  }
  const auto ssao = MakeTexture(W, H, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene->ssao_bytes.data(), W);
  scene->ssao_view = MakeView(ssao.Get(), DXGI_FORMAT_R8_UNORM);
  // World = (ndc x 2.0, ndc y 1.5, depth x 2) + offsets, a little skewed, w near 1 (test\tw_point_light's camera).
  const std::array<float, 3> offset = {unit(-1.f, 1.f), unit(-1.f, 1.f), unit(-0.5f, 0.5f)};
  const std::array<float, 16> matrix = {2.f, unit(-0.1f, 0.1f), unit(-0.1f, 0.1f), offset[0],
                                        unit(-0.1f, 0.1f), 1.5f, unit(-0.1f, 0.1f), offset[1],
                                        unit(-0.1f, 0.1f), unit(-0.1f, 0.1f), 2.f, offset[2],
                                        unit(-0.02f, 0.02f), unit(-0.02f, 0.02f), unit(-0.02f, 0.02f), 1.f};
  scene->camera = {};
  scene->camera[0] = unit(-1.f, 1.f);
  scene->camera[1] = unit(-1.f, 1.f);
  scene->camera[2] = unit(-4.f, -2.f);
  std::copy(matrix.begin(), matrix.end(), scene->camera.begin() + 21 * 4);
  const std::array<float, 4> screen = {float(W), float(H), 1.f / float(W), 1.f / float(H)};
  std::copy(screen.begin(), screen.end(), scene->camera.begin() + 27 * 4);  // c28.x g_vpos_texel_offset 0 (W3: 0.25)
  for (int light = 0; light < 8; ++light) {
    // Over a random pixel's world point, reach 3-5 m (W3's one-light arms lit < 10 % of the frame at 1.5-4 m).
    const float ndc_x = unit(-0.6f, 0.6f);
    const float ndc_y = unit(-0.6f, 0.6f);
    const std::array<float, 4> centre = {2.f * ndc_x + offset[0] + unit(-0.5f, 0.5f), 1.5f * ndc_y + offset[1] + unit(-0.5f, 0.5f),
                                         1.f + offset[2] - unit(0.4f, 1.6f), unit(3.f, 5.f)};
    const std::array<float, 4> colour = {unit(0.f, 3.f), unit(0.f, 3.f), unit(0.f, 3.f), 1.f};
    std::copy(centre.begin(), centre.end(), scene->lights.begin() + light * 4);
    std::copy(colour.begin(), colour.end(), scene->lights.begin() + (8 + light) * 4);
  }
  return scene->ssao_view != nullptr && scene->depth_view != nullptr;
}

// The test's fixed objects: the light draw's pipeline (the game's two shaders, the add-on's builds of them, the light
// vertex shader), the helper stand-in, the target, the set's three textures.
struct Pipeline {
  ComPtr<ID3D11VertexShader> light_vs;
  std::array<ComPtr<ID3D11PixelShader>, 2> game;         // slm, skinlm (the dump's bytes)
  std::array<ComPtr<ID3D11PixelShader>, 2> replacement;  // shaders/pointlight00 / 01
  ComPtr<ID3D11ComputeShader> probe;
  ComPtr<ID3D11SamplerState> point;
  ComPtr<ID3D11SamplerState> linear;
  ComPtr<ID3D11BlendState> add;
  ComPtr<ID3D11DepthStencilState> stencil_equal;
  ComPtr<ID3D11ShaderResourceView> white;    // an SSAO of 1
  ComPtr<ID3D11InputLayout> layout;          // the state gate's sentinels: a real input layout, a rasterizer state that
  ComPtr<ID3D11RasterizerState> scissored;   // culls the full-screen triangle and scissors
  ComPtr<ID3D11Buffer> mask_constants;       // b9 (rt_local_lights.hlsli), the light mask's texture written by MakeMask
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> lighting;
  ComPtr<ID3D11Buffer> point_light;
  ComPtr<ID3D11Buffer> render_scale;
  ComPtr<ID3D11Buffer> lights;
  ComPtr<ID3D11Buffer> probe_constants;
  ComPtr<ID3D11Buffer> probe_request;  // di_probe's in_parts
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  // C1's frames 3-6: a depth-stencil re-created taller (W x TALL_H), and a target of its size (D3D11 binds a
  // depth-stencil view only with render targets of its own dimensions).
  ComPtr<ID3D11Texture2D> tall_target;
  ComPtr<ID3D11RenderTargetView> tall_target_view;
  ComPtr<ID3D11Texture2D> surface;
  ComPtr<ID3D11UnorderedAccessView> surface_uav;
  ComPtr<ID3D11ShaderResourceView> surface_view;
  std::array<ComPtr<ID3D11Texture2D>, 2> di;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> di_uavs;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> di_views;
  std::array<ComPtr<ID3D11Texture2D>, 2> sun_share;  // the sun's share of each pixel, its colour
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> sun_share_uavs;
  ComPtr<ID3D11Texture2D> counts;  // di_probe's lights per pixel
  ComPtr<ID3D11UnorderedAccessView> counts_uav;
};
Pipeline pipeline;

ComPtr<ID3D11Buffer> MakeConstants(UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf());
  return buffer;
}

// The set's textures as dlaa_bridge.h's RT_DI_LIGHTS rules make them (here not shared).
bool MakeSet(Pipeline* made) {
  made->surface = MakeTexture(W, H, DXGI_FORMAT_R32G32B32A32_UINT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  if (made->surface == nullptr) return false;
  device->CreateUnorderedAccessView(made->surface.Get(), nullptr, made->surface_uav.ReleaseAndGetAddressOf());
  made->surface_view = MakeView(made->surface.Get(), DXGI_FORMAT_R32G32B32A32_UINT);
  for (int i = 0; i < 2; ++i) {
    made->di[i] = MakeTexture(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
    if (made->di[i] == nullptr) return false;
    device->CreateUnorderedAccessView(made->di[i].Get(), nullptr, made->di_uavs[i].ReleaseAndGetAddressOf());
    made->di_views[i] = MakeView(made->di[i].Get(), DXGI_FORMAT_R11G11B10_FLOAT);
    made->sun_share[i] = MakeTexture(W, H, (i == 0) ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM,
                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
    if (made->sun_share[i] == nullptr) return false;
    device->CreateUnorderedAccessView(made->sun_share[i].Get(), nullptr, made->sun_share_uavs[i].ReleaseAndGetAddressOf());
    if (made->sun_share_uavs[i] == nullptr) return false;
  }
  return made->surface_uav != nullptr && made->surface_view != nullptr && made->di_views[0] != nullptr && made->di_views[1] != nullptr;
}

// The scene's constants: the camera, lighting_VS_PS's g_hdr_on (c11.x), point_light_PS's viewport (0, 0, 1, 1), the
// render share at b12 (0 at 100 %: render_scale.hlsli reads 1), the lights, the probe's.
void Upload(const Scene& scene, bool hdr, float share, uint32_t light_count, UINT render_width, UINT render_height) {
  context->UpdateSubresource(pipeline.camera.Get(), 0, nullptr, scene.camera.data(), 0, 0);
  std::array<float, 64 * 4> lighting = {};
  lighting[11 * 4] = hdr ? 1.f : 0.f;
  context->UpdateSubresource(pipeline.lighting.Get(), 0, nullptr, lighting.data(), 0, 0);
  const std::array<float, 4> viewport = {0.f, 0.f, 1.f, 1.f};
  context->UpdateSubresource(pipeline.point_light.Get(), 0, nullptr, viewport.data(), 0, 0);
  const float scale = (share < 1.f) ? share : 0.f;
  const std::array<float, 4> render_scale = {scale, scale, scale, scale};
  context->UpdateSubresource(pipeline.render_scale.Get(), 0, nullptr, render_scale.data(), 0, 0);
  context->UpdateSubresource(pipeline.lights.Get(), 0, nullptr, scene.lights.data(), 0, 0);
  struct ProbeConstants {
    std::array<uint32_t, 2> render_size;
    uint32_t light_count;
    float diffuse_scale;
    std::array<float, 2> render_share;
    std::array<float, 2> padding;
    std::array<float, 16 * 4> lights;
  };
  const ProbeConstants probe = {.render_size = {render_width, render_height}, .light_count = light_count,
                                .diffuse_scale = hdr ? 0.004f : 1.f, .render_share = {share, share}, .padding = {},
                                .lights = scene.lights};
  context->UpdateSubresource(pipeline.probe_constants.Get(), 0, nullptr, &probe, 0, 0);
}

// The light draw's state as the game binds it (pre callback): its shader (slm: s0 the SSAO's linear sampler, t4 the SSAO;
// skinlm: s0-s3 the channels' point samplers), the channels at t0-t2, the depth plane at t3, b0 camera, b1 lighting, b2
// point light, b12 render scale; the target, the read-only-depth DSV, stencil EQUAL ref 1 / 3 read mask 3, added.
void BindLightDraw(const Scene& scene, bool skin, bool replacement, UINT render_width, UINT render_height) {
  context->ClearState();
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(pipeline.light_vs.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, pipeline.lights.GetAddressOf());
  const auto& shaders = (replacement ? pipeline.replacement : pipeline.game);
  context->PSSetShader(shaders[skin ? 1 : 0].Get(), nullptr, 0);
  const std::array<ID3D11Buffer*, 3> constants = {pipeline.camera.Get(), pipeline.lighting.Get(), pipeline.point_light.Get()};
  context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->PSSetConstantBuffers(12, 1, pipeline.render_scale.GetAddressOf());
  std::array<ID3D11SamplerState*, 5> samplers = {pipeline.linear.Get(), pipeline.point.Get(), pipeline.point.Get(),
                                                  pipeline.point.Get(), pipeline.point.Get()};
  if (skin) samplers[0] = pipeline.point.Get();
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  const std::array<ID3D11ShaderResourceView*, 5> views = {scene.channel_views[0].Get(), scene.channel_views[1].Get(),
                                                          scene.channel_views[2].Get(), scene.depth_view.Get(),
                                                          scene.ssao_view.Get()};
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->OMSetRenderTargets(1, pipeline.target_view.GetAddressOf(), scene.depth_stencil_view.Get());
  context->OMSetDepthStencilState(pipeline.stencil_equal.Get(), skin ? MODEL_SKIN : MODEL_SLM);
  context->OMSetBlendState(pipeline.add.Get(), nullptr, 0xFFFFFFFF);
  const D3D11_VIEWPORT viewport = {.Width = float(render_width), .Height = float(render_height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
}

// The trace's light mask as BindLocalLights binds it (t42, b9): `slots` the list of every 8 x 8 tile (indices into
// `lights`, at most 32), the pixel words of column x: words[x % 4]; b9's w `words_kind`.
struct Mask {
  ComPtr<ID3D11ShaderResourceView> view;
  std::array<float, 257 * 4> constants = {};

  void Bind() const {
    context->UpdateSubresource(pipeline.mask_constants.Get(), 0, nullptr, constants.data(), 0, 0);
    context->PSSetShaderResources(42, 1, view.GetAddressOf());
    context->PSSetConstantBuffers(9, 1, pipeline.mask_constants.GetAddressOf());
  }
};
void UnbindMask() {
  context->PSSetShaderResources(42, 1, std::array<ID3D11ShaderResourceView*, 1>{}.data());
  context->PSSetConstantBuffers(9, 1, NO_BUFFER.data());
}
Mask MakeMask(const std::vector<std::array<float, 4>>& lights, const std::vector<uint8_t>& slots, const std::array<uint32_t, 4>& words,
              uint32_t words_kind, bool tiles = true) {
  Mask mask;
  std::vector<uint32_t> texels(size_t(W) * (H + H / 4), 0xFFFFFFFFu);
  for (size_t pixel = 0; pixel < size_t(W) * H; ++pixel) {
    texels[pixel] = words[pixel % 4];
  }
  std::array<uint32_t, 8> list;
  list.fill(0xFFFFFFFFu);
  for (size_t slot = 0; slot < slots.size(); ++slot) {
    list[slot / 4] = (list[slot / 4] & ~(0xFFu << (slot % 4 * 8))) | (uint32_t(slots[slot]) << (slot % 4 * 8));
  }
  for (size_t y = 0; y < H / 8; ++y) {
    for (size_t x = 0; x < W / 8; ++x) {
      for (size_t word = 0; word < list.size(); ++word) {
        texels[(H + y * 2 + word / 4) * W + x * 4 + word % 4] = list[word];
      }
    }
  }
  mask.view = MakeView(MakeTexture(W, H + H / 4, DXGI_FORMAT_R32_UINT, D3D11_BIND_SHADER_RESOURCE, texels.data(), W * 4).Get(),
                       DXGI_FORMAT_R32_UINT);
  for (size_t light = 0; light < lights.size(); ++light) {
    std::ranges::copy(lights[light], mask.constants.begin() + light * 4);
  }
  const std::array<uint32_t, 4> count = {uint32_t(lights.size()), 0u, tiles ? H : 0u, words_kind};
  std::memcpy(mask.constants.data() + 128 * 4, count.data(), sizeof(count));
  return mask;
}

template <typename Core>
typename Core::SetViews Views() {
  return {.light_surface = pipeline.surface_uav.Get(),
          .di_light_uavs = {pipeline.di_uavs[0].Get(), pipeline.di_uavs[1].Get()},
          .di_light_views = {pipeline.di_views[0].Get(), pipeline.di_views[1].Get()},
          .sun_share_uavs = {pipeline.sun_share_uavs[0].Get(), pipeline.sun_share_uavs[1].Get()},
          .light_surface_view = pipeline.surface_view.Get()};
}

void ClearTarget(ID3D11RenderTargetView* target_view = pipeline.target_view.Get(), const std::array<FLOAT, 4>& colour = {}) {
  context->ClearRenderTargetView(target_view, colour.data());
}

void ClearSurface() {
  const std::array<UINT, 4> sentinel = {SENTINEL, SENTINEL, SENTINEL, SENTINEL};
  context->ClearUnorderedAccessViewUint(pipeline.surface_uav.Get(), sentinel.data());
}

// The helper stand-in (W3): di_probe over the packed surface into both DI textures, when the request asks DI.
bool ProbeRequest(const Scene& scene, UINT render_width, UINT render_height, uint32_t di_flags) {
  if ((di_flags & twattila::dlaa_bridge::RT_DI_LIGHTS) == 0) return true;
  context->CSSetShader(pipeline.probe.Get(), nullptr, 0);
  const std::array<uint32_t, 4> in_parts = {di_flags & twattila::dlaa_bridge::RT_DI_PARTS};
  context->UpdateSubresource(pipeline.probe_request.Get(), 0, nullptr, in_parts.data(), 0, 0);
  const std::array<ID3D11Buffer*, 6> constants = {pipeline.camera.Get(), nullptr, pipeline.point_light.Get(), nullptr,
                                                  pipeline.probe_constants.Get(), pipeline.probe_request.Get()};
  context->CSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  const std::array<ID3D11ShaderResourceView*, 2> views = {pipeline.surface_view.Get(), scene.depth_view.Get()};
  context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  const std::array<ID3D11UnorderedAccessView*, 3> uavs = {pipeline.di_uavs[0].Get(), pipeline.di_uavs[1].Get(),
                                                          pipeline.counts_uav.Get()};
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data(), nullptr);
  context->Dispatch((render_width + 7) / 8, (render_height + 7) / 8, 1);
  const std::array<ID3D11UnorderedAccessView*, 3> no_uavs = {};
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(no_uavs.size()), no_uavs.data(), nullptr);
  const std::array<ID3D11ShaderResourceView*, 2> no_views = {};
  context->CSSetShaderResources(0, static_cast<UINT>(no_views.size()), no_views.data());
  return true;
}

// C1 / W3b's fake helper: known light in both DI textures, only when the request asks DI.
bool FakeRequest(uint32_t di_flags) {
  if ((di_flags & twattila::dlaa_bridge::RT_DI_LIGHTS) == 0) return true;
  context->ClearUnorderedAccessViewFloat(pipeline.di_uavs[0].Get(), FAKE_SLM.data());
  context->ClearUnorderedAccessViewFloat(pipeline.di_uavs[1].Get(), FAKE_SKIN.data());
  return true;
}

// The core's light-draw callback at the slm draw: frame 0 makes its objects and passes the checks (no ask), frame 1
// asks. `replace` (after frame 0): a mutant's shaders in the core's objects. `live_stencil`: the core's test switch.
// `parts`: the light asked in its two parts. Returns the light surface and the target.
struct Pass {
  std::vector<uint32_t> surface;
  std::vector<uint32_t> target;
  uint32_t requested_flags = UINT32_MAX;  // UINT32_MAX: no request
  bool lights_back = false;
};
template <typename Core>
Pass RunPass(const Scene& scene, UINT render_width, UINT render_height, bool replacement,
             const std::function<void(typename Core::State*)>& replace, const std::function<bool(uint32_t)>& helper,
             bool live_stencil = false, bool parts = false) {
  typename Core::State state;
  BindLightDraw(scene, false, replacement, render_width, render_height);
  const auto views = Views<Core>();
  Pass pass;
  const auto request = [&](uint32_t di_flags) {
    pass.requested_flags = di_flags;
    return helper(di_flags);
  };
  Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = 0, .main_view = true, .asked = false, .render_width = render_width,
                      .render_height = render_height},
             views, request);
  if (replace) replace(&state);
  ClearSurface();
  ClearTarget();
  pass.lights_back = Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = 1, .main_view = true, .asked = true,
                                         .render_width = render_width, .render_height = render_height, .parts = parts, .live_stencil = live_stencil},
                                views, request);
  pass.surface = ReadBack(pipeline.surface.Get());
  pass.target = ReadBack(pipeline.target.Get());
  return pass;
}

// W-S1's verdict: every packed word in the rect = the CPU's, every word outside = the sentinel.
struct PackCheck {
  size_t wrong = 0;
  size_t outside_touched = 0;
  std::array<size_t, 4> models = {};  // rect pixels by stencil & 3
};
PackCheck CheckPack(const Scene& scene, const std::vector<uint32_t>& surface, UINT render_width, UINT render_height) {
  PackCheck check;
  for (size_t y = 0; y < H; ++y) {
    for (size_t x = 0; x < W; ++x) {
      const uint32_t* texel = &surface[(y * W + x) * 4];
      if (x < render_width && y < render_height) {
        ++check.models[scene.Stencil(x, y) & 3u];
        for (int k = 0; k < 4; ++k) {
          check.wrong += (texel[k] != scene.Packed(x, y, k)) ? 1 : 0;
        }
      } else {
        for (int k = 0; k < 4; ++k) {
          check.outside_touched += (texel[k] != SENTINEL) ? 1 : 0;
        }
      }
    }
  }
  return check;
}

// W3's distance in R11G11B10 ULPs at the game value's binade, per rect pixel and channel; the bar n + 2 with n the
// pixel's lights (`counts`, di_probe's).
struct LightCheck {
  double max_ulp = 0.;
  std::array<double, 9> max_ulp_by_n = {};
  std::array<size_t, 9> lit_by_n = {};
  size_t over_bar = 0;     // values past the bar
  size_t lit = 0;          // rect pixels the game lit (any channel > 0)
  size_t lit_slm = 0;
  size_t lit_skin = 0;
  size_t ssao_values = 0;  // distinct SSAO bytes under lit slm pixels
  size_t far_rg = 0;       // lit pixels whose R or G is >= 10x the bar off
};
LightCheck CheckLight(const Scene& scene, const std::vector<uint32_t>& game, const std::vector<uint32_t>& ours,
                      const std::vector<uint32_t>& counts, UINT render_width, UINT render_height) {
  LightCheck check;
  std::array<bool, 256> ssao_seen = {};
  for (size_t y = 0; y < render_height; ++y) {
    for (size_t x = 0; x < render_width; ++x) {
      const size_t pixel = y * W + x;
      const uint32_t n = std::min(counts[pixel], 8u);
      const double bar = n + 2.;
      bool lit = false;
      double rg = 0.;
      double worst = 0.;
      for (int channel = 0; channel < 3; ++channel) {
        const float g = SmallFloat(game[pixel], channel);
        const float o = SmallFloat(ours[pixel], channel);
        lit = lit || g > 0.f;
        const double ulp = (std::isfinite(g) && std::isfinite(o)) ? std::abs(double(o) - double(g)) / SmallUlp(g, channel) : 1e30;
        worst = std::max(worst, ulp);
        check.over_bar += (ulp > bar) ? 1 : 0;
        if (channel < 2) {
          rg = std::max(rg, ulp);
        }
      }
      check.max_ulp = std::max(check.max_ulp, worst);
      check.max_ulp_by_n[n] = std::max(check.max_ulp_by_n[n], worst);
      if (!lit) continue;
      ++check.lit;
      ++check.lit_by_n[n];
      const uint32_t model = scene.Stencil(x, y) & 3u;
      check.lit_slm += (model == MODEL_SLM) ? 1 : 0;
      check.lit_skin += (model == MODEL_SKIN) ? 1 : 0;
      if (model == MODEL_SLM) {
        ssao_seen[scene.ssao_bytes[pixel]] = true;
      }
      check.far_rg += (rg >= 10. * bar) ? 1 : 0;
    }
  }
  check.ssao_values = size_t(std::ranges::count(ssao_seen, true));
  return check;
}

// W3's reference: the game's (or the add-on's) slm then skinlm draw, every light instanced, added into a cleared target,
// its SSAO 1: the torches' direct light takes none.
std::vector<uint32_t> DrawGame(const Scene& scene, uint32_t light_count, bool replacement, UINT render_width, UINT render_height) {
  BindLightDraw(scene, false, replacement, render_width, render_height);
  context->PSSetShaderResources(4, 1, pipeline.white.GetAddressOf());
  ClearTarget();
  context->DrawInstanced(3, light_count, 0, 0);
  BindLightDraw(scene, true, replacement, render_width, render_height);
  context->DrawInstanced(3, light_count, 0, 0);
  return ReadBack(pipeline.target.Get());
}

// The target after the fake helper's light composited once over the base (`added`, <= 1 ulp), or the base alone
// (`untouched`), over the render rect (the tall target's rows below it are not drawn).
struct TargetCheck {
  bool added = true;
  bool untouched = true;
};
TargetCheck CheckTarget(const std::vector<uint32_t>& target) {
  TargetCheck check;
  for (size_t pixel = 0; pixel < size_t(W) * H; ++pixel) {
    check.untouched = check.untouched && target[pixel] == BASE_WORD;
    for (int channel = 0; channel < 3; ++channel) {
      const float expected = BASE[channel] + FAKE_SLM[channel] + FAKE_SKIN[channel];
      const float got = SmallFloat(target[pixel], channel);
      check.added = check.added && std::abs(got - expected) <= SmallUlp(expected, channel);
    }
  }
  return check;
}

// C1's frame record (design 5.3 [D1]).
struct C1Frame {
  bool ask = false;
  uint32_t requested_flags = UINT32_MAX;
  bool packed = false;    // the rect's surface = this frame's inputs
  bool sentinel = false;  // the rect's surface untouched
  bool added = false;     // the target after the game's own draw = the fake light alone composited (<= 1 ulp)
  bool game = false;      // ... = the game's own light whole, as with no mask bound (bit for bit)
  bool checks_ok = false;
  uint64_t failures = 0;
  size_t lit = 0;      // pixels the game's own light lights
  size_t changed = 0;  // the surface's pixels that differ from the frame before's
};
bool operator==(const C1Frame& a, const C1Frame& b) {
  return a.ask == b.ask && a.requested_flags == b.requested_flags && a.packed == b.packed && a.sentinel == b.sentinel
         && a.added == b.added && a.game == b.game && a.checks_ok == b.checks_ok && a.failures == b.failures;
}
std::string Text(const C1Frame& frame) {
  return Format("ask %d request %s pack %s light %s checks %d failures %llu lit %zu", frame.ask ? 1 : 0,
                (frame.requested_flags == UINT32_MAX) ? "none" : ((frame.requested_flags != 0) ? "RT_DI_LIGHTS" : "flags 0"),
                frame.packed ? "packed" : (frame.sentinel ? "untouched" : "WRONG"),
                frame.added ? "DI" : (frame.game ? "the game's" : "WRONG"), frame.checks_ok ? 1 : 0,
                static_cast<unsigned long long>(frame.failures), frame.lit);
}

// C1: frames 0-7 through the core (the ask of frame F reads frame F-1's checks). Scenes: 0, 1 A; 2 B (a camera cut);
// 3-6 C (a re-created larger depth-stencil); 7 D. Frames 4 and 5 bind a smaller texture at t1 (`bad_frame_4` false: frame
// 4 keeps the good one, the control). After the callback the game's own draw of light 0 (the add-on's pointlight00) under
// the trace's mask as the host binds it: every pixel a DI pixel (word 0) in a frame that asked, every bit on in one that did
// not, none where the callback gave the lights back (`heed` false: a host that does not, the control).
template <typename Core>
std::vector<C1Frame> RunC1(const std::array<const Scene*, 8>& scenes, const ComPtr<ID3D11ShaderResourceView>& small_view,
                           bool bad_frame_4, bool live_stencil = false, bool heed = true) {
  typename Core::State state;
  const auto views = Views<Core>();
  std::vector<C1Frame> frames(8);
  std::vector<uint32_t> last_surface;
  for (uint64_t f = 0; f < 8; ++f) {
    const Scene& scene = *scenes[f];
    C1Frame& frame = frames[f];
    Upload(scene, true, 1.f, 1, W, H);
    BindLightDraw(scene, false, false, W, H);
    const bool tall = scene.ds_height != H;
    ID3D11RenderTargetView* target_view = (tall ? pipeline.tall_target_view.Get() : pipeline.target_view.Get());
    if (tall) context->OMSetRenderTargets(1, &target_view, scene.depth_stencil_view.Get());
    if (f == 5 || (f == 4 && bad_frame_4)) context->PSSetShaderResources(1, 1, small_view.GetAddressOf());
    frame.ask = Core::Asks(state, f);
    ClearSurface();
    ClearTarget(target_view, BASE);
    const auto request = [&](uint32_t di_flags) {
      frame.requested_flags = di_flags;
      return FakeRequest(di_flags);
    };
    const bool lights_back = Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = f, .main_view = true, .asked = frame.ask, .render_width = W,
                                                 .render_height = H, .live_stencil = live_stencil},
                                        views, request);
    ID3D11Texture2D* target_texture = (tall ? pipeline.tall_target.Get() : pipeline.target.Get());
    const std::array<float, 4> light = {scene.lights[0], scene.lights[1], scene.lights[2], scene.lights[3]};
    const Mask mask = MakeMask({light}, {0}, frame.ask ? std::array<uint32_t, 4>{} : ALL_LIT, frame.ask ? WORDS_DI : 0u);
    context->PSSetShader(pipeline.replacement[0].Get(), nullptr, 0);
    if (!lights_back || !heed) mask.Bind();
    context->DrawInstanced(3, 1, 0, 0);
    std::vector<uint32_t> surface = ReadBack(pipeline.surface.Get());
    const std::vector<uint32_t> target = ReadBack(target_texture);
    UnbindMask();
    ClearTarget(target_view, BASE);
    context->DrawInstanced(3, 1, 0, 0);
    const std::vector<uint32_t> game = ReadBack(target_texture);
    frame.game = target == game;
    frame.lit = size_t(std::ranges::count_if(game | std::views::take(size_t(W) * H), [](uint32_t texel) { return texel != BASE_WORD; }));
    frame.packed = true;
    frame.sentinel = true;
    for (size_t y = 0; y < H; ++y) {
      for (size_t x = 0; x < W; ++x) {
        if (!last_surface.empty()) frame.changed += (std::memcmp(&surface[(y * W + x) * 4], &last_surface[(y * W + x) * 4], 16) != 0) ? 1 : 0;
        for (int k = 0; k < 4; ++k) {
          const uint32_t word = surface[(y * W + x) * 4 + k];
          frame.packed = frame.packed && word == scene.Packed(x, y, k);
          frame.sentinel = frame.sentinel && word == SENTINEL;
        }
      }
    }
    frame.added = CheckTarget(target).added;
    frame.checks_ok = state.checks_ok;
    frame.failures = state.check_failures;
    last_surface = std::move(surface);
  }
  return frames;
}

// B-4, the real-frame gate (run.ps1 -Frame, frame_inputs.py's folder): a recorded night frame's light draw (its channels,
// depth-stencil, SSAO and constants; the game's own depth copy offered as the host offers it) through the pack, the DI
// textures the helper itself wrote (its play of a recorded night battle) as the request's result, and the composite into
// a cleared RGBA16F target. Bar: at every pixel the light added = DI[0] + DI[1], the planes being the light times the
// game's surface already (dlaa_bridge.h RT_DI_LIGHTS), within 1 half-float ulp of the exact sum.
struct FrameCheck {
  size_t torch_pixels = 0;  // the exact sum not 0
  size_t slm_pixels = 0;    // DI[0] / DI[1] not 0
  size_t skin_pixels = 0;
  size_t over_bar = 0;      // pixels past 1 half ulp (any channel)
  double max_ulp = 0.;
  PackCheck pack;
  bool own_copy = false;
  bool lights_back = false;
  uint32_t requested_flags = UINT32_MAX;
};
struct RealFrame {
  Scene scene;
  std::vector<uint8_t> camera;
  std::vector<uint16_t> ssao;  // half floats
  UINT ssao_width = 0;
  UINT ssao_height = 0;
  ComPtr<ID3D11Texture2D> depth_copy;
  std::array<std::vector<uint32_t>, 2> planes;
};

bool LoadFrame(const std::filesystem::path& folder, RealFrame* frame) {
  std::ifstream list(folder / "inputs.txt");
  std::vector<uint32_t> copy_words;
  int loaded = 0;
  for (std::string line; std::getline(list, line);) {
    std::istringstream cells(line);
    std::string name;
    UINT width = 0;
    UINT height = 0;
    cells >> name >> width >> height;
    std::ifstream file(folder / (name + ".bin"), std::ios::binary);
    const std::vector<char> bytes = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const auto words = [&](std::vector<uint32_t>* to) {
      if (width != W || height != H || bytes.size() != size_t(W) * H * 4) return;
      to->resize(size_t(W) * H);
      std::memcpy(to->data(), bytes.data(), bytes.size());
      ++loaded;
    };
    if (name.starts_with("channel_")) words(&frame->scene.channel_words.at(name.back() - '0'));
    if (name.starts_with("di_light_")) words(&frame->planes.at(name.back() - '0'));
    if (name == "depth_stencil") words(&frame->scene.depth_words);
    if (name == "depth_copy") words(&copy_words);
    if (name == "camera") {
      frame->camera.assign(bytes.begin(), bytes.end());
      ++loaded;
    }
    if (name == "ssao" && bytes.size() == size_t(width) * height * 2) {
      frame->ssao_width = width;
      frame->ssao_height = height;
      frame->ssao.resize(size_t(width) * height);
      std::memcpy(frame->ssao.data(), bytes.data(), bytes.size());
      ++loaded;
    }
  }
  if (loaded != 9 || frame->camera.size() < 29 * 16) return false;  // the camera up to c28
  Scene& scene = frame->scene;
  for (size_t channel = 0; channel < scene.channel_views.size(); ++channel) {
    scene.channel_views[channel] = MakeView(
        MakeTexture(W, H, DXGI_FORMAT_B8G8R8A8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, scene.channel_words[channel].data(), W * 4).Get(),
        DXGI_FORMAT_B8G8R8A8_UNORM);
    if (scene.channel_views[channel] == nullptr) return false;
  }
  scene.depth_stencil = MakeTexture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE,
                                    scene.depth_words.data(), W * 4);
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT,
                                                  .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
                                                  .Flags = D3D11_DSV_READ_ONLY_DEPTH};
  if (scene.depth_stencil == nullptr
      || FAILED(device->CreateDepthStencilView(scene.depth_stencil.Get(), &dsv_desc, scene.depth_stencil_view.GetAddressOf()))) {
    return false;
  }
  scene.depth_view = MakeView(scene.depth_stencil.Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  frame->depth_copy = MakeTexture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, copy_words.data(), W * 4);
  scene.ssao_view = MakeView(MakeTexture(frame->ssao_width, frame->ssao_height, DXGI_FORMAT_R16_FLOAT, D3D11_BIND_SHADER_RESOURCE,
                                         frame->ssao.data(), frame->ssao_width * 2).Get(),
                             DXGI_FORMAT_R16_FLOAT);
  return scene.depth_view != nullptr && frame->depth_copy != nullptr && scene.ssao_view != nullptr;
}

// The controls: `shift`: the planes land that many pixels to the right; `without`: that plane left empty; `composite`: another
// composite shader's bytes.
FrameCheck RunFrame(const RealFrame& frame, UINT shift = 0, size_t without = SIZE_MAX, std::span<const uint8_t> composite = {}) {
  FrameCheck check;
  const auto target = MakeTexture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> target_view;
  if (target == nullptr || FAILED(device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf()))) return check;
  std::array<uint8_t, 64 * 16> camera = {};
  std::ranges::copy(frame.camera | std::views::take(camera.size()), camera.begin());
  context->UpdateSubresource(pipeline.camera.Get(), 0, nullptr, camera.data(), 0, 0);
  context->UpdateSubresource(pipeline.render_scale.Get(), 0, nullptr, std::array<float, 4>{}.data(), 0, 0);
  std::array<std::vector<uint32_t>, 2> landed;
  for (size_t plane = 0; plane < landed.size(); ++plane) {
    landed[plane] = (plane == without) ? std::vector<uint32_t>(size_t(W) * H) : frame.planes[plane];
    std::shift_right(landed[plane].begin(), landed[plane].end(), shift);
  }
  Real::State state;
  BindLightDraw(frame.scene, false, false, W, H);
  if (!composite.empty()) {
    (void)Real::Draw(&state, {.shader_hash = SKIN_HASH, .frame = 0, .main_view = true, .render_width = W, .render_height = H}, Views<Real>(),
                     [](uint32_t) { return true; });
    device->CreatePixelShader(composite.data(), composite.size(), nullptr, state.objects.composite.ReleaseAndGetAddressOf());
  }
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), frame.scene.depth_stencil_view.Get());
  ClearTarget(target_view.Get());
  ClearSurface();
  marks.clear();
  check.lights_back = Real::Draw(&state, {.shader_hash = SLM_HASH, .frame = 1, .main_view = true, .asked = true, .render_width = W,
                                          .render_height = H, .stencil_copy = frame.depth_copy.Get(),
                                          .stencil_copy_of = frame.scene.depth_stencil.Get()},
                                 Views<Real>(), [&](uint32_t di_flags) {
                                   check.requested_flags = di_flags;
                                   for (size_t plane = 0; plane < landed.size(); ++plane) {
                                     context->UpdateSubresource(pipeline.di[plane].Get(), 0, nullptr, landed[plane].data(), W * 4, 0);
                                   }
                                   return true;
                                 });
  check.own_copy = marks.find("rt_di_depth_copy") != std::string::npos;
  check.pack = CheckPack(frame.scene, ReadBack(pipeline.surface.Get()), W, H);
  const std::vector<uint32_t> light = ReadBack(target.Get());
  for (size_t y = 0; y < H; ++y) {
    for (size_t x = 0; x < W; ++x) {
      const size_t pixel = y * W + x;
      const uint32_t slm = frame.planes[0][pixel];
      const uint32_t skin = frame.planes[1][pixel];
      bool lit = false;
      double worst = 0.;
      for (int channel = 0; channel < 3; ++channel) {
        const double exact = double(SmallFloat(slm, channel)) + double(SmallFloat(skin, channel));
        const auto got = HalfFloat(static_cast<uint16_t>(light[pixel * 2 + channel / 2] >> ((channel % 2) * 16)));
        const int binade = (exact > 0.) ? std::max(int(std::floor(std::log2(exact))), -14) : -14;
        lit = lit || exact > 0.;
        worst = std::max(worst, std::abs(double(got) - exact) / std::ldexp(1., binade - 10));
      }
      check.torch_pixels += lit ? 1 : 0;
      check.slm_pixels += (slm != 0u) ? 1 : 0;
      check.skin_pixels += (skin != 0u) ? 1 : 0;
      check.over_bar += (worst > 1.) ? 1 : 0;
      check.max_ulp = std::max(check.max_ulp, worst);
    }
  }
  return check;
}

// The own passes' GPU time on that frame (bars G1 and G2 of d_s8_1205.md 5.8), `runs` asked frames after 8 unread ones, at
// a native and a DLSS Quality render rect, the stencil from the game's depth copy, from the add-on's own copy, and read where
// it lies (LightDraw::live_stencil; the arms in turn, run by run): the median, the median deviation and the range of each
// pass and of their sums. The depth-stencil is drawn before each run (stencil_fill_ps), so it is stored as a drawn one is.
bool TimeFrame(const RealFrame& frame, int runs) {
  std::array<ComPtr<ID3D11Texture2D>, 2> planes;
  for (size_t plane = 0; plane < planes.size(); ++plane) {
    planes[plane] = MakeTexture(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_SHADER_RESOURCE, frame.planes[plane].data(), W * 4);
    if (planes[plane] == nullptr) return false;
  }
  constexpr D3D11_QUERY_DESC DISJOINT_DESC = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  ComPtr<ID3D11Query> disjoint;
  if (FAILED(device->CreateQuery(&DISJOINT_DESC, disjoint.GetAddressOf()))) return false;
  const auto depth_stencil = MakeTexture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
  if (depth_stencil == nullptr) return false;
  std::array<ComPtr<ID3D11DepthStencilView>, 2> depth_views;  // written by the fill; the light draw's, its depth read-only
  for (size_t view = 0; view < depth_views.size(); ++view) {
    const D3D11_DEPTH_STENCIL_VIEW_DESC desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
                                                .Flags = (view == 1) ? UINT{D3D11_DSV_READ_ONLY_DEPTH} : 0u};
    if (FAILED(device->CreateDepthStencilView(depth_stencil.Get(), &desc, depth_views[view].GetAddressOf()))) return false;
  }
  const std::array<ComPtr<ID3D11ShaderResourceView>, 2> recorded = {MakeView(frame.depth_copy.Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS),
                                                                    MakeView(frame.depth_copy.Get(), DXGI_FORMAT_X24_TYPELESS_G8_UINT)};
  const auto live_depth = MakeView(depth_stencil.Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> fill;
  device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, full_screen.GetAddressOf());
  device->CreatePixelShader(__stencil_fill_ps.data(), __stencil_fill_ps.size(), nullptr, fill.GetAddressOf());
  std::array<ComPtr<ID3D11DepthStencilState>, 9> fill_states;
  for (size_t pass = 0; pass < fill_states.size(); ++pass) {
    const D3D11_DEPTH_STENCILOP_DESC replace = {.StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP,
                                                .StencilPassOp = D3D11_STENCIL_OP_REPLACE, .StencilFunc = D3D11_COMPARISON_ALWAYS};
    const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE,
                                           .DepthWriteMask = (pass == 0) ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO,
                                           .DepthFunc = D3D11_COMPARISON_ALWAYS, .StencilEnable = (pass != 0) ? TRUE : FALSE, .StencilReadMask = 0xFF,
                                           .StencilWriteMask = static_cast<UINT8>((pass != 0) ? (1u << (pass - 1)) : 0u), .FrontFace = replace,
                                           .BackFace = replace};
    if (FAILED(device->CreateDepthStencilState(&desc, fill_states[pass].GetAddressOf()))) return false;
  }
  const auto fill_constants = MakeConstants(16);
  const auto draw_depth_stencil = [&] {
    context->ClearState();
    context->ClearDepthStencilView(depth_views[0].Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(full_screen.Get(), nullptr, 0);
    context->PSSetShader(fill.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 2, std::array{recorded[0].Get(), recorded[1].Get()}.data());
    context->PSSetConstantBuffers(0, 1, fill_constants.GetAddressOf());
    context->OMSetRenderTargets(0, nullptr, depth_views[0].Get());
    constexpr D3D11_VIEWPORT WHOLE = {.Width = float(W), .Height = float(H), .MaxDepth = 1.f};
    context->RSSetViewports(1, &WHOLE);
    for (size_t pass = 0; pass < fill_states.size(); ++pass) {
      const std::array<uint32_t, 4> bit = {(pass != 0) ? (1u << (pass - 1)) : 0u};
      context->UpdateSubresource(fill_constants.Get(), 0, nullptr, bit.data(), 0, 0);
      context->OMSetDepthStencilState(fill_states[pass].Get(), 0xFF);
      context->Draw(3, 0);
    }
  };
  draw_depth_stencil();
  size_t stencils_off = 0;
  const std::vector<uint32_t> drawn = ReadBack(depth_stencil.Get());
  for (size_t pixel = 0; pixel < drawn.size(); ++pixel) stencils_off += ((drawn[pixel] ^ frame.scene.depth_words[pixel]) >> 24 != 0) ? 1 : 0;
  std::printf("INFO the drawn depth-stencil: %zu stencils off the recorded one\n", stencils_off);
  if (stencils_off != 0) return false;

  constexpr std::array<const char*, 3> ARMS = {"the game's depth copy", "the own copy", "the live stencil"};
  for (const auto& [width, height] : {std::pair{W, H}, std::pair{W * 2 / 3, H * 2 / 3}}) {
    std::array<Real::State, ARMS.size()> states;
    std::array<std::vector<std::pair<std::string, std::vector<double>>>, ARMS.size()> arm_rows;
    for (int run = 0; run < runs + 8; ++run) {
      for (size_t arm = 0; arm < ARMS.size(); ++arm) {
        auto& state = states[arm];
        auto& rows = arm_rows[arm];
        std::vector<ComPtr<ID3D11Query>> run_stamps;
        draw_depth_stencil();
        BindLightDraw(frame.scene, false, false, width, height);
        context->PSSetShaderResources(3, 1, live_depth.GetAddressOf());
        context->OMSetRenderTargets(1, pipeline.target_view.GetAddressOf(), depth_views[1].Get());
        ClearTarget();
        marks.clear();
        context->Begin(disjoint.Get());
        stamps = &run_stamps;
        (void)Real::Draw(&state, {.shader_hash = SLM_HASH, .frame = uint64_t(run) + 1, .main_view = true, .asked = true, .render_width = width,
                                  .render_height = height, .stencil_copy = (arm == 0) ? frame.depth_copy.Get() : nullptr,
                                  .stencil_copy_of = depth_stencil.Get(), .live_stencil = arm == 2},
                   Views<Real>(), [&](uint32_t) {
                     for (size_t plane = 0; plane < planes.size(); ++plane) {
                       context->CopyResource(pipeline.di[plane].Get(), planes[plane].Get());
                     }
                     return true;
                   });
        stamps = nullptr;
        context->End(disjoint.Get());
        context->Flush();
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
        HRESULT read = S_FALSE;
        while ((read = context->GetData(disjoint.Get(), &clock, sizeof(clock), 0)) == S_FALSE) YieldProcessor();
        if (FAILED(read)) return false;
        if (run < 8 || clock.Disjoint) continue;
        std::istringstream names(marks);
        double sum = 0.;
        double whole = 0.;
        const auto add = [&](const std::string& name, double ms) {
          auto row = std::ranges::find(rows, name, &std::pair<std::string, std::vector<double>>::first);
          if (row == rows.end()) row = rows.insert(rows.end(), {name, {}});
          row->second.push_back(ms);
        };
        for (size_t pass = 0; pass * 2 + 1 < run_stamps.size(); ++pass) {
          std::array<uint64_t, 2> ticks = {};
          for (size_t end = 0; end < ticks.size(); ++end) {
            while ((read = context->GetData(run_stamps[pass * 2 + end].Get(), &ticks[end], sizeof(ticks[end]), 0)) == S_FALSE) YieldProcessor();
            if (FAILED(read)) return false;
          }
          std::string name;
          names >> name;
          const double ms = double(ticks[1] - ticks[0]) * 1000. / double(clock.Frequency);
          add(name, ms);
          whole += ms;
          if (name != "rt_di_depth_copy") sum += ms;
        }
        add("G2 (clears, pack, composite)", sum);
        add("all own passes (the arms' judge)", whole);
      }
    }
    for (size_t arm = 0; arm < ARMS.size(); ++arm) {
      for (auto& [name, times] : arm_rows[arm]) {
        std::ranges::sort(times);
        const double median = times[times.size() / 2];
        std::vector<double> off;
        for (const double time : times) off.push_back(std::abs(time - median));
        std::ranges::sort(off);
        std::printf("TIME %ux%u, %s: %s: median %.4f ms, deviation %.4f, %.4f to %.4f, %zu runs\n", width, height,
                    ARMS[arm], name.c_str(), median, off[off.size() / 2], times.front(), times.back(), times.size());
      }
    }
  }
  return true;
}

std::vector<uint32_t> ParseHashes(const std::filesystem::path& readme, bool want_lowdef, bool want_slm_highdef) {
  std::ifstream file(readme);
  std::vector<uint32_t> hashes;
  for (std::string line; std::getline(file, line);) {
    // "| 00 | 0x6426B042 | ps_4_0 | smooth slm highdef | ..."
    std::istringstream cells(line);
    std::vector<std::string> cell;
    for (std::string part; std::getline(cells, part, '|');) {
      cell.push_back(part);
    }
    if (cell.size() < 5 || cell[2].find("0x") == std::string::npos) continue;
    const uint32_t hash = std::stoul(cell[2].substr(cell[2].find("0x")), nullptr, 16);
    const bool lowdef = cell[4].find("lowdef") != std::string::npos;
    const bool slm = cell[4].find(" slm ") != std::string::npos;
    if ((want_lowdef && lowdef) || (want_slm_highdef && slm && !lowdef)) hashes.push_back(hash);
  }
  std::ranges::sort(hashes);
  return hashes;
}

// twins: most of the game's torches are two lights at one place, a near bright one and a far dim one, often only one of them in
// the list. One of the add-on's light draws (pointlight00) under the trace's mask (columns of pixels with the words 0, the
// first one's bit off, the second one's bit off, every bit on): each pixel = the same draw with no mask bound times the
// light's share, bit for bit; in a frame that asked DI without the SSAO.
template <typename Gate, typename Control>
bool TwinLights(const Gate& gate, const Control& control) {
  Scene scene;
  if (!MakeScene(4, W, H, &scene)) return false;
  const auto light = [&](float x, float reach) { return std::array{scene.lights[0] + x, scene.lights[1], scene.lights[2], scene.lights[3] * reach}; };
  const std::array<float, 4> first = light(0.f, 1.f);
  const std::array<float, 4> second = light(0.f, 0.6f);
  const std::array<float, 4> decoy = light(90.f, 1.f);
  static constexpr std::array<uint32_t, 4> WORDS = {0u, ~(1u << 1), ~(1u << 2), ~0u};
  static constexpr std::array<uint32_t, 4> RATIO_WORDS = {0u, std::bit_cast<uint32_t>(1.f), ~(1u << 1), ~0u};
  struct Case {
    const char* name;
    std::vector<std::array<float, 4>> listed;
    std::vector<uint8_t> slots;
    std::array<float, 4> drawn;
    std::array<bool, 4> lit;
    uint32_t kind = WORDS_DI;
    std::array<uint32_t, 4> words = WORDS;
    bool tiles = true;
  };
  const std::vector<Case> cases = {
      {"the unlisted one of two at a place: the game's own light in a DI pixel, its place's shadow elsewhere", {decoy, first}, {0, 1}, second, {true, false, true, true}},
      {"the listed one of the two", {decoy, first}, {0, 1}, first, {false, false, true, true}},
      {"the second one in the frame's list, not in the tile's", {decoy, first, second}, {0, 1}, second, {true, false, true, true}},
      {"both listed, the first", {decoy, first, second}, {0, 1, 2}, first, {false, false, true, true}},
      {"both listed, the second", {decoy, first, second}, {0, 1, 2}, second, {false, true, false, true}},
      {"both listed, the first's reach flickered by 0.17", {decoy, first, second}, {0, 1, 2}, light(0.f, 1.2f), {false, false, true, true}},
      {"both listed, the second's by 0.2", {decoy, first, second}, {0, 1, 2}, light(0.f, 0.48f), {false, true, false, true}},
      {"the first carried 0.2 m", {decoy, first}, {0, 1}, light(0.2f, 1.f), {false, false, true, true}},
      {"another light 0.3 m away", {decoy, first}, {0, 1}, light(0.3f, 1.f), {true, true, true, true}},
      {"no DI asked: the unlisted one takes its place's bit", {decoy, first}, {0, 1}, second, {false, false, true, true}, 0u},
      {"shadow ratios: the same", {decoy, first}, {0, 1}, second, {false, true, false, true}, WORDS_RATIO, RATIO_WORDS},
      {"shadow ratios in a frame that asked DI: the same", {decoy, first}, {0, 1}, second, {false, true, false, true}, WORDS_RATIO | WORDS_DI, RATIO_WORDS},
      {"no tiles: the list's own order", {decoy, first, second}, {}, second, {false, true, false, true}, WORDS_DI, WORDS, false}};
  struct Verdict {
    size_t wrong_cases = 0;
    std::array<size_t, 4> lit = {SIZE_MAX, SIZE_MAX, SIZE_MAX, SIZE_MAX};  // the fewest lit pixels of a case, a column kind
    std::string text;
  };
  const auto run = [&](std::span<const uint8_t> bytes) {
    ComPtr<ID3D11PixelShader> shader;
    device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, shader.GetAddressOf());
    Verdict verdict;
    for (const Case& twin : cases) {
      Scene drawn;
      drawn.lights = scene.lights;
      std::ranges::copy(twin.drawn, drawn.lights.begin());
      drawn.camera = scene.camera;
      Upload(drawn, true, 1.f, 1, W, H);
      const bool di = (twin.kind & WORDS_DI) != 0u;
      const auto draw = [&](const Mask* mask) {
        BindLightDraw(scene, false, true, W, H);
        context->PSSetShader(shader.Get(), nullptr, 0);
        if (mask != nullptr) mask->Bind();
        if (mask == nullptr && di) context->PSSetShaderResources(4, 1, pipeline.white.GetAddressOf());
        ClearTarget();
        context->DrawInstanced(3, 1, 0, 0);
        return ReadBack(pipeline.target.Get());
      };
      const std::vector<uint32_t> whole = draw(nullptr);
      const Mask mask = MakeMask(twin.listed, twin.slots, twin.words, twin.kind, twin.tiles);
      const std::vector<uint32_t> got = draw(&mask);
      std::array<size_t, 4> wrong = {};
      std::array<size_t, 4> lit = {};
      for (size_t pixel = 0; pixel < whole.size(); ++pixel) {
        wrong[pixel % 4] += (got[pixel] != (twin.lit[pixel % 4] ? whole[pixel] : 0u)) ? 1 : 0;
        lit[pixel % 4] += (whole[pixel] != 0u) ? 1 : 0;
      }
      for (size_t column = 0; column < lit.size(); ++column) {
        verdict.lit[column] = std::min(verdict.lit[column], lit[column]);
      }
      if (std::ranges::any_of(wrong, [](size_t count) { return count != 0; })) {
        ++verdict.wrong_cases;
        verdict.text += Format("\n    %s: %zu / %zu / %zu / %zu pixels wrong of %zu lit", twin.name, wrong[0], wrong[1], wrong[2], wrong[3],
                               lit[0] + lit[1] + lit[2] + lit[3]);
      }
    }
    return verdict;
  };
  const Verdict real = run(__ref_pointlight00);
  const size_t fewest = std::ranges::min(real.lit);
  gate("twins: two lights at one place under the trace's mask", real.wrong_cases == 0 && fewest * 1000 >= size_t(W) * H,
       Format("%zu of %zu cases wrong, at least %zu lit pixels a column kind (floor 0.1 %%)", real.wrong_cases, cases.size(), fewest) + real.text);
#define RUN_LIGHT_MUTANT(name, what)                                                                              \
  {                                                                                                              \
    const Verdict verdict = run(__ref_pointlight00_##name);                                                      \
    control(what " (twins)", verdict.wrong_cases != 0, Format("%zu cases wrong", verdict.wrong_cases) + verdict.text); \
  }
  LIGHT_MUTANTS(RUN_LIGHT_MUTANT)
#undef RUN_LIGHT_MUTANT

  // Nothing bound: the add-on's two builds against the game's own bytes, within W3's bar for one light.
  Upload(scene, true, 1.f, 1, W, H);
  double worst = 0.;
  size_t lit = 0;
  for (const bool skin : {false, true}) {
    std::array<std::vector<uint32_t>, 2> targets;
    for (const bool replacement : {false, true}) {
      BindLightDraw(scene, skin, replacement, W, H);
      ClearTarget();
      context->DrawInstanced(3, 1, 0, 0);
      targets[replacement ? 1 : 0] = ReadBack(pipeline.target.Get());
    }
    for (size_t pixel = 0; pixel < targets[0].size(); ++pixel) {
      lit += (targets[0][pixel] != 0u) ? 1 : 0;
      for (int channel = 0; channel < 3; ++channel) {
        const float game = SmallFloat(targets[0][pixel], channel);
        worst = std::max(worst, std::abs(double(SmallFloat(targets[1][pixel], channel)) - game) / SmallUlp(game, channel));
      }
    }
  }
  gate("nothing bound: the add-on's light shaders are the game's", worst <= 3. && lit * 100 >= size_t(W) * H,
       Format("max %.2f ulp (bar 3), %zu lit pixels", worst, lit));
  return true;
}

// night_lights.hlsl's answer a record: all lights' light, DI's part, the draws' part. `lights`: 8 words each, `records`: 16
// words each, `list`: the frame's, `listed` of them, `words`: b9's w. Record i is the pixel at the corner of the mask's tile
// (i % 480, i / 480).
std::vector<std::array<float, 4>> LightSums(std::span<const uint8_t> shader_bytes, std::span<const uint32_t> lights, std::span<const uint32_t> records,
                                            const std::array<std::array<float, 4>, 128>& list, uint32_t listed, uint32_t words) {
  const auto count = static_cast<UINT>(records.size() / 16);
  const UINT tile_row = (count + 479) / 480 * 8;
  std::vector<uint32_t> texels(size_t(W) * (tile_row + tile_row / 4), 0xFFFFFFFFu);
  for (size_t record = 0; record < count; ++record) {
    const size_t x = record % 480;
    const size_t y = record / 480;
    texels[y * 8 * W + x * 8] = records[record * 16 + 15];
    for (size_t word = 0; word < 8; ++word) {
      texels[(tile_row + y * 2 + word / 4) * W + x * 4 + word % 4] = records[record * 16 + word];
    }
  }
  const auto mask = MakeView(MakeTexture(W, tile_row + tile_row / 4, DXGI_FORMAT_R32_UINT, D3D11_BIND_SHADER_RESOURCE, texels.data(), W * 4).Get(), DXGI_FORMAT_R32_UINT);
  std::array<float, 257 * 4> constants = {};
  std::memcpy(constants.data(), list.data(), sizeof(list));
  const std::array<uint32_t, 4> counts = {listed, 0u, tile_row, words};
  std::memcpy(constants.data() + 128 * 4, counts.data(), sizeof(counts));
  context->UpdateSubresource(pipeline.mask_constants.Get(), 0, nullptr, constants.data(), 0, 0);
  const auto structured = [&](const void* data, UINT stride, UINT elements, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = stride * elements, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                    .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = stride};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, (data != nullptr) ? &initial : nullptr, buffer.GetAddressOf());
    return buffer;
  };
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> inputs;
  device->CreateShaderResourceView(structured(lights.data(), 32, static_cast<UINT>(lights.size() / 8), D3D11_BIND_SHADER_RESOURCE).Get(), nullptr, inputs[0].GetAddressOf());
  device->CreateShaderResourceView(structured(records.data(), 64, count, D3D11_BIND_SHADER_RESOURCE).Get(), nullptr, inputs[1].GetAddressOf());
  const auto sums = structured(nullptr, 16, count, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> sums_view;
  device->CreateUnorderedAccessView(sums.Get(), nullptr, sums_view.GetAddressOf());
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 16 * count, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf());
  ComPtr<ID3D11ComputeShader> shader;
  device->CreateComputeShader(shader_bytes.data(), shader_bytes.size(), nullptr, shader.GetAddressOf());
  context->ClearState();
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 2, std::array{inputs[0].Get(), inputs[1].Get()}.data());
  context->CSSetShaderResources(42, 1, mask.GetAddressOf());
  context->CSSetConstantBuffers(9, 1, pipeline.mask_constants.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, sums_view.GetAddressOf(), nullptr);
  context->Dispatch((count + 15) / 16, 1, 1);
  context->CopyResource(staging.Get(), sums.Get());
  std::vector<std::array<float, 4>> read;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return read;
  read.resize(count);
  std::memcpy(read.data(), mapped.pData, read.size() * 16);
  context->Unmap(staging.Get(), 0);
  return read;
}

// night lights: a recorded night frame's own torches (night_lights.py) through the add-on's visibility, at lists of 64 and 128:
// in a DI pixel the helper's DI and the game's draws give every light once; elsewhere each light's share by the rule.
template <typename Gate, typename Control>
void NightLights(const std::filesystem::path& folder, const Gate& gate, const Control& control) {
  for (const uint32_t listed : {64u, 128u}) {
    std::ifstream file(folder / Format("lights_%u.bin", listed), std::ios::binary);
    const std::vector<char> bytes = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    std::array<uint32_t, 2> counts = {};
    if (bytes.size() >= sizeof(counts)) std::memcpy(counts.data(), bytes.data(), sizeof(counts));
    const auto [light_count, records] = counts;
    const size_t lights_at = sizeof(counts);
    const size_t list_at = lights_at + size_t(light_count) * 32;
    const size_t records_at = list_at + 128 * 16;
    const size_t wants_at = records_at + size_t(records) * 64;
    if (records == 0 || records > 480 * 270 || bytes.size() != wants_at + size_t(records) * 8) {
      gate(Format("night lights, a list of %u", listed), false, "no lights_<n>.bin of night_lights.py in the frame's folder");
      continue;
    }
    std::vector<uint32_t> record_words(size_t(records) * 16);
    std::memcpy(record_words.data(), bytes.data() + records_at, record_words.size() * 4);
    std::vector<std::array<float, 2>> wants(records);
    std::memcpy(wants.data(), bytes.data() + wants_at, wants.size() * 8);
    std::vector<uint32_t> light_words(size_t(light_count) * 8);
    std::memcpy(light_words.data(), bytes.data() + lights_at, light_words.size() * 4);
    std::array<std::array<float, 4>, 128> list = {};
    std::memcpy(list.data(), bytes.data() + list_at, sizeof(list));
    struct Verdict {
      size_t di_pixels = 0;
      double lost = 0.;     // the DI pixels' light in neither part, over all of theirs
      double worst_di = 0.; // a DI pixel's error over its light
      double worst = 0.;    // any record's draws' share of its light off the rule's
      double off = 0.;      // all records' light off the rule's, over all of it (the two reckonings read the same lights)
    };
    const auto run = [&](std::span<const uint8_t> shader_bytes) {
      Verdict verdict;
      const auto read = LightSums(shader_bytes, light_words, record_words, list, listed, WORDS_DI);
      if (read.size() != records) return verdict;
      double all = 0.;
      std::array<double, 2> light_sums = {};
      for (size_t record = 0; record < records; ++record) {
        const auto& [total, di, game, unused] = read[record];
        const double light = std::max(double(total), 1e-6);
        light_sums[0] += total;
        light_sums[1] += wants[record][0];
        // A share, each of its own total: at a light's rim the amount is all float rounding (1 - distance / reach), and a pixel
        // only a rim reaches holds 6e-7 of light. Lit in one reckoning alone: the amounts.
        const auto& [want_total, want_game] = wants[record];
        verdict.worst = std::max(verdict.worst, (total > 0.f && want_total > 0.f) ? std::abs(double(game) / total - double(want_game) / want_total)
                                                                                  : std::abs(double(total) - want_total));
        if (record_words[record * 16 + 11] == 0u) continue;
        ++verdict.di_pixels;
        all += total;
        verdict.lost += double(total) - di - game;
        verdict.worst_di = std::max(verdict.worst_di, std::abs(double(total) - di - game) / light);
      }
      verdict.lost /= std::max(all, 1e-6);
      verdict.off = std::abs(light_sums[0] / std::max(light_sums[1], 1e-6) - 1.);
      return verdict;
    };
    const auto text = [&](const Verdict& verdict) {
      return Format("%zu DI pixels of %u: %.4f %% of their light in neither part, the worst pixel %.2e of its light off; every record's draws' share within %.2e of the rule's, all light within %.2e",
                    verdict.di_pixels, records, verdict.lost * 100., verdict.worst_di, verdict.worst, verdict.off);
    };
    const Verdict real = run(__night_lights);
    gate(Format("night lights, a list of %u: every light once", listed), real.di_pixels >= 100 && real.worst_di <= 1e-4 && real.worst <= 1e-4 && real.off <= 1e-4, text(real));
    if (listed == 64u) {
      const Verdict placed = run(__night_lights_place);
      control("lights matched by place alone (night lights, a list of 64)", placed.lost >= 0.01, text(placed));
    }
  }
}

// light stacks: the pick itself against one that compares every light with every other, over made-up lights in heaps of up to
// 9 on the search cells' borders, both signs, one of them no number.
template <typename Pick>
size_t WrongPicks(const Pick& pick) {
  std::mt19937 random(5);
  const auto between = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
  size_t wrong = 0;
  for (int set = 0; set < 200; ++set) {
    std::vector<std::array<float, 4>> lights;
    for (int heap = 0; heap < 60; ++heap) {
      const std::array<float, 3> at = {std::floor(between(-9.f, 9.f)) * 0.5f, std::floor(between(-2.f, 2.f)) * 0.5f, std::floor(between(-9.f, 9.f)) * 0.5f};
      for (int left = static_cast<int>(random() % 9u); left >= 0; --left) {
        lights.push_back({at[0] + between(-0.2f, 0.2f), at[1] + between(-0.2f, 0.2f), at[2] + between(-0.2f, 0.2f), between(1.f, 9.f)});
      }
    }
    lights[random() % lights.size()][0] = std::numeric_limits<float>::quiet_NaN();
    std::vector<uint32_t> leads(lights.size());
    std::iota(leads.begin(), leads.end(), 0u);
    std::ranges::shuffle(leads, random);
    const size_t room = 8 + random() % 121u;
    const bool any_reach = set % 2 == 1;
    std::vector<std::vector<uint32_t>> wanted;
    std::vector<bool> seen(lights.size());
    size_t taken = 0;
    for (const uint32_t lead : leads) {
      if (seen[lead] || taken == room) continue;
      std::vector<uint32_t> stack = {lead};
      seen[lead] = true;
      for (size_t place = 0; place < stack.size(); ++place) {
        for (uint32_t other = 0; other < lights.size(); ++other) {
          const auto& [x, y, z, reach] = lights[stack[place]];
          const auto& mate = lights[other];
          const bool close_by = std::hypot(mate[0] - x, mate[1] - y, mate[2] - z) < 0.25f;
          if (seen[other] || !close_by || (!any_reach && std::abs(mate[3] - reach) > 0.52f * std::max(mate[3], reach))) continue;
          seen[other] = true;
          stack.push_back(other);
        }
      }
      if (stack.size() > room - taken) continue;
      taken += stack.size();
      std::ranges::sort(stack);
      wanted.push_back(stack);
    }
    std::vector<uint32_t> picked;
    pick(lights, leads, room, any_reach, &picked);
    size_t at = 0;
    bool same = picked.size() == taken;
    for (const auto& stack : wanted) {
      if (!same) break;
      std::ranges::sort(picked.begin() + at, picked.begin() + at + stack.size());
      same = std::ranges::equal(stack, std::span(picked).subspan(at, stack.size()));
      at += stack.size();
    }
    wrong += same ? 0 : 1;
  }
  return wrong;
}

// fire stacks: the same night's torches with the camera beside a burning house (the recorded view's nearest is 164 m away),
// flat ground 1 m under each fire: the add-on's own pick (light_stacks.hpp), then as NightLights: every light once.
template <typename Gate, typename Control>
void FireStacks(const std::filesystem::path& folder, const Gate& gate, const Control& control) {
  const auto whole = [](const auto& lights, const auto& leads, size_t room, bool any_reach, std::vector<uint32_t>* picked) {
    twattila::light_stacks::Workspace workspace;
    twattila::light_stacks::PickWhole(lights, leads, room, any_reach, &workspace, picked);
  };
  const auto one_cell = [](const auto& lights, const auto& leads, size_t room, bool any_reach, std::vector<uint32_t>* picked) {
    twattila::light_stacks_m62::Workspace workspace;
    twattila::light_stacks_m62::PickWhole(lights, leads, room, any_reach, &workspace, picked);
  };
  const auto plain = [](const auto&, const auto& leads, size_t room, bool, std::vector<uint32_t>* picked) {
    const auto best = leads | std::views::take(room);
    picked->assign(best.begin(), best.end());
  };
  const auto by_reach = [&](const auto& lights, const auto& leads, size_t room, bool, std::vector<uint32_t>* picked) {
    whole(lights, leads, room, false, picked);
  };
  const size_t wrong = WrongPicks(whole);
  gate("light stacks, the pick", wrong == 0, Format("%zu of 200 made-up sets differ from comparing every light with every other", wrong));
  const size_t missed = WrongPicks(one_cell);
  control("M62 only one cell searched for a light's neighbours", missed > 0, Format("%zu of 200 made-up sets differ", missed));

  // night_lights.py's table: place, reach, brightness, the list's place, the brightest channel.
  struct NightLight {
    std::array<float, 4> light;
    float brightness;
    int32_t listed;
    float channel;
    float traced_reach;  // 0: as drawn
  };
  std::ifstream file(folder / "lights_64.bin", std::ios::binary);
  std::array<uint32_t, 2> counts = {};
  file.read(reinterpret_cast<char*>(counts.data()), sizeof(counts));
  std::vector<NightLight> night(file ? std::min(counts[0], 100000u) : 0u);
  file.read(reinterpret_cast<char*>(night.data()), static_cast<std::streamsize>(night.size() * sizeof(NightLight)));
  if (!file || night.empty() || night[0].channel <= 0.f) {
    gate("fire stacks", false, "no lights_64.bin of today's night_lights.py in the frame's folder");
    return;
  }
  const auto close_by = [&](const NightLight& a, const NightLight& b) {
    return std::hypot(a.light[0] - b.light[0], a.light[1] - b.light[1], a.light[2] - b.light[2]) < 0.25f;
  };
  struct Verdict {
    size_t points = 0;
    double all = 0.;
    double lost = 0.;
    double worst = 0.;
    size_t listed = 0;
  };
  const auto half = [&](const auto& lights, const auto& leads, size_t room, bool any_reach, std::vector<uint32_t>* picked) {
    whole(lights, leads, room, any_reach, picked);
    size_t place = 0;
    std::erase_if(*picked, [&](uint32_t) { return (place++ % 2) != 0; });
  };
  // Every arm sees the same cameras and points. `pulse`: the list is older than the draws, a light's reach off its middle by
  // up to this share in each, on its own (0: the same reaches).
  const auto run = [&](const auto& pick, uint32_t room, uint32_t words, bool any_reach, float pulse, std::span<const uint8_t> shader_bytes) {
    std::vector<size_t> fires;
    for (size_t index = 0; index < night.size(); ++index) {
      const bool several = std::ranges::any_of(night, [&](const NightLight& other) {
        return &other != &night[index] && close_by(other, night[index])
               && (any_reach || std::abs(other.light[3] - night[index].light[3]) <= 0.3f * std::max(other.light[3], night[index].light[3]));
      });
      if (several && std::ranges::none_of(fires, [&](size_t fire) { return close_by(night[fire], night[index]); })) fires.push_back(index);
    }
    Verdict verdict;
    std::mt19937 random(3);
    const auto between = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
    for (int camera = 0; camera < 40 && !fires.empty(); ++camera) {
      const auto& beside = night[fires[random() % fires.size()]].light;
      const float angle = between(0.f, 6.2831853f);
      const float distance = between(10.f, 60.f);
      const std::array<float, 3> eye = {beside[0] + (distance * std::cos(angle)), beside[1] + (distance * 0.5f), beside[2] + (distance * std::sin(angle))};
      std::vector<NightLight> traced = night;  // as listed
      std::vector<NightLight> lights = night;  // as drawn
      if (pulse > 0.f) {
        for (size_t index = 0; index < night.size(); ++index) {
          traced[index].light[3] *= 1.f + between(-pulse, pulse);
          lights[index].light[3] *= 1.f + between(-pulse, pulse);
          lights[index].traced_reach = traced[index].light[3];
        }
      }
      // rt_core.hpp Trace's score and its leads: up to twice the list.
      std::vector<std::pair<float, uint32_t>> ranks;
      for (uint32_t index = 0; index < traced.size(); ++index) {
        const auto& [x, y, z, reach] = traced[index].light;
        const float squared = ((x - eye[0]) * (x - eye[0])) + ((y - eye[1]) * (y - eye[1])) + ((z - eye[2]) * (z - eye[2]));
        ranks.emplace_back(traced[index].channel * reach * reach / std::max(squared, 1.f), index);
      }
      std::ranges::stable_sort(ranks, std::greater{}, &std::pair<float, uint32_t>::first);
      std::vector<uint32_t> picked;
      pick(traced | std::views::transform(&NightLight::light), ranks | std::views::take(room * 2) | std::views::values, size_t{room}, any_reach, &picked);
      verdict.listed += picked.size();
      for (NightLight& light : lights) light.listed = -1;
      std::array<std::array<float, 4>, 128> list = {};
      for (size_t place = 0; place < picked.size(); ++place) {
        lights[picked[place]].listed = static_cast<int32_t>(place);
        list[place] = traced[picked[place]].light;
      }
      std::vector<uint32_t> records;
      for (const size_t fire : fires) {
        const auto& [x, y, z, reach] = night[fire].light;
        if (std::hypot(x - eye[0], y - eye[1], z - eye[2]) >= 150.f) continue;
        for (int point = 0; point < 16; ++point) {
          const float around = between(0.f, 6.2831853f);
          const float away = 3.5f * std::sqrt(between(0.f, 1.f));
          const std::array<float, 3> at = {x + (away * std::cos(around)), y - 1.f, z + (away * std::sin(around))};
          std::array<uint8_t, 32> slots;
          slots.fill(255);
          size_t reached = 0;
          for (size_t place = 0; place < picked.size() && reached < slots.size(); ++place) {
            const auto& listed = list[place];
            if (listed[1] > at[1] && std::hypot(listed[0] - at[0], listed[1] - at[1], listed[2] - at[2]) < listed[3]) {
              slots[reached++] = static_cast<uint8_t>(place);
            }
          }
          if (reached <= 4) continue;  // no DI pixel
          std::array<uint32_t, 16> record = {};
          std::memcpy(record.data(), slots.data(), slots.size());
          std::memcpy(record.data() + 8, at.data(), sizeof(at));
          record[11] = 1u;
          record[13] = std::bit_cast<uint32_t>(1.f);
          records.insert(records.end(), record.begin(), record.end());
        }
      }
      if (records.empty()) continue;
      const std::span light_words(reinterpret_cast<const uint32_t*>(lights.data()), lights.size() * 8);
      for (const auto& [total, di, game, unused] : LightSums(shader_bytes, light_words, records, list, static_cast<uint32_t>(picked.size()), words)) {
        ++verdict.points;
        verdict.all += total;
        verdict.lost += double(total) - di - game;
        verdict.worst = std::max(verdict.worst, std::abs(double(total) - di - game) / std::max(double(total), 1e-6));
      }
    }
    verdict.lost /= std::max(verdict.all, 1e-6);
    return verdict;
  };
  const auto text = [](const Verdict& verdict) {
    return Format("%zu DI points at 40 cameras: %.4f %% of their light in neither part, the worst point %.2e of its light off; %.1f lights listed a frame",
                  verdict.points, verdict.lost * 100., verdict.worst, double(verdict.listed) / 40.);
  };
  for (const auto& [room, words] : {std::pair{32u, WORDS_DI}, {64u, WORDS_DI}, {128u, WORDS_DI}, {32u, WORDS_DI | WORDS_RATIO}}) {
    const bool both = words != WORDS_DI;
    const std::string arm = Format("a list of %u%s", room, both ? ", Torch and Fire Shadows from Path Tracing on too" : "");
    const Verdict real = run(whole, room, words, both, 0.f, __night_lights);
    gate("fire stacks, " + arm + ": every light once", real.points >= 10000 && real.worst <= 1e-4, text(real));
    // A control passes where the gate's own light bar is false (no DI point: no light off, not passed).
    const Verdict cut = run(plain, room, words, both, 0.f, __night_lights);
    control("the list cut anywhere (fire stacks, " + arm + ")", cut.worst > 1e-4, text(cut));
    if (both) {
      const Verdict reach = run(by_reach, room, words, both, 0.f, __night_lights);
      control("the stacks told by reach too (fire stacks, " + arm + ")", reach.worst > 1e-4, text(reach));
    }
    // The list a few frames older than the draws, the reaches up to 0.2 apart (rt_light_match.h: 0.225 in 8 frames): a light's
    // own light at the older reach is right, so the mean over the fires' points, neither dark nor lit twice (bar 2 %).
    const auto mean = [](const Verdict& verdict) {
      return Format("%zu DI points at 40 cameras: %+.3f %% of their light too much; %.1f lights listed a frame", verdict.points, verdict.lost * -100.,
                    double(verdict.listed) / 40.);
    };
    const Verdict old = run(whole, room, words, both, RT_LIGHT_REACH_FLICKER / 2.f, __night_lights);
    gate("fire stacks, " + arm + ", an older list: neither dark nor lit twice", old.points >= 10000 && std::abs(old.lost) <= 0.02, mean(old));
    const Verdict parted = run(half, room, words, both, RT_LIGHT_REACH_FLICKER / 2.f, __night_lights);
    control("every second light of an older list left out (fire stacks, " + arm + ")", std::abs(parted.lost) > 0.02, mean(parted));
    if (!both) {
      const Verdict twice = run(whole, room, words, both, RT_LIGHT_REACH_FLICKER / 2.f, __night_lights_steady);
      control("no tolerance for an older list's reach (fire stacks, " + arm + ")", std::abs(twice.lost) > 0.02, mean(twice));
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <the dump's cso folder> [<frame_inputs.py's folder> [<runs>]]\n");
    return 2;
  }
  const std::filesystem::path repository = argv[1];
  const std::filesystem::path cso_folder = argv[2];
  int gates_failed = 0;
  int controls_passed = 0;
  const auto gate = [&](const std::string& what, bool pass, const std::string& detail) {
    std::printf("%s %s: %s\n", pass ? "PASS" : "FAIL", what.c_str(), detail.c_str());
    gates_failed += pass ? 0 : 1;
  };
  const auto control = [&](const std::string& what, bool failed, const std::string& detail) {
    std::printf("CONTROL %s %s: %s\n", failed ? "FAILS as it must" : "PASSED (wrong)", what.c_str(), detail.c_str());
    controls_passed += failed ? 0 : 1;
  };
  const auto setup_failed = [&](const char* what) {
    std::printf("FAIL setup: %s\n", what);
    return 1;
  };

  // table: the core's two lists = test\tw_point_light's README table.
  const std::filesystem::path readme = repository / "test" / "tw_point_light" / "README.md";
  const auto sorted = [](auto list) {
    std::vector<uint32_t> hashes(list.begin(), list.end());
    std::ranges::sort(hashes);
    return hashes;
  };
  const std::vector<uint32_t> table_slm = ParseHashes(readme, false, true);
  const std::vector<uint32_t> table_lowdef = ParseHashes(readme, true, false);
  gate("table slm highdef", table_slm.size() == 10 && table_slm == sorted(twattila::torch_di::SLM_HIGHDEF_SHADERS),
       Format("%zu in the README, %zu in torch_di", table_slm.size(), twattila::torch_di::SLM_HIGHDEF_SHADERS.size()));
  gate("table lowdef", table_lowdef.size() == 20 && table_lowdef == sorted(twattila::torch_di::LOWDEF_SHADERS),
       Format("%zu in the README, %zu in torch_di", table_lowdef.size(), twattila::torch_di::LOWDEF_SHADERS.size()));

  // lowdef (CPU): a lowdef draw in another view at frame m = 10; the asks of frames 11-17.
  const auto lowdef_case = [&]<typename Core>(Core) {
    typename Core::State state;
    state.checks_ok = true;
    (void)Core::Draw(&state, {.shader_hash = twattila::torch_di::LOWDEF_SHADERS[0], .frame = 10, .main_view = false},
               typename Core::SetViews{}, [](uint32_t) { return true; });
    std::string refused;
    std::string asked;
    bool right = true;
    for (uint64_t frame = 11; frame <= 17; ++frame) {
      state.slm_frame = frame - 1;
      const bool asks = Core::Asks(state, frame);
      std::string& list = (asks ? asked : refused);
      list += Format("%llu ", static_cast<unsigned long long>(frame));
      right = right && asks == (frame >= 16);
    }
    return std::pair{right && !refused.empty() && !asked.empty(), "refused " + refused + "| asked " + asked};
  };
  const auto [lowdef_right, lowdef_text] = lowdef_case(Real{});
  gate("lowdef rule (m = 10: no ask at 11-15, ask at 16)", lowdef_right, lowdef_text);
  const auto [m8_right, m8_text] = lowdef_case(M8{});
  control("M8 no lowdef rule", !m8_right, m8_text);

  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                               device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    return setup_failed("no D3D11 device");
  }
  // The pipeline's objects.
  const auto game_shader = [&](uint32_t hash) {
    std::ifstream file(cso_folder / Format("0x%08X.ps_4_0.cso", hash), std::ios::binary);
    const std::vector<char> bytes = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    ComPtr<ID3D11PixelShader> shader;
    if (!bytes.empty()) device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, shader.GetAddressOf());
    return shader;
  };
  pipeline.game = {game_shader(SLM_HASH), game_shader(SKIN_HASH)};
  device->CreateVertexShader(__light_vs.data(), __light_vs.size(), nullptr, pipeline.light_vs.GetAddressOf());
  device->CreatePixelShader(__ref_pointlight00.data(), __ref_pointlight00.size(), nullptr, pipeline.replacement[0].GetAddressOf());
  device->CreatePixelShader(__ref_pointlight01.data(), __ref_pointlight01.size(), nullptr, pipeline.replacement[1].GetAddressOf());
  device->CreateComputeShader(__di_probe.data(), __di_probe.size(), nullptr, pipeline.probe.GetAddressOf());
  const auto sampler = [&](D3D11_FILTER filter) {
    const D3D11_SAMPLER_DESC desc = {.Filter = filter, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> state;
    device->CreateSamplerState(&desc, state.GetAddressOf());
    return state;
  };
  pipeline.point = sampler(D3D11_FILTER_MIN_MAG_MIP_POINT);
  pipeline.linear = sampler(D3D11_FILTER_MIN_MAG_MIP_LINEAR);
  D3D11_BLEND_DESC add_desc = {};
  add_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE,
                              .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ONE,
                              .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  device->CreateBlendState(&add_desc, pipeline.add.GetAddressOf());
  const D3D11_DEPTH_STENCILOP_DESC equal = {.StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP,
                                            .StencilPassOp = D3D11_STENCIL_OP_KEEP, .StencilFunc = D3D11_COMPARISON_EQUAL};
  const D3D11_DEPTH_STENCIL_DESC stencil_desc = {.DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO,
                                                 .DepthFunc = D3D11_COMPARISON_ALWAYS, .StencilEnable = TRUE,
                                                 .StencilReadMask = 3, .StencilWriteMask = 0, .FrontFace = equal, .BackFace = equal};
  device->CreateDepthStencilState(&stencil_desc, pipeline.stencil_equal.GetAddressOf());
  pipeline.camera = MakeConstants(64 * 16);
  pipeline.lighting = MakeConstants(64 * 16);
  pipeline.point_light = MakeConstants(16);
  pipeline.render_scale = MakeConstants(16);
  pipeline.lights = MakeConstants(16 * 16);
  pipeline.probe_constants = MakeConstants(32 + 16 * 16);
  pipeline.probe_request = MakeConstants(16);
  pipeline.target = MakeTexture(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
  if (pipeline.target != nullptr) device->CreateRenderTargetView(pipeline.target.Get(), nullptr, pipeline.target_view.GetAddressOf());
  pipeline.tall_target = MakeTexture(W, TALL_H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
  if (pipeline.tall_target != nullptr) {
    device->CreateRenderTargetView(pipeline.tall_target.Get(), nullptr, pipeline.tall_target_view.GetAddressOf());
  }
  pipeline.mask_constants = MakeConstants(257 * 16);
  constexpr uint8_t WHITE = 255;
  pipeline.white = MakeView(MakeTexture(1, 1, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, &WHITE, 1).Get(), DXGI_FORMAT_R8_UNORM);
  const D3D11_INPUT_ELEMENT_DESC element = {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT};
  device->CreateInputLayout(&element, 1, __layout_vs.data(), __layout_vs.size(), pipeline.layout.GetAddressOf());
  const D3D11_RASTERIZER_DESC scissored_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_FRONT, .DepthClipEnable = TRUE, .ScissorEnable = TRUE};
  device->CreateRasterizerState(&scissored_desc, pipeline.scissored.GetAddressOf());
  if (!MakeSet(&pipeline)) return setup_failed("the set's textures");
  pipeline.counts = MakeTexture(W, H, DXGI_FORMAT_R32_UINT, D3D11_BIND_UNORDERED_ACCESS);
  if (pipeline.counts != nullptr) device->CreateUnorderedAccessView(pipeline.counts.Get(), nullptr, pipeline.counts_uav.GetAddressOf());
  if (pipeline.game[0] == nullptr || pipeline.game[1] == nullptr) return setup_failed("the game's two point-light shaders (-Cso)");
  if (pipeline.light_vs == nullptr || pipeline.replacement[0] == nullptr || pipeline.replacement[1] == nullptr
      || pipeline.probe == nullptr || pipeline.add == nullptr || pipeline.stencil_equal == nullptr || pipeline.target_view == nullptr
      || pipeline.tall_target_view == nullptr || pipeline.white == nullptr || pipeline.layout == nullptr || pipeline.scissored == nullptr
      || pipeline.mask_constants == nullptr || pipeline.probe_constants == nullptr || pipeline.probe_request == nullptr || pipeline.counts_uav == nullptr) {
    return setup_failed("the test's shaders, states or textures");
  }
  const auto shader_swap = [](const std::span<const uint8_t> bytes, bool compute) {
    return [bytes, compute](auto* state) {
      if (compute) {
        device->CreateComputeShader(bytes.data(), bytes.size(), nullptr, state->objects.pack.ReleaseAndGetAddressOf());
      } else {
        device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, state->objects.composite.ReleaseAndGetAddressOf());
      }
    };
  };

  // B-4: a real frame (run.ps1 -Frame); its controls.
  if (argc > 3) {
    RealFrame frame;
    if (!LoadFrame(argv[3], &frame)) return setup_failed("the real frame's inputs");
    if (argc > 4) return TimeFrame(frame, std::max(1, std::atoi(argv[4]))) ? 0 : setup_failed("the timed runs");
    const auto text = [](const FrameCheck& check) {
      return Format("%zu of %zu torch pixels past 1 half ulp, max %.3f ulp; DI[0] %zu pixels, DI[1] %zu; pack: %zu wrong words, stencil & 3 = 0 / 1 / 2 / 3: %zu / %zu / %zu / %zu, own depth copy %d, request 0x%X",
                    check.over_bar, check.torch_pixels, check.max_ulp, check.slm_pixels, check.skin_pixels, check.pack.wrong, check.pack.models[0],
                    check.pack.models[1], check.pack.models[2], check.pack.models[3], check.own_copy ? 1 : 0, check.requested_flags);
    };
    const FrameCheck real = RunFrame(frame);
    gate("B-4 a real night frame: the light added = DI[0] + DI[1]",
         real.over_bar == 0 && real.torch_pixels >= 10000 && real.slm_pixels > 0 && real.skin_pixels > 0 && real.pack.wrong == 0 && !real.own_copy
             && !real.lights_back
             && real.requested_flags == twattila::dlaa_bridge::RT_DI_LIGHTS,
         text(real));
    const auto must_fail = [&](const std::string& what, const FrameCheck& check) {
      control(what + " (B-4)", check.over_bar * 100 >= check.torch_pixels && check.torch_pixels > 0, text(check));
    };
    must_fail("the DI planes one pixel to the right", RunFrame(frame, 1));
    must_fail("DI[0] left empty", RunFrame(frame, 0, 0));
    must_fail("DI[1] left empty", RunFrame(frame, 0, 1));
    must_fail("M4 the SSAO back in the composite", RunFrame(frame, 0, SIZE_MAX, __rt_di_composite_m4));
    NightLights(argv[3], gate, control);
    FireStacks(argv[3], gate, control);
  }

  // W-S1: the pack, at the two render rects; its controls at 3840 x 2160.
  {
    Scene scene;
    if (!MakeScene(1, W, H, &scene)) return setup_failed("W-S1's scene");
    Upload(scene, true, 1.f, 1, W, H);
    const auto judge = [&](const Pass& pass, UINT render_width, UINT render_height) {
      const PackCheck check = CheckPack(scene, pass.surface, render_width, render_height);
      const size_t floor = (render_width == W) ? 1000000 : 500000;
      const bool vacuous = std::ranges::any_of(check.models, [&](size_t count) { return count < floor; });
      return std::pair{check.wrong == 0 && check.outside_touched == 0 && !vacuous && pass.requested_flags == twattila::dlaa_bridge::RT_DI_LIGHTS,
                       Format("%zu wrong words, %zu outside touched, stencil & 3 = 0 / 1 / 2 / 3: %zu / %zu / %zu / %zu pixels (floor %zu), request %s",
                              check.wrong, check.outside_touched, check.models[0], check.models[1], check.models[2],
                              check.models[3], floor, (pass.requested_flags == UINT32_MAX) ? "none" : Format("0x%X", pass.requested_flags).c_str())};
    };
    const auto no_helper = [](uint32_t) { return true; };
    for (const auto& [width, height] : {std::pair{W, H}, std::pair{2560u, 1440u}}) {
      const auto [pass, text] = judge(RunPass<Real>(scene, width, height, false, {}, no_helper), width, height);
      gate(Format("W-S1 pack %u x %u", width, height), pass, text);
    }
    for (const auto& [width, height] : {std::pair{W, H}, std::pair{2560u, 1440u}}) {
      const auto [pass, text] = judge(RunPass<Real>(scene, width, height, false, {}, no_helper, true), width, height);
      gate(Format("W-S1 pack %u x %u, the live stencil", width, height), pass, text);
    }
    const auto [m1, m1_text] = judge(RunPass<M1>(scene, W, H, false, {}, no_helper), W, H);
    control("M1 the stencil view on the depth plane (W-S1)", !m1, m1_text);
    const auto [m3, m3_text] = judge(RunPass<Real>(scene, W, H, false, shader_swap(__rt_light_surface_m3, true), no_helper), W, H);
    control("M3 the channels packed BGRA (W-S1)", !m3, m3_text);
    const auto [m70, m70_text] = judge(RunPass<Real>(scene, W, H, false, shader_swap(__rt_light_surface_m70, true), no_helper), W, H);
    control("M70 a cloth of the skin model marked too (W-S1)", !m70, m70_text);
    const auto [m36, m36_text] = judge(RunPass<M36>(scene, W, H, false, {}, no_helper, true), W, H);
    control("M36 the game's targets left on for the live stencil's pack (W-S1)", !m36, m36_text);

    // game copy: one State; the game's own copy of the bound depth-stencil (no copy of our own), one of another
    // resource (other stencils in it), the good one again, one of half the width, of half the height, of another format;
    // none, with the live stencil's switch (no copy either); that again while the output merger holds an unordered access
    // view (the own copy, the view still bound after): always the bound one's stencils.
    std::vector<uint32_t> other_words = scene.depth_words;
    std::ranges::rotate(other_words, other_words.begin() + 1);
    const auto game_copy = MakeTexture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE);
    const auto other_copy = MakeTexture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, other_words.data(), W * 4);
    const auto half_copy = MakeTexture(W / 2, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, scene.depth_words.data(), W * 4);
    const auto low_copy = MakeTexture(W, H / 2, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, scene.depth_words.data(), W * 4);
    const auto float_copy = MakeTexture(W, H, DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_SHADER_RESOURCE, scene.depth_words.data(), W * 4);
    const auto output_texture = MakeTexture(W, H, DXGI_FORMAT_R32_UINT, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> output_view;
    if (output_texture != nullptr) device->CreateUnorderedAccessView(output_texture.Get(), nullptr, output_view.GetAddressOf());
    if (game_copy == nullptr || other_copy == nullptr || half_copy == nullptr || low_copy == nullptr || float_copy == nullptr || output_view == nullptr) {
      return setup_failed("the game copy gate's textures");
    }
    context->CopyResource(game_copy.Get(), scene.depth_stencil.Get());
    struct Offer {
      const char* name;
      ID3D11Resource* copy;
      const ID3D11Resource* copy_of;
      bool own_copy;
      bool live_stencil = false;
      ID3D11UnorderedAccessView* output_view = nullptr;
    };
    const ID3D11Resource* bound_depth = scene.depth_stencil.Get();
    const std::array<Offer, 9> offers = {{{"the game's", game_copy.Get(), bound_depth, false},
                                          {"another resource's", other_copy.Get(), other_copy.Get(), true},
                                          {"the game's again", game_copy.Get(), bound_depth, false},
                                          {"half the width", half_copy.Get(), bound_depth, true},
                                          {"half the height", low_copy.Get(), bound_depth, true},
                                          {"another format", float_copy.Get(), bound_depth, true},
                                          {"the game's, the live switch on", game_copy.Get(), bound_depth, false, true},
                                          {"none, the live switch on", nullptr, nullptr, false, true},
                                          {"none, the live switch on, an output view", nullptr, nullptr, true, true, output_view.Get()}}};
    const auto game_copy_case = [&]<typename Core>(Core) {
      typename Core::State state;
      BindLightDraw(scene, false, false, W, H);
      const auto views = Views<Core>();
      bool right = true;
      std::string text;
      for (uint64_t f = 0; f < offers.size(); ++f) {
        const Offer& offer = offers[f];
        ClearSurface();
        marks.clear();
        if (offer.output_view != nullptr) {
          context->OMSetRenderTargetsAndUnorderedAccessViews(1, pipeline.target_view.GetAddressOf(), scene.depth_stencil_view.Get(), 1, 1,
                                                             &offer.output_view, nullptr);
        }
        const bool lights_back = Core::Draw(&state, {.shader_hash = SKIN_HASH, .frame = f, .main_view = true, .asked = true, .render_width = W,
                                                     .render_height = H, .stencil_copy = offer.copy, .stencil_copy_of = offer.copy_of,
                                                     .live_stencil = offer.live_stencil},
                                            views, no_helper);
        ComPtr<ID3D11UnorderedAccessView> output_after;
        context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 1, 1, output_after.GetAddressOf());
        const bool own_copy = marks.find("rt_di_depth_copy") != std::string::npos;
        const PackCheck check = CheckPack(scene, ReadBack(pipeline.surface.Get()), W, H);
        right = right && check.wrong == 0 && own_copy == offer.own_copy && state.checks_ok && !lights_back && output_after.Get() == offer.output_view;
        text += Format("%s: %zu wrong words, own copy %d (want %d); ", offer.name, check.wrong, own_copy ? 1 : 0, offer.own_copy ? 1 : 0);
      }
      return std::pair{right, text};
    };
    const auto [game_copy_right, game_copy_text] = game_copy_case(Real{});
    gate("game copy: its stencil read, no copy of our own; any other copy refused", game_copy_right, game_copy_text);
    const auto [m29, m29_text] = game_copy_case(M29{});
    control("M29 no test of the copy's source (game copy)", !m29, m29_text);
    const auto [m30, m30_text] = game_copy_case(M30{});
    control("M30 no test of the copy's width (game copy)", !m30, m30_text);
    const auto [m31, m31_text] = game_copy_case(M31{});
    control("M31 no test of the copy's height (game copy)", !m31, m31_text);
    const auto [m37, m37_text] = game_copy_case(M37{});
    control("M37 no test of the output merger's unordered access views (game copy)", !m37, m37_text);
  }

  // W3: pack -> the helper stand-in -> the composite (a random SSAO bound at that draw, as the game's) against the game's
  // two shaders at an SSAO of 1: no ambient occlusion on the torches' direct light.
  {
    Scene scene;
    if (!MakeScene(2, W, H, &scene)) return setup_failed("W3's scene");
    scene.camera[28 * 4] = 0.25f;  // g_vpos_texel_offset: the game's shaders and the probe add it
    struct Arm {
      const char* name;
      uint32_t lights;
      bool hdr;
      float share;
    };
    for (const Arm& arm : {Arm{"one light", 1, true, 1.f}, Arm{"8 lights", 8, false, 1.f}, Arm{"one light, 50 % render", 1, true, 0.5f}}) {
      const UINT width = static_cast<UINT>(W * arm.share);
      const UINT height = static_cast<UINT>(H * arm.share);
      const bool replacement = arm.share < 1.f;
      Upload(scene, arm.hdr, arm.share, arm.lights, width, height);
      const std::vector<uint32_t> game = DrawGame(scene, arm.lights, replacement, width, height);
      const auto helper = [&](uint32_t di_flags) { return ProbeRequest(scene, width, height, di_flags); };
      const std::vector<uint32_t> ours = RunPass<Real>(scene, width, height, replacement, {}, helper).target;
      const std::vector<uint32_t> counts = ReadBack(pipeline.counts.Get());
      const LightCheck check = CheckLight(scene, game, ours, counts, width, height);
      const size_t pixels = size_t(width) * height;
      const bool vacuous = check.lit * 10 < pixels || check.ssao_values < 100 || check.lit_slm * 100 < pixels
                           || check.lit_skin * 100 < pixels;
      std::string by_n;
      for (uint32_t n = 0; n <= arm.lights; ++n) {
        by_n += Format(" %u: %.2f (%zu lit)", n, check.max_ulp_by_n[n], check.lit_by_n[n]);
      }
      gate(Format("W3 %s (%s, %s)", arm.name, arm.hdr ? "HDR" : "SDR", replacement ? "the add-on's pointlight00 / 01" : "the game's 0x6426B042 / 0x90981DA1"),
           check.over_bar == 0 && !vacuous,
           Format("max %.2f ulp (bar n + 2), %zu values past it; max by n lights:%s; lit %zu of %zu pixels (slm %zu, skinlm %zu; floors 10 %% / 1 %% / 1 %%), %zu SSAO values under lit slm (floor 100)",
                  check.max_ulp, check.over_bar, by_n.c_str(), check.lit, pixels, check.lit_slm, check.lit_skin, check.ssao_values));
      const auto mutant = [&](const char* name, const std::vector<uint32_t>& target) {
        const LightCheck wrong = CheckLight(scene, game, target, counts, width, height);
        control(Format("%s (W3 %s)", name, arm.name), wrong.far_rg * 100 >= wrong.lit && wrong.lit > 0,
                Format("max %.1f ulp; %zu of %zu lit pixels R or G >= 10x the bar off (need >= 1 %%)", wrong.max_ulp, wrong.far_rg,
                       wrong.lit));
      };
      const auto swapped = [&](const std::span<const uint8_t> bytes) {
        return RunPass<Real>(scene, width, height, replacement, shader_swap(bytes, false), helper).target;
      };
      if (arm.lights == 1) {
        mutant("M4 the SSAO back in the composite", swapped(__rt_di_composite_m4));
        mutant("M5 the skinlm light left out", swapped(__rt_di_composite_m5));
        mutant("M7 the slm light left out", swapped(__rt_di_composite_m7));
        mutant("M9 one texel off", swapped(__rt_di_composite_m9));
      }

      // The same light in its two parts: asked for, and put together with the colour of the pack.
      const auto parts_shader = [](const std::span<const uint8_t> bytes) {
        return [bytes](auto* state) { device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, state->objects.composite_parts.ReleaseAndGetAddressOf()); };
      };
      const Pass parts = RunPass<Real>(scene, width, height, replacement, {}, helper, false, true);
      const LightCheck parts_check = CheckLight(scene, game, parts.target, counts, width, height);
      gate(Format("W3 in two parts, %s", arm.name),
           parts_check.over_bar == 0 && !vacuous && parts.requested_flags == (twattila::dlaa_bridge::RT_DI_LIGHTS | twattila::dlaa_bridge::RT_DI_PARTS),
           Format("max %.2f ulp (bar n + 2), %zu values past it; request 0x%X", parts_check.max_ulp, parts_check.over_bar, parts.requested_flags));
      if (arm.lights == 1) {
        mutant("M70 the parts not asked for", RunPass<M70>(scene, width, height, replacement, {}, helper, false, true).target);
        mutant("M71 the matte light without the colour", RunPass<Real>(scene, width, height, replacement, parts_shader(__rt_di_composite_parts_m71), helper, false, true).target);
        mutant("M72 the shine left out", RunPass<Real>(scene, width, height, replacement, parts_shader(__rt_di_composite_parts_m72), helper, false, true).target);
      }
    }
  }

  // W3b: frame 1 lights the DI textures (asked, the fake helper), frame 2 asks and the helper lights nothing: no change;
  // frame 3 lights again, frame 4 does not ask: no change.
  {
    Scene scene;
    if (!MakeScene(3, W, H, &scene)) return setup_failed("W3b's scene");
    Upload(scene, true, 1.f, 1, W, H);
    const auto w3b = [&]<typename Core>(Core) {
      typename Core::State state;
      BindLightDraw(scene, false, false, W, H);
      const auto views = Views<Core>();
      std::array<std::vector<uint32_t>, 5> targets;
      for (uint64_t f = 0; f < 5; ++f) {
        ClearTarget(pipeline.target_view.Get(), BASE);
        const bool lights = (f == 1 || f == 3);
        Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = f, .main_view = true, .asked = (f >= 1 && f <= 3), .render_width = W, .render_height = H},
                   views, [&](uint32_t di_flags) {
                     if (lights) return FakeRequest(di_flags);
                     return true;  // the helper ran no DI
                   });
        targets[f] = ReadBack(pipeline.target.Get());
      }
      const auto lit = [](const std::vector<uint32_t>& target) { return size_t(std::ranges::count_if(target, [](uint32_t t) { return t != BASE_WORD; })); };
      return std::array{lit(targets[1]), lit(targets[2]), lit(targets[4])};
    };
    const auto real = w3b(Real{});
    const size_t pixels = size_t(W) * H;
    gate("W3b the clear: a request that lights nothing adds nothing", real[1] == 0 && real[0] * 10 >= pixels,
         Format("frame 2: %zu pixels changed (want 0); frame 1 lit %zu of %zu", real[1], real[0], pixels));
    gate("W3b no ask: no composite", real[2] == 0, Format("frame 4: %zu pixels changed (want 0)", real[2]));
    const auto m6 = w3b(M6{});
    control("M6 no clear (W3b frame 2)", m6[1] != 0, Format("frame 2: %zu pixels changed", m6[1]));
    const auto m13 = w3b(M13{});
    control("M13 no request check (W3b frame 4)", m13[2] != 0, Format("frame 4: %zu pixels changed", m13[2]));

    // checks: one bad input each at an asked first frame: no pack, flags 0, one failure, the log naming the check. The
    // depth-stencil cases bind no target (D3D11 binds a depth-stencil view only with targets of its own kind).
    const auto no_request = [](uint32_t) { return true; };
    const auto texture = [&](D3D11_TEXTURE2D_DESC desc) {
      ComPtr<ID3D11Texture2D> made;
      device->CreateTexture2D(&desc, nullptr, made.GetAddressOf());
      return made;
    };
    const D3D11_TEXTURE2D_DESC channel_desc = {.Width = W, .Height = H, .MipLevels = 2, .ArraySize = 1,
                                               .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .SampleDesc = {.Count = 1},
                                               .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const auto two_mips = MakeView(texture(channel_desc).Get(), DXGI_FORMAT_B8G8R8A8_UNORM);
    const auto depth_view = [&](UINT array_size, UINT samples, DXGI_FORMAT format, DXGI_FORMAT view_format) {
      const auto made = texture({.Width = W, .Height = H, .MipLevels = 1, .ArraySize = array_size, .Format = format,
                                 .SampleDesc = {.Count = samples}, .Usage = D3D11_USAGE_DEFAULT,
                                 .BindFlags = D3D11_BIND_DEPTH_STENCIL});
      D3D11_DEPTH_STENCIL_VIEW_DESC desc = {.Format = view_format, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
      if (array_size > 1) {
        desc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
        desc.Texture2DArray = {.MipSlice = 0, .FirstArraySlice = 0, .ArraySize = 1};
      }
      if (samples > 1) desc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMS;
      ComPtr<ID3D11DepthStencilView> view;
      if (made != nullptr) device->CreateDepthStencilView(made.Get(), &desc, view.GetAddressOf());
      return view;
    };
    const auto two_slices = depth_view(2, 1, DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_D24_UNORM_S8_UINT);
    const auto msaa = depth_view(1, 4, DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_D24_UNORM_S8_UINT);
    const auto d32 = depth_view(1, 1, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_D32_FLOAT);
    const auto msaa_texture = texture({.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_B8G8R8A8_UNORM,
                                       .SampleDesc = {.Count = 4}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET});
    ComPtr<ID3D11ShaderResourceView> msaa_channel;
    if (msaa_texture != nullptr) device->CreateShaderResourceView(msaa_texture.Get(), nullptr, msaa_channel.GetAddressOf());
    if (two_mips == nullptr || two_slices == nullptr || msaa == nullptr || d32 == nullptr || msaa_channel == nullptr) {
      return setup_failed("the checks' inputs");
    }
    struct CheckCase {
      const char* name;
      const char* check;
      std::function<void()> bind;
      UINT render_width = W;
    };
    const auto bind_depth = [](ID3D11DepthStencilView* view) { context->OMSetRenderTargets(0, nullptr, view); };
    const std::array<CheckCase, 8> cases = {{
        {"an sRGB view at t1", "channel views", [&] { context->PSSetShaderResources(1, 1, scene.channel_2_srgb.GetAddressOf()); }},
        {"no view at t2", "channel views", [&] { context->PSSetShaderResources(2, 1, std::array<ID3D11ShaderResourceView*, 1>{}.data()); }},
        {"a 2-mip channel at t0", "channel views", [&] { context->PSSetShaderResources(0, 1, two_mips.GetAddressOf()); }},
        {"a 2-slice depth-stencil", "depth-stencil", [&] { bind_depth(two_slices.Get()); }},
        {"a 4x MSAA depth-stencil", "depth-stencil", [&] { bind_depth(msaa.Get()); }},
        {"a D32 depth-stencil", "depth-stencil", [&] { bind_depth(d32.Get()); }},
        {"render size 0", "render size", [] {}, 0},
        {"a 4x MSAA channel at t0", "channel views", [&] { context->PSSetShaderResources(0, 1, msaa_channel.GetAddressOf()); }},
    }};
    const auto check_case = [&]<typename Core>(Core, const CheckCase& check_case) {
      typename Core::State state;
      BindLightDraw(scene, false, false, W, H);
      check_case.bind();
      ClearSurface();
      last_log.clear();
      uint32_t flags = UINT32_MAX;
      const bool lights_back = Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = 0, .main_view = true, .asked = true,
                                                   .render_width = check_case.render_width, .render_height = H},
                                          Views<Core>(), [&](uint32_t di_flags) {
                                            flags = di_flags;
                                            return true;
                                          });
      const std::vector<uint32_t> surface = ReadBack(pipeline.surface.Get());
      const bool untouched = std::ranges::all_of(surface, [](uint32_t word) { return word == SENTINEL; });
      const bool named = last_log.find(std::string("check of the ") + check_case.check + " failed") != std::string::npos;
      return std::pair{flags == 0 && untouched && !state.checks_ok && state.check_failures == 1 && named && lights_back,
                       Format("request %s, surface %s, checks %d, failures %llu, log names \"%s\": %d, the lights given back %d",
                              (flags == UINT32_MAX) ? "none" : Format("0x%X", flags).c_str(), untouched ? "untouched" : "WRITTEN",
                              state.checks_ok ? 1 : 0, static_cast<unsigned long long>(state.check_failures), check_case.check,
                              named ? 1 : 0, lights_back ? 1 : 0)};
    };
    for (const CheckCase& bad : cases) {
      const auto [right, text] = check_case(Real{}, bad);
      gate(Format("checks: %s", bad.name), right, text);
    }
    const auto [m2, m2_text] = check_case(M2{}, cases[0]);
    control("M2 no 8-bit UNORM test (checks: an sRGB view at t1)", !m2, m2_text);
    const auto [m28, m28_text] = check_case(M28{}, cases[3]);
    control("M28 no ArraySize test (checks: a 2-slice depth-stencil)", !m28, m28_text);
    const auto [m32, m32_text] = check_case(M32{}, cases[7]);
    control("M32 no test of the channel view's kind (checks: a 4x MSAA channel)", !m32, m32_text);

    // state: an asked frame (pack, request, composite) with a sentinel in every slot the core changes; the same after.
    const auto bound = [] {
      std::vector<uintptr_t> values;
      const auto add = [&](IUnknown* object) {
        values.push_back(reinterpret_cast<uintptr_t>(object));
        if (object != nullptr) object->Release();
      };
      ID3D11ComputeShader* compute = nullptr;
      context->CSGetShader(&compute, nullptr, nullptr);
      add(compute);
      std::array<ID3D11ShaderResourceView*, 4> compute_views = {};
      context->CSGetShaderResources(0, static_cast<UINT>(compute_views.size()), compute_views.data());
      std::ranges::for_each(compute_views, add);
      ID3D11UnorderedAccessView* compute_uav = nullptr;
      context->CSGetUnorderedAccessViews(0, 1, &compute_uav);
      add(compute_uav);
      ID3D11Buffer* compute_constants = nullptr;
      context->CSGetConstantBuffers(0, 1, &compute_constants);
      add(compute_constants);
      ID3D11VertexShader* vertex = nullptr;
      context->VSGetShader(&vertex, nullptr, nullptr);
      add(vertex);
      ID3D11InputLayout* layout = nullptr;
      context->IAGetInputLayout(&layout);
      add(layout);
      D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
      context->IAGetPrimitiveTopology(&topology);
      values.push_back(topology);
      ID3D11RasterizerState* rasterizer = nullptr;
      context->RSGetState(&rasterizer);
      add(rasterizer);
      ID3D11DepthStencilState* depth = nullptr;
      UINT reference = 0;
      context->OMGetDepthStencilState(&depth, &reference);
      add(depth);
      values.push_back(reference);
      ID3D11BlendState* blend = nullptr;
      std::array<FLOAT, 4> factor = {};
      UINT mask = 0;
      context->OMGetBlendState(&blend, factor.data(), &mask);
      add(blend);
      for (const FLOAT value : factor) {
        values.push_back(std::bit_cast<uint32_t>(value));
      }
      values.push_back(mask);
      ID3D11PixelShader* pixel = nullptr;
      context->PSGetShader(&pixel, nullptr, nullptr);
      add(pixel);
      std::array<ID3D11ShaderResourceView*, 3> di_slots = {};
      context->PSGetShaderResources(twattila::torch_di::DI_LIGHT_SLOT, static_cast<UINT>(di_slots.size()), di_slots.data());
      std::ranges::for_each(di_slots, add);
      ID3D11Buffer* render_scale = nullptr;
      context->PSGetConstantBuffers(12, 1, &render_scale);
      add(render_scale);
      std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
      ID3D11DepthStencilView* depth_stencil = nullptr;
      context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth_stencil);
      std::ranges::for_each(targets, add);
      add(depth_stencil);
      std::array<ID3D11ShaderResourceView*, 5> pixel_views = {};
      context->PSGetShaderResources(0, static_cast<UINT>(pixel_views.size()), pixel_views.data());
      std::ranges::for_each(pixel_views, add);
      D3D11_VIEWPORT viewport = {};
      UINT viewports = 1;
      context->RSGetViewports(&viewports, &viewport);
      for (const FLOAT value : {viewport.TopLeftX, viewport.TopLeftY, viewport.Width, viewport.Height, viewport.MinDepth, viewport.MaxDepth}) {
        values.push_back(std::bit_cast<uint32_t>(value));
      }
      return values;
    };
    const auto sentinel_texture = MakeTexture(16, 16, DXGI_FORMAT_R32_UINT, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> sentinel_uav;
    device->CreateUnorderedAccessView(sentinel_texture.Get(), nullptr, sentinel_uav.GetAddressOf());
    // The game's blend state there: red alone, replaced (the game's own light draws add: the composite in it would look right).
    D3D11_BLEND_DESC sentinel_desc = {};
    sentinel_desc.RenderTarget[0] = {.BlendEnable = FALSE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO,
                                     .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO,
                                     .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED};
    ComPtr<ID3D11BlendState> sentinel_blend;
    device->CreateBlendState(&sentinel_desc, sentinel_blend.GetAddressOf());
    if (sentinel_uav == nullptr || sentinel_blend == nullptr) return setup_failed("the state gate's sentinels");
    // `live_stencil`: the pack's stencil read where it lies; `game_copy`: from the game's own copy; else from the own one. `parts`: the light asked in
    // its two parts (the fake light's sum then takes the pixels' colours: W3's).
    const auto state_copy = MakeTexture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE);
    const auto second_target = MakeTexture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
    ComPtr<ID3D11RenderTargetView> second_view;
    if (second_target != nullptr) device->CreateRenderTargetView(second_target.Get(), nullptr, second_view.GetAddressOf());
    if (state_copy == nullptr || second_view == nullptr) return setup_failed("the state gate's textures");
    context->CopyResource(state_copy.Get(), scene.depth_stencil.Get());
    const auto state_case = [&]<typename Core>(Core, bool live_stencil, bool game_copy, bool parts) {
      typename Core::State state;
      BindLightDraw(scene, false, false, W, H);
      const std::array<ID3D11RenderTargetView*, 2> targets = {pipeline.target_view.Get(), second_view.Get()};
      context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), scene.depth_stencil_view.Get());
      context->IASetInputLayout(pipeline.layout.Get());
      context->RSSetState(pipeline.scissored.Get());
      const D3D11_RECT no_pixel = {0, 0, 1, 1};
      context->RSSetScissorRects(1, &no_pixel);
      context->PSSetConstantBuffers(12, 1, NO_BUFFER.data());
      context->CSSetShader(pipeline.probe.Get(), nullptr, 0);
      const std::array<ID3D11ShaderResourceView*, 4> compute_views = {scene.ssao_view.Get(), scene.ssao_view.Get(),
                                                                       scene.ssao_view.Get(), scene.ssao_view.Get()};
      context->CSSetShaderResources(0, static_cast<UINT>(compute_views.size()), compute_views.data());
      context->CSSetUnorderedAccessViews(0, 1, sentinel_uav.GetAddressOf(), nullptr);
      context->CSSetConstantBuffers(0, 1, pipeline.camera.GetAddressOf());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
      constexpr std::array<FLOAT, 4> FACTOR = {0.125f, 0.25f, 0.5f, 1.f};
      context->OMSetBlendState(sentinel_blend.Get(), FACTOR.data(), 0x0F);
      const std::array<ID3D11ShaderResourceView*, 3> di_slots = {scene.ssao_view.Get(), scene.channel_views[0].Get(), scene.channel_views[1].Get()};
      context->PSSetShaderResources(twattila::torch_di::DI_LIGHT_SLOT, static_cast<UINT>(di_slots.size()), di_slots.data());
      const auto views = Views<Core>();
      uint32_t flags = UINT32_MAX;
      const auto request = [&](uint32_t di_flags) {
        flags = di_flags;
        return FakeRequest(di_flags);
      };
      Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = 0, .main_view = true, .render_width = W, .render_height = H},
                 views, request);
      const std::vector<uintptr_t> before = bound();
      ClearTarget(pipeline.target_view.Get(), BASE);
      ClearSurface();
      Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = 1, .main_view = true, .asked = true, .render_width = W, .render_height = H,
                          .parts = parts, .stencil_copy = game_copy ? state_copy.Get() : nullptr, .stencil_copy_of = scene.depth_stencil.Get(),
                          .live_stencil = live_stencil},
                 views, request);
      const std::vector<uintptr_t> after = bound();
      size_t differ = 0;
      for (size_t i = 0; i < before.size(); ++i) {
        differ += (before[i] != after[i]) ? 1 : 0;
      }
      const TargetCheck target = CheckTarget(ReadBack(pipeline.target.Get()));
      const bool composited = (parts ? !target.untouched : target.added);
      const size_t wrong = CheckPack(scene, ReadBack(pipeline.surface.Get()), W, H).wrong;
      return std::pair{differ == 0 && composited && wrong == 0 && flags == (twattila::dlaa_bridge::RT_DI_LIGHTS | (parts ? twattila::dlaa_bridge::RT_DI_PARTS : 0u)),
                       Format("%zu of %zu slot values differ after the frame; request 0x%X; composited whole %d; pack %zu wrong words", differ,
                              before.size(), flags, composited ? 1 : 0, wrong)};
    };
    for (const auto& [name, live_stencil, game_copy, parts] : {std::tuple{"the own copy", false, false, false}, std::tuple{"the game's copy", false, true, false},
                                                               std::tuple{"the live stencil", true, false, false}, std::tuple{"the light in two parts", false, false, true}}) {
      const auto [state_right, state_text] = state_case(Real{}, live_stencil, game_copy, parts);
      gate(Format("state: the game's slots put back after pack + composite (%s)", name), state_right, state_text);
    }
    const auto state_mutant = [&]<typename Core>(Core core, const char* name) {
      const auto [right, text] = state_case(core, true, false, false);
      control(Format("%s (state, the live stencil)", name), !right, text);
    };
#define RUN_STATE_MUTANT(Name, what) state_mutant(Name{}, #Name " " what);
    STATE_MUTANTS(RUN_STATE_MUTANT)
#undef RUN_STATE_MUTANT
    const auto [m73, m73_text] = state_case(M73{}, false, false, true);
    control("M73 the third pixel view not put back (state, the light in two parts)", !m73, m73_text);

    // size: one State packs 2560 x 1440, 3840 x 2160, 2560 x 1440 (the pack dispatches the draw's rect: only a rect that
    // grows shows stale constants).
    const auto size_case = [&]<typename Core>(Core) {
      typename Core::State state;
      const auto views = Views<Core>();
      bool right = true;
      std::string text;
      const std::array<std::pair<UINT, UINT>, 4> rects = {{{W, H}, {2560u, 1440u}, {W, H}, {2560u, 1440u}}};
      for (uint64_t f = 0; f < rects.size(); ++f) {
        const auto [width, height] = rects[f];
        BindLightDraw(scene, false, false, width, height);
        ClearSurface();
        Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = f, .main_view = true, .asked = f > 0, .render_width = width,
                            .render_height = height},
                   views, [](uint32_t) { return true; });
        if (f == 0) continue;
        const PackCheck check = CheckPack(scene, ReadBack(pipeline.surface.Get()), width, height);
        right = right && check.wrong == 0 && check.outside_touched == 0;
        text += Format("%u x %u: %zu wrong, %zu outside touched; ", width, height, check.wrong, check.outside_touched);
      }
      return std::pair{right, text};
    };
    const auto [size_right, size_text] = size_case(Real{});
    gate("size: one State at 2560 x 1440, 3840 x 2160, 2560 x 1440", size_right, size_text);
    const auto [m22, m22_text] = size_case(M22{});
    control("M22 the rect uploaded once (size)", !m22, m22_text);

    // guards: frame 1 draws another view's slm, then the main view's skinlm, slm and a shadowed slm: one request at the
    // skinlm (the first main-view light draw), one composite at the first main-view slm.
    const auto guards_case = [&]<typename Core>(Core) {
      typename Core::State state;
      const auto views = Views<Core>();
      BindLightDraw(scene, false, false, W, H);
      Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = 0, .main_view = true, .render_width = W, .render_height = H}, views,
                 [](uint32_t) { return true; });
      ClearTarget(pipeline.target_view.Get(), BASE);
      std::string requests;
      int draw_index = 0;
      const auto request = [&](uint32_t di_flags) {
        requests += Format("%d:0x%X ", draw_index, di_flags);
        return FakeRequest(di_flags);
      };
      const std::array<std::pair<uint32_t, bool>, 4> draws = {
          {{SLM_HASH, false}, {SKIN_HASH, true}, {SLM_HASH, true}, {SHADOWED_SLM_HASH, true}}};
      bool untouched_after_skin = false;
      for (const auto& [hash, main_view] : draws) {
        Core::Draw(&state, {.shader_hash = hash, .frame = 1, .main_view = main_view, .asked = true, .render_width = W, .render_height = H},
                   views, request);
        if (draw_index == 1) untouched_after_skin = CheckTarget(ReadBack(pipeline.target.Get())).untouched;
        ++draw_index;
      }
      const bool added_once = CheckTarget(ReadBack(pipeline.target.Get())).added;
      const std::string want = Format("1:0x%X ", twattila::dlaa_bridge::RT_DI_LIGHTS);
      return std::pair{requests == want && untouched_after_skin && added_once,
                       Format("requests (draw:flags) %s(want %s); the base alone after the skinlm %d; added once at the end %d",
                              requests.c_str(), want.c_str(), untouched_after_skin ? 1 : 0, added_once ? 1 : 0)};
    };
    const auto [guards_right, guards_text] = guards_case(Real{});
    gate("guards: one request, one composite a frame", guards_right, guards_text);
    const auto [m23, m23_text] = guards_case(M23{});
    control("M23 no main-view test (guards)", !m23, m23_text);
    const auto [m24, m24_text] = guards_case(M24{});
    control("M24 no once-a-frame composite (guards)", !m24, m24_text);
    const auto [m25, m25_text] = guards_case(M25{});
    control("M25 no once-a-frame pack (guards)", !m25, m25_text);
    const auto [m26, m26_text] = guards_case(M26{});
    control("M26 no slm test before the composite (guards)", !m26, m26_text);

    // refused: the request of frame 1 answered false (the helper gone, busy, too late), sent at the skinlm draw or at the slm
    // one: the lights given back at that draw, no composite at any; frame 2 (answered) lit by DI again.
    const auto refused_case = [&]<typename Core>(Core, uint32_t first_hash) {
      typename Core::State state;
      const auto views = Views<Core>();
      BindLightDraw(scene, false, false, W, H);
      ClearTarget(pipeline.target_view.Get(), BASE);
      std::string text;
      std::vector<bool> given_back;
      for (uint64_t f = 0; f < 3; ++f) {
        if (f == 2) text += Format("frame 1's target the base alone %d; ", CheckTarget(ReadBack(pipeline.target.Get())).untouched ? 1 : 0);
        const bool untouched = f != 2 || CheckTarget(ReadBack(pipeline.target.Get())).untouched;
        for (const uint32_t hash : {first_hash, SLM_HASH, SHADOWED_SLM_HASH}) {
          given_back.push_back(Core::Draw(&state, {.shader_hash = hash, .frame = f, .main_view = true, .asked = f > 0, .render_width = W, .render_height = H},
                                          views, [&](uint32_t di_flags) { return FakeRequest(di_flags) && f != 1; }));
        }
        if (!untouched) return std::pair{false, text + "a composite in the refused frame"};
      }
      const std::vector<bool> want = {false, false, false, true, false, false, false, false, false};
      const bool added = CheckTarget(ReadBack(pipeline.target.Get())).added;
      text += Format("frame 2's target with the light once %d; given back at frame 1's first draw alone %d", added ? 1 : 0, given_back == want ? 1 : 0);
      return std::pair{given_back == want && added, text};
    };
    for (const uint32_t first_hash : {SKIN_HASH, SLM_HASH}) {
      const auto [refused_right, refused_text] = refused_case(Real{}, first_hash);
      gate(Format("refused: a request answered false at the %s draw: the game's lights back, no composite", (first_hash == SLM_HASH) ? "slm" : "skinlm"),
           refused_right, refused_text);
    }
    const auto [m34, m34_text] = refused_case(M34{}, SLM_HASH);
    control("M34 the request's answer ignored (refused)", !m34, m34_text);
    const auto [m35, m35_text] = refused_case(M35{}, SKIN_HASH);
    control("M35 the refusal not told to the host (refused, skinlm first)", !m35, m35_text);
    const auto [m38, m38_text] = refused_case(M38{}, SLM_HASH);
    control("M38 the refusal not told to the host (refused, slm first)", !m38, m38_text);

    // sun: five frames from a fresh state, each: two sun draws (channels 1-3 at slots 8-10, 0-2 empty), with real torches the sun
    // draws' end, then a slm light draw. The sun is asked as the host asks it (SunAllowed of the frame before); torches from frame 1 on.
    enum class SunTorches { NONE, GAME, REAL };
    const auto sun_case = [&]<typename Core>(Core, SunTorches torches) {
      constexpr UINT SLOT = 8;
      constexpr uint32_t SHARED = twattila::dlaa_bridge::RT_DI_LIGHTS | twattila::dlaa_bridge::RT_DI_SUN;
      constexpr uint32_t NO_SHARE_WORD = 0xBC00BC00u;  // -1 and -1 as 16-bit floats
      typename Core::State state;
      const auto views = Views<Core>();
      const bool real = torches == SunTorches::REAL;
      std::string asks;
      std::string text;
      bool right = true;
      for (uint64_t f = 0; f < 5; ++f) {
        const bool sun_asked = Core::SunAsks(state, f);
        const bool asked = torches != SunTorches::NONE && f > 0;
        asks += sun_asked ? "1" : "0";
        std::string requests;
        int draw_index = 0;
        const auto request = [&](uint32_t di_flags) {
          requests += Format("%d:0x%X ", draw_index, di_flags);
          return FakeRequest(di_flags);
        };
        for (const auto& share : pipeline.sun_share_uavs) {
          context->ClearUnorderedAccessViewFloat(share.Get(), std::array{0.5f, 0.5f, 0.5f, 0.5f}.data());
        }
        ClearSurface();
        BindLightDraw(scene, false, false, W, H);
        ClearTarget(pipeline.target_view.Get(), BASE);
        std::array<ID3D11ShaderResourceView*, SLOT + 3> channels = {};
        for (UINT channel = 0; channel < 3; ++channel) channels[SLOT + channel] = scene.channel_views[channel].Get();
        context->PSSetShaderResources(0, static_cast<UINT>(channels.size()), channels.data());
        for (; draw_index < 2; ++draw_index) {
          (void)Core::Sun(&state, {.frame = f, .main_view = true, .asked = asked, .sun_asked = sun_asked, .sun_checks = true, .channel_slot = SLOT,
                                   .torch_real = real, .render_width = W, .render_height = H},
                          views, request);
        }
        BindLightDraw(scene, false, false, W, H);
        const bool untouched_at_sun = CheckTarget(ReadBack(pipeline.target.Get())).untouched;
        if (real) {
          (void)Core::Draw(&state, {.frame = f, .main_view = true, .asked = asked, .sun_asked = sun_asked, .torch_real = true, .sun_end = true,
                                    .render_width = W, .render_height = H},
                           views, request);
        }
        const bool added_at_end = CheckTarget(ReadBack(pipeline.target.Get())).added;
        ++draw_index;
        (void)Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = f, .main_view = true, .asked = asked, .sun_asked = sun_asked, .torch_real = real,
                                  .render_width = W, .render_height = H},
                         views, request);
        const TargetCheck target = CheckTarget(ReadBack(pipeline.target.Get()));
        const std::vector<uint32_t> share = ReadBack(pipeline.sun_share[0].Get());
        const std::vector<uint32_t> tint = ReadBack(pipeline.sun_share[1].Get());
        const bool cleared = std::ranges::all_of(share, [](uint32_t word) { return word == NO_SHARE_WORD; })
                             && std::ranges::all_of(tint, [](uint32_t word) { return word == 0u; });
        const bool packed = f == 0 || CheckPack(scene, ReadBack(pipeline.surface.Get()), W, H).wrong == 0;
        const std::string want = (f == 0) ? "" : Format("0:0x%X ", SHARED);
        const bool light = (asked ? target.added : target.untouched) && untouched_at_sun && added_at_end == (asked && real);
        const bool frame_right = requests == want && light && packed && cleared == (f != 0);
        right = right && frame_right;
        text += Format("\n    frame %llu: requests %s(want %s), light %d, pack %d, share cleared %d%s", static_cast<unsigned long long>(f), requests.c_str(),
                       want.c_str(), light ? 1 : 0, packed ? 1 : 0, cleared ? 1 : 0, frame_right ? "" : "  <- wrong");
      }
      return std::pair{right && asks == "01111", "asks " + asks + " (want 01111)" + text};
    };
    const auto [sun_day, sun_day_text] = sun_case(Real{}, SunTorches::NONE);
    gate("sun, no torch asked: one pack and one request at the first sun draw, none at a light draw, no composite", sun_day, sun_day_text);
    const auto [sun_night, sun_night_text] = sun_case(Real{}, SunTorches::GAME);
    gate("sun and torches: the request at the first sun draw, the composite at the slm draw, once each", sun_night, sun_night_text);
    const auto [sun_real, sun_real_text] = sun_case(Real{}, SunTorches::REAL);
    gate("sun and real torches: the request at the first sun draw, the composite at the sun draws' end, once each", sun_real, sun_real_text);
    const auto [m25_sun, m25_sun_text] = sun_case(M25{}, SunTorches::NONE);
    control("M25 a pack at every draw (sun)", !m25_sun, m25_sun_text);
    const auto [m63, m63_text] = sun_case(M63{}, SunTorches::NONE);
    control("M63 the composite due with the sun alone asked (sun)", !m63, m63_text);
    const auto [m65, m65_text] = sun_case(M65{}, SunTorches::NONE);
    control("M65 the share not cleared (sun)", !m65, m65_text);
    const auto [m67, m67_text] = sun_case(M67{}, SunTorches::NONE);
    control("M67 the channels from the light draws' slots (sun)", !m67, m67_text);
    const auto [m68, m68_text] = sun_case(M68{}, SunTorches::NONE);
    control("M68 the request without the sun (sun)", !m68, m68_text);

    // sun asks: a main-view sun draw a frame; frame 3 a low-definition one too, frame 10's with a channel gone, frame 12 none of the
    // main view, frame 14 without the unified mode's trace (no check: the channel gone there changes nothing).
    const auto sun_asks_case = [&]<typename Core>(Core) {
      typename Core::State state;
      const auto views = Views<Core>();
      std::string asks;
      for (uint64_t f = 0; f < 17; ++f) {
        asks += Core::SunAsks(state, f) ? "1" : "0";
        BindLightDraw(scene, false, false, W, H);
        if (f == 10 || f == 14) context->PSSetShaderResources(1, 1, std::array<ID3D11ShaderResourceView*, 1>{}.data());
        for (const bool low_definition : {false, true}) {
          if (low_definition && f != 3) continue;
          (void)Core::Sun(&state, {.frame = f, .main_view = f != 12, .sun_checks = f != 14, .low_definition = low_definition, .render_width = W, .render_height = H},
                          views, no_request);
        }
      }
      return std::pair{asks == "01110000011010111", "asks " + asks + " (want 01110000011010111)"};
    };
    const auto [sun_asks_right, sun_asks_text] = sun_asks_case(Real{});
    gate("sun asks: after a frame with a main-view sun draw that passed the checks, no low-definition one for five frames", sun_asks_right, sun_asks_text);
    // Here, not in `sun`: that gate's light draw runs the checks too (AskOnce); by day there is none.
    const auto [m64, m64_text] = sun_asks_case(M64{});
    control("M64 no checks where no sun was asked (sun asks)", !m64, m64_text);
    const auto [m66, m66_text] = sun_asks_case(M66{});
    control("M66 no rule for low-definition sun draws (sun asks)", !m66, m66_text);
    const auto [m69, m69_text] = sun_asks_case(M69{});
    control("M69 the checks' verdict not asked (sun asks)", !m69, m69_text);

    // asks: main-view light draws in frames 0-3, none in 4-6, a skinlm one alone in 7, both in 8 and 9.
    const auto asks_case = [&]<typename Core>(Core) {
      typename Core::State state;
      const auto views = Views<Core>();
      BindLightDraw(scene, false, false, W, H);
      std::string asks;
      for (uint64_t f = 0; f < 11; ++f) {
        asks += Core::Asks(state, f) ? "1" : "0";
        for (const uint32_t hash : {SKIN_HASH, SLM_HASH}) {
          const bool drawn = f < 4 || (f == 7 && hash == SKIN_HASH) || f == 8 || f == 9;
          if (drawn) (void)Core::Draw(&state, {.shader_hash = hash, .frame = f, .main_view = true, .render_width = W, .render_height = H}, views, no_request);
        }
      }
      return std::pair{asks == "01111000011", "asks " + asks + " (want 01111000011)"};
    };
    const auto [asks_right, asks_text] = asks_case(Real{});
    gate("asks: only the frame after a main-view slm light draw", asks_right, asks_text);
    const auto [m39, m39_text] = asks_case(M39{});
    control("M39 asks go on after the last light draw (asks)", !m39, m39_text);

    // two devices: frames 0 and 1 on the first; frame 2 on a second one, still asked with the first one's set; frames 3 and 4
    // on the second with its own set. The first one's objects gone at frame 2: its count as before the state's frames.
    {
      Real::State state;
      const auto first_views = Views<Real>();
      const ComPtr<ID3D11Device> first_device = device;
      const ComPtr<ID3D11DeviceContext> first_context = context;
      const auto references = [&] {
        first_context->ClearState();
        first_context->Flush();
        first_device->AddRef();
        return first_device->Release();
      };
      BindLightDraw(scene, false, false, W, H);
      const ULONG before = references();
      BindLightDraw(scene, false, false, W, H);
      const auto draw = [&](uint64_t frame, bool asked, const Real::SetViews& views, uint32_t* flags) {
        return Real::Draw(&state, {.shader_hash = SLM_HASH, .frame = frame, .main_view = true, .asked = asked, .render_width = W, .render_height = H},
                          views, [&](uint32_t di_flags) {
                            *flags = di_flags;
                            return true;
                          });
      };
      std::array<uint32_t, 5> flags;
      flags.fill(UINT32_MAX);
      std::array<bool, 5> back = {};
      back[0] = draw(0, false, first_views, &flags[0]);
      back[1] = draw(1, true, first_views, &flags[1]);
      const ULONG held = references();
      const Pipeline first_pipeline = pipeline;
      ComPtr<ID3D11Device> second_device;
      ComPtr<ID3D11DeviceContext> second_context;
      D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, second_device.GetAddressOf(), nullptr,
                        second_context.GetAddressOf());
      if (second_device == nullptr) return setup_failed("a second device");
      device = second_device;
      context = second_context;
      Scene second_scene;
      if (!MakeSet(&pipeline) || !MakeScene(21, W, H, &second_scene)) return setup_failed("the second device's scene");
      context->PSSetShaderResources(0, 3, std::array{second_scene.channel_views[0].Get(), second_scene.channel_views[1].Get(),
                                                    second_scene.channel_views[2].Get()}.data());
      context->OMSetRenderTargets(0, nullptr, second_scene.depth_stencil_view.Get());
      back[2] = draw(2, true, first_views, &flags[2]);
      const ULONG after = references();
      const bool asks_3 = Real::Asks(state, 3);
      back[3] = draw(3, asks_3, Views<Real>(), &flags[3]);
      const PackCheck pack = CheckPack(second_scene, ReadBack(pipeline.surface.Get()), W, H);
      context->ClearState();
      device = first_device;
      context = first_context;
      pipeline = first_pipeline;
      const bool right = back == std::array{false, false, true, false, false} && flags[1] == twattila::dlaa_bridge::RT_DI_LIGHTS
                         && flags[2] == UINT32_MAX && asks_3 && flags[3] == twattila::dlaa_bridge::RT_DI_LIGHTS && pack.wrong == 0 && held > before
                         && after + 1 == before;  // `device`, the test's own, points at the second one by then
      gate("two devices: the first one's objects let go, the frame between refused, the second one's pack right", right,
           Format("the first device's count %lu before, %lu held, %lu after (want one less than before: the test's own pointer); frame 2 given back %d, request %s; frame 3 asks %d, request 0x%X, %zu wrong words",
                  before, held, after, back[2] ? 1 : 0, (flags[2] == UINT32_MAX) ? "none" : "sent", asks_3 ? 1 : 0, flags[3], pack.wrong));
    }
  }

  TwinLights(gate, control);

  // C1: frames 0-7.
  {
    std::array<Scene, 4> scenes;
    if (!MakeScene(11, W, H, &scenes[0]) || !MakeScene(12, W, H, &scenes[1]) || !MakeScene(13, W, TALL_H, &scenes[2])
        || !MakeScene(14, W, H, &scenes[3])) {
      return setup_failed("C1's scenes");
    }
    for (Scene& scene : scenes) {
      // Light 0, the one C1 draws: every frame must have light to lose. The whole scene in reach, and bright: an HDR frame's
      // light is 0.004 of its colour, over the base of 0.25 a target's step is 0.004.
      scene.lights[3] = 20.f;
      std::fill_n(scene.lights.begin() + 8 * 4, 3, 1000.f);
    }
    const std::array<const Scene*, 8> frames = {&scenes[0], &scenes[0], &scenes[1], &scenes[2], &scenes[2], &scenes[2], &scenes[2], &scenes[3]};
    // Grey, not black: the game's light on it in frames 4 and 5.
    const std::vector<uint32_t> small_words(size_t(W / 2) * (H / 2), 0x80808080u);
    const auto small_texture = MakeTexture(W / 2, H / 2, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, small_words.data(), W / 2 * 4);
    const auto small_view = MakeView(small_texture.Get(), DXGI_FORMAT_B8G8R8A8_UNORM);
    constexpr uint32_t LIGHTS = twattila::dlaa_bridge::RT_DI_LIGHTS;
    constexpr uint32_t NONE = UINT32_MAX;
    // ask, request, packed, sentinel, the light (DI's or the game's own, whole), checks_ok, failures (design 5.3 [D1]).
    const std::array<C1Frame, 8> expected = {{
        {.ask = false, .requested_flags = NONE, .sentinel = true, .game = true, .checks_ok = true, .failures = 0},
        {.ask = true, .requested_flags = LIGHTS, .packed = true, .added = true, .checks_ok = true, .failures = 0},
        {.ask = true, .requested_flags = LIGHTS, .packed = true, .added = true, .checks_ok = true, .failures = 0},
        {.ask = true, .requested_flags = LIGHTS, .packed = true, .added = true, .checks_ok = true, .failures = 0},
        {.ask = true, .requested_flags = 0, .sentinel = true, .game = true, .checks_ok = false, .failures = 1},
        {.ask = false, .requested_flags = NONE, .sentinel = true, .game = true, .checks_ok = false, .failures = 2},
        {.ask = false, .requested_flags = NONE, .sentinel = true, .game = true, .checks_ok = true, .failures = 2},
        {.ask = true, .requested_flags = LIGHTS, .packed = true, .added = true, .checks_ok = true, .failures = 2},
    }};
    const auto judge = [&](const std::vector<C1Frame>& got, std::string* text) {
      bool right = got.size() == 8;
      std::string asks;
      for (size_t f = 0; f < got.size(); ++f) {
        const bool frame_right = (got[f] == expected[f]);
        right = right && frame_right && got[f].lit * 100 >= size_t(W) * H;
        asks += got[f].ask ? "1" : "0";
        *text += Format("\n    frame %zu: %s%s", f, Text(got[f]).c_str(), frame_right ? "" : "  <- want: ");
        if (!frame_right) *text += Text(expected[f]);
      }
      *text = "asks " + asks + " (want 01111001)" + *text;
      return right;
    };
    const std::vector<C1Frame> real = RunC1<Real>(frames, small_view, true);
    std::string text;
    const bool right = judge(real, &text);
    const size_t half = size_t(W) * H / 2;
    gate("C1 frames 0-7", right && real[2].changed >= half && real[3].changed >= half,
         Format("packed pixels changed 1 -> 2: %zu, 2 -> 3: %zu (want >= %zu); ", real[2].changed, real[3].changed, half) + text);
    std::string live_text;
    gate("C1 frames 0-7, the live stencil", judge(RunC1<Real>(frames, small_view, true, true), &live_text), live_text);
    std::string heedless_text;
    control("a host that leaves the mask on after a refusal (C1 frame 4)", !judge(RunC1<Real>(frames, small_view, true, false, false), &heedless_text),
            heedless_text);
    std::string m17_text;
    control("M17 no own copy (C1)", !judge(RunC1<M17>(frames, small_view, true), &m17_text), m17_text);
    std::string m18_text;
    control("M18 the failure branch sends RT_DI_LIGHTS (C1)", !judge(RunC1<M18>(frames, small_view, true), &m18_text), m18_text);
    std::string m19_text;
    control("M19 the composite replaces the target (DestBlend ZERO; C1)", !judge(RunC1<M19>(frames, small_view, true), &m19_text),
            m19_text);
    std::string valid_text;
    control("frame 4 with t1 left valid (C1)", !judge(RunC1<Real>(frames, small_view, false), &valid_text), valid_text);
  }

  std::printf("%s: %d gates failed, %d controls passed (want 0 / 0)\n", (gates_failed == 0 && controls_passed == 0) ? "ALL OK" : "NOT OK",
              gates_failed, controls_passed);
  return (gates_failed == 0 && controls_passed == 0) ? 0 : 1;
}
