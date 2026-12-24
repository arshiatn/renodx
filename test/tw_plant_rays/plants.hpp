/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// What tests.cpp and sway.cpp share: a tree mesh of the packs, an instance's rows, the still copy's place.

#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace plant_rays {

using Microsoft::WRL::ComPtr;
using Vector = std::array<double, 3>;
using Rows = std::array<std::array<float, 4>, 3>;

constexpr UINT STRIDE = 60;  // a vertex: 30 halves

struct Mesh {
  uint32_t material = 0;
  std::vector<uint8_t> vertex_data;
  std::vector<uint16_t> indices;
  UINT vertices = 0;
  ComPtr<ID3D11Buffer> vertex_buffer;
  ComPtr<ID3D11Buffer> index_buffer;
};

struct Instance {
  Rows ground;
  Rows upright;
  std::array<float, 3> extra;  // TEXCOORD6
};

inline float HalfValue(uint16_t half) {
  const int exponent = (half >> 10) & 31;
  const float mantissa = static_cast<float>(half & 1023);
  const float value = (exponent == 0 ? std::ldexp(mantissa, -24) : std::ldexp(mantissa + 1024.f, exponent - 25));
  return ((half & 0x8000) != 0) ? -value : value;
}

inline double Quantile(std::vector<double> values, double share) {
  std::ranges::sort(values);
  return values[std::min(static_cast<size_t>(share * static_cast<double>(values.size())), values.size() - 1)];
}

inline double Distance(const Vector& a, const Vector& b) {
  return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

// The game's vertex layout: the pack's vertices, an instance's rows.
constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 15> ELEMENTS = {{
    {"POSITION", 0, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 2, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 3, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 5, DXGI_FORMAT_R16G16_FLOAT, 0, 40, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 6, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 44, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"POSITION", 7, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 52, D3D11_INPUT_PER_VERTEX_DATA, 0},
    {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 5, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    {"TEXCOORD", 6, DXGI_FORMAT_R32G32B32_FLOAT, 1, 96, D3D11_INPUT_PER_INSTANCE_DATA, 1},
}};

// Instance `index` (its turn, size and lean direction) at `place`, the ground there leaning `degrees`.
inline Instance MakeInstance(UINT index, int degrees, const std::array<float, 3>& place) {
  const float turn = 0.7f + (1.3f * static_cast<float>(index));
  const float size = 0.8f + (0.07f * static_cast<float>(index));
  const float lean = static_cast<float>(degrees) * 3.14159265f / 180.f;
  const float along = 0.4f + (2.1f * static_cast<float>(index));
  const std::array<std::array<float, 3>, 3> standing = {{{std::cos(turn) * size, 0.f, std::sin(turn) * size},
                                                          {0.f, size, 0.f},
                                                          {-std::sin(turn) * size, 0.f, std::cos(turn) * size}}};
  // The lean about a level axis (Rodrigues).
  const float x = std::cos(along);
  const float z = std::sin(along);
  const float c = std::cos(lean);
  const float s = std::sin(lean);
  const std::array<std::array<float, 3>, 3> leaning = {{{c + (x * x * (1.f - c)), -z * s, x * z * (1.f - c)},
                                                         {z * s, c, -x * s},
                                                         {x * z * (1.f - c), x * s, c + (z * z * (1.f - c))}}};
  Instance made = {};
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 3; ++column) {
      made.upright[row][column] = standing[row][column];
      for (int inner = 0; inner < 3; ++inner) made.ground[row][column] += leaning[row][inner] * standing[inner][column];
    }
    made.upright[row][3] = place[row];
    made.ground[row][3] = place[row];
  }
  if (degrees == 0) made.ground = made.upright;
  made.extra = {0.31f * static_cast<float>(index), 0.f, 0.5f};
  return made;
}

// The still copy's corner by rt_place.cs_6_5.hlsl: the rows now x the inverse of the build's, in floats as there.
inline Vector PlacedCorner(const std::array<float, 4>& corner, const float* now, const float* build) {
  const auto cross = [](const float* a, const float* b) {
    return std::array<float, 3>{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
  };
  const std::array<std::array<float, 3>, 3> cofactors = {cross(build + 4, build + 8), cross(build + 8, build), cross(build, build + 4)};
  const float determinant = (build[0] * cofactors[0][0]) + (build[1] * cofactors[0][1]) + (build[2] * cofactors[0][2]);
  Vector placed = {};
  for (int row = 0; row < 3; ++row) {
    std::array<float, 3> rotation = {};
    for (int column = 0; column < 3; ++column) {
      for (int inner = 0; inner < 3; ++inner) rotation[column] += now[(row * 4) + inner] * (cofactors[column][inner] / determinant);
    }
    const float translation = now[(row * 4) + 3] - ((rotation[0] * build[3]) + (rotation[1] * build[7]) + (rotation[2] * build[11]));
    placed[row] = static_cast<double>((rotation[0] * corner[0]) + (rotation[1] * corner[1]) + (rotation[2] * corner[2]) + translation);
  }
  return placed;
}

inline ComPtr<ID3D11Buffer> MakeBuffer(ID3D11Device* device, const void* data, size_t size, UINT bind) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(size), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  if (FAILED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()))) std::exit(2);
  return buffer;
}

// meshes.py's meshes: `last` how many at the end are special (the named trunks, or the sway file's leaves), `end` where they end in the file.
inline std::vector<Mesh> ReadMeshes(ID3D11Device* device, const std::vector<char>& bytes, uint32_t* last, size_t* end) {
  if (bytes.size() < 12 || std::memcmp(bytes.data(), "PLNT", 4) != 0) std::exit(2);
  uint32_t mesh_count = 0;
  std::memcpy(&mesh_count, bytes.data() + 4, 4);
  std::memcpy(last, bytes.data() + 8, 4);
  std::vector<Mesh> meshes;
  size_t at = 12;
  while (meshes.size() < mesh_count) {
    std::array<uint32_t, 3> head = {};
    std::memcpy(head.data(), bytes.data() + at, sizeof(head));
    Mesh& mesh = meshes.emplace_back(Mesh{.material = head[0], .vertices = head[1]});
    const char* vertex_data = bytes.data() + at + sizeof(head);
    mesh.vertex_data.assign(vertex_data, vertex_data + (size_t{head[1]} * STRIDE));
    mesh.indices.resize(head[2]);
    std::memcpy(mesh.indices.data(), vertex_data + mesh.vertex_data.size(), size_t{head[2]} * 2);
    mesh.vertex_buffer = MakeBuffer(device, mesh.vertex_data.data(), mesh.vertex_data.size(), D3D11_BIND_VERTEX_BUFFER);
    mesh.index_buffer = MakeBuffer(device, mesh.indices.data(), mesh.indices.size() * 2, D3D11_BIND_INDEX_BUFFER);
    at += sizeof(head) + mesh.vertex_data.size() + (mesh.indices.size() * 2);
  }
  *end = at;
  return meshes;
}

// What the helper would hold: a mesh's captured corners and its build rows (its first instance's).
struct Shape {
  std::vector<std::array<float, 4>> corners;
  std::array<float, 12> build = {};
};

}  // namespace plant_rays
