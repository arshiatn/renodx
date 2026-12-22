/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// The add-on's LUT builder lut00 (0x61F067B4, CombineLUTs without SDR LUTs) drawn as the game draws it and sampled as the
// tone mapper samples it, shared by v35_fit.cpp and hue_clip_sky.cpp (each its own exe).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <embed/0x61F067B4.h>

namespace expeditions {
#include "src/games/expeditionsrome/shared.h"
}  // namespace expeditions

namespace {

using Microsoft::WRL::ComPtr;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;
using Injection = expeditions::ShaderInjectData;

constexpr UINT LUT_SIZE = 32;
constexpr UINT WIDTH = 64;   // grey, then 21 hues x 3 saturations
constexpr UINT HEIGHT = 64;  // a quarter stop a row
constexpr float FIRST_STOP = -8.f;  // of mid grey
constexpr float NITS = 203.f;
constexpr float HUE_CLIP = 0.7f;  // addon.cpp HUE_CLIP_DEFAULT (70)

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<ID3D11PixelShader> lut00;  // the add-on's built one unless a test sets another
int failures = 0;

#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

// A full-screen triangle per LUT slice (its instance), the slice through the geometry shader's render target array
// index: lut00's inputs TEXCOORD0 (the uv), SV_Position, SV_RenderTargetArrayIndex (the slice: blue).
constexpr char SLICE_SHADERS[] = R"(
struct VertexOutput { float4 position : SV_Position; float2 uv : TEXCOORD0; uint slice : SLICE; };
VertexOutput vertex_main(uint id : SV_VertexID, uint instance : SV_InstanceID) {
  VertexOutput output;
  output.uv = float2((id << 1) & 2, id & 2);
  output.position = float4((output.uv * float2(2.f, -2.f)) + float2(-1.f, 1.f), 0.f, 1.f);
  output.slice = instance;
  return output;
}
struct GeometryOutput { float2 uv : TEXCOORD0; float4 position : SV_Position; uint slice : SV_RenderTargetArrayIndex; };
[maxvertexcount(3)]
void geometry_main(triangle VertexOutput input[3], inout TriangleStream<GeometryOutput> stream) {
  [unroll]
  for (uint corner = 0; corner < 3; ++corner) {
    GeometryOutput output;
    output.uv = input[corner].uv;
    output.position = input[corner].position;
    output.slice = input[corner].slice;
    stream.Append(output);
  }
})";

// The graphics card's device (no software drawing); false: none.
bool CreateDevice() {
  return SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(),
                                     nullptr, context.GetAddressOf()));
}

ComPtr<ID3DBlob> Compile(const char* entry, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(SLICE_SHADERS, sizeof(SLICE_SHADERS) - 1, "slices", nullptr, nullptr, entry, target, 0, 0, code.GetAddressOf(),
                        errors.GetAddressOf()))) {
    std::printf("compile %s: %s\n", entry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    std::exit(2);
  }
  return code;
}

// CombineLUTs' constants (cb0, 67 registers), Unreal 4.23's defaults (the header's level B).
std::array<Float4, 67> GameConstants() {
  std::array<Float4, 67> cb0 = {};
  cb0[26] = {0.f, 1.f, 0.f, 0.f};          // MappingPolynomial: x^2, x, 1
  cb0[27] = {1.f / 2.2f, 1.f, 1.f, 0.f};   // InverseGamma: .y 2.2 / display gamma (Brightness 40: 2.2)
  cb0[35] = {0.f, 0.f, 0.f, 1.f};          // .w: the film tonemapper
  cb0[36] = {0.88f, 0.55f, 0.26f, 0.f};    // FilmSlope, FilmToe, FilmShoulder, FilmBlackClip
  cb0[37] = {0.04f, 0.f, 0.f, 0.f};        // FilmWhiteClip
  cb0[42] = {0.f, 1.f, 1.f, 1.f};          // .yzw ColorScale
  cb0[43] = {0.f, 0.f, 0.f, 0.f};          // OverlayColor
  cb0[44] = {6500.f, 0.f, 0.f, 0.f};       // WhiteTemp, WhiteTint
  // ColorSaturation, Contrast, Gamma, Gain, Offset: global (45 - 49), shadows, midtones, highlights.
  for (UINT row = 45; row < 65; ++row) {
    const float value = ((row - 45) % 5 == 4) ? 0.f : 1.f;
    cb0[row] = {value, value, value, value};
  }
  cb0[65] = {0.09f, 0.5f, 0.f, 0.f};       // ColorCorrectionShadowsMax, HighlightsMin, OutputDevice 0 (sRGB), OutputGamut
  cb0[66] = {0.6f, 1.f, 0.f, 0.f};         // BlueCorrection, ExpandGamut
  return cb0;
}

ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = ((bytes + 15) / 16) * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<uint8_t> registers(desc.ByteWidth);
  std::memcpy(registers.data(), data, bytes);
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = registers.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, buffer.GetAddressOf());
  return buffer;
}

