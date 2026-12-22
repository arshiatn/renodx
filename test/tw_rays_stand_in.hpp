/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// The rays' helper as a stand-in for the capture tests, with its rules (dlaa_helper/rt_d3d12.hpp, rt_place.cs_6_5.hlsl): a still mesh
// stays until it is not drawn for 300 frames, one captured again under its key is replaced; dynamic ones are the frame's alone; a placed
// one (RT_INSTANCED) stands where its rows of the frame put it, by its build rows, and where the frame before did if the frame doesn't
// say that it moves (RT_PLACE_MOVING).
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"

// The helper's stand-in, in place of the two calls that would start and ask the real one.
namespace twattila::dlaa_bridge {
struct TestScene {
  using Corner = std::array<float, 3>;
  using Triangle = std::array<Corner, 3>;
  using Rows = std::array<float, 12>;  // rows 0-2, the place in their fourth
  struct Still {
    uint64_t drawn = 0;
    std::vector<Triangle> triangles;
    bool placed = false;
    Rows build = {};
    std::vector<Rows> instances;  // from the build's space to where they stand
  };
  std::map<uint64_t, Still> still;
  std::vector<Triangle> moving;
  uint64_t frame = 0;
  uint32_t still_captures = 0;  // this frame's, with triangles
  uint32_t still_triangles = 0;
  uint32_t moving_triangles = 0;
  bool read = true;  // the vertices, not the counts alone
};
static TestScene test_scene;

template <typename... Rest>
bool PrepareForTest(ID3D11Device*, UINT, UINT, Rest...) {
  return true;
}

// As rt_place's DrawnInstance: the rows now over the build's; false: left out.
inline bool InstanceRows(const TestScene::Rows& build, const TestScene::Rows& now, TestScene::Rows* placed) {
  const auto cross = [&](size_t first, size_t second) {
    const float* a = build.data() + (first * 4);
    const float* b = build.data() + (second * 4);
    return std::array<float, 3>{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
  };
  const std::array<std::array<float, 3>, 3> cofactors = {cross(1, 2), cross(2, 0), cross(0, 1)};
  const float determinant = (build[0] * cofactors[0][0]) + (build[1] * cofactors[0][1]) + (build[2] * cofactors[0][2]);
  if (!(std::abs(determinant) > 9.997891e-13f)) return false;
  float longest = 0.f;
  for (size_t row = 0; row < 3; ++row) {
    float* out = placed->data() + (row * 4);
    for (size_t column = 0; column < 3; ++column) {
      out[column] = 0.f;
      for (size_t axis = 0; axis < 3; ++axis) out[column] += now[(row * 4) + axis] * cofactors[column][axis] / determinant;
      longest = std::max(longest, std::abs(out[column]));
    }
    out[3] = now[(row * 4) + 3] - ((out[0] * build[3]) + (out[1] * build[7]) + (out[2] * build[11]));
  }
  return longest != 0.f;
}

inline bool TraceSceneForTest(ID3D11DeviceContext* context, const TraceRequest& request) {
  ++test_scene.frame;
  test_scene.moving.clear();
  test_scene.still_captures = 0;
  test_scene.still_triangles = 0;
  test_scene.moving_triangles = 0;
  D3D11_TEXTURE2D_DESC desc = {};
  bridge.rt_vertices.texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  static Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
  context->GetDevice(device.GetAddressOf());
  if (!staging && FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return false;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (test_scene.read) {
    context->CopyResource(staging.Get(), bridge.rt_vertices.texture.Get());
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
  }
  const auto texel = [&](uint32_t vertex) {
    std::array<float, 4> value = {};
    std::memcpy(value.data(), static_cast<const uint8_t*>(mapped.pData) + (size_t{vertex / RT_TRANSFER_WIDTH} * mapped.RowPitch) + (size_t{vertex % RT_TRANSFER_WIDTH} * 16), 16);
    return value;
  };
  // This frame's places by their mesh, the captures' own rows first; whether it moves.
  std::map<uint64_t, std::pair<std::vector<TestScene::Rows>, bool>> places;
  const auto place = [&](uint64_t key, uint32_t first_vertex, uint32_t instances, bool moving) {
    const auto mesh = test_scene.still.find(key);
    if (mesh == test_scene.still.end() || !mesh->second.placed || instances == 0) return;
    mesh->second.drawn = test_scene.frame;
    auto& [list, moves] = places[key];
    moves = moves || moving;
    for (uint32_t instance = 0; test_scene.read && instance < instances; ++instance) {
      TestScene::Rows rows = {};
      for (uint32_t row = 0; row < 3; ++row) std::ranges::copy(texel(first_vertex + (instance * 4) + row), rows.begin() + (row * 4));
      if (TestScene::Rows placed = {}; InstanceRows(mesh->second.build, rows, &placed)) list.push_back(placed);
    }
  };
  for (const RtCapture& capture : request.captures) {
    std::vector<TestScene::Triangle> triangles;
    for (uint32_t first = 0; test_scene.read && first + 2 < capture.vertex_count; first += 3) {
      TestScene::Triangle triangle;
      for (uint32_t corner = 0; corner < 3; ++corner) {
        const auto position = texel(capture.first_vertex + first + corner);
        std::copy_n(position.begin(), 3, triangle[corner].begin());
      }
      // No ray meets one without an area (rt_outside_view's in the view lie on their first corner).
      if (!std::isnan(triangle[0][0]) && (triangle[1] != triangle[0] || triangle[2] != triangle[0])) triangles.push_back(triangle);
    }
    if ((capture.flags & RT_DYNAMIC) != 0) {
      test_scene.moving_triangles += capture.vertex_count / 3;
      test_scene.moving.insert(test_scene.moving.end(), triangles.begin(), triangles.end());
    } else {
      if (!triangles.empty() || !test_scene.read) {
        ++test_scene.still_captures;
        test_scene.still_triangles += capture.vertex_count / 3;
      }
      auto& mesh = test_scene.still[capture.key];
      mesh = {.drawn = test_scene.frame, .triangles = std::move(triangles), .placed = (capture.flags & RT_INSTANCED) != 0};
      if (mesh.placed && test_scene.read) {
        const uint32_t rows = capture.first_vertex + capture.vertex_count;
        for (uint32_t row = 0; row < 3; ++row) std::ranges::copy(texel(rows + row), mesh.build.begin() + (row * 4));
      }
      if (mesh.placed) place(capture.key, capture.first_vertex + capture.vertex_count, capture.instances, false);
    }
  }
  for (const RtPlacement& placement : request.placements) {
    place(placement.key, placement.first_vertex, placement.instances, (placement.flags & RT_PLACE_MOVING) != 0);
  }
  if (test_scene.read) context->Unmap(staging.Get(), 0);
  // One at a place (a centimetre), the drawn first, then the kept.
  for (auto& [key, placed] : places) {
    auto& [list, moves] = placed;
    auto& mesh = test_scene.still[key];
    if (!moves) list.insert(list.end(), mesh.instances.begin(), mesh.instances.end());
    mesh.instances.clear();
    for (const TestScene::Rows& rows : list) {
      const auto same = [&](const TestScene::Rows& other) {
        return std::ranges::all_of(std::array{3, 7, 11}, [&](int at) { return std::floor(rows[at] * 100.f) == std::floor(other[at] * 100.f); });
      };
      if (std::ranges::none_of(mesh.instances, same)) mesh.instances.push_back(rows);
    }
  }
  for (const uint64_t key : request.drawn) {
    if (const auto mesh = test_scene.still.find(key); mesh != test_scene.still.end()) mesh->second.drawn = test_scene.frame;
  }
  return true;
}

// All that casts now.
inline std::vector<TestScene::Triangle> SceneTriangles() {
  std::vector<TestScene::Triangle> scene = test_scene.moving;
  for (const auto& [key, mesh] : test_scene.still) {
    if (mesh.drawn + 300 < test_scene.frame) continue;
    if (!mesh.placed) scene.insert(scene.end(), mesh.triangles.begin(), mesh.triangles.end());
    for (const TestScene::Rows& rows : mesh.instances) {
      for (TestScene::Triangle triangle : mesh.triangles) {
        for (auto& corner : triangle) {
          const auto from = corner;
          for (size_t axis = 0; axis < 3; ++axis) {
            const float* row = rows.data() + (axis * 4);
            corner[axis] = (row[0] * from[0]) + (row[1] * from[1]) + (row[2] * from[2]) + row[3];
          }
        }
        scene.push_back(triangle);
      }
    }
  }
  return scene;
}

}  // namespace twattila::dlaa_bridge
