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
//   game copy  the game's own copy of the bound depth-stencil offered: its stencil packed, no copy of our own; a copy of
//           another resource or of another size: the own copy.
//   W3      pack -> a stand-in for the helper's DI (di_probe.hlsl: TwPointLight per light, V 1, the light's centre, SSAO 1,
//           DiStore's rounding) -> the composite, against the game's slm and skinlm shaders (the dump's 0x6426B042 /
//           0x90981DA1) drawn with the same stencil, instanced, added: |S8 - game| <= (n + 2) ulp of R11G11B10 at the
//           game value's binade; one light, 8 lights; and at a 50 % render against the add-on's builds of the two
//           (shaders/pointlight00 / 01: view_share's render share, which the dump lacks). Per pixel:
//           n = the lights with a non-zero term at that pixel (di_probe counts them); g_vpos_texel_offset 0.25; b12
//           bound with the frame's render share before the callback, as view_share's command-wide callback binds it
//           before the host's shader-hash one.
//   W3b     the clears: a frame whose DI request lights nothing adds exactly nothing; a frame that did not ask, none.
//   checks  one bad input each (an sRGB, a missing, a 2-mip channel view; a 2-slice, a 4x MSAA, a D32 depth-stencil;
//           render size 0): no pack, the request with flags 0, one failure, the log naming that check.
//   state   every slot the pack and the composite change holds the game's sentinel again after an asked frame.
//   size    one State packing 2560 x 1440, 3840 x 2160, 2560 x 1440: each rect right, nothing outside it.
//   guards  a frame drawing {another view's slm, skinlm, slm, a shadowed slm}: one request (at the skinlm), one
//           composite (at the first main-view slm).
//   C1      frames 0-7 through the core with a fake helper (writes known light only with RT_DI_LIGHTS): the ask, the
//           pack, the request's flags, the composite and the check failures of each frame (design 5.3 [D1] table).
// W3b, guards, state and C1 draw over a base light of 0.25 (the game's lights before the composite): the composite
// must add to it.
// Mutants (each must FAIL its gate; CONTROL lines): M1 the stencil view on the depth plane, M3 the channels packed BGRA
// (W-S1); M4 no SSAO, M5 the DI textures swapped, M9 no g_vpos_texel_offset (W3 one light); M7 no render share, M20 the
// host's b12 not bound (W3 50 %); M6 no clear, M13 no request check (W3b); M2 no 8-bit UNORM test (checks: sRGB), M28 no ArraySize
// test (checks: 2 slices); M21 the compute UAV not put back (state); M22 the rect uploaded once (size); M23 no main-view
// test, M24 no once-a-frame composite, M25 no once-a-frame pack, M26 no slm test (guards); M8 no lowdef rule (lowdef);
// M17 no own copy, M18 the failure branch with RT_DI_LIGHTS, M19 the composite replaces (DestBlend ZERO), and frame 4
// left valid (C1). M1, M2, M6, M8, M13, M17-M19, M21-M26 and M28 are torch_di.hpp with that line edited (run.ps1: one copy
// each in its own namespace, all in this one program); M3, M4, M5, M7, M9 the shader with that line edited (embedded
// beside the add-on's); M20 this test's host: it fails exactly as M7, so the composite takes its share from b12 (in the
// game b12 holds the slm draw's share by command_action's order, command-wide callbacks first).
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
#include <random>
#include <ranges>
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
#include "torch_di_m19.hpp"
#include "torch_di_m2.hpp"
#include "torch_di_m21.hpp"
#include "torch_di_m22.hpp"
#include "torch_di_m23.hpp"
#include "torch_di_m24.hpp"
#include "torch_di_m25.hpp"
#include "torch_di_m26.hpp"
#include "torch_di_m28.hpp"
#include "torch_di_m29.hpp"
#include "torch_di_m30.hpp"
#include "torch_di_m6.hpp"
#include "torch_di_m8.hpp"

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
    static void Draw(State* state, const LightDraw& draw, const SetViews& views, const RequestDi& request_di) { \
      twattila::ns::OnLightDraw(state, context.Get(), draw, views, request_di,                                    \
                                [](const char* name) { return PassMark(name); });                                \
    }                                                                                                            \
  };
