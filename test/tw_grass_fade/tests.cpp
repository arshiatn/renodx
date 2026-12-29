/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Grass Fades Out (R-3741): rt_sway.hlsli GrassInRange on the card, asked with the very words of its two callers (run.ps1 cuts them out of
// rt_place.cs_6_5.hlsl, the still copies, and rt_compact.cs_6_5.hlsl, the swaying ones, into callers.hlsli).
// NVIDIA room: none (nothing is lit; RTX Remix has no test of its own rule, point_instancer_culling.comp.slang:74-87).
// Bars (written before any data):
//   F1 the row at 0: the hard end, patch for patch;
//   F2 the share of the patches kept falls evenly from the fade's start to the range's end: half way 50 %, every tenth within 2 %;
//   F3 60 frames of a still camera, the patches in another order and at other heights each frame: none comes or goes;
//   F4 a patch's still and swaying copies are kept or left out together.
// Planted faults: the patch's place in the list as its number (F3), the still copy asked with another key (F4).
// grass_fade.exe <folder of fade.hlsl, rt_sway.hlsli and callers.hlsli>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <random>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

#define CHECK(condition)                                    \
  do {                                                      \
    if (!(condition)) {                                     \
      std::printf("FAIL: line %d: %s\n", __LINE__, #condition); \
      std::exit(1);                                         \
    }                                                       \
  } while (false)

struct Patch {
  std::array<float, 3> place;
  uint32_t name;
};

struct Constants {
  std::array<float, 4> row3 = {0.f, 0.f, 1.f, 0.f};  // the distance along the view is z
  float range = 0.f;
  uint32_t flags = 0;
  std::array<uint32_t, 2> fill = {};
};

int main(int argc, char** argv) {
  CHECK(argc == 2);
  constexpr uint32_t PATCHES = 1u << 20;
  constexpr uint32_t STILL = 1u;
  constexpr uint32_t SWAYING = 2u;
  constexpr float RANGE = 80.f;
  constexpr uint32_t PERCENT = 40;
  constexpr uint32_t OTHER_FLAGS = 3u;  // SWAY_CUT, SWAY_IN_VIEW: no business of the fade
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  const auto build = [&](const char* fault) {
    const std::string folder = argv[1];
    const std::wstring path(folder.begin(), folder.end());
    const std::array<D3D_SHADER_MACRO, 2> macros = {{{fault, "1"}, {nullptr, nullptr}}};
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    const HRESULT compiled = D3DCompileFromFile((path + L"\\fade.hlsl").c_str(), macros.data(), D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0",
                                                D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(compiled)) std::printf("%s\n", (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "no text");
    CHECK(SUCCEEDED(compiled));
    ComPtr<ID3D11ComputeShader> shader;
    CHECK(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader)));
    return shader;
  };
  const auto shipped = build("SHIPPED");
  const auto by_order = build("FAULT_LIST_PLACE");
  const auto other_key = build("FAULT_OTHER_KEY");

  const auto structured = [&](uint32_t stride, uint32_t bind, D3D11_USAGE usage, uint32_t access) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = PATCHES * stride, .Usage = usage, .BindFlags = bind, .CPUAccessFlags = access,
                                    .MiscFlags = (bind != 0) ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u, .StructureByteStride = stride};
    ComPtr<ID3D11Buffer> buffer;
    CHECK(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &buffer)));
    return buffer;
  };
  const auto patches_buffer = structured(sizeof(Patch), D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0);
  const auto kept_buffer = structured(4, D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, 0);
  const auto read_buffer = structured(4, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
  ComPtr<ID3D11ShaderResourceView> patches_view;
  ComPtr<ID3D11UnorderedAccessView> kept_view;
  CHECK(SUCCEEDED(device->CreateShaderResourceView(patches_buffer.Get(), nullptr, &patches_view)));
  CHECK(SUCCEEDED(device->CreateUnorderedAccessView(kept_buffer.Get(), nullptr, &kept_view)));
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> constants_buffer;
  CHECK(SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, &constants_buffer)));

  // Which copies of each patch stay in, by its name.
  const auto kept = [&](ID3D11ComputeShader* shader, const std::vector<Patch>& patches, uint32_t percent) {
    const Constants constants = {.range = RANGE, .flags = OTHER_FLAGS | (percent << 10)};
    context->UpdateSubresource(patches_buffer.Get(), 0, nullptr, patches.data(), 0, 0);
    context->UpdateSubresource(constants_buffer.Get(), 0, nullptr, &constants, 0, 0);
    context->CSSetShader(shader, nullptr, 0);
    context->CSSetConstantBuffers(0, 1, constants_buffer.GetAddressOf());
    context->CSSetShaderResources(0, 1, patches_view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, kept_view.GetAddressOf(), nullptr);
    context->Dispatch(PATCHES / 64u, 1, 1);
    context->CopyResource(read_buffer.Get(), kept_buffer.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    CHECK(SUCCEEDED(context->Map(read_buffer.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const auto* const first = static_cast<const uint32_t*>(mapped.pData);
    std::vector<uint32_t> result(first, first + PATCHES);
    context->Unmap(read_buffer.Get(), 0);
    return result;
  };

  std::mt19937 random(20261229);
  std::uniform_real_distribution<float> across(-2000.f, 2000.f);
  std::uniform_real_distribution<float> height(0.f, 40.f);
  std::uniform_real_distribution<float> along(0.f, RANGE * 1.2f);
  std::vector<Patch> patches(PATCHES);
  for (uint32_t name = 0; name < PATCHES; ++name) patches[name] = {.place = {across(random), height(random), along(random)}, .name = name};
  const std::vector<Patch> home = patches;
  int failures = 0;
  const auto verdict = [&](bool passed, const char* text) {
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", text);
    failures += passed ? 0 : 1;
  };

  const auto hard = kept(shipped.Get(), patches, 0);
  size_t hard_wrong = 0;
  for (const Patch& one : home) hard_wrong += (hard[one.name] == ((one.place[2] <= RANGE) ? (STILL | SWAYING) : 0u)) ? 0 : 1;
  std::printf("F1 the row at 0: %zu of %u patches not as the hard end\n", hard_wrong, PATCHES);
  verdict(hard_wrong == 0, "F1");

  const auto faded = kept(shipped.Get(), patches, PERCENT);
  constexpr float START = RANGE * (1.f - PERCENT / 100.f);
  std::array<double, 10> stay = {};
  std::array<double, 10> all = {};
  size_t outside_wrong = 0;
  for (const Patch& one : home) {
    if (one.place[2] <= START || one.place[2] > RANGE) {
      outside_wrong += (faded[one.name] == ((one.place[2] <= START) ? (STILL | SWAYING) : 0u)) ? 0 : 1;
      continue;
    }
    const auto tenth = std::min<size_t>(static_cast<size_t>((one.place[2] - START) / (RANGE - START) * 10.f), 9);
    stay[tenth] += ((faded[one.name] & STILL) != 0u) ? 1.0 : 0.0;
    all[tenth] += 1.0;
  }
  double worst = 0.0;
  for (size_t tenth = 0; tenth < stay.size(); ++tenth) {
    const double share = stay[tenth] / all[tenth];
    worst = std::max(worst, std::abs(share - (0.95 - tenth * 0.1)));
    std::printf("F2 %3zu to %3zu %% of the fade: %.2f %% kept of %.0f\n", tenth * 10, tenth * 10 + 10, share * 100.0, all[tenth]);
  }
  std::printf("F2 the worst tenth is %.2f %% off; %zu patches before the fade or past the range wrong\n", worst * 100.0, outside_wrong);
  verdict(worst <= 0.02 && outside_wrong == 0, "F2");

  // Patches that are not the same in each of 60 frames, and patches whose two copies ever differ.
  const auto frames = [&](ID3D11ComputeShader* shader) {
    std::vector<uint32_t> first;
    std::vector<uint8_t> changed(PATCHES);
    size_t apart = 0;
    for (uint32_t frame = 0; frame < 60; ++frame) {
      // Another order (steps of an odd number meet every place once), and the shrinking blades' height moves with the camera.
      const uint32_t step = frame * 7919u * 2u + 1u;
      for (uint32_t index = 0; index < PATCHES; ++index) {
        Patch& one = patches[index];
        one = home[(index * step + frame) & (PATCHES - 1u)];
        one.place[1] += static_cast<float>(frame) * 0.01f;
      }
      const auto now = kept(shader, patches, PERCENT);
      if (frame == 0) first = now;
      for (uint32_t name = 0; name < PATCHES; ++name) {
        if (now[name] != first[name]) changed[name] = 1;
        if ((now[name] & STILL) != ((now[name] & SWAYING) >> 1)) ++apart;
      }
    }
    return std::pair{static_cast<size_t>(std::accumulate(changed.begin(), changed.end(), 0u)), apart};
  };
  const auto [changed, apart] = frames(shipped.Get());
  const auto [changed_by_order, apart_by_order] = frames(by_order.Get());
  const auto [changed_other, apart_other] = frames(other_key.Get());
  std::printf("F3 60 frames, a still camera: %zu patches come or go; CONTROL the place in the list as the number: %zu\n", changed, changed_by_order);
  verdict(changed == 0 && changed_by_order > 0, "F3");
  std::printf("F4 a patch's two copies apart: %zu times; CONTROL the still copy with another key: %zu\n", apart, apart_other);
  verdict(apart == 0 && apart_other > 0, "F4");
  std::printf("GRASS FADE: %d failed\n", failures);
  return (failures == 0) ? 0 : 1;
}
