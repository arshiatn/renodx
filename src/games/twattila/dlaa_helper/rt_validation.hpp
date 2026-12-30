/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <nvapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// NVIDIA's ray tracing validation (tests only: rt_d3d12.hpp includes this in recorder builds): the driver looks at acceleration structure builds
// and at DispatchRays, never at ray queries. Clusters' arguments: NVIDIA says so [NV: RTXMG DEBUGGING.md:41], driver 595.79 is silent about them
// (test\tw_ray_validation). RENODX_TW_RT_VALIDATION=1 turns it on; unset, no NVAPI call is made and no variable set. In NVRHI's order
// [NV: NVRHI d3d12-device.cpp:349-385, :560-566, :593-594, :836-837]: the process's own variable, enable before any other ray tracing call
// on the device, register, flush, unregister behind the last wait.
// It costs 3 to 40 % and moves the timing: never in a timed run.
namespace twattila::dlaa_helper {

// Where a scene's last messages go when it ends and nobody asks for its reports any more (main.cpp's log).
inline void (*ray_validation_log)(const char* message) = nullptr;

class RayValidation {
 public:
  RayValidation() = default;
  RayValidation(const RayValidation&) = delete;
  RayValidation& operator=(const RayValidation&) = delete;
  ~RayValidation() { Stop(); }

  // State() says how it went. Not beside Aftermath, which silences it without a word on Vulkan [NV: RTXMG DEBUGGING.md:55-62], and not
  // beside D3D12's GPU-based validation.
  void Start(ID3D12Device5* device) {
    if (GetEnvironmentVariableW(L"RENODX_TW_AFTERMATH", nullptr, 0) != 0 || GetEnvironmentVariableW(L"RENODX_TW_D3D12_GBV", nullptr, 0) != 0) {
      state_ = " Ray tracing validation refused: not beside RENODX_TW_AFTERMATH or RENODX_TW_D3D12_GBV.";
      return;
    }
    NvAPI_Status status = NvAPI_Initialize();
    if (status == NVAPI_OK) {
      // For this process alone; NVAPI reads it in the call below.
      _putenv_s("NV_ALLOW_RAYTRACING_VALIDATION", "1");
      status = NvAPI_D3D12_EnableRaytracingValidation(device, NVAPI_D3D12_RAYTRACING_VALIDATION_FLAG_NONE);
    }
    if (status == NVAPI_OK) {
      status = NvAPI_D3D12_RegisterRaytracingValidationMessageCallback(device, &Collect, this, &callback_);
    }
    if (status == NVAPI_OK) {
      device_ = device;
      state_ = " Ray tracing validation on.";
    } else {
      NvAPI_ShortString text = {};
      NvAPI_GetErrorMessage(status, text);
      state_ = std::format(" Ray tracing validation refused (NVAPI {} {}).", static_cast<int>(status), text);
    }
  }

  [[nodiscard]] bool On() const { return device_ != nullptr; }
  // For the ready line; empty: not asked for.
  [[nodiscard]] const std::string& State() const { return state_; }

  // The messages about the work the card has finished since the last call: a line for each different one with its count and the
  // first one's details.
  [[nodiscard]] std::string Take() {
    if (!On()) return {};
    // Calls Collect: without the lock.
    NvAPI_D3D12_FlushRaytracingValidationMessages(device_.Get());
    std::vector<Message> messages;
    {
      const std::unique_lock lock(mutex_);
      messages = std::exchange(messages_, {});
    }
    std::string text;
    for (const Message& message : messages) {
      const bool error = message.severity == NVAPI_D3D12_RAYTRACING_VALIDATION_MESSAGE_SEVERITY_ERROR;
      text += std::format("{}[TW ray tracing] Ray validation: {} [{}] {} ({} times) {}", (text.empty() ? "" : "\n"), (error ? "ERROR" : "WARNING"),
                          message.code, message.text, message.count, message.details);
    }
    return text;
  }

  // Behind the last wait for the card.
  void Stop() {
    if (!On()) return;
    NvAPI_D3D12_UnregisterRaytracingValidationMessageCallback(device_.Get(), callback_);
    device_.Reset();
  }

 private:
  struct Message {
    NVAPI_D3D12_RAYTRACING_VALIDATION_MESSAGE_SEVERITY severity = NVAPI_D3D12_RAYTRACING_VALIDATION_MESSAGE_SEVERITY_ERROR;
    std::string code;
    std::string text;
    std::string details;  // on one line
    uint64_t count = 0;
  };