// The LUT lut00 draws with the add-on's `si` (RGBA, [blue][green][red]); `inverse_gamma`: InverseGamma.y, 2.2 over the
// in-game Brightness' display gamma (1 at 40, 0.88 at 50).
std::vector<Float4> DrawLut(const Injection& si, float inverse_gamma = 1.f) {
  static ComPtr<ID3D11VertexShader> vertex;
  static ComPtr<ID3D11GeometryShader> geometry;
  static ComPtr<ID3D11Texture3D> target;
  static ComPtr<ID3D11RenderTargetView> target_view;
  static ComPtr<ID3D11Texture3D> staging;
  if (vertex == nullptr) {
    const auto vertex_code = Compile("vertex_main", "vs_5_0");
    const auto geometry_code = Compile("geometry_main", "gs_5_0");
    device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex.GetAddressOf());
    device->CreateGeometryShader(geometry_code->GetBufferPointer(), geometry_code->GetBufferSize(), nullptr, geometry.GetAddressOf());
    if (!lut00 && FAILED(device->CreatePixelShader(__0x61F067B4.data(), __0x61F067B4.size(), nullptr, lut00.GetAddressOf()))) {
      std::printf("lut00 (0x61F067B4): CreatePixelShader failed\n");
      std::exit(2);
    }
    D3D11_TEXTURE3D_DESC desc = {.Width = LUT_SIZE, .Height = LUT_SIZE, .Depth = LUT_SIZE, .MipLevels = 1,
                                 .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    device->CreateTexture3D(&desc, nullptr, target.GetAddressOf());
    const D3D11_RENDER_TARGET_VIEW_DESC view_desc = {.Format = desc.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE3D,
                                                     .Texture3D = {.MipSlice = 0, .FirstWSlice = 0, .WSize = LUT_SIZE}};
    device->CreateRenderTargetView(target.Get(), &view_desc, target_view.GetAddressOf());
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture3D(&desc, nullptr, staging.GetAddressOf());
  }
  auto cb0 = GameConstants();
  cb0[27][1] = inverse_gamma;
  const auto game_constants = Constants(cb0.data(), static_cast<UINT>(sizeof(cb0)));
  const auto injection = Constants(&si, static_cast<UINT>(sizeof(si)));
  const D3D11_VIEWPORT viewport = {.Width = LUT_SIZE, .Height = LUT_SIZE, .MaxDepth = 1.f};
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex.Get(), nullptr, 0);
  context->GSSetShader(geometry.Get(), nullptr, 0);
  context->PSSetShader(lut00.Get(), nullptr, 0);
  context->PSSetConstantBuffers(0, 1, game_constants.GetAddressOf());
  context->PSSetConstantBuffers(13, 1, injection.GetAddressOf());
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  context->DrawInstanced(3, LUT_SIZE, 0, 0);
  context->ClearState();
  context->CopyResource(staging.Get(), target.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<Float4> lut(static_cast<size_t>(LUT_SIZE) * LUT_SIZE * LUT_SIZE);
  for (UINT blue = 0; blue < LUT_SIZE; ++blue) {
    for (UINT green = 0; green < LUT_SIZE; ++green) {
      const auto* row = reinterpret_cast<const Float4*>(static_cast<const uint8_t*>(mapped.pData) + (blue * mapped.DepthPitch) + (green * mapped.RowPitch));
      std::copy(row, row + LUT_SIZE, lut.begin() + ((blue * LUT_SIZE + green) * LUT_SIZE));
    }
  }
  context->Unmap(staging.Get(), 0);
  return lut;
}

float Luminance(const Float3& c) { return 0.2126390059f * c[0] + 0.7151686788f * c[1] + 0.0721923154f * c[2]; }

Float3 Hue(float degrees, float saturation) {
  Float3 rgb;
  for (int i = 0; i < 3; ++i) {
    const float k = std::fmod(degrees / 60.f + (i == 0 ? 5.f : (i == 1 ? 3.f : 1.f)), 6.f);
    rgb[i] = 1.f - std::max(0.f, std::min({k, 4.f - k, 1.f}));
  }
  for (float& channel : rgb) channel = 1.f - saturation * (1.f - channel);
  return rgb;
}

// Each column's colour at one luminance a row: mid grey x 2^(FIRST_STOP + row / 4), linear BT.709 (the scene colour).
std::vector<Float3> Scene() {
  std::vector<Float3> columns = {{1.f, 1.f, 1.f}};
  for (int h = 0; h < 21; ++h) {
    for (const float s : {0.4f, 0.8f, 0.95f}) columns.push_back(Hue(h * 360.f / 21.f, s));
  }
  std::vector<Float3> scene(WIDTH * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float brightness = 0.18f * std::exp2(FIRST_STOP + 0.25f * y);
    for (UINT x = 0; x < WIDTH; ++x) {
      const float scale = brightness / Luminance(columns[x]);
      scene[y * WIDTH + x] = {columns[x][0] * scale, columns[x][1] * scale, columns[x][2] * scale};
    }
  }
  return scene;
}

