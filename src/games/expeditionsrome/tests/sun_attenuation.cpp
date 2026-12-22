/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The shadows the add-on writes into Unreal's light attenuation (sun_attenuation.hlsli: 0x7A1E0D45 the rays', ue_sss_apply
 * Bend's), on the graphics card, judged by the game's own sun light pass (0xC38C91CD from the shader dump): the light it
 * draws with the written B8G8R8A8 attenuation against the light it draws with a float attenuation that holds the wanted
 * surface and transmission shadows plainly (x = z' = the surface's, y the transmission's, no fade, no baked shadows). The
 * game's light constants go through 0x7A1E0D43 for the written one, as contact_shadows.hpp does (the fade taken out).
 * Wanted: the rays: min(the baked shadows where the game fades to them, the rays) x z on the surface and in the light
 * through leaves, the game's own transmission through the other materials; Bend: the game's shadows x Unreal's contact
 * shadow rule (surface s; transmission 0.5 + 0.5 s, hair s, eyes 1). Pixels: default lit, subsurface, two-sided foliage, hair
 * and eye, facing the sun and away from it; the fade 0, 0.09, 0.25, 0.64, 1 (across the zone).
 * Bar, set before the first run (the attenuation holds 8-bit square roots, two of them multiplied: at most 2 / 255 each):
 * every pixel's light within 0.02 of its material's brightest at every fade.
 * Controls, each must miss it by 0.1: the forms before (z x sqrt(min(1, rays / the game's)); z x sqrt(s)); inside the fade the
 * light constants as the game made them (the fade counted twice) and red and blue alone written.
 * And Unreal's capsule shadows (0.3 left of the light over every pixel; one value in all four channels, which of them its blend state
 * lets through no trace has shown), under the rays' shadows in the attenuation's x and y or in its z and w, against the rays
 * alone: in x and y the rays' write covers them on every surface and in leaves (within the bar), in z and w they darken a
 * second time (planted fault: 0.1 off or more). So left out is right in either place.
 * And the guides (0x7A1E0D44): sky and unlit 0.5 / 0 / 0 / 0; else the specular albedo is EnvBRDFApprox2 of F0 at N.V (the
 * DLSS-RR integration guide's appendix, written out here) within 2 / 255; control: the bare F0 misses it.
 * Built and run by test/tw_expeditions_unit/run.ps1 (after the expeditionsrome target); -Tests sun_attenuation.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <embed/shaders.h>

namespace {

using Microsoft::WRL::ComPtr;
using Float4 = std::array<float, 4>;
constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 48;
constexpr size_t PIXELS = static_cast<size_t>(WIDTH) * HEIGHT;
constexpr std::array<uint32_t, 5> MODELS = {1, 2, 6, 7, 9};  // default lit, subsurface, two-sided foliage, hair, eye
constexpr double BAR = 0.02;
constexpr double CONTROL = 0.1;

constexpr char VERTEX_SHADER[] = R"(
struct Output { float4 uv : TEXCOORD0; float3 screen_vector : TEXCOORD1; float4 position : SV_Position; };
Output main(uint id : SV_VertexID) {
  Output output;
  output.uv = float4((id << 1) & 2, id & 2, 0.f, 0.f);
  output.screen_vector = float3(0.2f * (output.uv.x - 0.5f), 0.2f * (output.uv.y - 0.5f), -1.f);
  output.position = float4((output.uv.xy * float2(2.f, -2.f)) + float2(-1.f, 1.f), 0.f, 1.f);
  return output;
})";

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<ID3D11VertexShader> vertex;

void Check(HRESULT result) {
  if (FAILED(result)) throw std::runtime_error("Direct3D failed: " + std::to_string(result));
}

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> source;
};

Target Texture(DXGI_FORMAT format, UINT texel_bytes, const void* texels, UINT bind) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind | D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels, .SysMemPitch = WIDTH * texel_bytes};
  Target result;
  Check(device->CreateTexture2D(&desc, texels != nullptr ? &initial : nullptr, result.texture.GetAddressOf()));
  Check(device->CreateShaderResourceView(result.texture.Get(), nullptr, result.source.GetAddressOf()));
  return result;
}

Target Floats(const std::vector<Float4>& texels) { return Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, texels.data(), 0); }

