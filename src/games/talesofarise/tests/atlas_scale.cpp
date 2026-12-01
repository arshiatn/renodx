/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Ray Tracing in the Helper's masks (twattila/rt_atlas.cs_5_0.hlsl with rt_core AtlasScale) on WARP: a masked prepass
 * draw's opacity mask copied into an atlas slice times the material's opacity factor (its register's component + 1 in
 * the copy's constants) gives the helper's test at 0.3333 the game's verdict (alpha x factor below 0.3333 discarded)
 * on every texel, for factors below and above 1 and at 0 (the component copied as rt_core's AtlasSlice does), and no
 * scale copies the alpha byte for byte. Control: the alpha as it is (no scale, the old copy) gets texels wrong at
 * factors other than 1. Run by test/tw_tales_unit (after the talesofarise target); its argument is the
 * add-on's source folder.
 */

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "./warp.hpp"

namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT MASK_SIZE = 8;
constexpr UINT SLICE = 1;
constexpr float CUTOFF = 0.3333f;  // ray_tracing.hpp LEAF_CUTOFF, the game's clip value

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: atlas_scale <src/games/talesofarise>");
    const std::filesystem::path source = argv[1];
    ComPtr<ID3D11DeviceContext> context;
    const ComPtr<ID3D11Device> device = warp::Device(&context);
    const auto code = warp::Compile(source / ".." / "twattila" / "rt_atlas.cs_5_0.hlsl", "cs_5_0");
    ComPtr<ID3D11ComputeShader> shader;
    warp::Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()));

    // The mask: alphas over 0-1 kept away from the cut-offs below (an R8 atlas holds 1/255 steps).
    std::vector<float> texels(MASK_SIZE * MASK_SIZE * 4, 0.f);
    std::vector<float> alphas(MASK_SIZE * MASK_SIZE);
    for (UINT index = 0; index < MASK_SIZE * MASK_SIZE; ++index) {
      alphas[index] = (static_cast<float>(index) + 0.37f) / static_cast<float>(MASK_SIZE * MASK_SIZE);
      texels[(index * 4) + 3] = alphas[index];
    }
    const D3D11_TEXTURE2D_DESC mask_desc = {.Width = MASK_SIZE, .Height = MASK_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA mask_data = {.pSysMem = texels.data(), .SysMemPitch = MASK_SIZE * 16};
    ComPtr<ID3D11Texture2D> mask;
    ComPtr<ID3D11ShaderResourceView> mask_view;
    warp::Check(device->CreateTexture2D(&mask_desc, &mask_data, mask.GetAddressOf()));
    warp::Check(device->CreateShaderResourceView(mask.Get(), nullptr, mask_view.GetAddressOf()));

    // The material register (the draw's constant buffer): factors 0.5, 2, 0 and 4 in x - w. rt_core copies the one
    // component into its scale buffer's x.
    const std::array<float, 4> factors = {0.5f, 2.f, 0.f, 4.f};
    const D3D11_BUFFER_DESC material_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA material_data = {.pSysMem = factors.data()};
    ComPtr<ID3D11Buffer> material;
    warp::Check(device->CreateBuffer(&material_desc, &material_data, material.GetAddressOf()));
    const D3D11_BUFFER_DESC scale_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Buffer> scale;
    warp::Check(device->CreateBuffer(&scale_desc, nullptr, scale.GetAddressOf()));
    D3D11_SHADER_RESOURCE_VIEW_DESC scale_view_desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    scale_view_desc.Buffer.NumElements = 1;
    ComPtr<ID3D11ShaderResourceView> scale_view;
    warp::Check(device->CreateShaderResourceView(scale.Get(), &scale_view_desc, scale_view.GetAddressOf()));

    // The atlas as the bridge's (R8 unorm slices).
    const D3D11_TEXTURE2D_DESC atlas_desc = {.Width = MASK_SIZE, .Height = MASK_SIZE, .MipLevels = 1, .ArraySize = 2, .Format = DXGI_FORMAT_R8_UNORM,
                                             .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    ComPtr<ID3D11Texture2D> atlas;
    ComPtr<ID3D11UnorderedAccessView> atlas_uav;
    warp::Check(device->CreateTexture2D(&atlas_desc, nullptr, atlas.GetAddressOf()));
    warp::Check(device->CreateUnorderedAccessView(atlas.Get(), nullptr, atlas_uav.GetAddressOf()));
    D3D11_TEXTURE2D_DESC read_desc = atlas_desc;
    read_desc.Usage = D3D11_USAGE_STAGING;
    read_desc.BindFlags = 0;
    read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> read;
    warp::Check(device->CreateTexture2D(&read_desc, nullptr, read.GetAddressOf()));

    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
                                             .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    warp::Check(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()));
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> constants;
    warp::Check(device->CreateBuffer(&constants_desc, nullptr, constants.GetAddressOf()));

    // The slice rt_atlas writes for `component` (rt_core's AtlasScale::component: the register's component + 1, 0 none).
    const auto copy = [&](uint32_t component) {
      if (component != 0) {
        const UINT left = (component - 1) * 4;  // rt_core AtlasSlice's box (the register at offset 0)
        const D3D11_BOX scale_register = {.left = left, .top = 0, .front = 0, .right = left + 4, .bottom = 1, .back = 1};
        context->CopySubresourceRegion(scale.Get(), 0, 0, 0, 0, material.Get(), 0, &scale_register);
      }
      const std::array<uint32_t, 4> values = {SLICE, 0u, MASK_SIZE, component};
      context->UpdateSubresource(constants.Get(), 0, nullptr, values.data(), 0, 0);
      const std::array<ID3D11ShaderResourceView*, 2> views = {mask_view.Get(), scale_view.Get()};
      context->CSSetShader(shader.Get(), nullptr, 0);
      context->CSSetShaderResources(0, 2, views.data());
      context->CSSetSamplers(0, 1, sampler.GetAddressOf());
      context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, atlas_uav.GetAddressOf(), nullptr);
      context->Dispatch(MASK_SIZE / 8, MASK_SIZE / 8, 1);
      context->CopyResource(read.Get(), atlas.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      warp::Check(context->Map(read.Get(), SLICE, D3D11_MAP_READ, 0, &mapped));
      std::vector<float> slice(MASK_SIZE * MASK_SIZE);
      for (UINT y = 0; y < MASK_SIZE; ++y) {
        for (UINT x = 0; x < MASK_SIZE; ++x) slice[(y * MASK_SIZE) + x] = static_cast<const uint8_t*>(mapped.pData)[(y * mapped.RowPitch) + x] / 255.f;
      }
      context->Unmap(read.Get(), SLICE);
      return slice;
    };
    // Texels whose helper verdict (atlas at or past the cut-off) differs from the game's (alpha x factor at or past it).
    const auto wrong = [&](const std::vector<float>& slice, float factor) {
      int count = 0;
      for (UINT index = 0; index < MASK_SIZE * MASK_SIZE; ++index) count += ((slice[index] >= CUTOFF) != (alphas[index] * factor >= CUTOFF)) ? 1 : 0;
      return count;
    };

    int failures = 0;
    const auto expect = [&](bool passed, const std::string& what) {
      std::cout << (passed ? "ok   " : "FAIL ") << what << "\n";
      failures += passed ? 0 : 1;
    };
    const std::vector<float> unscaled = copy(0);
    expect(wrong(unscaled, 1.f) == 0, "no scale: the alpha as it is (factor 1)");
    int unscaled_changed = 0;
    for (UINT index = 0; index < MASK_SIZE * MASK_SIZE; ++index) {
      unscaled_changed += (std::lround(unscaled[index] * 255.f) != std::lround(alphas[index] * 255.f)) ? 1 : 0;
    }
    expect(unscaled_changed == 0, "no scale: every byte the raw alpha quantised (" + std::to_string(unscaled_changed) + " differ)");
    for (uint32_t component = 0; component < 4; ++component) {
      const int scaled_wrong = wrong(copy(component + 1), factors[component]);
      const int raw_wrong = wrong(unscaled, factors[component]);
      expect(scaled_wrong == 0, "factor " + std::to_string(factors[component]) + ": every texel the game's verdict (" + std::to_string(scaled_wrong) + " wrong)");
      expect(raw_wrong > 0, "control, factor " + std::to_string(factors[component]) + ": the raw alpha gets " + std::to_string(raw_wrong) + " texels wrong");
    }
    std::cout << (failures == 0 ? "atlas_scale: all passed\n" : "atlas_scale: FAILED\n");
    return (failures == 0) ? 0 : 1;
  } catch (const std::exception& error) {
    std::cerr << "atlas_scale: " << error.what() << "\n";
    return 1;
  }
}