// The scene through the LUT as tonemap.hlsli samples it (LinToLog, the half-texel scale and offset, trilinear) and
// outputs it (x 1.05, the SDR LUT clipped at 1), decoded as the 2.2 display shows it (Paper White 1).
std::vector<Float3> Picture(const std::vector<Float4>& lut, bool hdr, const std::vector<Float3>& scene) {
  std::vector<Float3> picture(scene.size());
  for (size_t pixel = 0; pixel < scene.size(); ++pixel) {
    std::array<float, 3> texel = {};
    for (int i = 0; i < 3; ++i) {
      const float log_coordinate = std::clamp((std::log2(scene[pixel][i] + 0.00266771927f) * 0.0714285746f) + 0.610726953f, 0.f, 1.f);
      texel[i] = log_coordinate * static_cast<float>(LUT_SIZE - 1);
    }
    std::array<UINT, 3> low = {};
    std::array<float, 3> weight = {};
    for (int i = 0; i < 3; ++i) {
      low[i] = std::min(static_cast<UINT>(texel[i]), LUT_SIZE - 2);
      weight[i] = texel[i] - static_cast<float>(low[i]);
    }
    Float3 sampled = {};
    for (UINT corner = 0; corner < 8; ++corner) {
      float corner_weight = 1.f;
      size_t index = 0;
      for (int i = 2; i >= 0; --i) {
        const UINT bit = (corner >> i) & 1u;
        corner_weight *= (bit != 0u) ? weight[i] : 1.f - weight[i];
        index = (index * LUT_SIZE) + low[i] + bit;
      }
      for (int c = 0; c < 3; ++c) sampled[c] += corner_weight * lut[index][c];
    }
    for (int c = 0; c < 3; ++c) {
      const float encoded = hdr ? (1.05f * sampled[c]) : std::clamp(1.05f * sampled[c], 0.f, 1.f);
      picture[pixel][c] = std::copysign(std::pow(std::abs(encoded), 2.2f), encoded);
    }
  }
  return picture;
}

// OkLab (Ottosson) from linear BT.709: {L, a, b}.
Float3 OkLab(const Float3& c) {
  const float l = 0.4122214708f * c[0] + 0.5363325363f * c[1] + 0.0514459929f * c[2];
  const float m = 0.2119034982f * c[0] + 0.6806995451f * c[1] + 0.1073969566f * c[2];
  const float s = 0.0883024619f * c[0] + 0.2817188376f * c[1] + 0.6299787005f * c[2];
  const float l3 = std::cbrt(l), m3 = std::cbrt(m), s3 = std::cbrt(s);
  return {0.2104542553f * l3 + 0.7936177850f * m3 - 0.0040720468f * s3, 1.9779984951f * l3 - 2.4285922050f * m3 + 0.4505937099f * s3,
          0.0259040371f * l3 + 0.7827717662f * m3 - 0.8086757660f * s3};
}

// The add-on's shader_injection at `hdr` (0 SDR, 1 UE Extended, 3 PsychoV35): Reset's values (addon.cpp
// ApplyResetPreset, psycho35::Defaults at Hue Clip 70), HDR10 output at `peak` / `paper_white` (UI = Paper White).
Injection Settings(float hdr, float peak = 1000.f, float paper_white = NITS) {
  Injection si = {};
  si.peak_white_nits = peak;
  si.diffuse_white_nits = paper_white;
  si.graphics_white_nits = paper_white;
  si.hdr = hdr;
  si.bloom = si.vignette = 1.f;
  si.exposure = si.highlights = si.shadows = si.contrast = si.saturation = si.highlight_saturation = si.roll_off = 1.f;
  si.godrays = si.volumetric_fog = 1.f;
  si.ext_exposure = si.ext_highlights = si.ext_shadows = si.ext_contrast = si.ext_saturation = si.ext_highlight_saturation = 1.f;
  si.film_grain = si.chromatic_aberration = 1.f;
  si.hue_clip = HUE_CLIP;
  si.v35_exposure = si.v35_highlights = si.v35_shadows = si.v35_contrast = 1.f;
  si.v35_highlight_contrast = si.v35_shadow_contrast = 1.f;
  si.v35_saturation = si.v35_highlight_saturation = si.v35_roll_off = si.v35_gamut_compression = 1.f;
  return si;
}

std::vector<Float3> Run(const Injection& si) {
  static const std::vector<Float3> scene = Scene();
  return Picture(DrawLut(si), si.hdr != 0.f, scene);
}

}  // namespace