TORCH_DI_CORE(Real, torch_di)
TORCH_DI_CORE(M1, torch_di_m1)
TORCH_DI_CORE(M2, torch_di_m2)
TORCH_DI_CORE(M19, torch_di_m19)
TORCH_DI_CORE(M21, torch_di_m21)
TORCH_DI_CORE(M22, torch_di_m22)
TORCH_DI_CORE(M23, torch_di_m23)
TORCH_DI_CORE(M24, torch_di_m24)
TORCH_DI_CORE(M25, torch_di_m25)
TORCH_DI_CORE(M26, torch_di_m26)
TORCH_DI_CORE(M28, torch_di_m28)
TORCH_DI_CORE(M29, torch_di_m29)
TORCH_DI_CORE(M30, torch_di_m30)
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
  const std::array<ID3D11Buffer*, 5> constants = {pipeline.camera.Get(), nullptr, pipeline.point_light.Get(), nullptr,
                                                  pipeline.probe_constants.Get()};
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
// asks. `replace` (after frame 0): a mutant's shaders in the core's objects. `bind_share`: b12 holds the frame's render
// share at the callback (view_share's command-wide callback binds it first); false: unbound (M20). Returns the light
// surface and the target.
struct Pass {
  std::vector<uint32_t> surface;
  std::vector<uint32_t> target;
  uint32_t requested_flags = UINT32_MAX;  // UINT32_MAX: no request
};
template <typename Core>
Pass RunPass(const Scene& scene, UINT render_width, UINT render_height, bool replacement,
             const std::function<void(typename Core::State*)>& replace, const std::function<bool(uint32_t)>& helper,
             bool bind_share = true) {
  typename Core::State state;
  BindLightDraw(scene, false, replacement, render_width, render_height);
  context->PSSetConstantBuffers(12, 1, bind_share ? pipeline.render_scale.GetAddressOf() : NO_BUFFER.data());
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

// W3's reference: the game's (or the add-on's) slm then skinlm draw, every light instanced, added into a cleared target.
std::vector<uint32_t> DrawGame(const Scene& scene, uint32_t light_count, bool replacement, UINT render_width, UINT render_height) {
  BindLightDraw(scene, false, replacement, render_width, render_height);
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
TargetCheck CheckTarget(const Scene& scene, const std::vector<uint32_t>& target) {
  TargetCheck check;
  for (size_t pixel = 0; pixel < size_t(W) * H; ++pixel) {
    check.untouched = check.untouched && target[pixel] == BASE_WORD;
    const float ssao = float(scene.ssao_bytes[pixel]) / 255.f;
    for (int channel = 0; channel < 3; ++channel) {
      const float expected = BASE[channel] + FAKE_SLM[channel] * ssao + FAKE_SKIN[channel];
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
  bool added = false;     // the target = the fake light composited (<= 1 ulp)
  bool untouched = false; // the target = the base everywhere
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
    ClearTarget(target_view, BASE);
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
    const TargetCheck target_check = CheckTarget(scene, target);
    frame.added = target_check.added;
    frame.untouched = target_check.untouched;
    frame.checks_ok = state.checks_ok;
    frame.failures = state.check_failures;
  }
  return frames;
}

// B-4, the real-frame gate (run.ps1 -Frame, frame_inputs.py's folder): a recorded night frame's light draw (its channels,
// depth-stencil, SSAO and constants; the game's own depth copy offered as the host offers it) through the pack, the DI
// textures the helper itself wrote (its play of a recorded night battle) as the request's result, and the composite into
// a cleared RGBA16F target. Bar: at every pixel the light added = DI[0] x the game's SSAO sample + DI[1], the planes
// being the light times the game's surface already (dlaa_bridge.h RT_DI_LIGHTS), within 1 half-float ulp of the exact sum.
struct FrameCheck {
  size_t torch_pixels = 0;  // the exact sum not 0
  size_t slm_pixels = 0;    // DI[0] / DI[1] not 0
  size_t skin_pixels = 0;
  size_t over_bar = 0;      // pixels past 1 half ulp (any channel)
  double max_ulp = 0.;
  PackCheck pack;
  bool own_copy = false;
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

// `shift`: the planes land that many pixels to the right; `swap`: each in the other's texture (the two controls).
FrameCheck RunFrame(const RealFrame& frame, UINT shift, bool swap) {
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
    landed[plane] = frame.planes[swap ? 1 - plane : plane];
    std::shift_right(landed[plane].begin(), landed[plane].end(), shift);
  }
  Real::State state;
  BindLightDraw(frame.scene, false, false, W, H);
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), frame.scene.depth_stencil_view.Get());
  ClearTarget(target_view.Get());
  ClearSurface();
  marks.clear();
  Real::Draw(&state, {.shader_hash = SLM_HASH, .frame = 1, .main_view = true, .asked = true, .render_width = W, .render_height = H,
                      .stencil_copy = frame.depth_copy.Get(), .stencil_copy_of = frame.scene.depth_stencil.Get()},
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
  // The SSAO's bilinear sample at the pixel's centre (s0 linear, clamped), its place from the game's own constants.
  const auto constant = [&](size_t index) {
    float value = 0.f;
    std::memcpy(&value, frame.camera.data() + index * 4, sizeof(value));
    return double(value);
  };
  const auto place = [&](size_t pixel, size_t axis, UINT size) {
    const double at = (constant(28 * 4) + double(pixel) + 0.5) * constant(27 * 4 + 2 + axis) * size - 0.5;
    const double steps = std::round(at * 256.);  // D3D11.3 7.18.8: 8 bits of fraction
    return std::pair{std::floor(steps / 256.), steps / 256. - std::floor(steps / 256.)};
  };
  for (size_t y = 0; y < H; ++y) {
    const auto [row, row_part] = place(y, 1, frame.ssao_height);
    for (size_t x = 0; x < W; ++x) {
      const size_t pixel = y * W + x;
      const uint32_t slm = frame.planes[0][pixel];
      const uint32_t skin = frame.planes[1][pixel];
      const auto [column, column_part] = place(x, 0, frame.ssao_width);
      const auto texel = [&](double at_x, double at_y) {
        const auto tx = static_cast<size_t>(std::clamp(at_x, 0., frame.ssao_width - 1.));
        const auto ty = static_cast<size_t>(std::clamp(at_y, 0., frame.ssao_height - 1.));
        return double(HalfFloat(frame.ssao[ty * frame.ssao_width + tx]));
      };
      const double ssao = (texel(column, row) * (1. - column_part) + texel(column + 1., row) * column_part) * (1. - row_part)
                          + (texel(column, row + 1.) * (1. - column_part) + texel(column + 1., row + 1.) * column_part) * row_part;
      bool lit = false;
      double worst = 0.;
      for (int channel = 0; channel < 3; ++channel) {
        const double exact = double(SmallFloat(slm, channel)) * ssao + double(SmallFloat(skin, channel));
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
// a native and a DLSS Quality render rect, with the game's depth copy offered and without: the median, the median
// deviation and the range of each pass and of their sum. The uploaded depth-stencil may be stored uncompressed: the own
// copy's time in the game is Nsight's.
bool TimeFrame(const RealFrame& frame, int runs) {
  std::array<ComPtr<ID3D11Texture2D>, 2> planes;
  for (size_t plane = 0; plane < planes.size(); ++plane) {
    planes[plane] = MakeTexture(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_SHADER_RESOURCE, frame.planes[plane].data(), W * 4);
    if (planes[plane] == nullptr) return false;
  }
  constexpr D3D11_QUERY_DESC DISJOINT_DESC = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  ComPtr<ID3D11Query> disjoint;
  if (FAILED(device->CreateQuery(&DISJOINT_DESC, disjoint.GetAddressOf()))) return false;
  for (const auto& [width, height] : {std::pair{W, H}, std::pair{W * 2 / 3, H * 2 / 3}}) {
    for (const bool offered : {true, false}) {
      Real::State state;
      std::vector<std::pair<std::string, std::vector<double>>> rows;
      for (int run = 0; run < runs + 8; ++run) {
        std::vector<ComPtr<ID3D11Query>> run_stamps;
        BindLightDraw(frame.scene, false, false, width, height);
        ClearTarget();
        marks.clear();
        context->Begin(disjoint.Get());
        stamps = &run_stamps;
        Real::Draw(&state, {.shader_hash = SLM_HASH, .frame = uint64_t(run) + 1, .main_view = true, .asked = true, .render_width = width,
                            .render_height = height, .stencil_copy = offered ? frame.depth_copy.Get() : nullptr,
                            .stencil_copy_of = frame.scene.depth_stencil.Get()},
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
          if (name != "rt_di_depth_copy") sum += ms;
        }
        add("G2 (clears, pack, composite)", sum);
      }
      for (auto& [name, times] : rows) {
        std::ranges::sort(times);
        const double median = times[times.size() / 2];
        std::vector<double> off;
        for (const double time : times) off.push_back(std::abs(time - median));
        std::ranges::sort(off);
        std::printf("TIME %ux%u, the game's depth copy %s: %s: median %.4f ms, deviation %.4f, %.4f to %.4f, %zu runs\n", width, height,
                    offered ? "offered" : "not offered", name.c_str(), median, off[off.size() / 2], times.front(), times.back(), times.size());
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
  pipeline.counts = MakeTexture(W, H, DXGI_FORMAT_R32_UINT, D3D11_BIND_UNORDERED_ACCESS);
  if (pipeline.counts != nullptr) device->CreateUnorderedAccessView(pipeline.counts.Get(), nullptr, pipeline.counts_uav.GetAddressOf());
  if (pipeline.game[0] == nullptr || pipeline.game[1] == nullptr) return setup_failed("the game's two point-light shaders (-Cso)");
  if (pipeline.light_vs == nullptr || pipeline.replacement[0] == nullptr || pipeline.replacement[1] == nullptr
      || pipeline.probe == nullptr || pipeline.add == nullptr || pipeline.stencil_equal == nullptr || pipeline.target_view == nullptr
      || pipeline.tall_target_view == nullptr || pipeline.surface_uav == nullptr || pipeline.surface_view == nullptr
      || pipeline.di_views[0] == nullptr || pipeline.di_views[1] == nullptr
      || pipeline.probe_constants == nullptr || pipeline.counts_uav == nullptr) {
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
    const FrameCheck real = RunFrame(frame, 0, false);
    gate("B-4 a real night frame: the light added = DI[0] x SSAO + DI[1]",
         real.over_bar == 0 && real.torch_pixels >= 10000 && real.slm_pixels > 0 && real.skin_pixels > 0 && real.pack.wrong == 0 && !real.own_copy
             && real.requested_flags == twattila::dlaa_bridge::RT_DI_LIGHTS,
         text(real));
    const FrameCheck shifted = RunFrame(frame, 1, false);
    control("the DI planes one pixel to the right (B-4)", shifted.over_bar * 100 >= shifted.torch_pixels && shifted.torch_pixels > 0, text(shifted));
    const FrameCheck swapped = RunFrame(frame, 0, true);
    control("the DI planes swapped (B-4)", swapped.over_bar * 100 >= swapped.torch_pixels && swapped.torch_pixels > 0, text(swapped));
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
    const auto [m1, m1_text] = judge(RunPass<M1>(scene, W, H, false, {}, no_helper), W, H);
    control("M1 the stencil view on the depth plane (W-S1)", !m1, m1_text);
    const auto [m3, m3_text] = judge(RunPass<Real>(scene, W, H, false, shader_swap(__rt_light_surface_m3, true), no_helper), W, H);
    control("M3 the channels packed BGRA (W-S1)", !m3, m3_text);

    // game copy: one State; the game's own copy of the bound depth-stencil (no copy of our own), one of another
    // resource (other stencils in it), the good one again, one of half the width: always the bound one's stencils.
    std::vector<uint32_t> other_words = scene.depth_words;
    std::ranges::rotate(other_words, other_words.begin() + 1);
    const auto game_copy = MakeTexture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE);
    const auto other_copy = MakeTexture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, other_words.data(), W * 4);
    const auto half_copy = MakeTexture(W / 2, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, scene.depth_words.data(), W * 4);
    if (game_copy == nullptr || other_copy == nullptr || half_copy == nullptr) return setup_failed("the game copy gate's textures");
    context->CopyResource(game_copy.Get(), scene.depth_stencil.Get());
    struct Offer {
      const char* name;
      ID3D11Resource* copy;
      const ID3D11Resource* copy_of;
      bool own_copy;
    };
    const ID3D11Resource* bound_depth = scene.depth_stencil.Get();
    const std::array<Offer, 4> offers = {{{"the game's", game_copy.Get(), bound_depth, false},
                                          {"another resource's", other_copy.Get(), other_copy.Get(), true},
                                          {"the game's again", game_copy.Get(), bound_depth, false},
                                          {"half the width", half_copy.Get(), bound_depth, true}}};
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
        Core::Draw(&state, {.shader_hash = SKIN_HASH, .frame = f, .main_view = true, .asked = true, .render_width = W,
                            .render_height = H, .stencil_copy = offer.copy, .stencil_copy_of = offer.copy_of},
                   views, no_helper);
        const bool own_copy = marks.find("rt_di_depth_copy") != std::string::npos;
        const PackCheck check = CheckPack(scene, ReadBack(pipeline.surface.Get()), W, H);
        right = right && check.wrong == 0 && own_copy == offer.own_copy && state.checks_ok;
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
  }

  // W3: pack -> the helper stand-in -> the composite against the game's two shaders.
  {
    Scene scene;
    if (!MakeScene(2, W, H, &scene)) return setup_failed("W3's scene");
    scene.camera[28 * 4] = 0.25f;  // g_vpos_texel_offset: the game's shaders, the probe and the composite add it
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
      if (arm.lights == 1 && !replacement) {
        mutant("M4 no SSAO", swapped(__rt_di_composite_m4));
        mutant("M5 the DI textures swapped", swapped(__rt_di_composite_m5));
        mutant("M9 no g_vpos_texel_offset", swapped(__rt_di_composite_m9));
      }
      if (replacement) {
        mutant("M7 no render share", swapped(__rt_di_composite_m7));
        mutant("M20 the host's b12 not bound", RunPass<Real>(scene, width, height, replacement, {}, helper, false).target);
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
    if (two_mips == nullptr || two_slices == nullptr || msaa == nullptr || d32 == nullptr) return setup_failed("the checks' inputs");
    struct CheckCase {
      const char* name;
      const char* check;
      std::function<void()> bind;
      UINT render_width = W;
    };
    const auto bind_depth = [](ID3D11DepthStencilView* view) { context->OMSetRenderTargets(0, nullptr, view); };
    const std::array<CheckCase, 7> cases = {{
        {"an sRGB view at t1", "channel views", [&] { context->PSSetShaderResources(1, 1, scene.channel_2_srgb.GetAddressOf()); }},
        {"no view at t2", "channel views", [&] { context->PSSetShaderResources(2, 1, std::array<ID3D11ShaderResourceView*, 1>{}.data()); }},
        {"a 2-mip channel at t0", "channel views", [&] { context->PSSetShaderResources(0, 1, two_mips.GetAddressOf()); }},
        {"a 2-slice depth-stencil", "depth-stencil", [&] { bind_depth(two_slices.Get()); }},
        {"a 4x MSAA depth-stencil", "depth-stencil", [&] { bind_depth(msaa.Get()); }},
        {"a D32 depth-stencil", "depth-stencil", [&] { bind_depth(d32.Get()); }},
        {"render size 0", "render size", [] {}, 0},
    }};
    const auto check_case = [&]<typename Core>(Core, const CheckCase& check_case) {
      typename Core::State state;
      BindLightDraw(scene, false, false, W, H);
      check_case.bind();
      ClearSurface();
      last_log.clear();
      uint32_t flags = UINT32_MAX;
      Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = 0, .main_view = true, .asked = true, .render_width = check_case.render_width,
                          .render_height = H},
                 Views<Core>(), [&](uint32_t di_flags) {
                   flags = di_flags;
                   return true;
                 });
      const std::vector<uint32_t> surface = ReadBack(pipeline.surface.Get());
      const bool untouched = std::ranges::all_of(surface, [](uint32_t word) { return word == SENTINEL; });
      const bool named = last_log.find(std::string("check of the ") + check_case.check + " failed") != std::string::npos;
      return std::pair{flags == 0 && untouched && !state.checks_ok && state.check_failures == 1 && named,
                       Format("request %s, surface %s, checks %d, failures %llu, log names \"%s\": %d",
                              (flags == UINT32_MAX) ? "none" : Format("0x%X", flags).c_str(), untouched ? "untouched" : "WRITTEN",
                              state.checks_ok ? 1 : 0, static_cast<unsigned long long>(state.check_failures), check_case.check,
                              named ? 1 : 0)};
    };
    for (const CheckCase& bad : cases) {
      const auto [right, text] = check_case(Real{}, bad);
      gate(Format("checks: %s", bad.name), right, text);
    }
    const auto [m2, m2_text] = check_case(M2{}, cases[0]);
    control("M2 no 8-bit UNORM test (checks: an sRGB view at t1)", !m2, m2_text);
    const auto [m28, m28_text] = check_case(M28{}, cases[3]);
    control("M28 no ArraySize test (checks: a 2-slice depth-stencil)", !m28, m28_text);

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
      std::array<ID3D11ShaderResourceView*, 2> di_slots = {};
      context->PSGetShaderResources(twattila::torch_di::DI_LIGHT_SLOT, static_cast<UINT>(di_slots.size()), di_slots.data());
      std::ranges::for_each(di_slots, add);
      ID3D11Buffer* render_scale = nullptr;
      context->PSGetConstantBuffers(12, 1, &render_scale);
      add(render_scale);
      return values;
    };
    const auto sentinel_texture = MakeTexture(16, 16, DXGI_FORMAT_R32_UINT, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> sentinel_uav;
    device->CreateUnorderedAccessView(sentinel_texture.Get(), nullptr, sentinel_uav.GetAddressOf());
    if (sentinel_uav == nullptr) return setup_failed("the state gate's sentinel view");
    const auto state_case = [&]<typename Core>(Core) {
      typename Core::State state;
      BindLightDraw(scene, false, false, W, H);
      context->PSSetConstantBuffers(12, 1, NO_BUFFER.data());
      context->CSSetShader(pipeline.probe.Get(), nullptr, 0);
      const std::array<ID3D11ShaderResourceView*, 4> compute_views = {scene.ssao_view.Get(), scene.ssao_view.Get(),
                                                                       scene.ssao_view.Get(), scene.ssao_view.Get()};
      context->CSSetShaderResources(0, static_cast<UINT>(compute_views.size()), compute_views.data());
      context->CSSetUnorderedAccessViews(0, 1, sentinel_uav.GetAddressOf(), nullptr);
      context->CSSetConstantBuffers(0, 1, pipeline.camera.GetAddressOf());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
      constexpr std::array<FLOAT, 4> FACTOR = {0.125f, 0.25f, 0.5f, 1.f};
      context->OMSetBlendState(pipeline.add.Get(), FACTOR.data(), 0x0F);
      const std::array<ID3D11ShaderResourceView*, 2> di_slots = {scene.ssao_view.Get(), scene.channel_views[0].Get()};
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
      Core::Draw(&state, {.shader_hash = SLM_HASH, .frame = 1, .main_view = true, .asked = true, .render_width = W, .render_height = H},
                 views, request);
      const std::vector<uintptr_t> after = bound();
      size_t differ = 0;
      for (size_t i = 0; i < before.size(); ++i) {
        differ += (before[i] != after[i]) ? 1 : 0;
      }
      const bool composited = !CheckTarget(scene, ReadBack(pipeline.target.Get())).untouched;
      return std::pair{differ == 0 && composited && flags == twattila::dlaa_bridge::RT_DI_LIGHTS,
                       Format("%zu of %zu slot values differ after the frame; request 0x%X; composited %d", differ, before.size(), flags,
                              composited ? 1 : 0)};
    };
    const auto [state_right, state_text] = state_case(Real{});
    gate("state: the game's slots put back after pack + composite", state_right, state_text);
    const auto [m21, m21_text] = state_case(M21{});
    control("M21 the compute UAV not put back (state)", !m21, m21_text);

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
        if (draw_index == 1) untouched_after_skin = CheckTarget(scene, ReadBack(pipeline.target.Get())).untouched;
        ++draw_index;
      }
      const bool added_once = CheckTarget(scene, ReadBack(pipeline.target.Get())).added;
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
