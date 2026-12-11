/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Path-Traced Torch Light's add-on half, part 1 (designs d_s8_1205.md Rev 3, 5.3 / 5.4 / 5.9): src/games/twattila/
// torch_di.hpp's own code (its light-draw core: the checks, the own depth-stencil copy, the DI clears, the pack, the DI
// request's flags, the composite) with the add-on's two new shaders (rt_light_surface, rt_di_composite: their embedded
// bytes, built by run.ps1 as CMake builds them), at 3840 x 2160. WARP (run.ps1 -Warp) is the gate; the GPU run is
// information (design 5.3: W3 once on the 5090).
//   table   torch_di's slm-highdef and lowdef hash lists = test\tw_point_light's 40-variant README table.
//   lowdef  a lowdef light draw (any view) at frame m: no ask at m+1 .. m+5, an ask at m+6 (AskRefusal).
//   W-S1    the pack: random BGRA8 channels 1-3 (0 and 255 included) and a random 8-bit stencil in an R24G8 depth-stencil
//           bound as the game's (read-only depth DSV, its depth plane at t3); every packed word = the CPU's, outside the
//           render rect untouched; render rects 3840 x 2160 and 2560 x 1440.
//   W3      pack -> a stand-in for the helper's DI (di_probe.hlsl: TwPointLight per light, V 1, the light's centre, SSAO 1,
//           DiStore's rounding) -> the composite, against the game's slm and skinlm shaders (the dump's 0x6426B042 /
//           0x90981DA1) drawn with the same stencil, instanced, added: |S8 - game| <= (n + 2) ulp of R11G11B10 at the
//           game value's binade, n lights; one light, 8 lights; and at a 50 % render against the add-on's builds of
//           the two (shaders/pointlight00 / 01: view_share's render share, which the dump lacks).
//   W3b     the clears: a frame whose DI request lights nothing adds exactly nothing; a frame that did not ask, none.
//   C1      frames 0-7 through the core with a fake helper (writes known light only with RT_DI_LIGHTS): the ask, the
//           pack, the request's flags, the composite and the check failures of each frame (design 5.3 [D1] table).
// Mutants (each must FAIL its gate; CONTROL lines): M1 the stencil view on the depth plane, M2 an sRGB channel view, M3
// the channels packed BGRA (W-S1); M4 no SSAO, M5 the DI textures swapped (W3 one light), M7 no render share (W3 50 %);
// M6 no clear, M13 no request check (W3b); M8 no lowdef rule (lowdef); M17 no own copy, M18 the failure branch with
// RT_DI_LIGHTS, and frame 4 left valid (C1). M1 / M6 / M8 / M13 / M17 / M18 are torch_di.hpp with that line edited
// (run.ps1: one copy each in its own namespace, all in this one program); M3 / M4 / M5 / M7 the shader with that line
// edited (embedded beside the add-on's).
// tests.exe <repository> <the dump's cso folder>; exit 0 when every gate passes and every control fails.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include <embed/shaders.h>

#include "../tw_device.hpp"
#include "src/games/twattila/torch_di.hpp"
#include "torch_di_m1.hpp"
#include "torch_di_m13.hpp"
#include "torch_di_m17.hpp"
#include "torch_di_m18.hpp"
#include "torch_di_m6.hpp"
#include "torch_di_m8.hpp"

extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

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

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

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
    static void Draw(State* state, const LightDraw& draw, const SetViews& views, const RequestDi& request_di) { \
      twattila::ns::OnLightDraw(state, context.Get(), draw, views, request_di);                                  \
    }                                                                                                            \
  };
TORCH_DI_CORE(Real, torch_di)
TORCH_DI_CORE(M1, torch_di_m1)
TORCH_DI_CORE(M6, torch_di_m6)
TORCH_DI_CORE(M8, torch_di_m8)
TORCH_DI_CORE(M13, torch_di_m13)
TORCH_DI_CORE(M17, torch_di_m17)
TORCH_DI_CORE(M18, torch_di_m18)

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

