// Rome Remastered's Lens Flare slider (src/games/twromeremastered/shaders/lensflare00) against the game's shader (EE7CB359) on
// the graphics card, 3840 x 2160 into a 32-bit float target of a marker value, a flare sprite with a soft edge, the game's noise:
// 1. Slider 1 in every Rendering Mode, and any slider in SDR: the game's pixels, each value within 2.4e-4 (tw_vanilla_exact's).
// 2. Slider 0 in HDR: no pixel written. The dither is sized for 1 + the flare, so a flare of 0 left its grain (R9, 12-24).
//    CONTROL: slider 0.001 writes the game's pixels, and what it adds there is the dither alone.
// tests.exe <the game's 0xEE7CB359.ps_5_0.cso> <the add-on's 0xEE7CB359.cso>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twromeremastered/shared.h"
#undef SI
#undef HDR
#undef HDR_PEAK
#undef HDR_INTSCALING
#undef HDR_STOPS

using Microsoft::WRL::ComPtr;

#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr float MARKER = -7.f;
constexpr float TOLERANCE = 2.4e-4f;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static ComPtr<ID3D11PixelShader> ReadShader(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  ComPtr<ID3D11PixelShader> shader;
  REQUIRE(!bytes.empty() && SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, shader.GetAddressOf())));
  return shader;
}

static ComPtr<ID3D11ShaderResourceView> MakeTexture(uint32_t width, uint32_t height, DXGI_FORMAT format, const std::vector<float>& values) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data(), .SysMemPitch = static_cast<UINT>(values.size() / height * sizeof(float))};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf())));
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())));
  return view;
}

static ComPtr<ID3D11Buffer> MakeConstants(const void* values, size_t size) {
  std::vector<uint8_t> bytes((size + 15) & ~size_t{15});
  std::memcpy(bytes.data(), values, size);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf())));
  return buffer;
}

