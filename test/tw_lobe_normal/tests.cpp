/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reflections' lobe normal and width on the card (R-2538, H2): dlaa_helper/rt_lobe_normal.hlsli LobeNormal and
// rr_specular.hlsli ReflectAlphaOf, as dxc builds them for the helper, one dispatch a build. Bars, written before any data:
// 1. formula: LobeNormal against RTX Remix's getBentNormal (a plane) and RTXPT's pull (none) worked out here in doubles, 100,000
//    triples (every fourth without a plane, every sixteenth on a floor or a wall along an axis, normals on both sides of the
//    plane), every component within 1e-5, none left out.
// 2. alpha: roughness^2, not below 0.0064, at the 256 values of an 8-bit guide, within 1e-5. [OURS until R-2541: the floor;
//    NVIDIA's is 0.0016, and below it a mirror: RTXPT BxDF.hlsli:52-54, :741-742]
// 3. mirrors: 1,000,000 triples whose normal has to be bent (eye 6 to 80 degrees above the plane, normal up to 40 degrees off it):
//    the mirror's ray is under the plane 0 times, from the normal as it is and from its 16-bit form, cut off and to the nearest.
//    Every fourth is drawn from the other side of its surface, the normal turned round. Bar 1's with a plane as well.
// 4. edge: 10,000 triples with the eye within 1e-6 of the plane, half of them with the plane's own normal: a unit vector.
// Planted faults, each of which must fail its bar: the bend's sign (1), the pull from 0.001 (1), a normal seen from behind not
// turned (1), one past the plane not brought onto its side (1), today's lobe (2), Donut's older bend (3, more than 20 % of the rays
// under the plane).
// lobe_normal.exe <folder of run.ps1's .dxil files>; exit 0 when all of it holds.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t FORMULA_TRIPLES = 100000;
constexpr uint32_t MIRROR_TRIPLES = 1000000;
constexpr uint32_t EDGE_TRIPLES = 10000;
constexpr uint32_t TRIPLES = FORMULA_TRIPLES + MIRROR_TRIPLES + EDGE_TRIPLES;
constexpr uint32_t THREADS = 64;
constexpr double TOLERANCE = 1e-5;
constexpr double DONUT_SHARE = 0.2;

#define CHECK(condition)                                      \
  do {                                                        \
    if (!(condition)) {                                       \
      std::printf("FAIL: %s (line %d)\n", #condition, __LINE__); \
      return 1;                                               \
    }                                                         \
  } while (false)

using Vector = std::array<double, 3>;

// probe.hlsl's.
struct Triple {
  std::array<float, 3> plane;
  std::array<float, 3> normal;
  std::array<float, 3> view;
};
struct Answer {
  std::array<float, 3> normal;
  float alpha;
  std::array<float, 3> heights;
};
static_assert(sizeof(Triple) == 36 && sizeof(Answer) == 28);

double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

// a + b x scale
Vector Sum(const Vector& a, const Vector& b, double scale) {
  return {a[0] + (b[0] * scale), a[1] + (b[1] * scale), a[2] + (b[2] * scale)};
}

Vector Unit(const Vector& a) { return Sum({}, a, 1.0 / std::sqrt(Dot(a, a))); }

Vector Widened(const std::array<float, 3>& a) { return {a[0], a[1], a[2]}; }

std::array<float, 3> Stored(const Vector& a) {
  return {static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])};
}

// HLSL's reflect.
Vector Reflected(const Vector& direction, const Vector& normal) { return Sum(direction, normal, -2.0 * Dot(direction, normal)); }

// NVIDIA's own steps and names, dxvk-remix a437ee8 math.slangh:528-599, Copyright (c) 2023-2024 NVIDIA CORPORATION, MIT License
// (docs/licenses/RTX_REMIX_DONUT_LICENSE.txt); `bent`: whether the normal had to turn.
Vector RemixBentNormal(const Vector& geometry_normal, const Vector& shading_normal, const Vector& view_direction, bool* bent) {
  const Vector incident = Sum({}, view_direction, -1.0);
  const double geometry_dot_incident = std::max(0.0, Dot(geometry_normal, incident));
  const double least_geometry_dot_reflection = std::min(0.98 * geometry_dot_incident, 0.01);
  *bent = !(Dot(geometry_normal, Reflected(view_direction, shading_normal)) >= least_geometry_dot_reflection);
  if (!*bent) return shading_normal;
  const Vector tangent_vector = Sum(shading_normal, geometry_normal, -Dot(shading_normal, geometry_normal));
  const double tangent_length = std::sqrt(Dot(tangent_vector, tangent_vector));
  if (tangent_length <= 1e-8) return geometry_normal;
  const Vector tangent = Sum({}, tangent_vector, 1.0 / tangent_length);
  const double tangent_dot_incident = Dot(tangent, incident);
  const double root = std::sqrt(std::max(0.0, (tangent_dot_incident * tangent_dot_incident) + (geometry_dot_incident * geometry_dot_incident)
                                                  - (least_geometry_dot_reflection * least_geometry_dot_reflection)));
  double slope = 0.0;
  if (tangent_dot_incident >= 0.0) {
    const double denominator = geometry_dot_incident + least_geometry_dot_reflection;
    if (denominator <= 1e-8) return geometry_normal;
    slope = (tangent_dot_incident + root) / denominator;
  } else {
    const double denominator = root - tangent_dot_incident;
    if (denominator <= 1e-8) return geometry_normal;
    slope = (geometry_dot_incident - least_geometry_dot_reflection) / denominator;
  }
  const Vector corrected = Unit(Sum(geometry_normal, tangent, slope));
  if (Dot(corrected, incident) <= 0.0 || Dot(geometry_normal, Reflected(view_direction, corrected)) < 0.0) return geometry_normal;
  return corrected;
}

