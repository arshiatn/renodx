/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's static dither (twattila/output_dither.hlsli) where Attila's own shaders use it, on the graphics card.
// S: Clean Sky's sky draw (shaders/sky00) into R11G11B10_FLOAT, 64 colours over 20 powers of 2 on 256 x 256 pixels each: with the noise
// their mean is the colour's to 0.05 of the target's step, over all and for each colour more than 2 steps from a power of 2 (the step
// changes there: printed, no bar). Black stays black, and without the flag the shader's value is the cube's to the bit.
// Must fail: the half step left out (planted in the shader's text); the draw without the noise.
// O: the swap chain proxy's SDR output (swap_chain_proxy.hlsli), 64 colours on 256 x 256 pixels each: the 10-bit chain cut to a display's
// 8 bits keeps the signal's mean to 0.05 of a code, whether the display rounds or cuts; black and white stay exact; the float chain
// (linear light) holds the same signal; HDR10's and scRGB's pictures have the same bits with the flag and without. Must fail: no flag;
// the dither planted in HDR10's branch.
// tests.exe <repository>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "../tw_device.hpp"

#include "src/games/twattila/shared.h"

using Microsoft::WRL::ComPtr;

namespace {

using Color = std::array<float, 3>;

constexpr UINT SIDE = 256;
constexpr UINT INJECTION_SLOT = 13;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;

void Bar(bool good, const std::string& text) {
  std::printf("%s %s\n", (good ? "PASS" : "FAIL"), text.c_str());
  failures += (good ? 0 : 1);
}

std::string ReadText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// Each include from beside the file that names it (D3DCompile's own handler: from beside the first file alone).
class Includes : public ID3DInclude {
 public:
  explicit Includes(const std::filesystem::path& first) : first_(first.parent_path()) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    const std::filesystem::path path = ((parent == nullptr) ? first_ : folders_.at(parent)) / name;
    if (!std::filesystem::exists(path)) return E_FAIL;
    texts_.push_back(std::make_unique<std::string>(ReadText(path)));
    *data = texts_.back()->data();
    *bytes = static_cast<UINT>(texts_.back()->size());
    folders_[*data] = path.parent_path();
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) override { return S_OK; }

 private:
  std::filesystem::path first_;
  std::map<const void*, std::filesystem::path> folders_;
  std::vector<std::unique_ptr<std::string>> texts_;
};

// A shader file of the repository, with one text (once in it) planted in place of another.
ComPtr<ID3D11PixelShader> Compile(const std::string& path, const char* target, const std::string& from = "", const std::string& to = "",
                                  const std::string& first_line = "") {
  std::string text = first_line + ReadText(path);
  if (!from.empty()) {
    const size_t at = text.find(from);
    if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) {
      Bar(false, "the planted fault's place in " + path + " changed: " + from);
      return nullptr;
    }
    text.replace(at, from.size(), to);
  }
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  Includes includes(path);
  if (FAILED(D3DCompile(text.data(), text.size(), path.c_str(), nullptr, &includes, "main", target,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    Bar(false, path + ": " + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no such file"));
    return nullptr;
  }
  ComPtr<ID3D11PixelShader> shader;
  device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader);
  return shader;
}

ComPtr<ID3D11Buffer> Constants(const void* data, size_t bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>((bytes + 15) / 16 * 16), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<uint8_t> padded(desc.ByteWidth);
  std::memcpy(padded.data(), data, bytes);
  const D3D11_SUBRESOURCE_DATA content = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &content, &buffer);
  return buffer;
}

