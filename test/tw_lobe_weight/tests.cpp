/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reflections' mean weight of a GGX lobe's samples (dlaa_helper/rt_lobe_weight.h, read by rt_path.hlsli LobeMeanWeight),
// as a shader reads it: the function's own text from this tree over the header's texels, at 10,000 random lobes
// (alpha 0.0016 to 1, n.v 0.001 to 1), against the integral in double precision (rt_lobe_weight.py's, its header has the form).
// 1. Every read within 0.2 % of the integral.
// CONTROL a: NVIDIA's fit (NRD.hlsli _NRD_EnvironmentTerm_Rtg, reflectance 1, from the SDK's file) in its place must fail 1.
// CONTROL b: the table read through a linear clamping sampler at the same 0-1 place, so its corners half a texel off, must
// fail 1.
// CONTROL c: a lobe narrower than linear roughness 0.08 read as that one's, as the table before R-2541 did, must fail 1.
// tests.exe <repository> <NRD's Shaders folder>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_lobe_weight.h"
#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

namespace lobe_weight = twattila::dlaa_helper::lobe_weight;

constexpr uint32_t LOBES = 10000;
constexpr uint32_t THREADS = 64;
constexpr double TOLERANCE = 0.002;
constexpr size_t NODES = 40;

#define CHECK(condition)                                      \
  do {                                                        \
    if (!(condition)) {                                       \
      std::printf("FAIL: %s (line %d)\n", #condition, __LINE__); \
      return 1;                                               \
    }                                                         \
  } while (false)

// Gauss-Legendre on 0 to 1 (Newton on the Legendre polynomial).
std::array<std::array<double, 2>, NODES> Nodes() {
  std::array<std::array<double, 2>, NODES> nodes;
  for (size_t index = 0; index < NODES; ++index) {
    double x = std::cos(std::numbers::pi * (static_cast<double>(index) + 0.75) / (NODES + 0.5));
    double slope = 0.0;
    for (int step = 0; step < 100; ++step) {
      double before = 1.0;
      double value = x;
      for (size_t degree = 2; degree <= NODES; ++degree) {
        const double next = ((2.0 * degree - 1.0) * x * value - (degree - 1.0) * before) / degree;
        before = value;
        value = next;
      }
      slope = NODES * (x * value - before) / (x * x - 1.0);
      const double move = value / slope;
      x -= move;
      if (std::abs(move) < 1e-15) break;
    }
    nodes[index] = {0.5 * (x + 1.0), 1.0 / ((1.0 - x * x) * slope * slope)};
  }
  return nodes;
}

double SmithLambda(double cosine, double alpha) {
  const double squared = std::max(cosine * cosine, 1e-30);
  return 0.5 * (std::sqrt(1.0 + alpha * alpha * (1.0 - squared) / squared) - 1.0);
}

// rt_lobe_weight.py mean_weight: the visible normals' cap, theta in three parts between the angles where the reflected ray
// meets the horizon, phi over the exact range above it, over the whole cap's measure (pi (1 + its top's height)).
double MeanWeight(double alpha, double nv, const std::array<std::array<double, 2>, NODES>& nodes) {
  const double vx = std::sqrt(std::max(1.0 - nv * nv, 0.0));
  const double norm = std::hypot(alpha * vx, nv);
  const double sx = alpha * vx / norm;
  const double sz = nv / norm;
  const double top = std::acos(-sz);
  std::array<double, 4> bounds = {0.0, 0.0, 0.0, top};
  for (size_t side = 0; side < 2; ++side) {
    const double mx = ((side == 0 ? 1.0 : -1.0) + vx) / alpha;
    const double k = 2.0 * (mx * sx + nv * sz) / std::max(mx * mx + nv * nv, 1e-300);
    bounds[1 + side] = std::clamp(std::acos(std::clamp(k * nv - sz, -1.0, 1.0)), 0.0, top);
  }
  std::sort(bounds.begin(), bounds.end());
  const double lambda_v = SmithLambda(nv, alpha);
  double sum = 0.0;
  for (size_t part = 0; part < 3; ++part) {
    for (const auto& [u, u_weight] : nodes) {
      const double rise = std::sin(0.5 * std::numbers::pi * u);
      const double theta = bounds[part] + ((bounds[part + 1] - bounds[part]) * rise * rise);
      const double s = std::sin(theta);
      const double measure = (bounds[part + 1] - bounds[part]) * u_weight * std::numbers::pi * rise * std::cos(0.5 * std::numbers::pi * u) * s;
      const double hz = std::max(std::cos(theta) + sz, 0.0);
      const double a = 2.0 * hz * vx * alpha * s - 2.0 * nv * alpha * alpha * s * sx;
      const double b = 2.0 * hz * (vx * alpha * sx + nv * hz) - nv * (alpha * alpha * (s * s + sx * sx) + hz * hz);
      const double edge = std::acos(std::clamp((a != 0.0) ? (-b / a) : ((b > 0.0) ? -1.0 : 1.0), -1.0, 1.0));
      const double low = (a < 0.0) ? edge : 0.0;
      const double high = (a < 0.0) ? std::numbers::pi : edge;
      for (const auto& [v, v_weight] : nodes) {
        const double c = std::cos(low + ((high - low) * v));
        const double v_dot_h = vx * alpha * (s * c + sx) + nv * hz;
        const double h_dot_h = alpha * alpha * (s * s + sx * sx + 2.0 * s * sx * c) + hz * hz;
        const double nl = std::clamp(2.0 * v_dot_h * hz / std::max(h_dot_h, 1e-30), 0.0, 2.0) - nv;
        if (nl > 0.0) sum += measure * (high - low) * v_weight * (1.0 + lambda_v) / (1.0 + lambda_v + SmithLambda(nl, alpha));
      }
    }
  }
  return sum / (std::numbers::pi * (1.0 + sz));
}

// The text of `name`'s function in `file`, from its line's start to its closing brace.
std::string FunctionText(const std::string& file, const std::string& name) {
  std::ifstream stream(file, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  const size_t start = text.find("\n" + name + "(");
  const size_t end = (start != std::string::npos) ? text.find("\n}", start) : std::string::npos;
  if (end == std::string::npos) return {};
  return text.substr(start + 1, end + 2 - start) + "\n";
}

}  // namespace

int main(int argc, char** argv) {
  CHECK(argc == 3);
  const std::string lobe = FunctionText(std::string(argv[1]) + "\\src\\games\\twattila\\dlaa_helper\\rt_path.hlsli", "float LobeMeanWeight");
  const std::string fit = FunctionText(std::string(argv[2]) + "\\NRD.hlsli", "float3 _NRD_EnvironmentTerm_Rtg");
  CHECK(!lobe.empty() && !fit.empty());

  // Half of them even over (alpha, n.v), half over their square roots: the smooth and the grazing lobes.
  std::mt19937 generator(1974);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  std::vector<std::array<float, 2>> lobes(LOBES);
  for (uint32_t index = 0; index < LOBES; ++index) {
    float alpha = uniform(generator);
    float n_dot_v = uniform(generator);
    if (index % 2 == 1) {
      alpha *= alpha;
      n_dot_v *= n_dot_v;
    }
    lobes[index] = {0.0016f + ((1.f - 0.0016f) * alpha), 0.001f + ((1.f - 0.001f) * n_dot_v)};
  }
  const auto nodes = Nodes();
  std::vector<double> exact(LOBES);
  for (uint32_t index = 0; index < LOBES; ++index) exact[index] = MeanWeight(lobes[index][0], lobes[index][1], nodes);
  const auto [least, most] = std::minmax_element(exact.begin(), exact.end());
  std::printf("the integral: %.5f to %.5f over %u lobes\n", *least, *most, LOBES);

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  CHECK(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));

  const D3D11_TEXTURE2D_DESC table_desc = {.Width = lobe_weight::SIZE, .Height = lobe_weight::SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16_UNORM,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA table_data = {.pSysMem = lobe_weight::TEXELS.data(), .SysMemPitch = lobe_weight::SIZE * sizeof(uint16_t)};
  ComPtr<ID3D11Texture2D> table;
  ComPtr<ID3D11ShaderResourceView> table_view;
  CHECK(SUCCEEDED(device->CreateTexture2D(&table_desc, &table_data, &table)) && SUCCEEDED(device->CreateShaderResourceView(table.Get(), nullptr, &table_view)));
  const D3D11_BUFFER_DESC lobes_desc = {.ByteWidth = LOBES * 8, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 8};
  const D3D11_SUBRESOURCE_DATA lobes_data = {.pSysMem = lobes.data()};
  ComPtr<ID3D11Buffer> lobes_buffer;
  ComPtr<ID3D11ShaderResourceView> lobes_view;
  CHECK(SUCCEEDED(device->CreateBuffer(&lobes_desc, &lobes_data, &lobes_buffer)) && SUCCEEDED(device->CreateShaderResourceView(lobes_buffer.Get(), nullptr, &lobes_view)));
  const D3D11_BUFFER_DESC read_desc = {.ByteWidth = LOBES * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                       .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = LOBES * 4, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> read;
  ComPtr<ID3D11Buffer> staging;
  ComPtr<ID3D11UnorderedAccessView> read_view;
  CHECK(SUCCEEDED(device->CreateBuffer(&read_desc, nullptr, &read)) && SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, &staging))
        && SUCCEEDED(device->CreateUnorderedAccessView(read.Get(), nullptr, &read_view)));
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  CHECK(SUCCEEDED(device->CreateSamplerState(&sampler_desc, &sampler)));

  struct Form {
    const char* name;
    const char* expression;
    bool passes;
  };
  static constexpr std::array<Form, 4> FORMS = {{
      {"LobeMeanWeight", "LobeMeanWeight(lobe.y, lobe.x)", true},
      {"CONTROL a (NVIDIA's fit)", "_NRD_EnvironmentTerm_Rtg(1.f, lobe.y, sqrt(lobe.x)).x", false},
      {"CONTROL b (a sampler's places)",
       "reflect_lobe_weight.SampleLevel(linear_clamp, saturate(float2(sqrt(lobe.y * (1.f + lobe.x) / (lobe.y + lobe.x)), (sqrt(lobe.x) - 0.04f) / 0.96f)), 0.f)", false},
      {"CONTROL c (a lobe under roughness 0.08 taken for 0.08)", "LobeMeanWeight(lobe.y, max(lobe.x, 0.0064f))", false},
  }};
  int failures = 0;
  for (const Form& form : FORMS) {
    const std::string source = "#define NRD_EPS 1e-6\nTexture2D<unorm float> reflect_lobe_weight : register(t0);\nStructuredBuffer<float2> lobes : register(t1);\n"
                               "RWStructuredBuffer<float> read : register(u0);\nSamplerState linear_clamp : register(s0);\n"
                               + lobe + fit + "[numthreads(" + std::to_string(THREADS) + ", 1, 1)] void main(uint id : SV_DispatchThreadID) {\n  if (id >= "
                               + std::to_string(LOBES) + ") return;\n  const float2 lobe = lobes[id];\n  read[id] = " + form.expression + ";\n}\n";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(source.data(), source.size(), form.name, nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
      std::printf("FAIL: %s does not compile: %s\n", form.name, (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "");
      return 1;
    }
    ComPtr<ID3D11ComputeShader> shader;
    CHECK(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)));
    ID3D11ShaderResourceView* const views[] = {table_view.Get(), lobes_view.Get()};
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 2, views);
    context->CSSetUnorderedAccessViews(0, 1, read_view.GetAddressOf(), nullptr);
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
    context->Dispatch((LOBES + THREADS - 1) / THREADS, 1, 1);
    context->CopyResource(staging.Get(), read.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    CHECK(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const auto* values = static_cast<const float*>(mapped.pData);
    double worst = 0.0;
    uint32_t worst_at = 0;
    uint32_t outside = 0;
    for (uint32_t index = 0; index < LOBES; ++index) {
      // (A NaN counts as outside.)
      const double error = std::abs((values[index] / exact[index]) - 1.0);
      if (!(error <= TOLERANCE)) ++outside;
      if (!(error <= worst)) {
        worst = error;
        worst_at = index;
      }
    }
    context->Unmap(staging.Get(), 0);
    const bool passed = outside == 0;
    std::printf("%s: %u of %u lobes outside 0.2 %%, the largest error %.4f %% at alpha %.4f, n.v %.4f -> %s\n", form.name, outside, LOBES, 100.0 * worst,
                lobes[worst_at][0], lobes[worst_at][1], passed ? "inside" : "outside");
    if (passed != form.passes) {
      std::printf("FAIL: %s %s\n", form.name, form.passes ? "is off the integral" : "passed (the test cannot see it)");
      ++failures;
    }
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return (failures == 0) ? 0 : 1;
}
