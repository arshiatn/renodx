/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Colour charts at 4K (R-631): a test's chart (each pixel one input: a colour at a brightness) tiled over the 3840 x 2160
 * screen, every pixel checked on the GPU against the first tile's (bit for bit), the first tile read back for the test's
 * fits and bars, so they judge the chart they judged at its own size. D3D11, RGBA32F targets.
 */

#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

namespace tw_test {

inline constexpr UINT SCREEN_WIDTH = 3840;
inline constexpr UINT SCREEN_HEIGHT = 2160;

// The chart over the screen: texel (x, y) is the chart's (x % width, y % height); the last column and row of tiles end
// where the screen does.
template <typename Texel>
std::vector<Texel> Tiled(const std::vector<Texel>& chart, UINT width, UINT height) {
  std::vector<Texel> screen(size_t{SCREEN_WIDTH} * SCREEN_HEIGHT);
  for (UINT y = 0; y < SCREEN_HEIGHT; ++y) {
    for (UINT x = 0; x < SCREEN_WIDTH; ++x) {
      screen[(size_t{y} * SCREEN_WIDTH) + x] = chart[((y % height) * width) + (x % width)];
    }
  }
  return screen;
}

// A screen-sized RGBA32F render target the next draw (or a tile check) can read.
struct ScreenTarget {
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
  bool read_by_next_draw = false;  // ReadFirstTile leaves it as drawn (the test clears it after that read)
};

inline ScreenTarget MakeScreenTarget(ID3D11Device* device) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = SCREEN_WIDTH, .Height = SCREEN_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
  ScreenTarget screen;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, screen.texture.GetAddressOf()))
      || FAILED(device->CreateRenderTargetView(screen.texture.Get(), nullptr, screen.target.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(screen.texture.Get(), nullptr, screen.view.GetAddressOf()))) {
    std::printf("tw_test::MakeScreenTarget: no %ux%u RGBA32F target\n", SCREEN_WIDTH, SCREEN_HEIGHT);
    std::exit(2);
  }
  return screen;
}

struct TileCheck {
  uint32_t mismatches = 0;  // screen pixels whose bits differ from the first tile's pixel at (x % width, y % height)
  uint32_t shifted = 0;  // the same against a period one texel wider: the check's control (a chart that varies differs)
};

struct FirstTile {
  std::vector<std::array<float, 4>> texels;  // width x height, row by row
  TileCheck check;
};

// NaN in every channel: a target cleared to it after its check, so a draw that writes nothing leaves every texel the
// same and fails the control.
inline void ClearToNaN(ID3D11DeviceContext* context, const ScreenTarget& screen) {
  constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
  constexpr std::array<float, 4> CLEAR = {NOT_A_NUMBER, NOT_A_NUMBER, NOT_A_NUMBER, NOT_A_NUMBER};
  context->ClearRenderTargetView(screen.target.Get(), CLEAR.data());
}

