/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Skin in the games' G-buffers, for tw_skin_guides and tw_skin_stencil: 8 x 8 surfaces, each its own; our guides' and Light Bounce
// shaders over them; and the game's own torch light on skin (its bytes from the dump, read only) as the judge of which channels
// skin's light comes from.

#pragma once

#include <d3d11.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "./tw_device.hpp"
#include "./tw_fxc_cache.hpp"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

namespace tw_skin {

using Microsoft::WRL::ComPtr;
using Texel = std::array<float, 4>;
using Picture = std::vector<Texel>;

constexpr UINT EDGE = 8;
constexpr size_t PIXELS = size_t{EDGE} * EDGE;
constexpr std::array<float, 3> CAMERA = {0.f, 2.f, 0.f};
constexpr float DEPTH = 0.5f;

inline ComPtr<ID3D11Device> device;
inline ComPtr<ID3D11DeviceContext> context;

inline void Need(bool condition, const std::string& what) {
  if (condition) return;
  std::printf("FAIL setup: %s\n", what.c_str());
  std::exit(1);
}

inline void MakeDevice() {
  const auto adapter = tw_test::Adapter();
  Need(adapter && SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "a D3D11 device");
}

inline std::string Bytes(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  Need(!bytes.empty(), path);
  return bytes;
}

// A planted fault: `text`, which must stand in the file exactly once, becomes `becomes`.
struct Fault {
  std::string text;
  std::string becomes;
};

inline ComPtr<ID3DBlob> Compile(std::string text, const std::string& path, const Fault& fault, const char* entry, const char* target) {
  if (!fault.text.empty()) {
    const size_t at = text.find(fault.text);
    Need(at != std::string::npos && text.find(fault.text, at + 1) == std::string::npos, "the planted fault's text once in " + path);
    text.replace(at, fault.text.size(), fault.becomes);
  }
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT compiled = tw_test::CompileKept(text.data(), text.size(), path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, entry, target,
                                                D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
  Need(SUCCEEDED(compiled), path + ": " + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not compiled"));
  return code;
}

// `path` with `defines` before it and `after` behind it.
inline ComPtr<ID3D11ComputeShader> Compute(const std::string& path, const Fault& fault = {}, const std::string& defines = "", const std::string& after = "",
                                           const char* entry = "main") {
  const auto code = Compile(defines + Bytes(path) + after, path, fault, entry, "cs_5_0");
  ComPtr<ID3D11ComputeShader> shader;
  Need(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)), path);
  return shader;
}

// The Light Bounce's diffuse colour (a light_bounce.hlsli's or its prepare's BounceDiffuseAlbedo) as a compute shader.
inline ComPtr<ID3D11ComputeShader> BounceColour(const std::string& path, const Fault& fault = {}) {
  return Compute(path, fault, "",
                 "\nRWTexture2D<float4> bounce_colour : register(u0);\n[numthreads(8, 8, 1)]\nvoid skin_bounce(uint3 id : SV_DispatchThreadID) {\n"
                 "  bounce_colour[id.xy] = float4(BounceDiffuseAlbedo(int2(id.xy)), 1.f);\n}\n",
                 "skin_bounce");
}

inline ComPtr<ID3D11ShaderResourceView> Input(const Picture& picture) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = EDGE, .Height = EDGE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = picture.data(), .SysMemPitch = EDGE * sizeof(Texel)};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  Need(picture.size() == PIXELS && SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture))
           && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)),
       "an input");
  return view;
}

inline ComPtr<ID3D11Buffer> Constants(const std::vector<Texel>& registers) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(registers.size() * sizeof(Texel)), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = registers.data()};
  ComPtr<ID3D11Buffer> buffer;
  Need(SUCCEEDED(device->CreateBuffer(&desc, &data, &buffer)), "constants");
  return buffer;
}

inline ComPtr<ID3D11Texture2D> Target(DXGI_FORMAT format, UINT bind) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = EDGE, .Height = EDGE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .BindFlags = bind};
  ComPtr<ID3D11Texture2D> texture;
  Need(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &texture)), "a target");
  return texture;
}

inline Picture Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Need(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "a texture to read back");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Need(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read back");
  Picture picture(PIXELS);
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    const auto* row = static_cast<const std::byte*>(mapped.pData) + (pixel / EDGE * mapped.RowPitch);
    const size_t column = pixel % EDGE;
    if (desc.Format == DXGI_FORMAT_R32G32B32A32_FLOAT) {
      picture[pixel] = reinterpret_cast<const Texel*>(row)[column];
    } else {
      const size_t channels = (desc.Format == DXGI_FORMAT_R16_UNORM) ? 1 : 4;
      for (size_t channel = 0; channel < channels; ++channel) {
        picture[pixel][channel] = static_cast<float>(reinterpret_cast<const uint16_t*>(row)[(column * channels) + channel]) / 65535.f;
      }
    }
  }
  context->Unmap(staging.Get(), 0);
  return picture;
}

