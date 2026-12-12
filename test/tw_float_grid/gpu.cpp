/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * float_grid on the GPU (d_f16_audit_1212 amendment 12-12 14:4x; lane f16f_1212; run_gpu.ps1 holds the bars):
 *  F32TOF16: the rounding of f32tof16 (BitmaskShPinned's f16 step, which D2's fix for g / zonal relies on: claimed
 *    toward zero from D3D11.3 22.13.2, not measured before). Inputs: for every 7th positive f16 code below 32768 (the
 *    subnormals included) and its negative, the f32 values 1/4, 1/2 (the tie) and 3/4 of the way to the next code and the
 *    f32 just above the tie. Prints how many outputs match toward zero and how many nearest even.
 *  SPECIALS: FloatGridRound (bits 10, 6, 5) on NaN, +-inf, +-1e6, 65536, +-65504, +-65520, the f32 below 65520, and every
 *    100th f16 code's tie: bit-equal to the model (NaN: any NaN).
 * Arguments: <probe cso>. Exit 0, 2 on a setup failure. GPU by default; WARP with RENODX_TW_TEST_WARP=1 (tw_device.hpp).
 */

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_device.hpp"

namespace {

using Microsoft::WRL::ComPtr;

void Must(HRESULT result, const char* what) {
  if (FAILED(result)) throw std::runtime_error(std::string(what) + " failed: " + std::to_string(result));
}

double HalfValue(uint32_t bits) {
  const uint32_t exponent = (bits >> 10) & 0x1Fu;
  const double magnitude = (exponent == 0) ? std::ldexp(static_cast<double>(bits & 0x3FFu), -24)
                                           : std::ldexp(1.0 + static_cast<double>(bits & 0x3FFu) / 1024.0, static_cast<int>(exponent) - 15);
  return ((bits & 0x8000u) != 0) ? -magnitude : magnitude;
}

double Unit(double value, int bits) {
  return std::ldexp(1.0, std::max(static_cast<int>(std::floor(std::log2(std::abs(value)))), -14) - bits);
}

// FloatGridRound's model: nearest even on the grid below 65536, else the value.
float GridRound(float value, int bits) {
  if (!(std::abs(value) < 65536.f)) return value;
  if (value == 0.f) return value;
  const double unit = Unit(value, bits);
  return static_cast<float>(std::nearbyint(static_cast<double>(value) / unit) * unit);
}

uint32_t Bits(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, 4);
  return bits;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: float_grid_gpu.exe <probe cso>\n");
    return 2;
  }
  try {
    std::vector<float> values;
    std::vector<bool> rounding_input;  // an F32TOF16 input (else a SPECIALS one)
    for (uint32_t code = 0; code < 0x7800u; code += 7) {
      const double low = HalfValue(code);
      const double high = HalfValue(code + 1);
      for (const double sign : {1.0, -1.0}) {
        for (const double share : {0.25, 0.5, 0.75}) {
          values.push_back(static_cast<float>(sign * (low + (high - low) * share)));
          rounding_input.push_back(true);
        }
        values.push_back(std::nextafter(static_cast<float>(sign * (low + high) / 2.0), static_cast<float>(sign) * INFINITY));
        rounding_input.push_back(true);
      }
    }
    for (const float special : {std::numeric_limits<float>::quiet_NaN(), INFINITY, -INFINITY, 1e6f, -1e6f, 65536.f, 65504.f,
                                -65504.f, 65520.f, -65520.f, std::nextafter(65520.f, 0.f)}) {
      values.push_back(special);
      rounding_input.push_back(false);
    }
    for (uint32_t code = 0; code < 0x7BFFu; code += 100) {
      values.push_back(static_cast<float>((HalfValue(code) + HalfValue(code + 1)) / 2.0));
      rounding_input.push_back(false);
    }

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Must(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                           device.GetAddressOf(), nullptr, context.GetAddressOf()),
         "D3D11CreateDevice");
    std::ifstream file(argv[1], std::ios::binary);
    if (!file) throw std::runtime_error(std::string("no ") + argv[1]);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    ComPtr<ID3D11ComputeShader> shader;
    Must(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "CreateComputeShader");
    const auto count = static_cast<UINT>(values.size());
    const D3D11_BUFFER_DESC input_desc = {.ByteWidth = count * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                          .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
    const D3D11_SUBRESOURCE_DATA input_data = {.pSysMem = values.data()};
    ComPtr<ID3D11Buffer> input;
    Must(device->CreateBuffer(&input_desc, &input_data, input.GetAddressOf()), "input buffer");
    ComPtr<ID3D11ShaderResourceView> input_view;
    Must(device->CreateShaderResourceView(input.Get(), nullptr, input_view.GetAddressOf()), "input SRV");
    const D3D11_BUFFER_DESC output_desc = {.ByteWidth = count * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                           .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
    ComPtr<ID3D11Buffer> output;
    Must(device->CreateBuffer(&output_desc, nullptr, output.GetAddressOf()), "output buffer");
    ComPtr<ID3D11UnorderedAccessView> output_view;
    Must(device->CreateUnorderedAccessView(output.Get(), nullptr, output_view.GetAddressOf()), "output UAV");
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = count * 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
                                            .StructureByteStride = 16};
    ComPtr<ID3D11Buffer> staging;
    Must(device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf()), "staging buffer");

    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, input_view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
    context->Dispatch((count + 63) / 64, 1, 1);
    context->CopyResource(staging.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map");
    std::vector<uint32_t> results(static_cast<size_t>(count) * 4);
    std::memcpy(results.data(), mapped.pData, results.size() * 4);
    context->Unmap(staging.Get(), 0);

    int probed = 0;
    int toward_zero = 0;
    int nearest = 0;
    int specials = 0;
    int specials_off = 0;
    for (UINT index = 0; index < count; ++index) {
      const float value = values[index];
      const uint32_t* result = &results[static_cast<size_t>(index) * 4];
      if (rounding_input[index]) {
        const double unit = Unit(value, 10);
        const double scaled = static_cast<double>(value) / unit;
        const double stored = HalfValue(result[0] & 0xFFFFu);
        ++probed;
        toward_zero += (stored == std::trunc(scaled) * unit) ? 1 : 0;
        nearest += (stored == std::nearbyint(scaled) * unit) ? 1 : 0;
        continue;
      }
      for (int channel = 0; channel < 3; ++channel) {
        const int bits = (channel == 0) ? 10 : ((channel == 1) ? 6 : 5);
        const float want = GridRound(value, bits);
        float got = 0.f;
        std::memcpy(&got, &result[channel + 1], 4);
        ++specials;
        const bool same = std::isnan(want) ? std::isnan(got) : (Bits(got) == Bits(want));
        if (!same) {
          ++specials_off;
          if (specials_off <= 5) std::printf("  SPECIALS off: %.9g bits %d -> %.9g want %.9g\n", value, bits, got, want);
        }
      }
    }
    std::printf("F32TOF16 inputs %d toward_zero %d nearest %d\n", probed, toward_zero, nearest);
    std::printf("SPECIALS values %d off %d\n", specials, specials_off);
  } catch (const std::exception& error) {
    std::printf("SETUP FAILURE: %s\n", error.what());
    return 2;
  }
  return 0;
}