// A texture's texels as 32-bit words (rows packed; 4 or 16 bytes a texel).
std::vector<uint32_t> ReadBack(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  const UINT texel_bytes = (desc.Format == DXGI_FORMAT_R32G32B32A32_UINT) ? 16 : 4;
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
  // The light surface's word k at a pixel: the channel's RGBA8, r in the low byte; w the stencil & 3.
  [[nodiscard]] uint32_t Packed(size_t x, size_t y, int k) const {
    if (k == 3) return Stencil(x, y) & 3u;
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
  std::copy(screen.begin(), screen.end(), scene->camera.begin() + 27 * 4);  // c28.x g_vpos_texel_offset 0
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
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> lighting;
  ComPtr<ID3D11Buffer> point_light;
  ComPtr<ID3D11Buffer> render_scale;
  ComPtr<ID3D11Buffer> lights;
  ComPtr<ID3D11Buffer> probe_constants;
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
};
Pipeline pipeline;

ComPtr<ID3D11Buffer> MakeConstants(UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf());
  return buffer;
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

template <typename Core>
typename Core::SetViews Views() {
  return {.light_surface = pipeline.surface_uav.Get(),
          .di_light_uavs = {pipeline.di_uavs[0].Get(), pipeline.di_uavs[1].Get()},
          .di_light_views = {pipeline.di_views[0].Get(), pipeline.di_views[1].Get()}};
}

void ClearTarget(ID3D11RenderTargetView* target_view = pipeline.target_view.Get()) {
  constexpr std::array<FLOAT, 4> ZERO = {};
  context->ClearRenderTargetView(target_view, ZERO.data());
}

void ClearSurface() {
  const std::array<UINT, 4> sentinel = {SENTINEL, SENTINEL, SENTINEL, SENTINEL};
  context->ClearUnorderedAccessViewUint(pipeline.surface_uav.Get(), sentinel.data());
}

// The helper stand-in (W3): di_probe over the packed surface into both DI textures, when the request asks DI.
bool ProbeRequest(const Scene& scene, UINT render_width, UINT render_height, uint32_t di_flags) {
  if ((di_flags & twattila::dlaa_bridge::RT_DI_LIGHTS) == 0) return true;
  context->CSSetShader(pipeline.probe.Get(), nullptr, 0);
  const std::array<ID3D11Buffer*, 5> constants = {pipeline.camera.Get(), nullptr, pipeline.point_light.Get(), nullptr,
                                                  pipeline.probe_constants.Get()};
  context->CSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  const std::array<ID3D11ShaderResourceView*, 2> views = {pipeline.surface_view.Get(), scene.depth_view.Get()};
  context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  const std::array<ID3D11UnorderedAccessView*, 2> uavs = {pipeline.di_uavs[0].Get(), pipeline.di_uavs[1].Get()};
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data(), nullptr);
  context->Dispatch((render_width + 7) / 8, (render_height + 7) / 8, 1);
  const std::array<ID3D11UnorderedAccessView*, 2> no_uavs = {};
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
// asks. `replace` (after frame 0): a mutant's shaders in the core's objects. Returns the light surface and the target.
struct Pass {
  std::vector<uint32_t> surface;
  std::vector<uint32_t> target;
  uint32_t requested_flags = UINT32_MAX;  // UINT32_MAX: no request
};
template <typename Core>
Pass RunPass(const Scene& scene, UINT render_width, UINT render_height, bool replacement,
             const std::function<void(typename Core::State*)>& replace, const std::function<bool(uint32_t)>& helper,
             bool srgb_channel_2 = false) {
  typename Core::State state;
  BindLightDraw(scene, false, replacement, render_width, render_height);
  if (srgb_channel_2) context->PSSetShaderResources(1, 1, scene.channel_2_srgb.GetAddressOf());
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
  Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = 1, .main_view = true, .asked = true, .render_width = render_width,
                      .render_height = render_height},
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

// W3's distance in R11G11B10 ULPs at the game value's binade, per rect pixel and channel.
struct LightCheck {
  double max_ulp = 0.;
  size_t over_bar = 0;     // values past the bar
  size_t lit = 0;          // rect pixels the game lit (any channel > 0)
  size_t lit_slm = 0;
  size_t lit_skin = 0;
  size_t far_rg = 0;       // lit pixels whose R or G is >= 10x the bar off
};
LightCheck CheckLight(const Scene& scene, const std::vector<uint32_t>& game, const std::vector<uint32_t>& ours,
                      UINT render_width, UINT render_height, double bar) {
  LightCheck check;
  for (size_t y = 0; y < render_height; ++y) {
    for (size_t x = 0; x < render_width; ++x) {
      const size_t pixel = y * W + x;
      bool lit = false;
      double rg = 0.;
      for (int channel = 0; channel < 3; ++channel) {
        const float g = SmallFloat(game[pixel], channel);
        const float o = SmallFloat(ours[pixel], channel);
        lit = lit || g > 0.f;
        const double ulp = (std::isfinite(g) && std::isfinite(o)) ? std::abs(double(o) - double(g)) / SmallUlp(g, channel) : 1e30;
        check.max_ulp = std::max(check.max_ulp, ulp);
        check.over_bar += (ulp > bar) ? 1 : 0;
        if (channel < 2) rg = std::max(rg, ulp);
      }
      if (!lit) continue;
      ++check.lit;
      check.lit_slm += ((scene.Stencil(x, y) & 3u) == MODEL_SLM) ? 1 : 0;
      check.lit_skin += ((scene.Stencil(x, y) & 3u) == MODEL_SKIN) ? 1 : 0;
      check.far_rg += (rg >= 10. * bar) ? 1 : 0;
    }
  }
  return check;
}

// W3's reference: the game's (or the add-on's) slm then skinlm draw, every light instanced, added into a cleared target.
std::vector<uint32_t> DrawGame(const Scene& scene, uint32_t light_count, bool replacement, UINT render_width, UINT render_height) {
  BindLightDraw(scene, false, replacement, render_width, render_height);
  ClearTarget();
  context->DrawInstanced(3, light_count, 0, 0);
  BindLightDraw(scene, true, replacement, render_width, render_height);
  context->DrawInstanced(3, light_count, 0, 0);
  return ReadBack(pipeline.target.Get());
}

// C1's frame record (design 5.3 [D1]).
struct C1Frame {
  bool ask = false;
  uint32_t requested_flags = UINT32_MAX;
  bool packed = false;    // the rect's surface = this frame's inputs
  bool sentinel = false;  // the rect's surface untouched
  bool added = false;     // the target = the fake light composited (<= 1 ulp)
  bool untouched = false; // the target = 0 everywhere
  bool checks_ok = false;
  uint64_t failures = 0;
  std::vector<uint32_t> surface;
};
bool operator==(const C1Frame& a, const C1Frame& b) {
  return a.ask == b.ask && a.requested_flags == b.requested_flags && a.packed == b.packed && a.sentinel == b.sentinel
         && a.added == b.added && a.untouched == b.untouched && a.checks_ok == b.checks_ok && a.failures == b.failures;
}
std::string Text(const C1Frame& frame) {
  return Format("ask %d request %s pack %s composite %s checks %d failures %llu", frame.ask ? 1 : 0,
                (frame.requested_flags == UINT32_MAX) ? "none" : ((frame.requested_flags != 0) ? "RT_DI_LIGHTS" : "flags 0"),
                frame.packed ? "packed" : (frame.sentinel ? "untouched" : "WRONG"),
                frame.added ? "added" : (frame.untouched ? "none" : "WRONG"), frame.checks_ok ? 1 : 0,
                static_cast<unsigned long long>(frame.failures));
}

// C1: frames 0-7 through the core (the ask of frame F reads frame F-1's checks). Scenes: 0, 1 A; 2 B (a camera cut);
// 3-6 C (a re-created larger depth-stencil); 7 D. Frames 4 and 5 bind a smaller texture at t1 (`bad_frame_4` false: frame
// 4 keeps the good one, the control).
template <typename Core>
std::vector<C1Frame> RunC1(const std::array<const Scene*, 8>& scenes, const ComPtr<ID3D11ShaderResourceView>& small_view,
                           bool bad_frame_4) {
  typename Core::State state;
  const auto views = Views<Core>();
  std::vector<C1Frame> frames(8);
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
    ClearTarget(target_view);
    const auto request = [&](uint32_t di_flags) {
      frame.requested_flags = di_flags;
      return FakeRequest(di_flags);
    };
    Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = f, .main_view = true, .asked = frame.ask, .render_width = W, .render_height = H},
               views, request);
    frame.surface = ReadBack(pipeline.surface.Get());
    const std::vector<uint32_t> target = ReadBack(tall ? pipeline.tall_target.Get() : pipeline.target.Get());
    frame.packed = true;
    frame.sentinel = true;
    for (size_t y = 0; y < H; ++y) {
      for (size_t x = 0; x < W; ++x) {
        for (int k = 0; k < 4; ++k) {
          const uint32_t word = frame.surface[(y * W + x) * 4 + k];
          frame.packed = frame.packed && word == scene.Packed(x, y, k);
          frame.sentinel = frame.sentinel && word == SENTINEL;
        }
      }
    }
    frame.added = true;
    frame.untouched = true;
    // The render rect's rows (the tall target's rows below it are not drawn).
    for (size_t pixel = 0; pixel < size_t(W) * H; ++pixel) {
      frame.untouched = frame.untouched && target[pixel] == 0u;
      const float ssao = float(scene.ssao_bytes[pixel]) / 255.f;
      for (int channel = 0; channel < 3; ++channel) {
        const float expected = FAKE_SLM[channel] * ssao + FAKE_SKIN[channel];
        const float got = SmallFloat(target[pixel], channel);
        frame.added = frame.added && std::abs(got - expected) <= SmallUlp(expected, channel);
      }
    }
    frame.checks_ok = state.checks_ok;
    frame.failures = state.check_failures;
  }
  return frames;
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

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <the dump's cso folder>\n");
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
  const bool warp = tw_test::Warp();
  std::printf("INFO %s run (%s)\n", warp ? "WARP" : "GPU", warp ? "the gates" : "information: the gates are WARP's");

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
    state.light_frame = 9;
    state.checks_ok = true;
    Core::Draw(&state, {.shader_hash = twattila::torch_di::LOWDEF_SHADERS[0], .frame = 10, .main_view = false},
               typename Core::SetViews{}, [](uint32_t) { return true; });
    std::string refused;
    std::string asked;
    bool right = true;
    for (uint64_t frame = 11; frame <= 17; ++frame) {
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
  pipeline.target = MakeTexture(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
  if (pipeline.target != nullptr) device->CreateRenderTargetView(pipeline.target.Get(), nullptr, pipeline.target_view.GetAddressOf());
  pipeline.tall_target = MakeTexture(W, TALL_H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
  if (pipeline.tall_target != nullptr) {
    device->CreateRenderTargetView(pipeline.tall_target.Get(), nullptr, pipeline.tall_target_view.GetAddressOf());
  }
  // The set's textures as dlaa_bridge.h's RT_DI_LIGHTS rules make them (here not shared).
  pipeline.surface = MakeTexture(W, H, DXGI_FORMAT_R32G32B32A32_UINT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  if (pipeline.surface != nullptr) {
    device->CreateUnorderedAccessView(pipeline.surface.Get(), nullptr, pipeline.surface_uav.GetAddressOf());
    pipeline.surface_view = MakeView(pipeline.surface.Get(), DXGI_FORMAT_R32G32B32A32_UINT);
  }
  for (int i = 0; i < 2; ++i) {
    pipeline.di[i] = MakeTexture(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
    if (pipeline.di[i] == nullptr) continue;
    device->CreateUnorderedAccessView(pipeline.di[i].Get(), nullptr, pipeline.di_uavs[i].GetAddressOf());
    pipeline.di_views[i] = MakeView(pipeline.di[i].Get(), DXGI_FORMAT_R11G11B10_FLOAT);
  }
  if (pipeline.game[0] == nullptr || pipeline.game[1] == nullptr) return setup_failed("the game's two point-light shaders (-Cso)");
  if (pipeline.light_vs == nullptr || pipeline.replacement[0] == nullptr || pipeline.replacement[1] == nullptr
      || pipeline.probe == nullptr || pipeline.add == nullptr || pipeline.stencil_equal == nullptr || pipeline.target_view == nullptr
      || pipeline.tall_target_view == nullptr || pipeline.surface_uav == nullptr || pipeline.surface_view == nullptr
      || pipeline.di_views[0] == nullptr || pipeline.di_views[1] == nullptr
      || pipeline.probe_constants == nullptr) {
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
    const auto [m1, m1_text] = judge(RunPass<M1>(scene, W, H, false, {}, no_helper), W, H);
    control("M1 the stencil view on the depth plane (W-S1)", !m1, m1_text);
    const auto [m2, m2_text] = judge(RunPass<Real>(scene, W, H, false, {}, no_helper, true), W, H);
    control("M2 an sRGB view of channel 2 (W-S1)", !m2, m2_text);
    const auto [m3, m3_text] = judge(RunPass<Real>(scene, W, H, false, shader_swap(__rt_light_surface_m3, true), no_helper), W, H);
    control("M3 the channels packed BGRA (W-S1)", !m3, m3_text);
  }

  // W3: pack -> the helper stand-in -> the composite against the game's two shaders.
  {
    Scene scene;
    if (!MakeScene(2, W, H, &scene)) return setup_failed("W3's scene");
    std::set<uint8_t> ssao_values(scene.ssao_bytes.begin(), scene.ssao_bytes.end());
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
      const double bar = arm.lights + 2.;
      Upload(scene, arm.hdr, arm.share, arm.lights, width, height);
      const std::vector<uint32_t> game = DrawGame(scene, arm.lights, replacement, width, height);
      const auto helper = [&](uint32_t di_flags) { return ProbeRequest(scene, width, height, di_flags); };
      const auto s8 = [&](const std::function<void(Real::State*)>& replace) {
        return RunPass<Real>(scene, width, height, replacement, replace, helper).target;
      };
      const LightCheck check = CheckLight(scene, game, s8({}), width, height, bar);
      const size_t pixels = size_t(width) * height;
      const bool vacuous = check.lit * 10 < pixels || ssao_values.size() < 100 || check.lit_slm == 0 || check.lit_skin == 0;
      gate(Format("W3 %s (%s, %s)", arm.name, arm.hdr ? "HDR" : "SDR", replacement ? "the add-on's pointlight00 / 01" : "the game's 0x6426B042 / 0x90981DA1"),
           check.over_bar == 0 && !vacuous,
           Format("max %.2f ulp (bar %.0f), %zu values past it; lit %zu of %zu pixels (slm %zu, skinlm %zu), %zu SSAO values",
                  check.max_ulp, bar, check.over_bar, check.lit, pixels, check.lit_slm, check.lit_skin, ssao_values.size()));
      const auto mutant = [&](const char* name, const std::span<const uint8_t> bytes) {
        const LightCheck wrong = CheckLight(scene, game, s8(shader_swap(bytes, false)), width, height, bar);
        control(Format("%s (W3 %s)", name, arm.name), wrong.far_rg * 100 >= wrong.lit && wrong.lit > 0,
                Format("max %.1f ulp; %zu of %zu lit pixels R or G >= %.0f ulp off (need >= 1 %%)", wrong.max_ulp, wrong.far_rg,
                       wrong.lit, 10. * bar));
      };
      if (arm.lights == 1 && !replacement) {
        mutant("M4 no SSAO", __rt_di_composite_m4);
        mutant("M5 the DI textures swapped", __rt_di_composite_m5);
      }
      if (replacement) mutant("M7 no render share", __rt_di_composite_m7);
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
        ClearTarget();
        const bool lights = (f == 1 || f == 3);
        Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = f, .main_view = true, .asked = (f >= 1 && f <= 3), .render_width = W, .render_height = H},
                   views, [&](uint32_t di_flags) {
                     if (lights) return FakeRequest(di_flags);
                     return true;  // the helper ran no DI
                   });
        targets[f] = ReadBack(pipeline.target.Get());
      }
      const auto lit = [](const std::vector<uint32_t>& target) { return size_t(std::ranges::count_if(target, [](uint32_t t) { return t != 0u; })); };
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
  }

  // C1: frames 0-7.
  {
    std::array<Scene, 4> scenes;
    if (!MakeScene(11, W, H, &scenes[0]) || !MakeScene(12, W, H, &scenes[1]) || !MakeScene(13, W, TALL_H, &scenes[2])
        || !MakeScene(14, W, H, &scenes[3])) {
      return setup_failed("C1's scenes");
    }
    const std::array<const Scene*, 8> frames = {&scenes[0], &scenes[0], &scenes[1], &scenes[2], &scenes[2], &scenes[2], &scenes[2], &scenes[3]};
    const auto small_texture = MakeTexture(W / 2, H / 2, DXGI_FORMAT_B8G8R8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
    const auto small_view = MakeView(small_texture.Get(), DXGI_FORMAT_B8G8R8A8_UNORM);
    constexpr uint32_t LIGHTS = twattila::dlaa_bridge::RT_DI_LIGHTS;
    constexpr uint32_t NONE = UINT32_MAX;
    // ask, request, packed, sentinel, added, untouched, checks_ok, failures (design 5.3 [D1]).
    const std::array<C1Frame, 8> expected = {{
        {.ask = false, .requested_flags = NONE, .sentinel = true, .untouched = true, .checks_ok = true, .failures = 0},
        {.ask = true, .requested_flags = LIGHTS, .packed = true, .added = true, .checks_ok = true, .failures = 0},
        {.ask = true, .requested_flags = LIGHTS, .packed = true, .added = true, .checks_ok = true, .failures = 0},
        {.ask = true, .requested_flags = LIGHTS, .packed = true, .added = true, .checks_ok = true, .failures = 0},
        {.ask = true, .requested_flags = 0, .sentinel = true, .untouched = true, .checks_ok = false, .failures = 1},
        {.ask = false, .requested_flags = NONE, .sentinel = true, .untouched = true, .checks_ok = false, .failures = 2},
        {.ask = false, .requested_flags = NONE, .sentinel = true, .untouched = true, .checks_ok = true, .failures = 2},
        {.ask = true, .requested_flags = LIGHTS, .packed = true, .added = true, .checks_ok = true, .failures = 2},
    }};
    const auto judge = [&](const std::vector<C1Frame>& got, std::string* text) {
      bool right = got.size() == 8;
      std::string asks;
      for (size_t f = 0; f < got.size(); ++f) {
        const bool frame_right = (got[f] == expected[f]);
        right = right && frame_right;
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
    const auto changed = [&](size_t a, size_t b) {
      size_t count = 0;
      for (size_t pixel = 0; pixel < size_t(W) * H; ++pixel) {
        count += std::memcmp(&real[a].surface[pixel * 4], &real[b].surface[pixel * 4], 16) != 0 ? 1 : 0;
      }
      return count;
    };
    const size_t changed_12 = (real.size() == 8) ? changed(1, 2) : 0;
    const size_t changed_23 = (real.size() == 8) ? changed(2, 3) : 0;
    const size_t half = size_t(W) * H / 2;
    gate("C1 frames 0-7", right && changed_12 >= half && changed_23 >= half,
         Format("packed pixels changed 1 -> 2: %zu, 2 -> 3: %zu (want >= %zu); ", changed_12, changed_23, half) + text);
    std::string m17_text;
    control("M17 no own copy (C1)", !judge(RunC1<M17>(frames, small_view, true), &m17_text), m17_text);
    std::string m18_text;
    control("M18 the failure branch sends RT_DI_LIGHTS (C1)", !judge(RunC1<M18>(frames, small_view, true), &m18_text), m18_text);
    std::string valid_text;
    control("frame 4 with t1 left valid (C1)", !judge(RunC1<Real>(frames, small_view, false), &valid_text), valid_text);
  }

  std::printf("%s: %d gates failed, %d controls passed (want 0 / 0)\n", (gates_failed == 0 && controls_passed == 0) ? "ALL OK" : "NOT OK",
              gates_failed, controls_passed);
  return (gates_failed == 0 && controls_passed == 0) ? 0 : 1;
}
