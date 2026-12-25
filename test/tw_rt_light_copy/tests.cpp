/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * rt_light_copy on the GPU (R-1808): Warhammer III's, Pharaoh's and Troy's copy of the reflection pass's RGBA16F
 * light into the helper's R11G11B10F rt_light (twattila/rt_light_copy.cs_5_0.hlsl, compiled by run.ps1 with the build's
 * flags), dispatched as rt_core.hpp Reflections does (t0 the light, u0 the copy, b0 traced_size, 8 x 8 groups), on one
 * 3840 x 2160 light whose channels walk every finite non-negative half (0x0000 - 0x7BFF; G and B offset by 7 and 13),
 * a few pixels replaced by inf, NaN, -1 and -0. The bars are run.ps1's header (set before any data):
 *  B0 every stored channel = the input rounded to the nearest step of the float11 / float10 grid, halves up, at most
 *     64512 (NVIDIA's packer, stored_float.hlsli NearestR11G11B10), 0 off;
 *  B1 the mean relative error over the inputs in the formats' normal range is within 1e-4 per channel of what the halves
 *     alone give (TIES_UP). CONTROL (12-11,
 *     review rv1808o / rv1808s): the stored values lie above the plain store's (toward zero's) model by more than 0.002
 *     mean relative on every channel, so a truncating shader fails it. POWER (a CPU-model check, not a control): that
 *     model's own mean relative error is below -0.002 on every channel, so B1's bar would catch it;
 *  B2 inf stores 64512, NaN / -1 / -0 store 0;
 *  B3 A == A2: a second dispatch stores the same bytes.
 * Argument: the cso. Exit 0 only with all of them; run.ps1 runs the mutant (the plain store) and needs it to fail.
 * On the GPU (tw_device.hpp).
 */

#include <windows.h>
#include <d3d11.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_device.hpp"

namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr uint32_t FINITE_HALVES = 0x7C00;  // 0x0000 - 0x7BFF
constexpr std::array<uint32_t, 3> OFFSETS = {0, 7, 13};
constexpr std::array<int, 3> FRACTION_BITS = {6, 6, 5};  // D3D11.3 3.1.6
constexpr double LARGEST = 64512.0;
// 1 input in 2^(10 - fraction bits) lies in the middle of a step and goes up by half of one; a step over its value is
// 2^-(fraction bits) x ln 2 on the mean: the same product for both formats.
const double TIES_UP = std::ldexp(std::log(2.0), -11);
// inf, NaN, -1, -0 (the last row's last 4 pixels)
constexpr std::array<uint16_t, 4> SPECIALS = {0x7C00, 0x7E00, 0xBC00, 0x8000};

// A value of the float11 / float10 field (5-bit exponent, bias 15; D3D11.3 3.1.6).
double Decode(uint32_t bits, int fraction_bits) {
  const uint32_t exponent = bits >> fraction_bits;
  const double fraction =
      static_cast<double>(bits & ((1u << fraction_bits) - 1u)) / static_cast<double>(1u << fraction_bits);
  if (exponent == 31) return (fraction == 0.0) ? INFINITY : NAN;
  if (exponent == 0) return std::ldexp(fraction, -14);
  return std::ldexp(1.0 + fraction, static_cast<int>(exponent) - 15);
}

// A non-negative finite value on the float11 / float10 grid: to the nearest step, halves up, or toward zero.
double Grid(double value, int fraction_bits, bool nearest) {
  if (value == 0.0) return 0.0;
  const double step = std::ldexp(1.0, std::max(static_cast<int>(std::floor(std::log2(value))), -14) - fraction_bits);
  const double on_grid = std::floor(value / step + (nearest ? 0.5 : 0.0)) * step;
  return std::min(on_grid, LARGEST);
}

int failures = 0;