struct Surfaces {
  Picture normal = Picture(PIXELS);
  Picture colour = Picture(PIXELS);
  Picture constants = Picture(PIXELS);  // channel 3
};

// A compute shader over `inputs` (slot, view); its outputs (slot, format) read back.
inline std::vector<Picture> Run(ID3D11ComputeShader* shader, const std::vector<std::pair<UINT, ID3D11ShaderResourceView*>>& inputs,
                                const std::vector<std::pair<UINT, DXGI_FORMAT>>& outputs, ID3D11Buffer* constants = nullptr) {
  context->ClearState();
  context->CSSetShader(shader, nullptr, 0);
  for (const auto& [slot, view] : inputs) context->CSSetShaderResources(slot, 1, &view);
  context->CSSetConstantBuffers(0, 1, &constants);
  std::vector<ComPtr<ID3D11Texture2D>> textures;
  for (const auto& [slot, format] : outputs) {
    textures.push_back(Target(format, D3D11_BIND_UNORDERED_ACCESS));
    ComPtr<ID3D11UnorderedAccessView> view;
    Need(SUCCEEDED(device->CreateUnorderedAccessView(textures.back().Get(), nullptr, &view)), "an output");
    constexpr Texel UNWRITTEN = {1.f, 1.f, 1.f, 1.f};
    context->ClearUnorderedAccessViewFloat(view.Get(), UNWRITTEN.data());
    context->CSSetUnorderedAccessViews(slot, 1, view.GetAddressOf(), nullptr);
  }
  context->Dispatch(1, 1, 1);
  context->ClearState();
  std::vector<Picture> pictures;
  for (const auto& texture : textures) pictures.push_back(Read(texture.Get()));
  return pictures;
}

// GuidesCamera (anti_aliasing.hpp): the inverse view projection the identity.
inline ComPtr<ID3D11Buffer> GuidesCamera() {
  return Constants({{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 0.f, 0.f, 1.f}, {CAMERA[0], CAMERA[1], CAMERA[2], 0.f},
                    {1.f / EDGE, 1.f / EDGE, 0.f, 0.f}, {}, {}});
}

// N.V of a pixel whose normal is straight up, as that camera sees it (the guides take the direction at depth 0.5).
inline double UprightCosine(size_t pixel) {
  const double x = ((static_cast<double>(pixel % EDGE) + 0.5) / EDGE * 2.) - 1.;
  const double y = 1. - ((static_cast<double>(pixel / EDGE) + 0.5) / EDGE * 2.);
  const std::array<double, 3> way = {CAMERA[0] - x, CAMERA[1] - y, CAMERA[2] - 0.5};
  return way[1] / std::sqrt((way[0] * way[0]) + (way[1] * way[1]) + (way[2] * way[2]));
}

// NVIDIA's EnvBRDFApprox2 for a grey F0 (DLSS-RR integration guide 310.9.16, appendix "Specular Albedo Calculation"), in doubles.
inline double EnvBrdf(double f0, double linear_roughness, double cosine) {
  const double alpha = linear_roughness * linear_roughness;
  const double cosine_2 = cosine * cosine;
  const double cosine_3 = cosine_2 * cosine;
  const double alpha_3 = alpha * alpha * alpha;
  const double bias = ((0.99044 - (1.28514 * cosine)) + (alpha * (1.29678 - (0.755907 * cosine))))
                      / ((1. + (2.92338 * cosine) + (59.4188 * cosine_3)) + (alpha * (20.3225 - (27.0302 * cosine) + (222.592 * cosine_3)))
                         + (alpha_3 * (121.563 + (626.13 * cosine) + (316.627 * cosine_3))));
  const double scale = ((0.0365463 + (3.32707 * cosine)) + (alpha * (9.0632 - (9.04756 * cosine))))
                       / ((1. + (3.59685 * cosine_2) - (1.36772 * cosine_3)) + (alpha * (9.04401 - (16.3174 * cosine_2) + (9.22949 * cosine_3)))
                          + (alpha_3 * (5.56589 + (19.7886 * cosine_2) - (20.2123 * cosine_3))));
  return std::fmin(std::fmax((f0 * std::fmax(scale, 0.)) + std::fmax(bias * std::fmin(f0 * 50., 1.), 0.), 0.), 1.);
}

inline bool Near(const Texel& texel, const std::array<double, 3>& value, double tolerance = 5e-5) {
  bool near_all = true;
  for (size_t channel = 0; channel < value.size(); ++channel) near_all = near_all && std::abs(texel[channel] - value[channel]) <= tolerance;
  return near_all;
}

