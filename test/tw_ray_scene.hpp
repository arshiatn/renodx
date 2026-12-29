/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Triangles as a scene of the helper's ray passes, and copies of the helper's shader files with faults in them: shared by the tests on
// tw_rt_neeat/gpu.hpp.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "./tw_rt_neeat/gpu.hpp"

namespace tw_ray_scene {

using gpu::ComPtr;

using Vector = std::array<float, 3>;
inline float Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
inline Vector Cross(const Vector& a, const Vector& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
inline Vector Minus(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Vector Sized(const Vector& a, float length) {
  const float scale = length / std::sqrt(Dot(a, a));
  return {a[0] * scale, a[1] * scale, a[2] * scale};
}
using Triangle = std::array<Vector, 3>;
inline double Area(const Triangle& triangle) {
  const Vector face = Cross(Minus(triangle[1], triangle[0]), Minus(triangle[2], triangle[0]));
  return 0.5 * std::sqrt(static_cast<double>(Dot(face, face)));
}
inline Vector Middle(const Triangle& triangle) {
  return {(triangle[0][0] + triangle[1][0] + triangle[2][0]) / 3.f, (triangle[0][1] + triangle[1][1] + triangle[2][1]) / 3.f, (triangle[0][2] + triangle[1][2] + triangle[2][2]) / 3.f};
}

struct Scene {
  ComPtr<ID3D12Resource> positions;
  ComPtr<ID3D12Resource> blas;
  ComPtr<ID3D12Resource> fading;  // the second mesh's, where it is an instance of its own
  ComPtr<ID3D12Resource> instances;
  ComPtr<ID3D12Resource> tlas;
  UINT words = 0;
};
// `cloth`: the first triangle of the second mesh (0: one mesh). `fade`: that mesh is an instance of its own that the game fades out, this
// its word (rt_fade_word.hlsli; 0: it does not). `places`: the instances of the first (none: one, where it is). `second_mask`: the second mesh is an
// instance of its own that only rays of these bits meet (0: it is not).
inline Scene BuildScene(gpu::Device* gpu, const std::vector<Triangle>& triangles, uint32_t cloth = 0, uint32_t fade = 0, std::vector<D3D12_RAYTRACING_INSTANCE_DESC> places = {},
                        uint32_t second_mask = 0) {
  Scene scene;
  scene.words = static_cast<UINT>(triangles.size() * 9);
  scene.positions = gpu->Buffer(triangles.size() * sizeof(Triangle));
  gpu->Write(scene.positions.Get(), triangles.data(), triangles.size() * sizeof(Triangle));
  gpu->Finish();
  const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    gpu->device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = sizes.ResultDataMaxSizeInBytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    ComPtr<ID3D12Resource> built;
    if (FAILED(gpu->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&built)))) gpu::Fail("ray structure");
    const ComPtr<ID3D12Resource> scratch = gpu->Buffer(sizes.ScratchDataSizeInBytes);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC work = {.DestAccelerationStructureData = built->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    gpu->list->BuildRaytracingAccelerationStructure(&work, 0, nullptr);
    gpu->Finish();
    return built;
  };
  const auto mesh = [&](size_t first, size_t last) {
    return D3D12_RAYTRACING_GEOMETRY_DESC{.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                                          .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
                                          .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                                                        .VertexCount = static_cast<UINT>((last - first) * 3),
                                                        .VertexBuffer = {.StartAddress = scene.positions->GetGPUVirtualAddress() + (first * sizeof(Triangle)), .StrideInBytes = 12}}};
  };
  const size_t split = (cloth != 0) ? cloth : triangles.size();
  const std::array<D3D12_RAYTRACING_GEOMETRY_DESC, 2> meshes = {mesh(0, split), mesh(split, triangles.size())};
  scene.blas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = (cloth != 0 && fade == 0 && second_mask == 0) ? 2u : 1u, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = meshes.data()});
  if (places.empty()) places.push_back({.Transform = {{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}, .InstanceMask = 1});
  for (D3D12_RAYTRACING_INSTANCE_DESC& place : places) place.AccelerationStructure = scene.blas->GetGPUVirtualAddress();
  if (fade != 0 || second_mask != 0) {
    scene.fading = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &meshes[1]});
    places.push_back({.Transform = {{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}, .InstanceID = 1, .InstanceMask = (second_mask != 0) ? second_mask : 1u, .InstanceContributionToHitGroupIndex = fade, .Flags = static_cast<UINT>((fade != 0) ? D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE : D3D12_RAYTRACING_INSTANCE_FLAG_NONE), .AccelerationStructure = scene.fading->GetGPUVirtualAddress()});
  }
  scene.instances = gpu->Upload(places.data(), places.size() * sizeof(places[0]));
  scene.tlas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = static_cast<UINT>(places.size()), .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = scene.instances->GetGPUVirtualAddress()});
  return scene;
}

using Changes = std::vector<std::pair<std::string, std::string>>;  // in one file's text, each once
using Files = std::map<std::string, Changes>;

// A file's text, its line ends as \n.
inline std::string TextOf(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  std::erase(text, '\r');
  if (text.empty()) gpu::Fail("no " + path.string());
  return text;
}

class Variants {
 public:
  Variants(std::string helper, std::string scratch) : helper_(std::move(helper)), scratch_(std::move(scratch)) {}
  // A folder of its own with copies of the helper's `files`, changed; what they include and is not there comes from the helper's.
  std::string Copy(const Files& files) {
    const std::string folder = std::format("{}\\variant_{}", scratch_, count_++);
    std::filesystem::remove_all(folder);  // an earlier run of other parts left its own changed files here
    std::filesystem::create_directory(folder);
    for (const auto& [name, changes] : files) {
      std::string text = TextOf(std::filesystem::path(helper_) / name);
      for (const auto& [from, to] : changes) {
        const size_t at = text.find(from);
        if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail("not once in " + name + ": " + from);
        text.replace(at, from.size(), to);
      }
      std::ofstream(std::filesystem::path(folder) / name, std::ios::binary) << text;
    }
    return folder;
  }

 private:
  std::string helper_;
  std::string scratch_;
  int count_ = 0;
};

}  // namespace tw_ray_scene