// The full screen's draw into a new target of `format`, its texels as they are stored (`Texel`: one texel's bytes).
template <typename Texel>
std::vector<Texel> Draw(ID3D11PixelShader* shader, ID3D11ShaderResourceView* view, const ShaderInjectData& injection, DXGI_FORMAT format) {
  D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                               .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  device->CreateTexture2D(&desc, nullptr, &target);
  device->CreateRenderTargetView(target.Get(), nullptr, &target_view);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> copy;
  device->CreateTexture2D(&desc, nullptr, &copy);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(SIDE), .Height = static_cast<float>(SIDE), .MaxDepth = 1.f};
  const ComPtr<ID3D11Buffer> buffer = Constants(&injection, sizeof(injection));
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetShaderResources(0, 1, &view);
  context->PSSetConstantBuffers(INJECTION_SLOT, 1, buffer.GetAddressOf());
  context->Draw(3, 0);
  context->CopyResource(copy.Get(), target.Get());
  std::vector<Texel> texels(size_t{SIDE} * SIDE);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    Bar(false, "the target was not read back");
    return texels;
  }
  for (UINT row = 0; row < SIDE; ++row) {
    std::memcpy(texels.data() + (size_t{row} * SIDE), static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), SIDE * sizeof(Texel));
  }
  context->Unmap(copy.Get(), 0);
  return texels;
}

constexpr std::array<int, 3> MANTISSA_BITS = {6, 6, 5};

// The target's step at `value` (Direct3D 11's 11-bit and 10-bit floats: 5 bits of exponent, denormals below 2^-14).
double StepAt(double value, size_t channel) {
  return std::ldexp(1.0, std::max(std::ilogb(value), -14) - MANTISSA_BITS[channel]);
}

double Decode(uint32_t texel, size_t channel) {
  const int bits = MANTISSA_BITS[channel];
  const uint32_t value = (texel >> (channel * 11)) & ((1u << (bits + 5)) - 1u);
  const uint32_t mantissa = value & ((1u << bits) - 1u);
  const int exponent = static_cast<int>(value >> bits);
  return ((exponent == 0) ? std::ldexp(mantissa, -14 - bits) : std::ldexp((1u << bits) + mantissa, exponent - 15 - bits));
}

struct Means {
  double all = 0.0;    // the mean's distance from the colour in steps, over every colour
  double worst = 0.0;  // the largest one's of a single colour's channel away from a power of 2
  double worst_at_power = 0.0;
};

Means SkyMeans(ID3D11PixelShader* shader, float dither) {
  std::mt19937 random(24);
  std::uniform_real_distribution<float> exponent(-16.f, 4.f);
  Means means;
  constexpr int COLORS = 64;
  for (int index = 0; index < COLORS; ++index) {
    const Color color = {std::exp2(exponent(random)), std::exp2(exponent(random)), std::exp2(exponent(random))};
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                       .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
    const std::array<float, 4> texel = {color[0], color[1], color[2], 1.f};
    std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {};
    faces.fill({.pSysMem = texel.data(), .SysMemPitch = sizeof(texel)});
    ComPtr<ID3D11Texture2D> cube;
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateTexture2D(&desc, faces.data(), &cube);
    device->CreateShaderResourceView(cube.Get(), nullptr, &view);
    ShaderInjectData injection = {};
    injection.sky_float_dither = dither;
    const std::vector<uint32_t> stored = Draw<uint32_t>(shader, view.Get(), injection, DXGI_FORMAT_R11G11B10_FLOAT);
    for (size_t channel = 0; channel < color.size(); ++channel) {
      const double step = StepAt(color[channel], channel);
      double sum = 0.0;
      for (const uint32_t value : stored) sum += (Decode(value, channel) - color[channel]) / step;
      const double mean = sum / static_cast<double>(stored.size());
      means.all += mean / (COLORS * 3.0);
      const double power = std::exp2(std::round(std::log2(color[channel])));
      double& worst = ((color[channel] > std::ldexp(1.0, -14) && std::abs(color[channel] - power) <= 2.0 * step) ? means.worst_at_power : means.worst);
      worst = std::max(worst, std::abs(mean));
    }
    if (index == 0 && dither == 0.f) {
      const auto exact = Draw<std::array<float, 4>>(shader, view.Get(), injection, DXGI_FORMAT_R32G32B32A32_FLOAT);
      Bar(std::ranges::all_of(exact, [&](const auto& value) { return value == texel; }), "S the flag off: the shader's value is the cube's");
    }
  }
  std::printf("  the mean's distance from the colour, in steps of the target: all %+.4f, worst colour %.4f, worst beside a power of 2 %.4f\n", means.all,
              means.worst, means.worst_at_power);
  return means;
}

