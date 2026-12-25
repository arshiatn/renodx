/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <vector>

namespace twattila {

// A texture whose levels are written one by one and read together.
struct LevelledTexture {
  std::array<UINT, 2> size = {};
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
  std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> level_views;
  std::vector<Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>> level_uavs;
};

// `*made` at this size and format, made again where it is not (then its content is 0). False: not available.
inline bool MakeLevels(ID3D11Device* device, std::array<UINT, 2> size, UINT levels, DXGI_FORMAT format, LevelledTexture* made) {
  if (made->view && made->size == size && made->format == format) return true;
  *made = {};
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = size[0],
      .Height = size[1],
      .MipLevels = levels,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
  };
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  bool complete = SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
                  && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, made->view.GetAddressOf()));
  for (UINT level = 0; complete && level < levels; ++level) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
        .Format = format,
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MostDetailedMip = level, .MipLevels = 1},
    };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {
        .Format = format,
        .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D,
        .Texture2D = {.MipSlice = level},
    };
    complete = SUCCEEDED(device->CreateShaderResourceView(texture.Get(), &view, made->level_views.emplace_back().GetAddressOf()))
               && SUCCEEDED(device->CreateUnorderedAccessView(texture.Get(), &uav, made->level_uavs.emplace_back().GetAddressOf()));
  }
  if (!complete) {
    *made = {};
    return false;
  }
  made->size = size;
  made->format = format;
  return true;
}

}  // namespace twattila