int main(int argc, char** argv) {
  REQUIRE(argc == 3);
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(),
                                      nullptr, context.GetAddressOf())));
  const ComPtr<ID3D11PixelShader> game = ReadShader(argv[1]);
  const ComPtr<ID3D11PixelShader> addon = ReadShader(argv[2]);

  constexpr std::string_view FULL_SCREEN =
      "void main(uint id : SV_VertexID, out float4 position : SV_POSITION0, out float2 uv : TEXCOORD0) {"
      "  uv = float2((id << 1) & 2, id & 2);"
      "  position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }";
  ComPtr<ID3DBlob> code;
  REQUIRE(SUCCEEDED(D3DCompile(FULL_SCREEN.data(), FULL_SCREEN.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, code.GetAddressOf(), nullptr)));
  ComPtr<ID3D11VertexShader> vertex_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf())));

  // The sprite: coloured, bright past 1, its alpha 0 at the edge (discarded there).
  constexpr uint32_t SPRITE = 256;
  std::vector<float> sprite;
  for (uint32_t y = 0; y < SPRITE; ++y) {
    for (uint32_t x = 0; x < SPRITE; ++x) {
      const float reach = 1.f - std::hypot(x / 127.5f - 1.f, y / 127.5f - 1.f);
      sprite.insert(sprite.end(), {3.f * x / SPRITE, 1.5f * y / SPRITE, 0.4f, std::clamp(reach, 0.f, 1.f)});
    }
  }
  std::mt19937 random(20261224);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  std::vector<float> noise(64 * 64);
  for (float& value : noise) value = uniform(random);
  const std::array<ComPtr<ID3D11ShaderResourceView>, 2> textures = {MakeTexture(SPRITE, SPRITE, DXGI_FORMAT_R32G32B32A32_FLOAT, sprite),
                                                                    MakeTexture(64, 64, DXGI_FORMAT_R32_FLOAT, noise)};
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
  std::array<float, 20> flare_constants = {};
  flare_constants[16] = 1.f;    // cb7[4].x: the alpha's scale
  flare_constants[17] = 0.05f;  // .y: discarded at or below
  const ComPtr<ID3D11Buffer> cb7 = MakeConstants(flare_constants.data(), sizeof(flare_constants));

  D3D11_TEXTURE2D_DESC target_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                      .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, target.GetAddressOf())));
  ComPtr<ID3D11RenderTargetView> target_view;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf())));
  target_desc.Usage = D3D11_USAGE_STAGING;
  target_desc.BindFlags = 0;
  target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&target_desc, nullptr, staging.GetAddressOf())));

  const auto draw = [&](ID3D11PixelShader* shader, float hdr, float slider) {
    ShaderInjectData injection = {};
    injection.hdr = hdr;
    injection.peak_white_nits = 1000.f;
    injection.diffuse_white_nits = 203.f;
    injection.graphics_white_nits = 203.f;
    injection.lensflare = slider;
    const ComPtr<ID3D11Buffer> si = MakeConstants(&injection, sizeof(injection));
    constexpr std::array<float, 4> CLEAR = {MARKER, MARKER, MARKER, MARKER};
    context->ClearRenderTargetView(target_view.Get(), CLEAR.data());
    context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->PSSetShaderResources(0, static_cast<UINT>(textures.size()), textures[0].GetAddressOf());
    context->PSSetSamplers(0, 1, sampler.GetAddressOf());
    context->PSSetConstantBuffers(7, 1, cb7.GetAddressOf());
    context->PSSetConstantBuffers(13, 1, si.GetAddressOf());
    context->Draw(3, 0);
    context->CopyResource(staging.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    std::vector<float> values(size_t{WIDTH} * HEIGHT * 4);
    for (uint32_t row = 0; row < HEIGHT; ++row) {
      std::memcpy(&values[size_t{row} * WIDTH * 4], static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch, WIDTH * 16);
    }
    context->Unmap(staging.Get(), 0);
    return values;
  };
  // Alpha is never negative: the marker there is a pixel without a draw.
  const auto written = [](const std::vector<float>& values) {
    size_t count = 0;
    for (size_t at = 3; at < values.size(); at += 4) count += (values[at] != MARKER ? 1 : 0);
    return count;
  };

  const std::vector<float> stock = draw(game.Get(), 0.f, 1.f);
  const size_t flare_pixels = written(stock);
  REQUIRE(flare_pixels > size_t{WIDTH} * HEIGHT / 4 && flare_pixels < size_t{WIDTH} * HEIGHT);
  // 1.
  constexpr std::array<std::array<float, 2>, 7> MODES_AND_SLIDERS = {{{0.f, 1.f}, {0.f, 0.f}, {0.f, 0.5f}, {1.f, 1.f}, {2.f, 1.f}, {3.f, 1.f}, {4.f, 1.f}}};
  for (const auto& [hdr, slider] : MODES_AND_SLIDERS) {
    const std::vector<float> ours = draw(addon.Get(), hdr, slider);
    float worst = 0.f;
    for (size_t at = 0; at < ours.size(); ++at) worst = std::max(worst, std::abs(ours[at] - stock[at]));
    std::printf("1. mode %.0f, slider %.1f: %zu pixels, the worst value %.2g off the game's\n", hdr, slider, written(ours), worst);
    REQUIRE(written(ours) == flare_pixels && worst <= TOLERANCE);
  }
  // 2.
  const std::vector<float> off = draw(addon.Get(), 4.f, 0.f);
  const std::vector<float> nearly_off = draw(addon.Get(), 4.f, 0.001f);
  float grain = 0.f;
  for (size_t at = 0; at < nearly_off.size(); at += 4) {
    if (nearly_off[at + 3] != MARKER) grain = std::max(grain, std::abs(nearly_off[at]));
  }
  std::printf("2. slider 0: %zu pixels written; CONTROL slider 0.001: %zu, up to %.4f in red\n", written(off), written(nearly_off), grain);
  REQUIRE(written(nearly_off) == flare_pixels && grain > 0.01f);
  REQUIRE(written(off) == 0);
  std::printf("PASS\n");
  return 0;
}