bool Holds(const Means& means) { return std::abs(means.all) <= 0.05 && means.worst <= 0.05; }

void TestSky(const std::string& games) {
  const std::string path = games + "twattila/shaders/sky00_0xA5BA3E04.ps_4_0.hlsl";
  const ComPtr<ID3D11PixelShader> sky = Compile(path, "ps_4_0");
  const ComPtr<ID3D11PixelShader> without_half = Compile(path, "ps_4_0", "(0.5f + DitherTriangle(", "(DitherTriangle(");
  if (sky == nullptr || without_half == nullptr) return;
  Bar(Holds(SkyMeans(sky.Get(), 1.f)), "S the sky's dither: the target's mean is the colour");
  Bar(!Holds(SkyMeans(sky.Get(), 0.f)), "S must fail: without the noise");
  Bar(!Holds(SkyMeans(without_half.Get(), 1.f)), "S must fail: without the half step");
  // No view bound: the cube reads 0.
  ShaderInjectData injection = {};
  injection.sky_float_dither = 1.f;
  Bar(std::ranges::all_of(Draw<uint32_t>(sky.Get(), nullptr, injection, DXGI_FORMAT_R11G11B10_FLOAT), [](uint32_t value) { return value == 0; }),
      "S black stays black");
}

using Texel = std::array<float, 4>;

ComPtr<ID3D11ShaderResourceView> OneColor(const Texel& color) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA content = {.pSysMem = color.data(), .SysMemPitch = sizeof(color)};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateTexture2D(&desc, &content, &texture);
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

