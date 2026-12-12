/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * D3's stores on the GPU (d_f16_audit_1212 rev 4, R-1624; lane f16i_1212): the R11G11B10F prepared light of the Light
 * Bounce prepare (Attila's), its levels, rt_bounce_prepare (Divinity 2's) and R.U.S.E.'s rt_bounce_light, each built by
 * run.ps1 from the tree with the build's flags (and CONTROL_LIGHT_GRID_RAW / the half-up mutant), run on a 256 x 32 input
 * of RGBA32F values: for float11 (r, g) and float10 (b) every finite code, every midpoint between two codes and the f32
 * values either side of it (a below / above value is not representable in an RGBA16F or R11G11B10F light; the levels'
 * input is 2 x 2 blocks of one value, so their mean is it). Prints the stored channels against the model and an FNV-1a
 * of the stored bytes; run.ps1 holds the bars (B0-B3, written 12-12 13:3x before any run).
 * Arguments: <kind: prepare | levels | rt_bounce_prepare | ruse> <cso> <vs cso (the PS kinds)> <model: nearest |
 * truncated> <input: all | grid>. Exit 0: every channel equals the model; 1: some don't; 2: setup failure.
 * GPU by default; WARP with RENODX_TW_TEST_WARP=1 (tw_device.hpp).
 */

#include <windows.h>
#include <d3d11.h>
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

constexpr UINT WIDTH = 256;
constexpr UINT HEIGHT = 32;
constexpr std::array<int, 3> FRACTION_BITS = {6, 6, 5};  // D3D11.3 3.1.6

// A value of the float11 / float10 field (5-bit exponent, bias 15).
double Decode(uint32_t bits, int fraction_bits) {
  const uint32_t exponent = bits >> fraction_bits;
  const double fraction = static_cast<double>(bits & ((1u << fraction_bits) - 1u)) / static_cast<double>(1u << fraction_bits);
  if (exponent == 31) return (fraction == 0.0) ? INFINITY : NAN;
  if (exponent == 0) return std::ldexp(fraction, -14);
  return std::ldexp(1.0 + fraction, static_cast<int>(exponent) - 15);
}

// The format's finite codes, ascending.
std::vector<double> Codes(int fraction_bits) {
  std::vector<double> codes;
  for (uint32_t code = 0; code < (31u << fraction_bits); ++code) codes.push_back(Decode(code, fraction_bits));
  return codes;
}

// `value` (>= 0) on the grid `codes`: nearest even or toward zero, saturating at the largest finite value. `tie`: it was
// an exact midpoint.
double Grid(const std::vector<double>& codes, double value, bool nearest, bool* tie) {
  *tie = false;
  if (value >= codes.back()) return codes.back();
  const size_t below = static_cast<size_t>(std::upper_bound(codes.begin(), codes.end(), value) - codes.begin()) - 1;
  if (!nearest || below + 1 >= codes.size()) return codes[below];
  const double low = value - codes[below];
  const double high = codes[below + 1] - value;
  *tie = (low == high);
  if (high < low || (high == low && (below & 1u) != 0)) return codes[below + 1];
  return codes[below];
}

// The inputs per channel: each code, then (all) the midpoint to the next and the f32 values either side of it (`coarse`:
// 1/64 of the step either side, for the levels' 2 x 2 mean, whose sum of 4 must stay exact in f32).
std::vector<float> Inputs(const std::vector<double>& codes, bool all, bool coarse) {
  std::vector<float> values;
  for (size_t index = 0; index < codes.size(); ++index) {
    values.push_back(static_cast<float>(codes[index]));
    if (!all || index + 1 >= codes.size()) continue;
    const auto middle = static_cast<float>((codes[index] + codes[index + 1]) / 2.0);
    const auto step = static_cast<float>((codes[index + 1] - codes[index]) / 64.0);
    values.push_back(middle);
    values.push_back(coarse ? middle - step : std::nextafter(middle, 0.f));
    values.push_back(coarse ? middle + step : std::nextafter(middle, INFINITY));
  }
  return values;
}