#define CHECK(condition, ...)            \
  do {                                   \
    if (!(condition)) {                  \
      std::printf("FAIL: " __VA_ARGS__); \
      std::printf("\n");                 \
      ++failures;                        \
    }                                    \
  } while (false)

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: rt_light_copy_gpu.exe <rt_light_copy.cso>\n");
    return 2;
  }
  try {
    const auto must = [](HRESULT result, const char* what) {
      if (FAILED(result)) throw std::runtime_error(std::string(what) + " failed: " + std::to_string(result));
    };
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    must(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                           device.GetAddressOf(), nullptr, context.GetAddressOf()),
         "D3D11CreateDevice");
    std::ifstream file(argv[1], std::ios::binary);
    if (!file) throw std::runtime_error(std::string("no ") + argv[1]);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    ComPtr<ID3D11ComputeShader> shader;
    must(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "CreateComputeShader");

    const size_t pixels = static_cast<size_t>(WIDTH) * HEIGHT;
    std::vector<uint16_t> light(pixels * 4);
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      for (size_t channel = 0; channel < 3; ++channel) {
        light[pixel * 4 + channel] = static_cast<uint16_t>((pixel + OFFSETS[channel]) % FINITE_HALVES);
      }
      light[pixel * 4 + 3] = 0x3C00;
    }
    for (size_t special = 0; special < SPECIALS.size(); ++special) {
      const size_t pixel = pixels - SPECIALS.size() + special;
      for (size_t channel = 0; channel < 3; ++channel) light[pixel * 4 + channel] = SPECIALS[special];
    }

    const D3D11_TEXTURE2D_DESC light_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                             .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1},
                                             .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA light_data = {.pSysMem = light.data(), .SysMemPitch = WIDTH * 8};
    ComPtr<ID3D11Texture2D> light_texture;
    must(device->CreateTexture2D(&light_desc, &light_data, light_texture.GetAddressOf()), "CreateTexture2D light");
    ComPtr<ID3D11ShaderResourceView> light_srv;
    must(device->CreateShaderResourceView(light_texture.Get(), nullptr, light_srv.GetAddressOf()),
         "CreateShaderResourceView");
    // rt_light (dlaa_bridge.hpp): R11G11B10F with a typed UAV.
    D3D11_TEXTURE2D_DESC copy_desc = light_desc;
    copy_desc.Format = DXGI_FORMAT_R11G11B10_FLOAT;
    copy_desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    ComPtr<ID3D11Texture2D> copy_texture;
    must(device->CreateTexture2D(&copy_desc, nullptr, copy_texture.GetAddressOf()), "CreateTexture2D copy");
    ComPtr<ID3D11UnorderedAccessView> copy_uav;
    must(device->CreateUnorderedAccessView(copy_texture.Get(), nullptr, copy_uav.GetAddressOf()),
         "CreateUnorderedAccessView");
    D3D11_TEXTURE2D_DESC staging_desc = copy_desc;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    must(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()), "CreateTexture2D staging");
    const std::array<uint32_t, 4> traced_size = {WIDTH, HEIGHT, 0, 0};
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(traced_size), .Usage = D3D11_USAGE_IMMUTABLE,
                                              .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA constants_data = {.pSysMem = traced_size.data()};
    ComPtr<ID3D11Buffer> constants;
    must(device->CreateBuffer(&constants_desc, &constants_data, constants.GetAddressOf()), "CreateBuffer");

    // One dispatch as rt_core.hpp Reflections' (the copy cleared first, so A2 cannot inherit A's bytes), read back.
    const auto run = [&]() {
      constexpr std::array<UINT, 4> CLEAR = {0x55555555u, 0x55555555u, 0x55555555u, 0x55555555u};
      context->ClearUnorderedAccessViewUint(copy_uav.Get(), CLEAR.data());
      context->CSSetShader(shader.Get(), nullptr, 0);
      context->CSSetShaderResources(0, 1, light_srv.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, copy_uav.GetAddressOf(), nullptr);
      context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
      context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
      context->CopyResource(staging.Get(), copy_texture.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map");
      std::vector<uint32_t> stored(pixels);
      for (UINT y = 0; y < HEIGHT; ++y) {
        const auto* row = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
        std::memcpy(stored.data() + static_cast<size_t>(y) * WIDTH, row, WIDTH * 4);
      }
      context->Unmap(staging.Get(), 0);
      return stored;
    };
    const std::vector<uint32_t> stored = run();
    const std::vector<uint32_t> again = run();

    uint64_t hash = 0xCBF29CE484222325ull;  // FNV-1a over the stored bytes
    for (const uint32_t word : stored) {
      for (int shift = 0; shift < 32; shift += 8) hash = (hash ^ ((word >> shift) & 0xFFu)) * 0x100000001B3ull;
    }
    std::printf("stored bytes FNV-1a %016llx\n", static_cast<unsigned long long>(hash));
    CHECK(stored == again, "B3: the second dispatch stored other bytes");

    const size_t finite_pixels = pixels - SPECIALS.size();
    std::array<long long, 3> off = {};
    std::array<double, 3> error_sum = {};
    std::array<double, 3> truncated_sum = {};
    std::array<double, 3> above_truncated_sum = {};
    std::array<long long, 3> judged = {};
    for (size_t pixel = 0; pixel < finite_pixels; ++pixel) {
      for (size_t channel = 0; channel < 3; ++channel) {
        const int bits = FRACTION_BITS[channel];
        const uint32_t field = (stored[pixel] >> (11 * channel)) & ((1u << (bits + 5)) - 1u);
        const double value = DirectX::PackedVector::XMConvertHalfToFloat(light[pixel * 4 + channel]);
        const double got = Decode(field, bits);
        if (got != Grid(value, bits, true)) {
          if (off[channel] < 3) {
            std::printf("  B0 %c: input %.9g stored %.9g, nearest %.9g\n", "RGB"[channel], value, got,
                        Grid(value, bits, true));
          }
          ++off[channel];
        }
        if (value >= std::ldexp(1.0, -14) && value <= LARGEST) {
          error_sum[channel] += (got - value) / value;
          const double truncated = Grid(value, bits, false);
          truncated_sum[channel] += (truncated - value) / value;
          above_truncated_sum[channel] += (got - truncated) / value;
          ++judged[channel];
        }
      }
    }
    for (size_t channel = 0; channel < 3; ++channel) {
      const double bias = error_sum[channel] / static_cast<double>(judged[channel]);
      const double truncated_bias = truncated_sum[channel] / static_cast<double>(judged[channel]);
      const double above_truncated = above_truncated_sum[channel] / static_cast<double>(judged[channel]);
      std::printf("%c: %lld of %zu stored off the nearest step; mean relative error %+.6f, above toward zero's model %+.6f "
                  "(the model's own error %+.6f) over %lld\n",
                  "RGB"[channel], off[channel], finite_pixels, bias, above_truncated, truncated_bias, judged[channel]);
      CHECK(off[channel] == 0, "B0 %c: %lld values off the nearest step", "RGB"[channel], off[channel]);
      CHECK(std::abs(bias - TIES_UP) <= 1e-4, "B1 %c: mean relative error %+.6f, the halves' %+.6f", "RGB"[channel], bias, TIES_UP);
      CHECK(above_truncated > 0.002, "B1 CONTROL %c: stored only %+.6f above toward zero's model", "RGB"[channel],
            above_truncated);
      CHECK(truncated_bias < -0.002, "B1 POWER %c: toward zero's model %+.6f would pass the bar", "RGB"[channel],
            truncated_bias);
    }
    for (size_t special = 0; special < SPECIALS.size(); ++special) {
      const uint32_t word = stored[finite_pixels + special];
      for (size_t channel = 0; channel < 3; ++channel) {
        const int bits = FRACTION_BITS[channel];
        const double got = Decode((word >> (11 * channel)) & ((1u << (bits + 5)) - 1u), bits);
        const bool expected = (got == ((special == 0) ? LARGEST : 0.0));
        CHECK(expected, "B2 %c: half 0x%04X stored %.9g", "RGB"[channel], SPECIALS[special], got);
      }
    }
  } catch (const std::exception& error) {
    std::printf("SETUP FAILURE: %s\n", error.what());
    return 2;
  }
  if (failures != 0) {
    std::printf("%d FAILED\n", failures);
    return 1;
  }
  std::printf("ALL PASS\n");
  return 0;
}