// The game's torch on skin, as one of its deferred light draws adds it: `viewport_slot` the constant buffer whose first register is
// g_viewport_offset_scale (every other register of b1-b3 is 1); with `own_light` b2 holds the light itself.
struct Torch {
  std::string path;
  UINT viewport_slot = 2;
  bool own_light = false;
};

inline Picture TorchLight(const Torch& torch, const Surfaces& surfaces) {
  const std::string bytes = Bytes(torch.path);
  ComPtr<ID3D11PixelShader> shader;
  Need(SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &shader)), torch.path);
  static const ComPtr<ID3D11VertexShader> VERTICES = [] {
    const auto code = Compile(
        "struct Out { float4 place : SV_Position; float4 corner : TEXCOORD0; float4 colour : POSITION1; float4 light : POSITION2;\n"
        "  float4 more : POSITION3; float4 last : POSITION4; };\n"
        "Out main(uint id : SV_VertexID) {\n"
        "  Out o; const float2 corner = float2((id << 1) & 2, id & 2);\n"
        "  o.place = o.corner = float4(corner * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f);\n"
        "  o.colour = float4(900.f, 700.f, 500.f, 1.f); o.light = float4(0.3f, 1.8f, 0.4f, 10.f); o.more = o.last = 1.f; return o; }\n",
        "skin torch vertices", {}, "main", "vs_5_0");
    ComPtr<ID3D11VertexShader> made;
    Need(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &made)), "the torch's vertices");
    return made;
  }();
  const std::vector<Texel> ones(64, Texel{1.f, 1.f, 1.f, 1.f});
  std::vector<Texel> camera(64);
  camera[0] = {CAMERA[0], CAMERA[1], CAMERA[2], 0.f};
  for (size_t axis = 0; axis < 4; ++axis) camera[9 + axis][axis] = camera[21 + axis][axis] = 1.f;  // view_projection, inv_view_projection
  camera[27] = {float{EDGE}, float{EDGE}, 1.f / EDGE, 1.f / EDGE};
  std::array<std::vector<Texel>, 4> registers = {camera, ones, ones, ones};
  constexpr Texel WHOLE_VIEW = {0.f, 0.f, 1.f, 1.f};
  if (torch.own_light) {
    registers[2] = {{0.3f, 1.8f, 0.4f, 0.f}, {900.f, 700.f, 500.f, 10.f}, WHOLE_VIEW, {}};
  } else {
    registers[torch.viewport_slot][0] = WHOLE_VIEW;
  }
  const auto target = Target(DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> target_view;
  Need(SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, &target_view)), "the light's target");
  const D3D11_SAMPLER_DESC point = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                    .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  Need(SUCCEEDED(device->CreateSamplerState(&point, &sampler)), "a sampler");
  context->ClearState();
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(VERTICES.Get(), nullptr, 0);
  context->PSSetShader(shader.Get(), nullptr, 0);
  for (UINT slot = 0; slot < registers.size(); ++slot) {
    const auto buffer = Constants(registers[slot]);
    context->PSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
    context->PSSetSamplers(slot, 1, sampler.GetAddressOf());
  }
  const std::array<ComPtr<ID3D11ShaderResourceView>, 4> channels = {Input(surfaces.normal), Input(surfaces.colour), Input(surfaces.constants),
                                                                    Input(Picture(PIXELS, Texel{DEPTH, DEPTH, DEPTH, DEPTH}))};
  for (UINT slot = 0; slot < channels.size(); ++slot) context->PSSetShaderResources(slot, 1, channels[slot].GetAddressOf());
  constexpr D3D11_VIEWPORT VIEWPORT = {.Width = float{EDGE}, .Height = float{EDGE}, .MaxDepth = 1.f};
  context->RSSetViewports(1, &VIEWPORT);
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  constexpr Texel BLACK = {};
  context->ClearRenderTargetView(target_view.Get(), BLACK.data());
  context->Draw(3, 0);
  context->ClearState();
  return Read(target.Get());
}

// Every pixel lit, and every value a number.
inline bool Lit(const Picture& light) {
  bool lit = true;
  for (const Texel& texel : light) lit = lit && std::isfinite(texel[0] + texel[1] + texel[2]) && texel[0] > 0.f && texel[1] > 0.f && texel[2] > 0.f;
  return lit;
}

// The rows' verdict: a planted fault's row must be red.
inline bool failed = false;

inline void Row(const std::string& name, bool holds, bool planted = false) {
  failed |= holds == planted;
  std::printf("%s %s%s\n", holds != planted ? "PASS" : "FAIL", planted ? "planted fault caught: " : "", name.c_str());
}

}  // namespace tw_skin
