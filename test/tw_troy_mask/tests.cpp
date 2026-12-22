// Troy's tone mapper in HDR and what comes back out of it, on the GPU at 3840 x 2160 (test/tw_tiles.hpp): the add-on's built
// t00 (0C12E608) on a chart of grey and 63 colours, 16 stops, at three burns, both Highlight Expansion settings.
// 1. HDR (Extended) (tone_curve.hlsli TroyExtendedInput): up to its white point Rendering Mode SDR's picture (within 1e-5);
//    above it brighter than SDR, and brighter with every row.
// 2. The god rays' and the glow's mask (display_mask.hlsli TroyDisplayMask, drawn from t00's frame): Rendering Mode SDR
//    the game's 1 - dot(frame, weights) (1e-6), the HDR modes SDR's mask: Extended within 1 / 255, PsychoV30 / V31 / V35
//    within 5e-4 (V35 without Hue Clip Emulation; with it reported: its hue stays in the frame, display_mask.hlsli).
//    CONTROLs: the game's formula on the HDR frame (the mask before) and the tone mapper's constants not bound (burn 0) are off.
// tests <t00 cso> <repository root>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_tiles.hpp"
#include "src/games/twtroy/shared.h"

using Microsoft::WRL::ComPtr;
using Float4 = std::array<float, 4>;

constexpr UINT WIDTH = 64;    // grey, then 21 hues x 3 saturations
constexpr UINT HEIGHT = 128;  // an eighth of a stop a row

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static ComPtr<ID3D11VertexShader> screen_triangle;
static int failures = 0;

static void Check(bool ok, const char* what, float value, float bar) {
  std::printf("  %s %s: %.3g (bar %.3g)\n", ok ? "ok  " : "FAIL", what, value, bar);
  if (!ok) {
    ++failures;
  }
}

static ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  std::vector<uint8_t> registers(((bytes + 15) / 16) * 16);
  std::memcpy(registers.data(), data, bytes);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(registers.size()), .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = registers.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, buffer.GetAddressOf());
  return buffer;
}

static std::vector<Float4> Draw(ID3D11PixelShader* shader, ID3D11ShaderResourceView* input,
                                const std::vector<std::pair<UINT, ID3D11Buffer*>>& constants, const tw_test::ScreenTarget& target) {
  const D3D11_VIEWPORT viewport = {.Width = tw_test::SCREEN_WIDTH, .Height = tw_test::SCREEN_HEIGHT, .MaxDepth = 1.f};
  static ComPtr<ID3D11SamplerState> point;
  if (point == nullptr) {
    const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .MaxLOD = D3D11_FLOAT32_MAX};
    device->CreateSamplerState(&desc, point.GetAddressOf());
  }
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(screen_triangle.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetShaderResources(0, 1, &input);
  context->PSSetSamplers(0, 1, point.GetAddressOf());
  for (const auto& [slot, buffer] : constants) context->PSSetConstantBuffers(slot, 1, &buffer);
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, target.target.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  auto tile = tw_test::ReadFirstTile(device.Get(), context.Get(), target, WIDTH, HEIGHT);
  if (tile.check.mismatches != 0) {
    ++failures;
  }
  return std::move(tile.texels);
}