struct Expected {
  Vector normal;
  bool bent;
};

Expected ExpectedNormal(const Triple& triple) {
  const Vector plane = Widened(triple.plane);
  const Vector view = Widened(triple.view);
  Expected expected = {.normal = Widened(triple.normal), .bent = false};
  if (Dot(plane, plane) > 0.0) {
    if (Dot(expected.normal, plane) < -0.5 && Dot(expected.normal, view) < 0.0) {
      expected.normal = Sum({}, expected.normal, -1.0);
    }
    // Falcor 2's step for a normal past the plane as what it does: its part along the plane, and 0.001 of the plane's
    // [NV: surface_material_common.slang:71-86]
    if (Dot(expected.normal, plane) < 0.0) {
      expected.normal = Unit(Sum(expected.normal, plane, 0.001 - Dot(expected.normal, plane)));
    }
    expected.normal = RemixBentNormal(plane, expected.normal, Sum({}, view, -1.0), &expected.bent);
    return expected;
  }
  // RTXPT's pull as what it does, not its text: from n.v 0.0501 down, 1 / 1.05 of what is missing [NV: ShadingData.hlsli:223-225]
  const double facing = Dot(view, expected.normal);
  if (facing < 0.0501) {
    expected.normal = Sum(expected.normal, view, (0.0501 - facing) / 1.05);
  }
  expected.normal = Unit(expected.normal);
  return expected;
}

// Unit vectors: evenly over the sphere, and at a cosine from `axis` with a random turn about it.
class Directions {
 public:
  double Between(double low, double high) { return std::uniform_real_distribution<double>(low, high)(generator_); }

  Vector Any() { return Near({0.0, 0.0, 1.0}, Between(-1.0, 1.0)); }

  Vector Near(const Vector& axis, double cosine) {
    const Vector other = (std::abs(axis[1]) < 0.9) ? Vector{0.0, 1.0, 0.0} : Vector{1.0, 0.0, 0.0};
    const Vector side = Unit(Sum(other, axis, -Dot(other, axis)));
    const Vector up = {(axis[1] * side[2]) - (axis[2] * side[1]), (axis[2] * side[0]) - (axis[0] * side[2]), (axis[0] * side[1]) - (axis[1] * side[0])};
    const double turn = Between(0.0, 2.0 * std::numbers::pi);
    const double sine = std::sqrt(std::max(0.0, 1.0 - (cosine * cosine)));
    return Unit(Sum(Sum(Sum({}, axis, cosine), side, sine * std::cos(turn)), up, sine * std::sin(turn)));
  }

 private:
  std::mt19937_64 generator_{2538};
};

struct Build {
  const char* name;
  int faulty_bar;  // 0: none, it must pass all four
};

}  // namespace