// Every pixel of a screen-sized view (any 4-channel float format) against its first tile's, bit for bit, on the GPU.
// One device per test binary: the check's shader and counters are made on the first call. Prints the counts on the
// first call, on a mismatch and on the first screen with no shifted difference. Leaves the context's compute stage
// cleared (shader, t0, u0 and b0: a caller's next dispatch binds its own constants again).
inline TileCheck CheckTiles(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11ShaderResourceView* screen,
                            UINT width, UINT height) {
  static ID3D11Device* first_device = nullptr;
  static Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
  static Microsoft::WRL::ComPtr<ID3D11Buffer> counts;
  static Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> counts_view;
  static Microsoft::WRL::ComPtr<ID3D11Buffer> counts_staging;
  const bool first_call = (shader == nullptr);
  if (first_call) {
    first_device = device;
    // A group's counts in groupshared memory, one global add a group per counter.
    constexpr char SOURCE[] = R"(
Texture2D<float4> screen : register(t0);
RWByteAddressBuffer counts : register(u0);
cbuffer Tile : register(b0) { uint2 tile; uint2 size; };
groupshared uint group_counts[2];
[numthreads(16, 16, 1)]
void main(uint2 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
  if (index == 0) { group_counts[0] = 0; group_counts[1] = 0; }
  GroupMemoryBarrierWithGroupSync();
  if (all(id < size)) {
    const uint4 bits = asuint(screen.Load(int3(id, 0)));
    if (any(bits != asuint(screen.Load(int3(id % tile, 0))))) InterlockedAdd(group_counts[0], 1);
    if (any(bits != asuint(screen.Load(int3(id % uint2(tile.x + 1, tile.y), 0))))) InterlockedAdd(group_counts[1], 1);
  }
  GroupMemoryBarrierWithGroupSync();
  if (index == 0) { counts.InterlockedAdd(0, group_counts[0]); counts.InterlockedAdd(4, group_counts[1]); }
})";
    Microsoft::WRL::ComPtr<ID3DBlob> code;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const D3D11_BUFFER_DESC counts_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                           .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_UNORDERED_ACCESS_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                        .Buffer = {.NumElements = 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    if (FAILED(D3DCompile(SOURCE, sizeof(SOURCE) - 1, "tw_tiles", nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                          code.GetAddressOf(), errors.GetAddressOf()))
        || FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()))
        || FAILED(device->CreateBuffer(&counts_desc, nullptr, counts.GetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(counts.Get(), &view_desc, counts_view.GetAddressOf()))
        || FAILED(device->CreateBuffer(&staging_desc, nullptr, counts_staging.GetAddressOf()))) {
      std::printf("tw_test::CheckTiles: no tile check (%s)\n",
                  (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "");
      std::exit(2);
    }
  }
  if (device != first_device) {
    std::printf("tw_test::CheckTiles: another device than the first call's (its shader and counters are that one's)\n");
    std::exit(2);
  }
  const std::array<UINT, 4> tile_constants = {width, height, SCREEN_WIDTH, SCREEN_HEIGHT};
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(tile_constants), .Usage = D3D11_USAGE_DEFAULT,
                                            .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA constants_data = {.pSysMem = tile_constants.data()};
  Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
  if (FAILED(device->CreateBuffer(&constants_desc, &constants_data, constants.GetAddressOf()))) {
    std::printf("tw_test::CheckTiles: no constants\n");
    std::exit(2);
  }
  constexpr std::array<UINT, 4> ZERO = {};
  context->ClearUnorderedAccessViewUint(counts_view.Get(), ZERO.data());
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, &screen);
  context->CSSetUnorderedAccessViews(0, 1, counts_view.GetAddressOf(), nullptr);
  context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->Dispatch((SCREEN_WIDTH + 15) / 16, (SCREEN_HEIGHT + 15) / 16, 1);
  ID3D11ShaderResourceView* const no_view = nullptr;
  ID3D11UnorderedAccessView* const no_access = nullptr;
  ID3D11Buffer* const no_constants = nullptr;
  context->CSSetShaderResources(0, 1, &no_view);
  context->CSSetUnorderedAccessViews(0, 1, &no_access, nullptr);
  context->CSSetConstantBuffers(0, 1, &no_constants);
  context->CSSetShader(nullptr, nullptr, 0);
  context->CopyResource(counts_staging.Get(), counts.Get());
  TileCheck result;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(counts_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::printf("tw_test::CheckTiles: the counts could not be read\n");
    std::exit(2);
  }
  std::memcpy(&result.mismatches, mapped.pData, 4);
  std::memcpy(&result.shifted, static_cast<const uint8_t*>(mapped.pData) + 4, 4);
  context->Unmap(counts_staging.Get(), 0);
  static uint32_t constant_screens = 0;
  if (result.shifted == 0) {
    ++constant_screens;
  }
  if (first_call || result.mismatches != 0 || (result.shifted == 0 && constant_screens == 1)) {
    std::printf("tw_test::CheckTiles: %u of %zu differ; control (one texel wider) %u\n", result.mismatches,
                size_t{SCREEN_WIDTH} * SCREEN_HEIGHT, result.shifted);
  }
  if (result.shifted == 0 && constant_screens == 1) {
    std::printf("tw_test::CheckTiles: a screen without a varying row (later ones not printed; a test that draws them "
                "counts them)\n");
  }
  return result;
}

// CheckTiles on an RGBA32F screen target, its first tile read back; then clears the target to NaN (unless
// `read_by_next_draw`).
inline FirstTile ReadFirstTile(ID3D11Device* device, ID3D11DeviceContext* context, const ScreenTarget& screen,
                               UINT width, UINT height) {
  FirstTile result = {.check = CheckTiles(device, context, screen.view.Get(), width, height)};
  D3D11_TEXTURE2D_DESC tile_desc = {};
  screen.texture->GetDesc(&tile_desc);
  tile_desc.Width = width;
  tile_desc.Height = height;
  tile_desc.Usage = D3D11_USAGE_STAGING;
  tile_desc.BindFlags = 0;
  tile_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> tile;
  if (FAILED(device->CreateTexture2D(&tile_desc, nullptr, tile.GetAddressOf()))) {
    std::printf("tw_test::ReadFirstTile: no %ux%u staging\n", width, height);
    std::exit(2);
  }
  const D3D11_BOX first = {.left = 0, .top = 0, .front = 0, .right = width, .bottom = height, .back = 1};
  context->CopySubresourceRegion(tile.Get(), 0, 0, 0, 0, screen.texture.Get(), 0, &first);
  result.texels.resize(size_t{width} * height);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(tile.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::printf("tw_test::ReadFirstTile: the tile could not be read\n");
    std::exit(2);
  }
  for (UINT y = 0; y < height; ++y) {
    std::memcpy(result.texels.data() + (size_t{y} * width),
                static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), width * 16);
  }
  context->Unmap(tile.Get(), 0);
  if (!screen.read_by_next_draw) {
    ClearToNaN(context, screen);
  }
  return result;
}

}  // namespace tw_test