std::vector<char> ReadFile(const char* path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error(std::string("no ") + path);
  return {(std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()};
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 6) {
    std::printf("usage: light_grid_round_gpu.exe <prepare|levels|rt_bounce_prepare|ruse> <cso> <vs cso> <nearest|truncated> <all|grid>\n");
    return 2;
  }
  const std::string kind = argv[1];
  const bool nearest = std::string(argv[4]) == "nearest";
  const bool all = std::string(argv[5]) == "all";
  try {
    const auto must = [](HRESULT result, const char* what) {
      if (FAILED(result)) throw std::runtime_error(std::string(what) + " failed: " + std::to_string(result));
    };
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    must(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                           device.GetAddressOf(), nullptr, context.GetAddressOf()),
         "D3D11CreateDevice");
    const bool levels = (kind == "levels");
    const std::array<std::vector<double>, 3> codes = {Codes(6), Codes(6), Codes(5)};
    const std::array<std::vector<float>, 3> inputs = {Inputs(codes[0], all, levels), Inputs(codes[1], all, levels),
                                                      Inputs(codes[2], all, levels)};
    const size_t pixels = static_cast<size_t>(WIDTH) * HEIGHT;
    std::vector<float> light(pixels * 4, 0.f);
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      for (size_t channel = 0; channel < 3; ++channel) {
        light[pixel * 4 + channel] = inputs[channel][pixel % inputs[channel].size()];
      }
      light[pixel * 4 + 3] = 1.f;
    }
    // The input: the light at the target's size (the levels' at twice it, 2 x 2 blocks of one value).
    const UINT input_width = levels ? WIDTH * 2 : WIDTH;
    const UINT input_height = levels ? HEIGHT * 2 : HEIGHT;
    std::vector<float> input(static_cast<size_t>(input_width) * input_height * 4);
    for (UINT y = 0; y < input_height; ++y) {
      for (UINT x = 0; x < input_width; ++x) {
        const size_t from = (static_cast<size_t>(levels ? y / 2 : y) * WIDTH + (levels ? x / 2 : x)) * 4;
        std::memcpy(&input[(static_cast<size_t>(y) * input_width + x) * 4], &light[from], 16);
      }
    }
    const D3D11_TEXTURE2D_DESC input_desc = {.Width = input_width, .Height = input_height, .MipLevels = 1, .ArraySize = 1,
                                             .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                             .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA input_data = {.pSysMem = input.data(), .SysMemPitch = input_width * 16};
    ComPtr<ID3D11Texture2D> input_texture;
    must(device->CreateTexture2D(&input_desc, &input_data, input_texture.GetAddressOf()), "CreateTexture2D input");
    ComPtr<ID3D11ShaderResourceView> input_srv;
    must(device->CreateShaderResourceView(input_texture.Get(), nullptr, input_srv.GetAddressOf()), "input SRV");
    const bool compute = (kind == "ruse");
    const D3D11_TEXTURE2D_DESC output_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                              .Format = DXGI_FORMAT_R11G11B10_FLOAT, .SampleDesc = {.Count = 1},
                                              .Usage = D3D11_USAGE_DEFAULT,
                                              .BindFlags = static_cast<UINT>(compute ? D3D11_BIND_UNORDERED_ACCESS : D3D11_BIND_RENDER_TARGET)};
    ComPtr<ID3D11Texture2D> output;
    must(device->CreateTexture2D(&output_desc, nullptr, output.GetAddressOf()), "CreateTexture2D output");
    D3D11_TEXTURE2D_DESC staging_desc = output_desc;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    must(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()), "CreateTexture2D staging");
    const std::vector<char> code = ReadFile(argv[2]);

    // Constants: the Light Bounce's at b12 (light_bounce.h: 24 floats; scale 1, the rest 0: no Multi-Bounce, no diffuse
    // bound, the whole level), rt_bounce_prepare's at b0 (sizes, settings.y 1), R.U.S.E.'s at b0 (identity reprojection,
    // size, texels, scale 1).
    std::array<float, 32> constant_floats = {};
    UINT constants_slot = 0;
    if (kind == "prepare" || levels) {
      constant_floats[5] = 1.f;  // scale
      constants_slot = 12;
    } else if (kind == "rt_bounce_prepare") {
      const std::array<uint32_t, 4> sizes = {WIDTH, HEIGHT, WIDTH, HEIGHT};
      std::memcpy(constant_floats.data(), sizes.data(), 16);
      constant_floats[5] = 1.f;
    } else if (compute) {
      for (int row = 0; row < 4; ++row) constant_floats[row * 4 + row] = 1.f;
      constant_floats[16] = static_cast<float>(WIDTH);
      constant_floats[17] = static_cast<float>(HEIGHT);
      constant_floats[18] = 1.f / WIDTH;
      constant_floats[19] = 1.f / HEIGHT;
      const std::array<uint32_t, 4> texels = {WIDTH, HEIGHT, 1, 0};
      std::memcpy(&constant_floats[20], texels.data(), 16);
    } else {
      throw std::runtime_error("unknown kind " + kind);
    }
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(constant_floats), .Usage = D3D11_USAGE_IMMUTABLE,
                                              .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA constants_data = {.pSysMem = constant_floats.data()};
    ComPtr<ID3D11Buffer> constants;
    must(device->CreateBuffer(&constants_desc, &constants_data, constants.GetAddressOf()), "CreateBuffer");

    if (compute) {
      // R.U.S.E.: this frame's start depth 0.5 everywhere (in front of the far plane), last frame's scene the input.
      std::vector<float> depth(pixels, 0.5f);
      const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                               .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1},
                                               .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA depth_data = {.pSysMem = depth.data(), .SysMemPitch = WIDTH * 4};
      ComPtr<ID3D11Texture2D> depth_texture;
      must(device->CreateTexture2D(&depth_desc, &depth_data, depth_texture.GetAddressOf()), "CreateTexture2D depth");
      ComPtr<ID3D11ShaderResourceView> depth_srv;
      must(device->CreateShaderResourceView(depth_texture.Get(), nullptr, depth_srv.GetAddressOf()), "depth SRV");
      ComPtr<ID3D11UnorderedAccessView> uav;
      must(device->CreateUnorderedAccessView(output.Get(), nullptr, uav.GetAddressOf()), "UAV");
      ComPtr<ID3D11ComputeShader> shader;
      must(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "CreateComputeShader");
      ID3D11ShaderResourceView* views[] = {depth_srv.Get(), input_srv.Get()};
      context->CSSetShader(shader.Get(), nullptr, 0);
      context->CSSetShaderResources(0, 2, views);
      context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
      context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
      context->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
    } else {
      const std::vector<char> vertex_code = ReadFile(argv[3]);
      ComPtr<ID3D11VertexShader> vertex_shader;
      must(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, vertex_shader.GetAddressOf()), "CreateVertexShader");
      ComPtr<ID3D11PixelShader> shader;
      must(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "CreatePixelShader");
      ComPtr<ID3D11RenderTargetView> rtv;
      must(device->CreateRenderTargetView(output.Get(), nullptr, rtv.GetAddressOf()), "RTV");
      const UINT slot = levels ? 46 : ((kind == "prepare") ? 40 : 0);
      context->PSSetShaderResources(slot, 1, input_srv.GetAddressOf());
      context->PSSetConstantBuffers(constants_slot, 1, constants.GetAddressOf());
      context->PSSetShader(shader.Get(), nullptr, 0);
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
      context->Draw(3, 0);
    }
    context->CopyResource(staging.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map");
    std::vector<uint32_t> stored(pixels);
    for (UINT y = 0; y < HEIGHT; ++y) {
      std::memcpy(stored.data() + static_cast<size_t>(y) * WIDTH, static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, WIDTH * 4);
    }
    context->Unmap(staging.Get(), 0);

    uint64_t hash = 0xCBF29CE484222325ull;
    for (const uint32_t word : stored) {
      for (int shift = 0; shift < 32; shift += 8) hash = (hash ^ ((word >> shift) & 0xFFu)) * 0x100000001B3ull;
    }
    std::printf("%s %s %s: stored bytes FNV-1a %016llx\n", kind.c_str(), argv[4], argv[5], static_cast<unsigned long long>(hash));
    long long off_total = 0;
    for (size_t channel = 0; channel < 3; ++channel) {
      const int bits = FRACTION_BITS[channel];
      long long off = 0;
      long long off_ties = 0;
      long long ties = 0;
      for (size_t pixel = 0; pixel < pixels; ++pixel) {
        const double value = light[pixel * 4 + channel];
        const double got = Decode((stored[pixel] >> (11 * channel)) & ((1u << (bits + 5)) - 1u), bits);
        bool tie = false;
        const double want = Grid(codes[channel], value, nearest, &tie);
        ties += tie ? 1 : 0;
        if (got != want) {
          if (off < 3) std::printf("  %c: input %.9g stored %.9g, model %.9g%s\n", "RGB"[channel], value, got, want, tie ? " (tie)" : "");
          ++off;
          off_ties += tie ? 1 : 0;
        }
      }
      std::printf("%c: %lld of %zu off the %s model (%lld of them exact ties; %lld ties in the input)\n", "RGB"[channel], off,
                  pixels, argv[4], off_ties, ties);
      std::printf("RESULT %c off %lld ties_off %lld\n", "RGB"[channel], off, off_ties);
      off_total += off;
    }
    return (off_total == 0) ? 0 : 1;
  } catch (const std::exception& error) {
    std::printf("SETUP FAILURE: %s\n", error.what());
    return 2;
  }
}
