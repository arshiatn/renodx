/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <utility>

#include <include/reshade.hpp>

#include "./dlaa.hpp"

// Fog (Experimental, Extra): how thick the game's distance and height fog is, for everything that has it. DeferredFog fogs
// the opaque scene; 1,721 pack shaders in all (water, effects, particles, see-through surfaces, the cloud shadows on the
// ground) compute it, every one from the same numbers in PerFrame (b13, GlobalConstants_DX11.shdh: one dynamic 144-byte
// buffer, filled whole as its clock moves), and every term is linear in them (1: no fog):
//   distance: (end - d) / (end - start), DeferredFog's -d x slope + offset for the same line; height: (y - base) / range.
// So the row changes those numbers in the game's own upload, term -> 1 - strength x (1 - term), and no shader.
namespace divinity2::fog {

// The row: 0 no fog, 1 the game's (its upload left alone).
static float strength = 1.f;

namespace internal {

constexpr UINT PER_FRAME_SLOT = 13;
constexpr UINT PER_FRAME_BYTES = 144;

// PerFrame's floats: FogPropertyMatrix (float4x3, column-major) at c4-c6, Data2 (DeferredFog's own two lines) at c8.
struct DistanceTerm {
  size_t start;
  size_t end;
  size_t slope;
  size_t offset;
};
constexpr std::array<DistanceTerm, 2> DISTANCE_TERMS = {{
    {.start = 18, .end = 22, .slope = 32, .offset = 33},  // the distance fog's
    {.start = 19, .end = 23, .slope = 34, .offset = 35},  // the height fog's
}};
constexpr size_t HEIGHT_BASE = 26;
constexpr size_t HEIGHT_RANGE = 27;

// PerFrame as DeferredFog's last draw had it, only compared (no reference held).
static std::atomic<ID3D11Buffer*> per_frame = nullptr;
static thread_local float* mapped_data = nullptr;

inline void OnMapBufferRegion(reshade::api::device*, reshade::api::resource resource, uint64_t offset, uint64_t,
                              reshade::api::map_access access, void** data) {
  auto* buffer = reinterpret_cast<ID3D11Buffer*>(resource.handle);
  if (strength == 1.f || buffer == nullptr || buffer != per_frame.load(std::memory_order_relaxed) || offset != 0
      || access == reshade::api::map_access::read_only || data == nullptr || *data == nullptr) {
    return;
  }
  // The game makes its buffers again after a display change: another one may sit at the old address until the next fog.
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  if (desc.ByteWidth != PER_FRAME_BYTES) return;
  mapped_data = static_cast<float*>(*data);
}

// Before the native Unmap, while the pointer is still valid.
inline void OnUnmapBufferRegion(reshade::api::device*, reshade::api::resource resource) {
  if (mapped_data == nullptr || reinterpret_cast<ID3D11Buffer*>(resource.handle) != per_frame.load(std::memory_order_relaxed)) return;
  float* values = std::exchange(mapped_data, nullptr);
  // 0 as a millionth: the lines keep a finite end.
  const float scale = std::max(strength, 1e-6f);
  for (const auto& term : DISTANCE_TERMS) {
    values[term.end] = values[term.start] + ((values[term.end] - values[term.start]) / scale);
    values[term.slope] *= scale;
    values[term.offset] = 1.f - (scale * (1.f - values[term.offset]));
  }
  // The height where the fog ends (base + range) stays.
  const float top = values[HEIGHT_BASE] + values[HEIGHT_RANGE];
  values[HEIGHT_RANGE] /= scale;
  values[HEIGHT_BASE] = top - values[HEIGHT_RANGE];
}

inline void OnDestroyDevice(reshade::api::device*) {
  per_frame.store(nullptr, std::memory_order_relaxed);
}

}  // namespace internal

// DeferredFog (before its draw): the game's PerFrame at its b13.
inline void KeepPerFrame(reshade::api::command_list* cmd_list) {
  ID3D11DeviceContext* native = dlaa::internal::ImmediateContext(cmd_list);
  if (native == nullptr) return;
  Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
  native->PSGetConstantBuffers(internal::PER_FRAME_SLOT, 1, buffer.GetAddressOf());
  internal::per_frame.store(buffer.Get(), std::memory_order_relaxed);
}

inline void Install() {
  reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::register_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
  reshade::register_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
  reshade::unregister_event<reshade::addon_event::destroy_device>(internal::OnDestroyDevice);
}

}  // namespace divinity2::fog
