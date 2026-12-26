/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>

#include "./vertex_fetch.hpp"

namespace twattila::rt_terrain {

// A rock's draw, the same in the depth pass (which ray tracing's capture sees) and in the pass that has its material and blend state.
struct RockKey {
  std::array<ID3D11Buffer*, 4> vertex_buffers = {};
  std::array<UINT, 4> offsets = {};
  ID3D11Buffer* index_buffer = nullptr;
  UINT index_offset = 0;
  UINT first = 0;
  UINT count = 0;
  INT base_vertex = 0;
  UINT first_instance = 0;
  UINT instances = 0;

  bool operator==(const RockKey&) const = default;
  // Its triangles, wherever its instances lie.
  [[nodiscard]] bool SameMesh(const RockKey& other) const {
    return vertex_buffers[0] == other.vertex_buffers[0] && offsets[0] == other.offsets[0] && index_buffer == other.index_buffer && index_offset == other.index_offset
           && first == other.first && count == other.count && base_vertex == other.base_vertex;
  }
};

// `first`, `count`, `base_vertex`, `first_instance`, `instances`: the draw's; what is bound completes it.
inline RockKey ReadRockKey(ID3D11DeviceContext* context, RockKey draw) {
  std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, 4> vertex_buffers;
  std::array<UINT, 4> strides = {};
  std::array<ID3D11Buffer*, 4> bound = {};
  context->IAGetVertexBuffers(0, static_cast<UINT>(bound.size()), bound.data(), strides.data(), draw.offsets.data());
  Microsoft::WRL::ComPtr<ID3D11Buffer> index_buffer;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  context->IAGetIndexBuffer(index_buffer.GetAddressOf(), &format, &draw.index_offset);
  if (const auto game = vertex_fetch::GameIndexBuffer({.buffer = index_buffer.Get(), .format = format, .offset = draw.index_offset}); game.buffer != index_buffer.Get()) {
    index_buffer = game.buffer;
    format = game.format;
    draw.index_offset = game.offset;
  }
  // Compared within the frame only, never followed: the references go back.
  for (size_t slot = 0; slot < bound.size(); ++slot) {
    draw.vertex_buffers[slot] = bound[slot];
    vertex_buffers[slot].Attach(bound[slot]);
  }
  draw.index_buffer = index_buffer.Get();
  return draw;
}

}  // namespace twattila::rt_terrain
