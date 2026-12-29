/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "../dlaa_bridge.h"

// Recorder builds' check of the draws' materials (test/tw_placed_materials): RENODX_TW_TEST_HIT_READ names a mapping of the
// test's, a HitReadBlock. Each trace whose frame it asks for sends its rays into the scene just built and gives back what a hit reads there.
// RENODX_TW_TEST_LAYER_READ names another, for the see-through layers' requests and their own scene.
namespace twattila::dlaa_helper {

// rt_hit_read.hlsl's.
struct HitReadRay {
  std::array<float, 3> origin = {};
  float reach = 0.f;
  std::array<float, 3> direction = {};
  uint32_t ring = 0;  // rt_hit_decoded.hlsl's: 1: asked as of last frame's scene; more: the cone's angle, a float's bits
};
struct HitReadAnswer {
  std::array<uint32_t, 4> hit = {};
  std::array<std::array<uint32_t, 4>, 4> instance = {};  // the entry's
  uint32_t entry_surface = 0;
  std::array<uint32_t, 3> lights = {};
  std::array<std::array<float, 4>, 3> rows = {};
  uint32_t material = 0;  // the surface's
  uint32_t blend = 0;
  uint32_t flags = 0;
  uint32_t layout = 0;
  uint32_t rock_blends = 0;
  uint32_t first_vertex = 0;  // of what is captured as drawn, as the two below
  uint32_t first_value = 0;
  uint32_t instance_corners = 0;
  std::array<uint32_t, 24> constants = {};
  dlaa_bridge::RtMaterial record;
  std::array<std::array<uint32_t, 8>, 3> corners = {};
  std::array<uint32_t, 104> blend_constants = {};
  uint32_t entries_first = 0;  // the frame's
  std::array<float, 3> camera = {};
  std::array<float, dlaa_bridge::RT_FRAME_VALUES> frame_values = {};
  float level_bias = 0.f;
  std::array<uint32_t, 2> frame_padding = {};
  std::array<float, 4> texel = {};
  std::array<uint32_t, 4> texture = {};
  std::array<float, 4> fine = {};
};
// rt_hit_decoded.hlsl's: the hit as the paths read it.
struct HitReadDecoded {
  std::array<float, 24> result = {};  // tw_rt_material/bench.hpp Result
  std::array<float, 3> face = {};
  uint32_t state = 0;  // HIT_READ_*
  std::array<float, 3> shading = {};
  uint32_t form = 0;
  float opacity = 0.f;  // how thick a leaf is there
  std::array<uint32_t, 2> unused = {};
  uint32_t met_numbers = 0;  // of HIT_READ_NUMBERS pixels, how many meet something along the ray
  std::array<uint32_t, 4> finest = {};  // the finest mip there of the colour map, the normal map, slice 2 of each decal array; UINT32_MAX: none
};
constexpr uint32_t HIT_READ_NUMBERS = 4096;
constexpr uint32_t HIT_READ_MET = 1;
constexpr uint32_t HIT_READ_THERE = 2;
constexpr uint32_t HIT_READ_MISSING = 4;
constexpr uint32_t HIT_READ_ASKED = 8;  // a ray had to ask the alpha test
static_assert(sizeof(HitReadRay) == 32 && sizeof(HitReadAnswer) == 1056 && sizeof(HitReadDecoded) == 160);

constexpr uint32_t HIT_READ_RAYS = 256;
struct HitReadBlock {
  uint32_t asked_frame = 0;  // Shared::rt_frame
  uint32_t ray_count = 0;
  uint32_t planted = 0;  // HIT_READ_HALF_*
  uint32_t answered_frame = 0;  // written last
  uint32_t ring_first = 0;      // that trace's first surface in the ring
  uint32_t decoded = 0;         // 1: the answers are HitReadDecoded, one behind the other
  std::array<uint32_t, 2> padding = {};
  std::array<HitReadRay, HIT_READ_RAYS> rays;
  std::array<HitReadAnswer, HIT_READ_RAYS> answers;
};
// Planted faults: the half the entries are read from by the frame's number, even or odd, not by the last rt_place's.
constexpr uint32_t HIT_READ_HALF_EVEN = 1;
constexpr uint32_t HIT_READ_HALF_ODD = 2;

class HitReadTest {
 public:
  explicit HitReadTest(const wchar_t* variable) : variable_(variable) {}
  // The mapping's block if this trace's frame is asked for. `buffer`, `pipeline`: RtScene12's Buffer, and MakePso for this pass (0) and for rt_hit_decoded (1).
  template <typename MakeBuffer, typename MakePipeline>
  bool Asked(uint32_t frame, const MakeBuffer& buffer, const MakePipeline& pipeline) {
    if (!looked_) {
      looked_ = true;
      std::array<wchar_t, 128> name = {};
      if (GetEnvironmentVariableW(variable_, name.data(), static_cast<DWORD>(name.size())) == 0) return false;
      if (HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.data()); mapping != nullptr) {
        block_ = static_cast<HitReadBlock*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(HitReadBlock)));
        CloseHandle(mapping);
      }
      rays_ = buffer(sizeof(HitReadBlock::rays), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
      answers_ = buffer(sizeof(HitReadBlock::answers), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
      readback_ = buffer(sizeof(HitReadBlock::answers), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
      if (!rays_ || !answers_ || !readback_ || !pipeline(0, &pipelines_[0]) || !pipeline(1, &pipelines_[1]) || FAILED(rays_->Map(0, nullptr, &rays_data_)) || FAILED(readback_->Map(0, nullptr, &readback_data_))) {
        block_ = nullptr;
      }
    }
    pending_ = block_ != nullptr && std::atomic_ref(block_->asked_frame).load(std::memory_order_acquire) == frame && block_->ray_count != 0;
    return pending_;
  }

  // With the trace's tables, scene, b0 (its first word is the frame's number that FadeNumber asks) and camera bound, and the rays' and the answers'
  // root views the two given. The caller waits for the list, then Give.
  void Read(ID3D12GraphicsCommandList* list, uint32_t frame, uint32_t capacity, uint32_t ring_first, UINT rays_root, UINT answers_root, UINT constants_root) {
    count_ = std::min(block_->ray_count, HIT_READ_RAYS);
    ring_first_ = ring_first;
    std::memcpy(rays_data_, block_->rays.data(), count_ * sizeof(HitReadRay));
    const uint32_t half = (frame + (block_->planted == HIT_READ_HALF_ODD ? 1u : 0u)) & 1u;
    const std::array<uint32_t, 2> constants = {count_, block_->planted != 0 ? half * capacity : 0xFFFFFFFEu};
    list->SetPipelineState(pipelines_[block_->decoded != 0 ? 1 : 0].Get());
    list->SetComputeRootShaderResourceView(rays_root, rays_->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(answers_root, answers_->GetGPUVirtualAddress());
    list->SetComputeRoot32BitConstants(constants_root, static_cast<UINT>(constants.size()), constants.data(), 0);
    D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                      .Transition = {.pResource = answers_.Get(), .StateBefore = D3D12_RESOURCE_STATE_COMMON, .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
    list->ResourceBarrier(1, &barrier);
    list->Dispatch(count_, 1, 1);
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &barrier);
    list->CopyBufferRegion(readback_.Get(), 0, answers_.Get(), 0, count_ * sizeof(HitReadAnswer));
  }

  // Whether the trace just sent has answers to wait for.
  [[nodiscard]] bool Pending() const { return pending_; }
  void Give(uint32_t frame) {
    pending_ = false;
    std::memcpy(block_->answers.data(), readback_data_, count_ * sizeof(HitReadAnswer));
    block_->ring_first = ring_first_;
    std::atomic_ref(block_->answered_frame).store(frame, std::memory_order_release);
  }

 private:
  const wchar_t* variable_;
  bool looked_ = false;
  bool pending_ = false;
  HitReadBlock* block_ = nullptr;
  uint32_t count_ = 0;
  uint32_t ring_first_ = 0;
  void* rays_data_ = nullptr;
  void* readback_data_ = nullptr;
  std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, 2> pipelines_;
  Microsoft::WRL::ComPtr<ID3D12Resource> rays_;
  Microsoft::WRL::ComPtr<ID3D12Resource> answers_;
  Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
};

}  // namespace twattila::dlaa_helper