int main(int argc, char** argv) {
  CHECK(argc == 2);

  Directions directions;
  std::vector<Triple> triples;
  triples.reserve(TRIPLES);
  while (triples.size() < FORMULA_TRIPLES) {
    Vector plane = directions.Any();
    if (triples.size() % 16 == 0) {
      plane = {};
      plane[(triples.size() / 16) % 3] = ((triples.size() / 48) % 2 == 0) ? 1.0 : -1.0;
    }
    if (triples.size() % 4 == 3) {
      const Vector view = directions.Any();
      triples.push_back({.plane = {}, .normal = Stored(directions.Near(view, directions.Between(-0.9, 1.0))), .view = Stored(view)});
    } else {
      triples.push_back({.plane = Stored(plane),
                         .normal = Stored(directions.Near(plane, directions.Between(-1.0, 1.0))),
                         .view = Stored(directions.Near(plane, directions.Between(0.001, 1.0)))});
    }
  }
  uint32_t drawn = 0;
  while (triples.size() < FORMULA_TRIPLES + MIRROR_TRIPLES) {
    constexpr double DEGREE = std::numbers::pi / 180.0;
    const Vector plane = directions.Any();
    const bool other_side = drawn % 4 == 3;
    const Triple triple = {.plane = Stored(plane),
                           .normal = Stored(Sum({}, directions.Near(plane, std::cos(directions.Between(0.0, 40.0) * DEGREE)), other_side ? -1.0 : 1.0)),
                           .view = Stored(directions.Near(plane, std::sin(directions.Between(6.0, 80.0) * DEGREE)))};
    ++drawn;
    if (ExpectedNormal(triple).bent) {
      triples.push_back(triple);
    }
  }
  while (triples.size() < TRIPLES) {
    const Vector plane = directions.Any();
    const Vector normal = ((triples.size() % 2 == 0) ? plane : directions.Any());
    triples.push_back({.plane = Stored(plane), .normal = Stored(normal), .view = Stored(directions.Near(plane, directions.Between(-1e-6, 1e-6)))});
  }
  std::vector<Expected> expected(FORMULA_TRIPLES);
  uint32_t bent = 0;
  for (uint32_t index = 0; index < FORMULA_TRIPLES; ++index) {
    expected[index] = ExpectedNormal(triples[index]);
    if (expected[index].bent) {
      ++bent;
    }
  }
  std::printf("formula triples: %u, bent %u; mirrors: %u of %u drawn\n", FORMULA_TRIPLES, bent, MIRROR_TRIPLES, drawn);

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
  DXGI_ADAPTER_DESC1 adapter_desc = {};
  adapter->GetDesc1(&adapter_desc);
  std::printf("card: %ls\n", adapter_desc.Description);

  // t0 through a table: the probe reads its length, and a root descriptor has none.
  const D3D12_DESCRIPTOR_RANGE range = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1};
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &range}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 0, .RegisterSpace = 0}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3D12RootSignature> root;
  CHECK(SUCCEEDED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr)));
  CHECK(SUCCEEDED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root))));

  const auto buffer = [&](size_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    const D3D12_HEAP_PROPERTIES heap_properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = size, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const size_t triples_size = triples.size() * sizeof(Triple);
  constexpr size_t ANSWERS_SIZE = TRIPLES * sizeof(Answer);
  const ComPtr<ID3D12Resource> upload = buffer(triples_size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
  const ComPtr<ID3D12Resource> output =
      buffer(ANSWERS_SIZE, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> readback = buffer(ANSWERS_SIZE, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
  CHECK(upload != nullptr && output != nullptr && readback != nullptr);
  void* mapped = nullptr;
  CHECK(SUCCEEDED(upload->Map(0, nullptr, &mapped)));
  std::memcpy(mapped, triples.data(), triples_size);
  upload->Unmap(0, nullptr);

  ComPtr<ID3D12DescriptorHeap> heap;
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 1, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  CHECK(SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap))));
  const D3D12_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D12_SRV_DIMENSION_BUFFER,
                                                     .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                     .Buffer = {.FirstElement = 0, .NumElements = TRIPLES, .StructureByteStride = sizeof(Triple)}};
  device->CreateShaderResourceView(upload.Get(), &view_desc, heap->GetCPUDescriptorHandleForHeapStart());

  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  CHECK(SUCCEEDED(list->Close()));
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));

  static constexpr std::array<Build, 7> BUILDS = {{{"shipped", 0}, {"bend_sign", 1}, {"turn_001", 1}, {"no_turn", 1}, {"no_lift", 1}, {"narrow_lobe", 2}, {"bend_donut", 3}}};
  int failures = 0;
  uint64_t submitted = 0;
  for (const Build& build : BUILDS) {
    std::ifstream file(std::string(argv[1]) + "\\" + build.name + ".dxil", std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    CHECK(!code.empty());
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root.Get(), .CS = {.pShaderBytecode = code.data(), .BytecodeLength = code.size()}};
    ComPtr<ID3D12PipelineState> pipeline;
    CHECK(SUCCEEDED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline))));
    CHECK(SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), pipeline.Get())));
    const auto transition = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                              .Transition = {.pResource = output.Get(), .StateBefore = before, .StateAfter = after}};
      list->ResourceBarrier(1, &barrier);
    };
    list->SetDescriptorHeaps(1, heap.GetAddressOf());
    list->SetComputeRootSignature(root.Get());
    list->SetComputeRootDescriptorTable(0, heap->GetGPUDescriptorHandleForHeapStart());
    list->SetComputeRootUnorderedAccessView(1, output->GetGPUVirtualAddress());
    static_assert((TRIPLES + THREADS - 1) / THREADS <= D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION);
    list->Dispatch((TRIPLES + THREADS - 1) / THREADS, 1, 1);
    transition(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyResource(readback.Get(), output.Get());
    transition(D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    CHECK(SUCCEEDED(list->Close()));
    ID3D12CommandList* const lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    ++submitted;
    CHECK(SUCCEEDED(queue->Signal(fence.Get(), submitted)) && SUCCEEDED(fence->SetEventOnCompletion(submitted, nullptr)));
    CHECK(SUCCEEDED(device->GetDeviceRemovedReason()));
    const D3D12_RANGE read_range = {.Begin = 0, .End = ANSWERS_SIZE};
    CHECK(SUCCEEDED(readback->Map(0, &read_range, &mapped)));
    std::vector<Answer> answers(TRIPLES);
    std::memcpy(answers.data(), mapped, ANSWERS_SIZE);
    const D3D12_RANGE written = {};
    readback->Unmap(0, &written);

    // A NaN counts as a miss, and stays the largest.
    const auto off_by = [](double got, double wanted) { return std::isnan(got) ? HUGE_VAL : std::abs(got - wanted); };
    uint32_t outside = 0;
    double worst = 0.0;
    uint32_t worst_at = 0;
    for (uint32_t index = 0; index < FORMULA_TRIPLES; ++index) {
      double error = 0.0;
      for (size_t axis = 0; axis < 3; ++axis) {
        error = std::max(error, off_by(answers[index].normal[axis], expected[index].normal[axis]));
      }
      if (error > TOLERANCE) {
        ++outside;
      }
      if (error > worst) {
        worst = error;
        worst_at = index;
      }
    }
    uint32_t alphas_off = 0;
    double worst_alpha = 0.0;
    for (uint32_t guide = 0; guide < 256; ++guide) {
      const double roughness = guide / 255.0;
      const double off = off_by(answers[guide].alpha, std::max(roughness * roughness, 0.0064));
      if (off > TOLERANCE) {
        ++alphas_off;
      }
      worst_alpha = std::max(worst_alpha, off);
    }
    uint32_t mirrors = 0;
    std::array<uint32_t, 3> under = {};
    std::array<float, 3> lowest = {1.f, 1.f, 1.f};
    for (uint32_t index = 0; index < FORMULA_TRIPLES + MIRROR_TRIPLES; ++index) {
      if (triples[index].plane == std::array<float, 3>{}) continue;
      ++mirrors;
      for (size_t form = 0; form < 3; ++form) {
        const float height = answers[index].heights[form];
        if (!(height >= 0.f)) {
          ++under[form];
        }
        if (!(height >= lowest[form])) {
          lowest[form] = height;
        }
      }
    }
    uint32_t edges_off = 0;
    for (uint32_t index = FORMULA_TRIPLES + MIRROR_TRIPLES; index < TRIPLES; ++index) {
      const Vector normal = Widened(answers[index].normal);
      if (!(std::abs(Dot(normal, normal) - 1.0) <= TOLERANCE)) {
        ++edges_off;
      }
    }
    const Triple& at = triples[worst_at];
    const Vector at_plane = Widened(at.plane);
    std::printf("%s: 1 formula: %u outside 1e-5, the largest %.2e (plane.view %.5f, plane.normal %.5f, normal.view %.5f)\n", build.name, outside, worst,
                Dot(at_plane, Widened(at.view)), Dot(at_plane, Widened(at.normal)), Dot(Widened(at.normal), Widened(at.view)));
    std::printf("%s: 2 alpha: %u of 256 outside 1e-5, the largest %.2e\n", build.name, alphas_off, worst_alpha);
    std::printf("%s: 3 mirrors under the plane, of %u: 32-bit %u (%.2f %%, lowest %.2e), 16-bit cut off %u (lowest %.2e), 16-bit nearest %u (lowest %.2e)\n", build.name, mirrors,
                under[0], 100.0 * under[0] / mirrors, lowest[0], under[1], lowest[1], under[2], lowest[2]);
    std::printf("%s: 4 edge: %u of %u no unit vector\n", build.name, edges_off, EDGE_TRIPLES);
    bool holds = false;
    switch (build.faulty_bar) {
      case 1:  holds = outside != 0; break;
      case 2:  holds = alphas_off != 0; break;
      case 3:  holds = under[0] > DONUT_SHARE * mirrors; break;
      default: holds = outside == 0 && alphas_off == 0 && under == std::array<uint32_t, 3>{} && edges_off == 0; break;
    }
    std::printf("%s %s\n", holds ? "PASS" : "FAIL", (build.faulty_bar == 0) ? build.name : (std::string(build.name) + " (planted: bar " + std::to_string(build.faulty_bar) + " must fail)").c_str());
    if (!holds) {
      ++failures;
    }
  }
  std::printf(failures == 0 ? "RESULT PASS\n" : "RESULT FAIL (%d)\n", failures);
  return (failures == 0) ? 0 : 1;
}
