/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// The soldiers' draws (Attila, R-2397): what a draw records of its instances for the passes that make their motion after the
// draws (soldier_lists.cs, soldier_past.cs).
namespace twattila::soldier_motion {

using Microsoft::WRL::ComPtr;

// What a soldier's draw binds beside the other moving draws' bindings: the geometry shader that numbers its triangles (null:
// the vertex shader does) and the constants with its first record (null: none of both, today's path), where they start and
// how many (D3D11.1's offsets; both 0: bound without).
struct Bindings {
  ComPtr<ID3D11GeometryShader> geometry_shader;
  ComPtr<ID3D11Buffer> record;
  UINT first = 0;
  UINT count = 0;
};

// A draw's records start at a multiple of BLOCK (soldier_past.hlsli SOLDIER_BLOCK); a record's bytes (motion_unit_point.vs) and
// typed texels; room for the first frame's; a record's number is drawn as a float, exact up to MOST_RECORDS.
constexpr UINT BLOCK = 64;
constexpr UINT RECORD_BYTES = 64;
constexpr UINT RECORD_TEXELS = 4;
constexpr UINT FIRST_CAPACITY = 1u << 16;
constexpr UINT MOST_RECORDS = 1u << 24;
// A block's constants, bound by offset: D3D11.1's unit of offsets and counts.
constexpr UINT FIRST_RECORD_CONSTANTS = 16;

// The records of this frame and the last (in turn), and where a draw's start: `first_records` holds BLOCK x k at
// FIRST_RECORD_CONSTANTS x k for every block, written once, so a draw binds its own by offset and nothing is written for it.
struct Records {
  struct Side {
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> srv;
    UINT capacity = 0;
    UINT count = 0;  // up to the last draw's last record
    uint64_t frame = UINT64_MAX;
  };
  std::array<Side, 2> sides;
  size_t index = 0;  // this frame's side
  ComPtr<ID3D11Buffer> first_records;
  UINT first_blocks = 0;
  UINT grown = 0;  // times a side was made larger inside a frame
};

// Room for a draw's `instances` in frame `frame`, its first record in `first`: a side too small is made anew at least twice as
// large, its records so far copied on the GPU. Failed: that draw has no records, what is there stays.
inline HRESULT TakeRecords(ID3D11Device* device, ID3D11DeviceContext* native, uint64_t frame, UINT instances, Records* records, UINT* first) {
  if (records->sides[records->index].frame != frame) {
    records->index ^= 1;
    auto& next = records->sides[records->index];
    next.count = 0;
    next.frame = frame;
  }
  auto& side = records->sides[records->index];
  const uint64_t start = (uint64_t{side.count} + BLOCK - 1) / BLOCK * BLOCK;
  const uint64_t end = start + instances;
  if (end > MOST_RECORDS) return E_OUTOFMEMORY;
  if (end > side.capacity) {
    // As large as the other side: what last frame needed, this one mostly does.
    uint64_t capacity = std::max({FIRST_CAPACITY, side.capacity, records->sides[records->index ^ 1].capacity});
    while (capacity < end) capacity *= 2;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(capacity * RECORD_BYTES), .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE};
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    view.Buffer.NumElements = static_cast<UINT>(capacity * RECORD_TEXELS);
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> srv;
    if (const HRESULT result = device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()); FAILED(result)) return result;
    if (const HRESULT result = device->CreateShaderResourceView(buffer.Get(), &view, srv.GetAddressOf()); FAILED(result)) return result;
    if (side.count != 0) {
      const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = side.count * RECORD_BYTES, .bottom = 1, .back = 1};
      native->CopySubresourceRegion(buffer.Get(), 0, 0, 0, 0, side.buffer.Get(), 0, &box);
      ++records->grown;
    }
    side.buffer = std::move(buffer);
    side.srv = std::move(srv);
    side.capacity = static_cast<UINT>(capacity);
  }
  if (const UINT blocks = side.capacity / BLOCK; blocks > records->first_blocks) {
    std::vector<uint32_t> constants(size_t{blocks} * FIRST_RECORD_CONSTANTS * 4);
    for (size_t block = 0; block < blocks; ++block) {
      constants[block * FIRST_RECORD_CONSTANTS * 4] = static_cast<uint32_t>(block * BLOCK);
    }
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(constants.size() * sizeof(uint32_t)), .Usage = D3D11_USAGE_IMMUTABLE,
                                    .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = constants.data()};
    ComPtr<ID3D11Buffer> buffer;
    if (const HRESULT result = device->CreateBuffer(&desc, &data, buffer.GetAddressOf()); FAILED(result)) return result;
    records->first_records = std::move(buffer);
    records->first_blocks = blocks;
  }
  *first = static_cast<UINT>(start);
  side.count = static_cast<UINT>(end);
  return S_OK;
}

}  // namespace twattila::soldier_motion
