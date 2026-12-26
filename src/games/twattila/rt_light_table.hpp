/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// The place table's buffers and passes (rt_light_table.h: what it is, its layout).

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "./compute_bindings.hpp"
#include "./dlaa_bridge.h"
#include "./rt_light_table.h"

namespace twattila::light_table {

static_assert(RT_LIGHT_TABLE_TORCHES == dlaa_bridge::RT_LISTED_LIGHTS && RT_LIGHT_TABLE_LISTED_BYTES == sizeof(dlaa_bridge::RtLight));
static_assert(offsetof(dlaa_bridge::RtLight, place) == 0 && offsetof(dlaa_bridge::RtLight, reach) == 12);
static_assert(RT_LIGHT_TABLE_TORCHES * 8 <= RT_LIGHT_TABLE_FIRST_MASK + 1 && RT_LIGHT_TABLE_BUCKETS == RT_LIGHT_TABLE_BLOCK * RT_LIGHT_TABLE_BLOCK);

struct CardTable {
  Microsoft::WRL::ComPtr<ID3D11Buffer> table;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> table_view;  // null: no table on this device
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> table_uav;
  Microsoft::WRL::ComPtr<ID3D11Buffer> work;
  Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> work_uav;
  Microsoft::WRL::ComPtr<ID3D11Buffer> list;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> list_view;
  Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
  Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
  bool tried = false;

  // Whether there is a table to fill: all of it made at the first call, tried once a device. `code`: rt_light_table.cs_5_0.hlsl's.
  bool Make(ID3D11Device* device, std::span<const uint8_t> code) {
    if (std::exchange(tried, true)) return table_view != nullptr;
    const auto raw_buffer = [&](UINT bytes, Microsoft::WRL::ComPtr<ID3D11Buffer>* buffer, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>* view,
                                Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>* uav) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes,
                                      .Usage = D3D11_USAGE_DEFAULT,
                                      .BindFlags = ((view != nullptr) ? UINT{D3D11_BIND_SHADER_RESOURCE} : 0u) | ((uav != nullptr) ? UINT{D3D11_BIND_UNORDERED_ACCESS} : 0u),
                                      .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
      if (FAILED(device->CreateBuffer(&desc, nullptr, buffer->ReleaseAndGetAddressOf()))) return false;
      if (uav != nullptr) {
        const D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R32_TYPELESS,
                                                           .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                           .Buffer = {.NumElements = bytes / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
        if (FAILED(device->CreateUnorderedAccessView(buffer->Get(), &uav_desc, uav->ReleaseAndGetAddressOf()))) return false;
      }
      const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS,
                                                         .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
                                                         .BufferEx = {.NumElements = bytes / 4, .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW}};
      return view == nullptr || SUCCEEDED(device->CreateShaderResourceView(buffer->Get(), &view_desc, view->ReleaseAndGetAddressOf()));
    };
    constexpr D3D11_BUFFER_DESC CONSTANTS = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (code.empty() || FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateBuffer(&CONSTANTS, nullptr, constants.ReleaseAndGetAddressOf()))
        || !raw_buffer(static_cast<UINT>(sizeof(dlaa_bridge::RtLight) * RT_LIGHT_TABLE_TORCHES), &list, &list_view, nullptr)
        || !raw_buffer(RT_LIGHT_TABLE_WORK_BYTES, &work, nullptr, &work_uav) || !raw_buffer(RT_LIGHT_TABLE_BYTES, &table, &table_view, &table_uav)) {
      *this = {.tried = true};
    }
    return table_view != nullptr;
  }

  // The table of `lights`, a frame's whole list (RT_LISTED_LIGHTS at most), after a true Make: made anew each time, nothing of the last
  // one stays valid [NV: vk_gltf_renderer ec55fd4 shaders/shaderio.h:348]. It must not be bound for reading.
  void Fill(ID3D11DeviceContext* native, std::span<const dlaa_bridge::RtLight> lights) {
    const auto count = static_cast<UINT>(lights.size());
    if (count != 0) {
      const D3D11_BOX box = {.right = count * RT_LIGHT_TABLE_LISTED_BYTES, .bottom = 1, .back = 1};
      native->UpdateSubresource(list.Get(), 0, &box, lights.data(), 0, 0);
    }
    constexpr std::array<UINT, 4> NO_COUNTS = {};
    native->ClearUnorderedAccessViewUint(work_uav.Get(), NO_COUNTS.data());
    const ComputeBindings<1, 1, 2> game_bindings(native);
    const std::array uavs = {table_uav.Get(), work_uav.Get()};
    native->CSSetShader(shader.Get(), nullptr, 0);
    native->CSSetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data(), nullptr);
    native->CSSetShaderResources(0, 1, list_view.GetAddressOf());
    native->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    const UINT torch_groups = (count + RT_LIGHT_TABLE_BLOCK - 1) / RT_LIGHT_TABLE_BLOCK;
    constexpr UINT BUCKET_GROUPS = RT_LIGHT_TABLE_BUCKETS / RT_LIGHT_TABLE_BLOCK;
    for (const auto& [phase, groups] : {std::pair{RT_LIGHT_TABLE_COUNT, torch_groups}, {RT_LIGHT_TABLE_BLOCKS, BUCKET_GROUPS}, {RT_LIGHT_TABLE_SUMS, 1u},
                                        {RT_LIGHT_TABLE_ADD, BUCKET_GROUPS}, {RT_LIGHT_TABLE_SCATTER, torch_groups}}) {
      if (groups == 0) continue;
      const std::array<uint32_t, 4> pass = {phase, count};
      native->UpdateSubresource(constants.Get(), 0, nullptr, pass.data(), 0, 0);
      native->Dispatch(groups, 1, 1);
    }
  }
};

}  // namespace twattila::light_table
