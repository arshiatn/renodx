/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke for a test's paths and reflections: a few cards as the helper has them (their quads and words in the scene's pools, a box a card
// in smoke_scene). tw_smoke_rays holds the add-on's and the helper's own passes that make them, from the game's particles.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

#include <d3d12.h>
#include <windows.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

namespace tw_test {

using Place = std::array<float, 3>;

struct SmokeCard {
  Place middle;
  Place side;  // halves, as the card stands (`kind` 2) or as it faces the sun (0)
  Place up;
  uint32_t kind = 2;           // smoke_words.hlsli: 0 turns to its viewer, 2 stands in the world
  float opacity = 0.6f;
  float radius = 0.1f;         // half its soft sphere's chord
  float own_light = 1.f;       // light of its own in place of the scene's; from 1 on all of it. 1 is exact in the words
  float glow = 0.f;            // the strength of its picture's second colour; 1 is exact in the words
  uint32_t picture = 0xFFFFu;  // SMOKE_WHOLE: white, opaque all over
  std::array<float, 3> colour = {1.f, 1.f, 1.f};
  std::array<float, 4> cell = {0.f, 0.f, 1.f, 1.f};  // its corner in the picture and its size; exact in whole 1 / 1024
  std::array<float, 2> next_cell = {};
  float mix = 0.f;  // the next cell's part, exact in whole 1 / 31
  uint32_t sun_step = 0;  // the sun's share: 2^((step - 63) / 10) of its colour; 0: 0.013
};

struct SmokeScene {
  Microsoft::WRL::ComPtr<ID3D12Resource> boxes;
  Microsoft::WRL::ComPtr<ID3D12Resource> blas;
  Microsoft::WRL::ComPtr<ID3D12Resource> instances;
  Microsoft::WRL::ComPtr<ID3D12Resource> tlas;  // smoke_scene
  // The pools with a scene's solids first (record 0), the smoke behind them (record 1); then MakeSmokeScene's `more_records`.
  Microsoft::WRL::ComPtr<ID3D12Resource> records;
  Microsoft::WRL::ComPtr<ID3D12Resource> uv_pool;
  Microsoft::WRL::ComPtr<ID3D12Resource> position_pool;
};

// smoke_words.hlsli PackSmokeWords, the pivot in the card's middle.
inline std::array<uint32_t, 6> PackSmokeWords(const SmokeCard& card) {
  const auto half = [](float value) { return uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(value)}; };
  const uint32_t own_light = (card.own_light > 0.f) ? static_cast<uint32_t>(std::clamp(std::round((std::log2(card.own_light) * 4.f) + 32.f), 1.f, 63.f)) : 0u;
  const uint32_t glow = (card.glow > 0.f) ? static_cast<uint32_t>(std::clamp(std::round((std::log2(card.glow) * 3.f) + 11.f), 1.f, 31.f)) : 0u;
  const auto steps = [](float value, float count) { return static_cast<uint32_t>(std::round(value * count)); };
  return {steps(card.cell[0], 1024.f) | (card.sun_step << 10) | (half(1.f + card.cell[1]) << 16), steps(card.next_cell[0], 1024.f) | (own_light << 10) | (half(1.f + card.next_cell[1]) << 16),
          half(1.f + card.cell[2]) | (half(1.f + card.cell[3]) << 16), half(card.radius) | (half(1.f + card.opacity) << 16),
          card.picture | ((0x3C00u | (steps(card.mix, 31.f) << 5) | glow) << 16),
          card.kind | (steps(card.colour[0], 15.f) << 2) | (steps(card.colour[1], 31.f) << 6) | (steps(card.colour[2], 31.f) << 11) | ((0x3C00u | (15u << 5) | 15u) << 16)};
}

// `solids`: the scene's own corners, three a triangle. `toward_sun`: the sun texture's first texel. `upload(data, bytes)`: a buffer with
// them; `buffer(bytes, structure)`: one the graphics card writes; `run()`: `list` run to its end. `more_records`: of solids that are more than
// one mesh, from the third on.
template <typename Upload, typename Buffer, typename Run>
SmokeScene MakeSmokeScene(ID3D12Device5* device, ID3D12GraphicsCommandList4* list, std::span<const Place> solids, std::span<const SmokeCard> cards, const Place& toward_sun,
                          const Upload& upload, const Buffer& buffer, const Run& run, std::span<const std::array<uint32_t, 4>> more_records = {}) {
  SmokeScene scene;
  std::vector<Place> corners(solids.begin(), solids.end());
  std::vector<uint32_t> words(solids.size());
  std::vector<D3D12_RAYTRACING_AABB> boxes;
  for (const SmokeCard& card : cards) {
    // Its quad a radius toward the sun, in rt_smoke_cards' order.
    const auto corner = [&](float side, float up) {
      Place place;
      for (size_t axis = 0; axis < 3; ++axis) place[axis] = card.middle[axis] + (side * card.side[axis]) + (up * card.up[axis]) + (toward_sun[axis] * card.radius);
      return place;
    };
    corners.insert(corners.end(), {corner(-1.f, -1.f), corner(1.f, -1.f), corner(1.f, 1.f), corner(-1.f, -1.f), corner(1.f, 1.f), corner(-1.f, 1.f)});
    const std::array<uint32_t, 6> packed = PackSmokeWords(card);
    words.insert(words.end(), packed.begin(), packed.end());
    const float half = std::hypot(std::hypot(card.side[0], card.side[1], card.side[2]), std::hypot(card.up[0], card.up[1], card.up[2]));
    boxes.push_back({card.middle[0] - half, card.middle[1] - half, card.middle[2] - half, card.middle[0] + half, card.middle[1] + half, card.middle[2] + half});
  }
  const uint32_t first = static_cast<uint32_t>(solids.size());
  constexpr uint32_t RECORD_SMOKE = 4;  // rt_scene.hlsli
  constexpr uint32_t RECORD_SMOKE_CARDS = 128;
  std::vector<std::array<uint32_t, 4>> records = {{}, {first, first / 3, (RECORD_SMOKE | RECORD_SMOKE_CARDS) << 16, 0}};
  records.insert(records.end(), more_records.begin(), more_records.end());
  scene.records = upload(records.data(), records.size() * sizeof(records[0]));
  scene.uv_pool = upload(words.data(), words.size() * sizeof(words[0]));
  scene.position_pool = upload(corners.data(), corners.size() * sizeof(corners[0]));
  scene.boxes = upload(boxes.data(), boxes.size() * sizeof(boxes[0]));

  const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    const Microsoft::WRL::ComPtr<ID3D12Resource> made = buffer(sizes.ResultDataMaxSizeInBytes, true);
    const Microsoft::WRL::ComPtr<ID3D12Resource> scratch = buffer(sizes.ScratchDataSizeInBytes, false);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {.DestAccelerationStructureData = made->GetGPUVirtualAddress(), .Inputs = inputs,
                                                                     .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    run();
    return made;
  };
  const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
      .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_PROCEDURAL_PRIMITIVE_AABBS, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,
      .AABBs = {.AABBCount = boxes.size(), .AABBs = {.StartAddress = scene.boxes->GetGPUVirtualAddress(), .StrideInBytes = sizeof(boxes[0])}}};
  scene.blas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
  D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceID = 1, .InstanceMask = 0x04, .AccelerationStructure = scene.blas->GetGPUVirtualAddress()};  // SMOKE_BOXES
  instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
  scene.instances = upload(&instance, sizeof(instance));
  scene.tlas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                      .InstanceDescs = scene.instances->GetGPUVirtualAddress()});
  return scene;
}

}  // namespace tw_test