static float Peak(const Float4& c) { return std::max({c[0], c[1], c[2]}); }
static float GameMask(const Float4& c) { return std::clamp(1.f - ((c[0] * 0.33f) + (c[1] * 0.56f) + (c[2] * 0.11f)), 0.f, 1.f); }

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("tests <t00 cso> <repository root>\n");
    return 2;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                               device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    return 2;
  }
  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<char> t00((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  ComPtr<ID3D11PixelShader> tone_mapper;
  if (t00.empty() || FAILED(device->CreatePixelShader(t00.data(), t00.size(), nullptr, tone_mapper.GetAddressOf()))) {
    std::printf("no t00 at %s\n", argv[1]);
    return 2;
  }
  const auto compile = [](const std::string& source, const std::string& name, const char* target) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(source.data(), source.size(), name.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", target,
                          D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
      std::printf("%s: %s\n", name.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no code");
      std::exit(2);
    }
    return code;
  };
  const std::string root = argv[2];
  const auto vertex = compile("float4 main(uint id : SV_VertexID) : SV_Position { const float2 uv = float2((id << 1) & 2, id & 2);"
                              " return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }", "triangle", "vs_5_0");
  device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, screen_triangle.GetAddressOf());
  const auto pixel = compile("#include \"display_mask.hlsli\"\n"
                             "Texture2D<float4> frame : register(t0);\n"
                             "float4 main(float4 position : SV_Position) : SV_Target {"
                             " return float4(TroyDisplayMask(frame.Load(int3(position.xy, 0)).xyz).xxx, 1.f); }",
                             root + "\\src\\games\\twtroy\\mask_test.hlsl", "ps_5_0");
  ComPtr<ID3D11PixelShader> mask_shader;
  device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, mask_shader.GetAddressOf());

  // The scene: each column's colour, its brightest channel 2^-8 .. 2^8 (exposed: x 0.25, brightness 1 and exposure 2).
  std::vector<Float4> chart(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      Float4& texel = chart[(size_t{y} * WIDTH) + x];
      texel = {1.f, 1.f, 1.f, 1.f};
      if (x > 0) {
        const float hue = static_cast<float>((x - 1) / 3) * 6.f / 21.f;
        constexpr std::array<float, 3> SATURATIONS = {0.4f, 0.8f, 0.95f};
        for (int c = 0; c < 3; ++c) {
          constexpr std::array<float, 3> OFFSETS = {5.f, 3.f, 1.f};
          const float k = std::fmod(hue + OFFSETS[c], 6.f);
          texel[c] = 1.f - (SATURATIONS[(x - 1) % 3] * std::max(0.f, std::min({k, 4.f - k, 1.f})));
        }
      }
      const float scale = std::exp2(-8.f + (0.125f * static_cast<float>(y))) / Peak(texel);
      for (int c = 0; c < 3; ++c) texel[c] *= scale;
    }
  }
  const std::vector<Float4> screen = tw_test::Tiled(chart, WIDTH, HEIGHT);
  const D3D11_TEXTURE2D_DESC desc = {.Width = tw_test::SCREEN_WIDTH, .Height = tw_test::SCREEN_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = screen.data(), .SysMemPitch = tw_test::SCREEN_WIDTH * 16};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> scene;
  device->CreateTexture2D(&desc, &initial, texture.GetAddressOf());
  device->CreateShaderResourceView(texture.Get(), nullptr, scene.GetAddressOf());

  std::array<float, 53 * 4> camera_values = {};
  for (const UINT c : {27u, 29u, 31u}) {
    camera_values[(c * 4) + 0] = tw_test::SCREEN_WIDTH;
    camera_values[(c * 4) + 1] = tw_test::SCREEN_HEIGHT;
    camera_values[(c * 4) + 2] = 1.f / tw_test::SCREEN_WIDTH;
    camera_values[(c * 4) + 3] = 1.f / tw_test::SCREEN_HEIGHT;
  }
  const auto camera = Constants(camera_values.data(), sizeof(camera_values));
  auto frame = tw_test::MakeScreenTarget(device.Get());
  frame.read_by_next_draw = true;
  const auto mask_target = tw_test::MakeScreenTarget(device.Get());

  for (const float burn : {0.f, 0.2f, 1.f}) {
    const std::array<float, 4> tone_mapping_values = {1.f, burn, 0.f, 0.5f};
    const auto tone_mapping = Constants(tone_mapping_values.data(), sizeof(tone_mapping_values));
    std::vector<Float4> sdr;
    const auto run = [&](float mode, float expansion, float hue_clip, bool bound, std::vector<Float4>* picture) {
      ShaderInjectData si = {};
      si.peak_white_nits = 1000.f;
      si.diffuse_white_nits = si.graphics_white_nits = 203.f;
      si.gamma_correction = 1.f;
      si.hdr = mode;
      si.highlight_expansion = expansion;
      si.hue_clip = hue_clip;
      const auto injection = Constants(&si, sizeof(si));
      *picture = Draw(tone_mapper.Get(), scene.Get(), {{0, camera.Get()}, {1, tone_mapping.Get()}, {13, injection.Get()}}, frame);
      auto mask = Draw(mask_shader.Get(), frame.view.Get(), {{11, bound ? tone_mapping.Get() : nullptr}, {13, injection.Get()}}, mask_target);
      tw_test::ClearToNaN(context.Get(), frame);
      return mask;
    };
    const auto off = [&](const std::vector<Float4>& mask) {
      float worst = 0.f;
      for (size_t i = 0; i < mask.size(); ++i) {
        const float difference = std::abs(mask[i][0] - GameMask(sdr[i]));
        worst = std::isnan(difference) ? 1e9f : std::max(worst, difference);
      }
      return worst;
    };
    std::printf("burn %.1f\n", burn);
    const auto sdr_mask = run(0.f, 0.f, 0.f, true, &sdr);
    Check(off(sdr_mask) <= 1e-6f, "SDR: the game's mask", off(sdr_mask), 1e-6f);

    const float lift = 0.25f * burn;
    for (const float expansion : {0.f, 1.f}) {
      std::printf(" HDR (Extended), Highlight Expansion %s\n", (expansion != 0.f) ? "on" : "off");
      std::vector<Float4> picture;
      const auto mask = run(1.f, expansion, 0.f, true, &picture);
      const float white = (7.2416574f - lift) * ((expansion != 0.f) ? std::exp2(-3.5f) : 1.f);
      float below = 0.f;
      float least_gain = 1e9f;
      float least_step = 1e9f;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const size_t i = (size_t{y} * WIDTH) + x;
          if (Peak(chart[i]) * 0.25f <= white * 0.99999f) {
            for (int c = 0; c < 3; ++c) below = std::max(below, std::abs(picture[i][c] - sdr[i][c]));
          } else {
            least_gain = std::min(least_gain, Peak(picture[i]) - Peak(sdr[i]));
          }
          if (y > 0) {
            least_step = std::min(least_step, Peak(picture[i]) / Peak(picture[i - WIDTH]));
          }
        }
      }
      Check(below <= 1e-5f, "below its white the SDR picture", below, 1e-5f);
      Check(least_gain >= 0.f, "above it at least SDR's brightness", least_gain, 0.f);
      Check(least_step > 1.f, "brighter with every row (least ratio)", least_step, 1.f);
      Check(off(mask) <= 1.f / 255.f, "the mask is SDR's", off(mask), 1.f / 255.f);
      float before = 0.f;
      for (size_t i = 0; i < picture.size(); ++i) before = std::max(before, std::abs(GameMask(picture[i]) - GameMask(sdr[i])));
      std::printf("  info the mask before: %.3g off\n", before);
    }
    for (const float mode : {2.f, 3.f, 4.f}) {
      std::vector<Float4> picture;
      const auto mask = run(mode, 0.f, 0.f, true, &picture);
      std::printf(" Rendering Mode %.0f\n", mode);
      Check(off(mask) <= 5e-4f, "the mask is SDR's", off(mask), 5e-4f);
      float before = 0.f;
      for (size_t i = 0; i < picture.size(); ++i) before = std::max(before, std::abs(GameMask(picture[i]) - GameMask(sdr[i])));
      Check(before > 0.05f, "CONTROL the mask before is off", before, 0.05f);
      if (burn != 0.f) {
        const float unbound = off(run(mode, 0.f, 0.f, false, &picture));
        Check(unbound > 1.f / 255.f, "CONTROL without the constants it is off", unbound, 1.f / 255.f);
      }
    }
    std::vector<Float4> picture;
    std::printf("  info PsychoV35 with Hue Clip Emulation 70: %.3g off\n", off(run(4.f, 0.f, 0.7f, true, &picture)));
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return failures == 0 ? 0 : 1;
}