ComPtr<ID3D11Buffer> Constants(std::span<const Float4> rows) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(rows.size_bytes()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = rows.data()};
  ComPtr<ID3D11Buffer> buffer;
  Check(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()));
  return buffer;
}

template <typename Texel>
std::vector<Texel> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Check(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
  std::vector<Texel> texels;
  for (UINT y = 0; y < HEIGHT; ++y) {
    const auto* row = reinterpret_cast<const Texel*>(static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch));
    texels.insert(texels.end(), row, row + WIDTH);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

void Draw(ID3D11PixelShader* shader, std::span<ID3D11ShaderResourceView* const> views, std::span<ID3D11Buffer* const> constants,
          ID3D11Texture2D* target, ID3D11BlendState* blend) {
  ComPtr<ID3D11RenderTargetView> view;
  Check(device->CreateRenderTargetView(target, nullptr, view.GetAddressOf()));
  const D3D11_SAMPLER_DESC point_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                         .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                         .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> point;
  Check(device->CreateSamplerState(&point_desc, point.GetAddressOf()));
  std::array<ID3D11SamplerState*, 10> samplers = {};
  samplers.fill(point.Get());
  const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->OMSetBlendState(blend, nullptr, UINT_MAX);
  context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
}

struct Pixel {
  uint32_t model;
  bool away;                       // from the sun: the transmission alone
  std::array<uint8_t, 4> stored;   // the attenuation's x, y, z, w
  float baked;
  float shadow;                    // the rays' visibility or Bend's s
};

// A fixed spread: every model, both sides, shadows of 0, 1 and between.
Pixel PixelAt(size_t index) {
  uint32_t seed = static_cast<uint32_t>(index) * 2654435761u + 12345u;
  const auto next = [&] {
    seed = (seed ^ (seed >> 15u)) * 2246822519u;
    seed ^= seed >> 13u;
    const uint32_t value = seed % 6u;
    return (value == 0u) ? 0.f : ((value == 1u) ? 1.f : static_cast<float>((seed >> 8u) % 256u) / 255.f);
  };
  Pixel pixel = {.model = MODELS[index % MODELS.size()], .away = ((index / MODELS.size()) % 2u) != 0u};
  for (auto& channel : pixel.stored) channel = static_cast<uint8_t>(std::lround(next() * 255.f));
  pixel.baked = next();
  pixel.shadow = next();
  return pixel;
}

struct Shadows {
  double surface;
  double transmission;
};

double Square(double value) { return value * value; }

// The light shader's own reading of the attenuation (sun_attenuation.hlsli's header).
Shadows Game(const std::array<double, 4>& stored, double baked, double fade) {
  const double z = Square(stored[2]);
  return {.surface = std::lerp(Square(stored[0]), baked, fade) * z,
          .transmission = std::min(std::lerp(Square(stored[1]), baked, fade), Square(stored[3])) * z};
}

double EnvBrdf(double f0, double green, double linear_roughness, double n_dot_v) {
  const double a = Square(linear_roughness);
  const double c = std::abs(n_dot_v);
  const double bias = (0.99044 - (1.28514 * c) + (a * (1.29678 - (0.755907 * c))))
                      / ((1.0 + (2.92338 * c) + (59.4188 * c * c * c)) + (a * (20.3225 - (27.0302 * c) + (222.592 * c * c * c)))
                         + (a * a * a * (121.563 + (626.13 * c) + (316.627 * c * c * c))));
  const double scale = (0.0365463 + (3.32707 * c) + (a * (9.0632 - (9.04756 * c))))
                       / ((1.0 + (3.59685 * c * c) - (1.36772 * c * c * c)) + (a * (9.04401 - (16.3174 * c * c) + (9.22949 * c * c * c)))
                          + (a * a * a * (5.56589 + (19.7886 * c * c) - (20.2123 * c * c * c))));
  return std::clamp((f0 * std::max(scale, 0.0)) + std::max(bias * std::clamp(green * 50.0, 0.0, 1.0), 0.0), 0.0, 1.0);
}

void CheckGuides() {
  std::vector<Float4> a(PIXELS);
  std::vector<Float4> b(PIXELS);
  std::vector<Float4> c(PIXELS);
  for (size_t index = 0; index < PIXELS; ++index) {
    const float turn = 0.37f * static_cast<float>(index);
    const float tilt = 1.5f * static_cast<float>(index % 97u) / 96.f;
    // The view looks along world -x here (world_to_view below): the normals lean around +x.
    a[index] = {(std::cos(tilt) * 0.5f) + 0.5f, (std::sin(tilt) * std::cos(turn) * 0.5f) + 0.5f, (std::sin(tilt) * std::sin(turn) * 0.5f) + 0.5f, 0.f};
    b[index] = {static_cast<float>(index % 5u) / 4.f, static_cast<float>(index % 7u) / 6.f, static_cast<float>(index % 11u) / 10.f,
                (index % 13u == 0u) ? (16.f / 255.f) : (17.f / 255.f)};
    c[index] = {static_cast<float>(index % 3u) / 3.f, static_cast<float>(index % 17u) / 17.f, 0.8f, 0.f};
  }
  // World to view: view x = world y, view y = world z, view z = - world x (rows: a world axis' view direction); 90 degrees wide.
  const float aspect = static_cast<float>(WIDTH) / HEIGHT;
  std::array<Float4, 4> constants = {{{0.f, 0.f, -1.f, 0.f}, {1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {1.f, aspect, 0.f, 0.f}}};
  const std::array<UINT, 2> extent = {WIDTH, HEIGHT};
  std::memcpy(&constants[3][2], extent.data(), sizeof(extent));
  const auto buffer = Constants(constants);
  const std::array<Target, 3> inputs = {Floats(a), Floats(b), Floats(c)};
  const std::array<ID3D11ShaderResourceView*, 3> views = {inputs[0].source.Get(), inputs[1].source.Get(), inputs[2].source.Get()};
  const std::array<DXGI_FORMAT, 4> formats = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM};
  std::array<Target, 4> outputs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 4> writes;
  std::array<ID3D11UnorderedAccessView*, 4> pointers = {};
  for (size_t index = 0; index < outputs.size(); ++index) {
    outputs[index] = Texture(formats[index], 0, nullptr, D3D11_BIND_UNORDERED_ACCESS);
    Check(device->CreateUnorderedAccessView(outputs[index].texture.Get(), nullptr, writes[index].GetAddressOf()));
    pointers[index] = writes[index].Get();
  }
  ComPtr<ID3D11ComputeShader> guides;
  Check(device->CreateComputeShader(__0x7A1E0D44.data(), __0x7A1E0D44.size(), nullptr, guides.GetAddressOf()));
  context->CSSetShader(guides.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 3, views.data());
  context->CSSetUnorderedAccessViews(0, 4, pointers.data(), nullptr);
  context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
  context->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
  context->ClearState();
  const auto diffuse = Read<std::array<uint8_t, 4>>(outputs[0].texture.Get());
  const auto specular = Read<std::array<uint8_t, 4>>(outputs[1].texture.Get());
  const auto normals = Read<std::array<uint16_t, 4>>(outputs[2].texture.Get());
  const auto roughness = Read<uint8_t>(outputs[3].texture.Get());
  double error = 0.0;
  double bare = 0.0;
  bool sky = true;
  for (size_t index = 0; index < PIXELS; ++index) {
    if (index % 13u == 0u) {
      sky = sky && std::abs(diffuse[index][0] - 127.5) < 1.0 && specular[index][0] == 0 && normals[index] == std::array<uint16_t, 4>{} && roughness[index] == 0;
      continue;
    }
    const double x = ((((index % WIDTH) + 0.5) / WIDTH) * 2.0) - 1.0;
    const double y = 1.0 - ((((index / WIDTH) + 0.5) / HEIGHT) * 2.0);
    const std::array<double, 3> ray = {x, y / aspect, 1.0};  // view space
    const std::array<double, 3> normal = {(a[index][1] * 2.0) - 1.0, (a[index][2] * 2.0) - 1.0, -((a[index][0] * 2.0) - 1.0)};
    const double n_dot_v = std::clamp(-((normal[0] * ray[0]) + (normal[1] * ray[1]) + (normal[2] * ray[2]))
                                          / std::sqrt((ray[0] * ray[0]) + (ray[1] * ray[1]) + 1.0), 0.0, 1.0);
    std::array<double, 3> f0 = {};
    for (size_t channel = 0; channel < 3; ++channel) f0[channel] = std::lerp(0.08 * b[index][1], static_cast<double>(c[index][channel]), static_cast<double>(b[index][0]));
    for (size_t channel = 0; channel < 3; ++channel) {
      error = std::max(error, std::abs((specular[index][channel] / 255.0) - EnvBrdf(f0[channel], f0[1], b[index][2], n_dot_v)));
      bare = std::max(bare, std::abs((specular[index][channel] / 255.0) - f0[channel]));
    }
  }
  std::cout << "guides: specular albedo within " << error << " of EnvBRDFApprox2 (limit " << (2.0 / 255.0) << "); control, bare F0: " << bare
            << "; sky values " << (sky ? "right" : "WRONG") << "\n";
  if (!sky || !(error <= 2.0 / 255.0)) throw std::runtime_error("the guides are not the integration guide's");
  if (!(bare > CONTROL)) throw std::runtime_error("the bare F0 was not caught");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  try {
    if (argc < 2) throw std::runtime_error("the add-on's source folder as the first argument");
    const auto dump = std::filesystem::path(argv[1]) / "../../../bin/cmd_Decompiler-1.3.16/dump_shaders_Expeditions_rome/all_shaders_/0xC38C91CD.ps_5_0.cso";
    std::ifstream file(dump, std::ios::binary);
    if (!file) throw std::runtime_error("no " + dump.string());
    const std::vector<char> sun_light((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                            context.GetAddressOf()));
    ComPtr<ID3DBlob> vertex_code;
    Check(D3DCompile(VERTEX_SHADER, sizeof(VERTEX_SHADER) - 1, "sun_attenuation_vs", nullptr, nullptr, "main", "vs_5_0", 0, 0,
                     vertex_code.GetAddressOf(), nullptr));
    Check(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex.GetAddressOf()));
    ComPtr<ID3D11PixelShader> game;
    ComPtr<ID3D11PixelShader> rays;
    ComPtr<ID3D11PixelShader> bend;
    Check(device->CreatePixelShader(sun_light.data(), sun_light.size(), nullptr, game.GetAddressOf()));
    Check(device->CreatePixelShader(__0x7A1E0D45.data(), __0x7A1E0D45.size(), nullptr, rays.GetAddressOf()));
    Check(device->CreatePixelShader(__ue_sss_apply.data(), __ue_sss_apply.size(), nullptr, bend.GetAddressOf()));
    ComPtr<ID3D11ComputeShader> without_fade;
    Check(device->CreateComputeShader(__0x7A1E0D43.data(), __0x7A1E0D43.size(), nullptr, without_fade.GetAddressOf()));
    // As sun_light.hpp OpenAttenuation makes it; the control writes red and blue alone.
    D3D11_BLEND_DESC blend_desc = {};
    blend_desc.RenderTarget[0] = {.BlendEnable = FALSE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO, .BlendOp = D3D11_BLEND_OP_ADD,
                                  .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                  .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
    ComPtr<ID3D11BlendState> replace;
    Check(device->CreateBlendState(&blend_desc, replace.GetAddressOf()));
    blend_desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_BLUE;
    ComPtr<ID3D11BlendState> red_and_blue;
    Check(device->CreateBlendState(&blend_desc, red_and_blue.GetAddressOf()));

    std::vector<Pixel> pixels(PIXELS);
    std::vector<Float4> depth(PIXELS, Float4{0.5f, 0.f, 0.f, 0.f});
    std::vector<Float4> normal(PIXELS);
    std::vector<Float4> material(PIXELS);
    std::vector<Float4> base(PIXELS, Float4{0.6f, 0.6f, 0.6f, 1.f});
    std::vector<Float4> custom(PIXELS, Float4{0.7f, 0.7f, 0.7f, 0.2f});  // G-buffer D: the subsurface colour, thin (light passes from behind)
    std::vector<Float4> baked(PIXELS);
    std::vector<Float4> shadow(PIXELS);
    std::vector<std::array<uint8_t, 4>> stored(PIXELS);
    for (size_t index = 0; index < PIXELS; ++index) {
      const Pixel pixel = PixelAt(index);
      pixels[index] = pixel;
      normal[index] = {0.5f, 0.5f, (pixel.away ? 0.f : 1.f), 0.f};
      material[index] = {0.f, 0.f, 0.9f, static_cast<float>(pixel.model) / 255.f};
      baked[index] = {pixel.baked, 1.f, 1.f, 1.f};
      stored[index] = {pixel.stored[2], pixel.stored[1], pixel.stored[0], pixel.stored[3]};  // B, G, R, A
    }
    const std::vector<Float4> zeros(PIXELS, Float4{});
    const std::vector<Float4> ones(PIXELS, Float4{1.f, 1.f, 1.f, 1.f});
    const auto zero = Floats(zeros);
    const auto one = Floats(ones);
    const auto depths = Floats(depth);
    const auto normals = Floats(normal);
    const auto materials = Floats(material);
    const auto bases = Floats(base);
    const auto customs = Floats(custom);
    const auto baked_shadows = Floats(baked);

    // Bend's s and the hair's / eyes' own contact march: none (their march finds nothing at one depth, length 0).
    std::array<Float4, 183> view = {};
    view[61] = {0.f, 1000.f, 0.f, -1.f};  // every pixel 1001 units away
    view[127] = {static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 1.f / WIDTH, 1.f / HEIGHT};
    view[129] = {1.f, 1.f, 1.f, 1.f};
    view[130] = {0.f, 0.f, 0.f, 1.f};
    view[131] = {0.f, 0.f, 0.f, 1.f};
    view[3] = {0.f, 0.f, 0.f, 1.f};
    const auto view_buffer = Constants(view);
    const auto light_buffer = [](double fade_root, bool has_baked) {
      std::array<Float4, 9> light = {};
      if (has_baked) light[0] = {1.f, 0.f, 0.f, 0.f};
      light[1] = {0.f, static_cast<float>(fade_root), 0.f, 0.f};
      const uint32_t shadowed_bits = 1;
      std::memcpy(light[2].data(), &shadowed_bits, 4);
      light[4] = {1.f, 1.f, 1.f, 0.f};
      light[5] = {0.f, 0.f, 1.f, 0.f};  // toward the sun; SpecularScale 0
      return Constants(light);
    };
    // The light's constants for the draw after a write: contact_shadows.hpp's copy, contact shadows off.
    const auto fade_taken_out = [&](ID3D11Buffer* light) {
      const D3D11_BUFFER_DESC written_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                              .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
      const D3D11_BUFFER_DESC copy_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      D3D11_UNORDERED_ACCESS_VIEW_DESC write_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
      write_desc.Buffer = {.FirstElement = 0, .NumElements = 64, .Flags = D3D11_BUFFER_UAV_FLAG_RAW};
      ComPtr<ID3D11Buffer> buffer;
      ComPtr<ID3D11Buffer> copy;
      ComPtr<ID3D11UnorderedAccessView> write;
      Check(device->CreateBuffer(&written_desc, nullptr, buffer.GetAddressOf()));
      Check(device->CreateBuffer(&copy_desc, nullptr, copy.GetAddressOf()));
      Check(device->CreateUnorderedAccessView(buffer.Get(), &write_desc, write.GetAddressOf()));
      std::array<Float4, 1> settings = {};
      const uint32_t fade_written = 1;
      std::memcpy(&settings[0][1], &fade_written, 4);
      const auto settings_buffer = Constants(settings);
      const std::array<ID3D11Buffer*, 2> constants = {light, settings_buffer.Get()};
      context->CSSetShader(without_fade.Get(), nullptr, 0);
      context->CSSetConstantBuffers(0, 2, constants.data());
      context->CSSetUnorderedAccessViews(0, 1, write.GetAddressOf(), nullptr);
      context->Dispatch(1, 1, 1);
      context->ClearState();
      context->CopyResource(copy.Get(), buffer.Get());
      return copy;
    };
    // What GT-VBGI reads back after the draw (sun_light::ReadConstants): the copy, bound whole, still counts as a light's.
    {
      ComPtr<ID3D11DeviceContext1> context1;
      Check(context.As(&context1));
      const auto copy = fade_taken_out(light_buffer(0.5, true).Get());
      context->PSSetConstantBuffers(1, 1, copy.GetAddressOf());
      ComPtr<ID3D11Buffer> bound;
      UINT first = 0;
      UINT count = 0;
      context1->PSGetConstantBuffers1(1, 1, bound.GetAddressOf(), &first, &count);
      context->ClearState();
      if (bound != copy || first != 0 || count < 9) throw std::runtime_error("the light's copy reads back as " + std::to_string(count) + " constants");
    }
    // The game's light (red) with an attenuation.
    const auto lit = [&](ID3D11ShaderResourceView* attenuation, ID3D11Buffer* light) {
      const auto target = Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 0, nullptr, D3D11_BIND_RENDER_TARGET);
      const std::array<ID3D11ShaderResourceView*, 10> views = {zero.source.Get(), depths.source.Get(), normals.source.Get(), materials.source.Get(),
                                                               bases.source.Get(), customs.source.Get(), baked_shadows.source.Get(), one.source.Get(),
                                                               attenuation, zero.source.Get()};
      const std::array<ID3D11Buffer*, 2> constants = {view_buffer.Get(), light};
      Draw(game.Get(), views, constants, target.texture.Get(), nullptr);
      return Read<Float4>(target.texture.Get());
    };

    bool passed = true;
    for (const bool is_rays : {true, false}) {
      for (size_t index = 0; index < PIXELS; ++index) shadow[index] = {is_rays ? pixels[index].shadow : 1.f - pixels[index].shadow, 0.f, 0.f, 0.f};
      const auto shadows = Floats(shadow);
      for (const double fade_root : {0.0, 0.3, 0.5, 0.8, 1.0}) {
        const double fade = Square(fade_root);
        const auto light = light_buffer(fade_root, true);
        const auto light_without_fade = fade_taken_out(light.Get());
        const auto plain_light = light_buffer(0.0, false);
        const auto game_attenuation = Texture(DXGI_FORMAT_B8G8R8A8_UNORM, 4, stored.data(), 0);
        const auto written = Texture(DXGI_FORMAT_B8G8R8A8_UNORM, 4, stored.data(), D3D11_BIND_RENDER_TARGET);
        const std::array<ID3D11ShaderResourceView*, 5> views = {game_attenuation.source.Get(), depths.source.Get(), materials.source.Get(),
                                                                baked_shadows.source.Get(), shadows.source.Get()};
        const std::array<ID3D11Buffer*, 2> constants = {view_buffer.Get(), light.Get()};
        Draw(is_rays ? rays.Get() : bend.Get(), views, constants, written.texture.Get(), replace.Get());
        const auto half_written = Texture(DXGI_FORMAT_B8G8R8A8_UNORM, 4, stored.data(), D3D11_BIND_RENDER_TARGET);
        Draw(is_rays ? rays.Get() : bend.Get(), views, constants, half_written.texture.Get(), red_and_blue.Get());

        std::vector<Float4> wanted(PIXELS);
        std::vector<Float4> before(PIXELS);
        for (size_t index = 0; index < PIXELS; ++index) {
          const Pixel& pixel = pixels[index];
          std::array<double, 4> values = {};
          for (size_t channel = 0; channel < 4; ++channel) values[channel] = pixel.stored[channel] / 255.0;
          const double s = pixel.shadow;
          Shadows want = Game(values, pixel.baked, fade);
          std::array<double, 4> old = values;
          if (is_rays) {
            want.surface = std::min(std::lerp(1.0, static_cast<double>(pixel.baked), fade), s) * Square(values[2]);
            if (pixel.model == 6) want.transmission = want.surface;
            old[2] *= std::sqrt(std::min(1.0, s / std::max(std::lerp(Square(values[0]), static_cast<double>(pixel.baked), fade), 1e-4)));
          } else {
            want.surface *= s;
            want.transmission *= (pixel.model == 9) ? 1.0 : ((pixel.model == 7) ? s : 0.5 + (0.5 * s));
            old[2] *= std::sqrt(s);
          }
          const Shadows was = Game(old, pixel.baked, fade);
          wanted[index] = {static_cast<float>(std::sqrt(want.surface)), static_cast<float>(std::sqrt(want.transmission)), 1.f, 1.f};
          before[index] = {static_cast<float>(std::sqrt(was.surface)), static_cast<float>(std::sqrt(was.transmission)), 1.f, 1.f};
        }
        const auto actual_light = lit(written.source.Get(), light_without_fade.Get());
        const auto twice_light = lit(written.source.Get(), light.Get());
        const auto half_light = lit(half_written.source.Get(), light_without_fade.Get());
        const auto wanted_light = lit(Floats(wanted).source.Get(), plain_light.Get());
        const auto before_light = lit(Floats(before).source.Get(), plain_light.Get());
        double control = 0.0;
        double twice = 0.0;
        double half = 0.0;
        std::array<double, MODELS.size()> worst = {};
        std::array<double, MODELS.size()> largest = {};  // each model's own brightest light: the bars are shares of it
        std::array<bool, MODELS.size()> away_lit = {};
        for (size_t index = 0; index < PIXELS; ++index) {
          const size_t model = index % MODELS.size();
          if (!std::isfinite(actual_light[index][0]) || !std::isfinite(wanted_light[index][0])) throw std::runtime_error("light not finite");
          largest[model] = std::max<double>(largest[model], wanted_light[index][0]);
          away_lit[model] = away_lit[model] || (pixels[index].away && wanted_light[index][0] > 0.f);
        }
        if (!(largest[0] > 0.0) || !(largest[1] > 0.0) || !away_lit[1] || !away_lit[2]) throw std::runtime_error("the pattern needs surface and transmitted light");
        for (size_t index = 0; index < PIXELS; ++index) {
          const size_t model = index % MODELS.size();
          if (!(largest[model] > 0.0)) continue;
          const auto off = [&](const std::vector<Float4>& light_drawn) {
            return std::abs(static_cast<double>(light_drawn[index][0]) - wanted_light[index][0]) / largest[model];
          };
          worst[model] = std::max(worst[model], off(actual_light));
          control = std::max(control, off(before_light));
          twice = std::max(twice, off(twice_light));
          half = std::max(half, off(half_light));
        }
        const bool good = *std::ranges::max_element(worst) <= BAR && control > CONTROL && (fade == 0.0 || (twice > CONTROL && half > CONTROL));
        passed = passed && good;
        std::cout << (is_rays ? "rays" : "Bend") << ", fade " << fade << ": error " << worst[0] << " / " << worst[1] << " / " << worst[2] << " / "
                  << worst[3] << " / " << worst[4] << " (lit, subsurface, leaves, hair, eye; limit " << BAR << "); controls: the form before "
                  << control << ", the fade twice " << twice << ", red and blue alone " << half << (good ? "" : "  MISSED") << "\n";
      }
    }
    // The capsule shadows under the rays' (ray_tracing.hpp OnSunCapsules leaves them out).
    {
      for (size_t index = 0; index < PIXELS; ++index) shadow[index] = {pixels[index].shadow, 0.f, 0.f, 0.f};
      const auto shadows = Floats(shadow);
      const auto light = light_buffer(0.0, true);
      const auto light_without_fade = fade_taken_out(light.Get());
      const auto lit_through = [&](const std::vector<std::array<uint8_t, 4>>& attenuation) {
        const auto game_attenuation = Texture(DXGI_FORMAT_B8G8R8A8_UNORM, 4, attenuation.data(), 0);
        const auto written = Texture(DXGI_FORMAT_B8G8R8A8_UNORM, 4, attenuation.data(), D3D11_BIND_RENDER_TARGET);
        const std::array<ID3D11ShaderResourceView*, 5> views = {game_attenuation.source.Get(), depths.source.Get(), materials.source.Get(),
                                                                baked_shadows.source.Get(), shadows.source.Get()};
        const std::array<ID3D11Buffer*, 2> constants = {view_buffer.Get(), light.Get()};
        Draw(rays.Get(), views, constants, written.texture.Get(), replace.Get());
        return lit(written.source.Get(), light_without_fade.Get());
      };
      const auto alone = lit_through(stored);
      for (const bool per_object : {false, true}) {
        const std::array<size_t, 2> channels = (per_object ? std::array<size_t, 2>{0, 3} : std::array<size_t, 2>{2, 1});  // B, G, R, A: z and w, x and y
        auto capsules = stored;
        for (auto& texel : capsules) {
          for (const size_t channel : channels) texel[channel] = static_cast<uint8_t>(std::lround(texel[channel] * std::sqrt(0.3)));
        }
        const auto drawn = lit_through(capsules);
        std::array<double, MODELS.size()> largest = {};
        std::array<double, MODELS.size()> off = {};
        for (size_t index = 0; index < PIXELS; ++index) largest[index % MODELS.size()] = std::max<double>(largest[index % MODELS.size()], alone[index][0]);
        for (size_t index = 0; index < PIXELS; ++index) {
          const size_t model = index % MODELS.size();
          // The skin's light from behind keeps the game's y: its surface alone here.
          if (!(largest[model] > 0.0) || (!per_object && pixels[index].away && model != 2)) continue;
          off[model] = std::max(off[model], std::abs(static_cast<double>(drawn[index][0]) - alone[index][0]) / largest[model]);
        }
        const bool good = per_object ? (off[0] > CONTROL && off[2] > CONTROL) : (off[0] <= BAR && off[2] <= BAR);
        passed = passed && good;
        std::cout << "capsule shadows under the rays, in " << (per_object ? "z and w" : "x and y") << ": " << off[0] << " / " << off[1] << " / " << off[2] << " / "
                  << off[3] << " / " << off[4] << " off the rays alone (lit, subsurface, leaves, hair, eye)" << (good ? "" : "  MISSED") << "\n";
      }
    }
    CheckGuides();
    if (!passed) throw std::runtime_error("a bar is missed (above)");
    std::cout << "PASS sun_attenuation\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL sun_attenuation: " << error.what() << '\n';
    return 1;
  }
}