void TestOutput(const std::string& games) {
  const std::string path = games + "twattila/swap_chain_proxy.hlsli";
  const std::string shared = "#include \"./shared.h\"\n";
  const ComPtr<ID3D11PixelShader> output = Compile(path, "ps_5_0", "", "", shared);
  const ComPtr<ID3D11PixelShader> hdr_fault =
      Compile(path, "ps_5_0", "x = renodx::color::pq::EncodeSafe(x);",
              "x = renodx::color::pq::EncodeSafe(x); if (TW_SDR_DITHER != 0.f) x += OutputDither(uint2(vpos.xy), x) * (1.f / 255.f);", shared);
  if (output == nullptr || hdr_fault == nullptr) return;
  // `swap_chain_encoding`: 0 HDR10, 1 scRGB, 2 SDR. Gamma Correction on: the SDR signal is the frame's.
  const auto settings = [](float encoding, bool dither, bool linear = false) {
    ShaderInjectData injection = {};
    injection.peak_white_nits = 1000.f;
    injection.diffuse_white_nits = 203.f;
    injection.graphics_white_nits = 203.f;
    injection.gamma_correction = 1.f;
    injection.hdr = 3.f;
    injection.swap_chain_encoding = encoding;
    injection.sdr_linear_output = (linear ? 1.f : 0.f);
    injection.sdr_dither = (dither ? 1.f : 0.f);
    return injection;
  };
  std::mt19937 random(8);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  constexpr int COLORS = 64;
  std::array<double, 2> worst = {};  // by the flag, the display rounds
  double worst_cut = 0.0;            // dithered, the display cuts the two low bits
  bool linear_same = true;
  bool hdr_same = true;
  bool fault_same = true;
  for (int index = 0; index < COLORS; ++index) {
    const Texel color = {unit(random), unit(random), unit(random), 1.f};
    const auto view = OneColor(color);
    for (const bool dither : {false, true}) {
      const std::vector<uint32_t> chain = Draw<uint32_t>(output.Get(), view.Get(), settings(2.f, dither), DXGI_FORMAT_R10G10B10A2_UNORM);
      for (size_t channel = 0; channel < 3; ++channel) {
        double sum = 0.0;
        double sum_cut = 0.0;
        for (const uint32_t value : chain) {
          const uint32_t code = (value >> (channel * 10)) & 1023u;
          sum += std::floor((code / 1023.0 * 255.0) + 0.5);
          sum_cut += (code >> 2);
        }
        if (dither) worst_cut = std::max(worst_cut, std::abs((sum_cut / static_cast<double>(chain.size())) - (color[channel] * 255.0)));
        double& largest = worst[(dither ? 1 : 0)];
        largest = std::max(largest, std::abs((sum / static_cast<double>(chain.size())) - (color[channel] * 255.0)));
      }
    }
    const auto signal = Draw<Texel>(output.Get(), view.Get(), settings(2.f, true), DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto light = Draw<Texel>(output.Get(), view.Get(), settings(2.f, true, true), DXGI_FORMAT_R32G32B32A32_FLOAT);
    for (size_t texel = 0; texel < signal.size(); ++texel) {
      for (size_t channel = 0; channel < 3; ++channel) {
        const double linear = light[texel][channel];
        const double encoded = ((linear <= 0.0031308) ? (linear * 12.92) : ((1.055 * std::pow(linear, 1.0 / 2.4)) - 0.055));
        linear_same = linear_same && std::abs(encoded - signal[texel][channel]) < 2e-5;
      }
    }
    // Colours outside BT.709 too: the frame is signed there.
    const auto wide = OneColor({(color[0] * 2.2f) - 0.2f, (color[1] * 2.2f) - 0.2f, (color[2] * 2.2f) - 0.2f, 1.f});
    for (const float encoding : {0.f, 1.f}) {
      const auto picture = [&](ID3D11PixelShader* shader, bool dither) {
        return Draw<Texel>(shader, wide.Get(), settings(encoding, dither), DXGI_FORMAT_R32G32B32A32_FLOAT);
      };
      hdr_same = hdr_same && picture(output.Get(), false) == picture(output.Get(), true);
      fault_same = fault_same && picture(hdr_fault.Get(), false) == picture(hdr_fault.Get(), true);
    }
  }
  std::printf("  the 8-bit display's mean from the signal, worst colour, in codes: %.4f dithered, %.4f not\n", worst[1], worst[0]);
  std::printf("  the same where the display cuts: %.4f dithered\n", worst_cut);
  Bar(worst[1] <= 0.05, "O SDR on 8 bits: the mean is the signal");
  Bar(worst_cut <= 0.05, "O SDR on 8 bits, a display that cuts: the mean is the signal");
  Bar(worst[0] > 0.05, "O must fail: without the flag");
  Bar(linear_same, "O the float chain's linear light holds the same dithered signal");
  Bar(hdr_same, "O HDR10 and scRGB: the same bits with the flag and without");
  Bar(!fault_same, "O must fail: the dither in HDR10's branch");
  for (const float end : {0.f, 1.f}) {
    const auto exact = Draw<Texel>(output.Get(), OneColor({end, end, end, 1.f}).Get(), settings(2.f, true), DXGI_FORMAT_R32G32B32A32_FLOAT);
    Bar(std::ranges::all_of(exact, [end](const Texel& value) { return value == Texel{end, end, end, 1.f}; }),
        ((end == 0.f) ? "O black stays black" : "O white stays white"));
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <repository>\n");
    return 2;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    return 2;
  }
  constexpr char FULL_SCREEN[] = R"(
    void main(uint id : SV_VertexID, out float4 position : SV_Position, out float4 texcoord : TEXCOORD0) {
      const float2 uv = float2((id << 1) & 2, id & 2);
      position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
      texcoord = float4(uv, 1, 1);
    })";
  ComPtr<ID3DBlob> code;
  ComPtr<ID3D11VertexShader> full_screen;
  D3DCompile(FULL_SCREEN, sizeof(FULL_SCREEN) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr);
  device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &full_screen);
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  // No sampler bound: Direct3D's default one, linear and clamped.

  const std::string games = std::string(argv[1]) + "/src/games/";
  TestSky(games);
  TestOutput(games);
  std::printf("%s: %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), failures);
  return failures;
}