  // From any driver thread at any time; no call into the device or NVAPI may be made here [NV: nvapi.h
  // NvAPI_D3D12_RegisterRaytracingValidationMessageCallback].
  static void __stdcall Collect(void* user, NVAPI_D3D12_RAYTRACING_VALIDATION_MESSAGE_SEVERITY severity, const char* code, const char* text,
                                const char* details) {
    auto* self = static_cast<RayValidation*>(user);
    const std::string_view code_view = (code != nullptr ? code : "");
    const std::string_view text_view = (text != nullptr ? text : "");
    const std::unique_lock lock(self->mutex_);
    const auto known = std::ranges::find_if(self->messages_, [&](const Message& message) {
      return message.severity == severity && message.code == code_view && message.text == text_view;
    });
    if (known != self->messages_.end()) {
      ++known->count;
      return;
    }
    std::string one_line = (details != nullptr ? details : "");
    std::ranges::replace_if(one_line, [](char letter) { return letter == '\n' || letter == '\r'; }, ' ');
    self->messages_.push_back({.severity = severity, .code = std::string(code_view), .text = std::string(text_view), .details = std::move(one_line), .count = 1});
  }

  std::shared_mutex mutex_;
  std::vector<Message> messages_;
  Microsoft::WRL::ComPtr<ID3D12Device5> device_;  // set: on
  void* callback_ = nullptr;
  std::string state_;
};

// RENODX_TW_TEST_RT_FAULT=<blas|clas>: one tiny structure with one wrong number, built once in a list of its own and never traced, so
// that a run without messages means something. [OURS OP-526: NVIDIA ships no test of its validation.] `blas`: a triangle whose third index is
// VertexCount. `clas`: the same in a cluster, whose argument also names a geometry above the build's highest: a wrong index alone went
// unreported, and NVIDIA promises the arguments' violations [NV: RTXMG DEBUGGING.md:41]; both went unreported (driver 595.79, 12-30). The
// buffer holds the vertex that index names, and the cluster's room is asked for four vertices and that geometry: nothing is read or
// written outside. Returns the line for the log.
inline std::string PlantRayFault(ID3D12Device5* device, ID3D12CommandQueue* queue, std::wstring_view fault, bool validated) {
  using Microsoft::WRL::ComPtr;
  const bool cluster = fault == L"clas";
  if (!cluster && fault != L"blas") return " Planted ray tracing fault ignored: RENODX_TW_TEST_RT_FAULT is blas or clas.";
  // What the card does with a wrong cluster argument is NVIDIA's to say, and only the validation looks at it.
  if (cluster && !validated) return " Planted ray tracing fault clas not built: the validation is off.";

  using ClusterArgument = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_CLUSTER_ARGS;
  struct Input {
    std::array<std::array<float, 3>, 4> vertices = {{{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {1.f, 1.f, 0.f}}};
    std::array<uint32_t, 3> indices = {0, 1, 3};
    uint32_t count = 1;  // the cluster build's
    ClusterArgument argument = {};
  };
  static constexpr uint32_t VERTEX_COUNT = 3;
  const auto buffer = [device](uint64_t bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {
        .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
        .Width = bytes,
        .Height = 1,
        .DepthOrArraySize = 1,
        .MipLevels = 1,
        .SampleDesc = {.Count = 1},
        .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
        .Flags = (type == D3D12_HEAP_TYPE_DEFAULT ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE),
    };
    ComPtr<ID3D12Resource> made;
    device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(made.GetAddressOf()));
    return made;
  };
  const auto failed = [&](std::string_view what) {
    return std::format(" Planted ray tracing fault {} NOT built: {}.", (cluster ? "clas" : "blas"), what);
  };

  const ComPtr<ID3D12Resource> input = buffer(sizeof(Input), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
  void* mapped = nullptr;
  if (!input || FAILED(input->Map(0, nullptr, &mapped))) return failed("no memory");
  const D3D12_GPU_VIRTUAL_ADDRESS address = input->GetGPUVirtualAddress();
  const Input content = {
      .argument = {
          .triangleCount = 1,
          .vertexCount = VERTEX_COUNT,
          .indexFormat = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INDEX_FORMAT_32BIT,
          .baseGeometryIndexAndFlags = 1u | static_cast<NvU32>(NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_GEOMETRY_FLAG_OPAQUE),
          .indexBufferStride = sizeof(uint32_t),
          .vertexBufferStride = sizeof(float) * 3,
          .indexBuffer = address + offsetof(Input, indices),
          .vertexBuffer = address + offsetof(Input, vertices),
      },
  };
  std::memcpy(mapped, &content, sizeof(content));
  input->Unmap(0, nullptr);

  const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
      .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
      .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
      .Triangles = {
          .IndexFormat = DXGI_FORMAT_R32_UINT,
          .VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
          .IndexCount = 3,
          .VertexCount = VERTEX_COUNT,
          .IndexBuffer = address + offsetof(Input, indices),
          .VertexBuffer = {.StartAddress = address + offsetof(Input, vertices), .StrideInBytes = sizeof(float) * 3},
      },
  };
  D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC triangles = {
      .Inputs = {
          .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
          .NumDescs = 1,
          .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
          .pGeometryDescs = &geometry,
      },
  };
  NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_DESC clusters = {
      .inputs = {
          .maxArgCount = 1,
          .flags = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_NONE,
          .type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLAS_FROM_TRIANGLES,
          .mode = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_IMPLICIT_DESTINATIONS,
      },
      .indirectArgArray = {.StartAddress = address + offsetof(Input, argument), .StrideInBytes = sizeof(ClusterArgument)},
      .indirectArgCount = address + offsetof(Input, count),
  };
  clusters.inputs.trianglesDesc = {
      .vertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
      .maxGeometryIndexValue = 1,
      .maxUniqueGeometryCountPerArg = 1,
      .maxTriangleCountPerArg = 1,
      .maxVertexCountPerArg = VERTEX_COUNT + 1,
      .maxTotalTriangleCount = 1,
      .maxTotalVertexCount = VERTEX_COUNT + 1,
  };
  uint64_t result_bytes = 0;
  uint64_t scratch_bytes = 0;
  if (cluster) {
    NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO info = {};
    const NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS question = {
        .version = NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS_VER,
        .pInput = &clusters.inputs,
        .pInfo = &info,
    };
    if (const NvAPI_Status asked = NvAPI_D3D12_GetRaytracingMultiIndirectClusterOperationRequirementsInfo(device, &question); asked != NVAPI_OK) {
      return failed(std::format("no cluster operations (NVAPI {})", static_cast<int>(asked)));
    }
    result_bytes = info.resultDataMaxSizeInBytes;
    scratch_bytes = info.scratchDataSizeInBytes;
    clusters.inputs.trianglesDesc.maxGeometryIndexValue = 0;
  } else {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&triangles.Inputs, &info);
    result_bytes = info.ResultDataMaxSizeInBytes;
    scratch_bytes = info.ScratchDataSizeInBytes;
  }
  const ComPtr<ID3D12Resource> result = buffer(std::max<uint64_t>(result_bytes, 256), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
  const ComPtr<ID3D12Resource> scratch = buffer(std::max<uint64_t>(scratch_bytes, 256), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
  const ComPtr<ID3D12Resource> places = buffer(256, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);  // the cluster's address
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList4> list;
  ComPtr<ID3D12Fence> fence;
  if (!result || !scratch || !places
      || FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf())))
      || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(list.GetAddressOf())))
      || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf())))) {
    return failed("no memory");
  }
  std::array<D3D12_RESOURCE_BARRIER, 2> written = {};
  std::ranges::transform(std::array{scratch.Get(), places.Get()}, written.begin(), [](ID3D12Resource* resource) {
    return D3D12_RESOURCE_BARRIER{
        .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
        .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = D3D12_RESOURCE_STATE_COMMON,
                       .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS},
    };
  });
  list->ResourceBarrier(static_cast<UINT>(written.size()), written.data());
  if (cluster) {
    clusters.batchResultData = result->GetGPUVirtualAddress();
    clusters.batchScratchData = scratch->GetGPUVirtualAddress();
    clusters.destinationAddressArray = {.StartAddress = places->GetGPUVirtualAddress(), .StrideInBytes = sizeof(uint64_t)};
    const NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS build = {
        .version = NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS_VER, .pDesc = &clusters};
    if (const NvAPI_Status built = NvAPI_D3D12_RaytracingExecuteMultiIndirectClusterOperation(list.Get(), &build); built != NVAPI_OK) {
      return failed(std::format("the call was refused (NVAPI {})", static_cast<int>(built)));
    }
  } else {
    triangles.DestAccelerationStructureData = result->GetGPUVirtualAddress();
    triangles.ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress();
    list->BuildRaytracingAccelerationStructure(&triangles, 0, nullptr);
  }
  if (FAILED(list->Close())) return failed("its list was refused");
  ID3D12CommandList* lists[] = {list.Get()};
  queue->ExecuteCommandLists(1, lists);
  // Returns when the card is done or gone: what the list uses ends with this function.
  if (FAILED(queue->Signal(fence.Get(), 1)) || FAILED(fence->SetEventOnCompletion(1, nullptr))) return failed("no end of its list");
  return std::format(" Planted ray tracing fault {} built.", (cluster ? "clas" : "blas"));
}

}  // namespace twattila::dlaa_helper
