/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's other side: a play through the helper's Nrd12 on D3D12, with the helper's own NRD library. A DLL: the two libraries
// hold the same names.
#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <NRD.h>

namespace {
nrd::CommonSettings told;
}  // namespace

namespace nrd {
inline Result KeepCommonSettings(Instance& instance, const CommonSettings& common) {
  told = common;
  return SetCommonSettings(instance, common);
}
}  // namespace nrd
#define SetCommonSettings KeepCommonSettings
#include "dlaa_helper/nrd_d3d12.hpp"
#undef SetCommonSettings
#include "scene.hpp"
#include "tw_device.hpp"
#include "tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr DXGI_FORMAT SIGNAL_FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr std::array<DXGI_FORMAT, 5> INPUT_FORMATS = {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R10G10B10A2_UNORM, SIGNAL_FORMAT, SIGNAL_FORMAT, SIGNAL_FORMAT};

std::vector<uint8_t> FileOf(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

}  // namespace

extern "C" __declspec(dllexport) bool HelperPlay(const char* folder, const scene::Play* play, uint16_t* pixels, nrd::CommonSettings* commons, double* ms) {
  const auto [width, height] = play->textures;
  const uint32_t outputs = scene::Outputs(play->signal);
  const auto& types = scene::RESOURCES[static_cast<size_t>(play->signal)];
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  uint64_t fence_value = 0;
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  if (!adapter || FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(device.GetAddressOf())))
      || FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(queue.GetAddressOf())))
      || FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf())))
      || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(list.GetAddressOf())))
      || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf())))) {
    return false;
  }
  const auto submit = [&] {
    if (FAILED(list->Close())) return false;
    ID3D12CommandList* const lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    ++fence_value;
    return SUCCEEDED(queue->Signal(fence.Get(), fence_value)) && SUCCEEDED(fence->SetEventOnCompletion(fence_value, nullptr))
           && SUCCEEDED(device->GetDeviceRemovedReason()) && SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr));
  };
  const auto transition = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &barrier);
  };
  const auto buffer = [&](D3D12_HEAP_TYPE type, uint64_t bytes, D3D12_RESOURCE_STATES state, ComPtr<ID3D12Resource>* made, void** data) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    return SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(made->GetAddressOf())))
           && SUCCEEDED((*made)->Map(0, nullptr, data));
  };

  // scene.hlsl over Nrd12's inputs.
  const std::vector<uint8_t> scene_code = FileOf(std::string(folder) + "\\scene.cso");
  const std::vector<uint8_t> finish_code = FileOf(std::string(folder) + "\\finish.cso");
  const D3D12_DESCRIPTOR_RANGE range = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = static_cast<UINT>(INPUT_FORMATS.size())};
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &range}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12DescriptorHeap> heap;
  ComPtr<ID3D12QueryHeap> queries;
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = static_cast<UINT>(INPUT_FORMATS.size()),
                                                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  const D3D12_QUERY_HEAP_DESC query_desc = {.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP, .Count = 2};
  if (scene_code.empty() || finish_code.empty() || FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), nullptr))
      || FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(root.GetAddressOf())))) {
    return false;
  }
  const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root.Get(), .CS = {scene_code.data(), scene_code.size()}};
  if (FAILED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(pipeline.GetAddressOf())))
      || FAILED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(heap.GetAddressOf()))) || FAILED(device->CreateQueryHeap(&query_desc, IID_PPV_ARGS(queries.GetAddressOf())))) {
    return false;
  }
  const uint32_t pitch = ((width * 8) + 255u) & ~255u;
  const uint64_t picture_bytes = uint64_t{pitch} * height;
  ComPtr<ID3D12Resource> constants;
  ComPtr<ID3D12Resource> read_back;
  ComPtr<ID3D12Resource> times;
  void* constants_data = nullptr;
  void* read_data = nullptr;
  void* times_data = nullptr;
  uint64_t frequency = 0;
  if (!buffer(D3D12_HEAP_TYPE_UPLOAD, 256, D3D12_RESOURCE_STATE_GENERIC_READ, &constants, &constants_data)
      || !buffer(D3D12_HEAP_TYPE_READBACK, picture_bytes * outputs, D3D12_RESOURCE_STATE_COPY_DEST, &read_back, &read_data)
      || !buffer(D3D12_HEAP_TYPE_READBACK, 16, D3D12_RESOURCE_STATE_COPY_DEST, &times, &times_data) || FAILED(queue->GetTimestampFrequency(&frequency))) {
    return false;
  }

  twattila::dlaa_helper::Nrd12 denoiser;
  std::string error;
  if (!denoiser.Create(device.Get(), scene::DENOISERS[static_cast<size_t>(play->signal)], 1, width, height, finish_code.data(), finish_code.size(), &error)) {
    std::printf("helper: %s\n", error.c_str());
    return false;
  }
  denoiser.fixed_frame_ms = scene::FRAME_MS;
  // The caller's motion texture stands beside the Added one (zeros, taken without screen motion).
  ComPtr<ID3D12Resource> motion;
  const D3D12_HEAP_PROPERTIES default_heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  const D3D12_RESOURCE_DESC motion_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = 1, .MipLevels = 1,
                                           .Format = SIGNAL_FORMAT, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
  std::array<ID3D12Resource*, INPUT_FORMATS.size()> inputs = {
      denoiser.Add(nrd::ResourceType::IN_VIEWZ, INPUT_FORMATS[0]),
      denoiser.Add(nrd::ResourceType::IN_NORMAL_ROUGHNESS, INPUT_FORMATS[1]),
      denoiser.Add(nrd::ResourceType::IN_MV, INPUT_FORMATS[2]),
      denoiser.Add(types[0], INPUT_FORMATS[3]),
      (outputs == 2) ? denoiser.Add(types[1], INPUT_FORMATS[4]) : nullptr,
  };
  std::array<ID3D12Resource*, 2> made = {denoiser.Add(types[2], SIGNAL_FORMAT), (outputs == 2) ? denoiser.Add(types[3], SIGNAL_FORMAT) : nullptr};
  if (FAILED(device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &motion_desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(motion.GetAddressOf())))) {
    return false;
  }
  if (play->screen_motion) {
    inputs[2] = motion.Get();
  }
  const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  for (size_t index = 0; index < inputs.size(); ++index) {
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = INPUT_FORMATS[index], .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    device->CreateUnorderedAccessView(inputs[index], nullptr, &view, {.ptr = heap->GetCPUDescriptorHandleForHeapStart().ptr + (index * step)});
  }

  std::vector<double> run_ms;
  for (uint32_t frame = 0; frame < play->frames; ++frame) {
    const scene::Constants frame_constants = scene::ConstantsAt(*play, frame, play->textures, 0.f);
    std::memcpy(constants_data, &frame_constants, sizeof(frame_constants));
    denoiser.ToWritten(list.Get());
    ID3D12DescriptorHeap* const heaps[] = {heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root.Get());
    list->SetComputeRootConstantBufferView(0, constants->GetGPUVirtualAddress());
    list->SetComputeRootDescriptorTable(1, heap->GetGPUDescriptorHandleForHeapStart());
    list->SetPipelineState(pipeline.Get());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    const D3D12_RESOURCE_BARRIER written = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &written);
    transition(motion.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    const scene::Camera camera = scene::CameraAt(*play, frame, play->textures);
    const nrd::ReblurSettings settings = scene::Settings(play->signal, denoiser.FramesSinceReset(frame, false));
    list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
    if (!denoiser.Run(list.Get(), 0, camera.rows, {camera.eye[0], camera.eye[1], camera.eye[2], 0.f}, camera.drawn_jitter, frame, false, width, height, 1.f, &settings,
                      play->screen_motion ? motion.Get() : nullptr, play->motion_depth)) {
      return false;
    }
    list->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
    list->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, times.Get(), 0);
    transition(motion.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    commons[frame] = told;
    const auto judged = std::ranges::find(play->judged, frame);
    if (judged != play->judged.end()) {
      denoiser.ToWritten(list.Get());
      for (uint32_t output = 0; output < outputs; ++output) {
        transition(made[output], D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        const D3D12_TEXTURE_COPY_LOCATION target = {.pResource = read_back.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                    .PlacedFootprint = {.Offset = picture_bytes * output,
                                                                        .Footprint = {.Format = SIGNAL_FORMAT, .Width = width, .Height = height, .Depth = 1, .RowPitch = pitch}}};
        const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = made[output], .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        list->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
        transition(made[output], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
      }
    }
    if (!submit()) return false;
    const auto* const stamps = static_cast<const uint64_t*>(times_data);
    if (frame >= play->frames / 2) {
      run_ms.push_back(static_cast<double>(stamps[1] - stamps[0]) * 1000.0 / static_cast<double>(frequency));
    }
    if (judged != play->judged.end()) {
      const size_t first = static_cast<size_t>(judged - play->judged.begin()) * outputs;
      for (uint32_t output = 0; output < outputs; ++output) {
        for (uint32_t y = 0; y < height; ++y) {
          std::memcpy(pixels + ((((first + output) * height) + y) * width * 4), static_cast<const uint8_t*>(read_data) + (picture_bytes * output) + (uint64_t{y} * pitch), size_t{width} * 8);
        }
      }
    }
  }
  std::ranges::nth_element(run_ms, run_ms.begin() + static_cast<ptrdiff_t>(run_ms.size() / 2));
  *ms = run_ms[run_ms.size() / 2];
  return true;
}
