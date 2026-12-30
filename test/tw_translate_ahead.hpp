/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * A test's shaders translated before it asks for the graphics card (tw_translate_ahead.ps1): most of a run's seconds behind a changed
 * shader were dxc on one core, with the card held and idle. With RENODX_TW_TRANSLATE_AHEAD set the same program walks through the same
 * parts and planted faults for tw_shader_cache.hpp alone, on a device of paper: it says yes to all that these tests ask for and does
 * nothing. No adapter is opened, neither the card's nor Windows' software one; upload and readback buffers are plain memory (the large
 * ones all the same, SharedMemory), the others have none, and what is read back is 0. Whatever the walk says is no result, so it ends with AHEAD_EXIT, never with a test's own exit
 * code; with AHEAD_STOPPED where it left the test before AtTheEnd or a part before its end (PartStopped). A shader that hangs on what a pass gave
 * may be missed here without that: the run on the card translates it, as before, and says how many it had to.
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <vector>

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include "./tw_device.hpp"
#include "./tw_pipelines_ahead.hpp"
#include "./tw_shader_cache.hpp"

namespace tw_test {

inline constexpr int AHEAD_EXIT = 77;     // tw_translate_ahead.ps1's
inline constexpr int AHEAD_STOPPED = 78;  // tw_translate_ahead.ps1's

inline bool TranslatesAhead() {
  static const bool ahead = GetEnvironmentVariableW(L"RENODX_TW_TRANSLATE_AHEAD", nullptr, 0) != 0;
  return ahead;
}

inline bool at_the_end = false;
inline uint32_t parts_stopped = 0;

// A test's last return, behind its last part (`exit_code`: its own, for the run on the card).
inline int AtTheEnd(int exit_code) {
  at_the_end = true;
  return exit_code;
}

// A part of the test that ended before its last shader.
inline void PartStopped(const std::string& what) {
  if (!TranslatesAhead()) return;
  ++parts_stopped;
  std::printf("ahead: a part stopped early: %s\n", what.c_str());
}

inline const int AHEAD_ENDS = std::atexit([] {
  const uint32_t translated = shader_cache::counts.translated;
  const uint32_t kept = shader_cache::counts.kept;
  if (TranslatesAhead()) {
    const bool walked = at_the_end && parts_stopped == 0;
    const bool opened = GetModuleHandleW(L"nvldumdx.dll") != nullptr || GetModuleHandleW(L"d3d10warp.dll") != nullptr;  // the card's driver, the software device
    pipelines_ahead::WriteList();
    std::printf("ahead: %u shaders translated, %u kept from before, %zu programs noted for the driver, %u not, %s, %s\n", translated, kept, pipelines_ahead::notes.size(), pipelines_ahead::not_noted,
                walked ? "walked to the end" : "STOPPED EARLY", opened ? "A DEVICE WAS OPENED" : "no device opened");
    std::fflush(stdout);
    std::_Exit(walked ? AHEAD_EXIT : AHEAD_STOPPED);
  } else if (translated + kept != 0) {
    std::printf("shaders: %u asked for, %u of them translated with the card held\n", translated + kept, translated);
    const double all = std::chrono::duration<double>(std::chrono::steady_clock::now() - PROGRAM_BEGUN).count();
    std::printf("seconds: %.0f in all; %.1f for the list's %u programs, %.1f for %u more (%u of all from the store, the others by the driver's compiler), %.1f waiting for the card, %.1f the rest\n", all,
                pipelines_ahead::seconds_ahead, pipelines_ahead::made_ahead, in_driver.Seconds() - pipelines_ahead::seconds_ahead, pipelines_ahead::programs - pipelines_ahead::made_ahead,
                pipelines_ahead::from_store.load(), waiting.Seconds(), all - in_driver.Seconds() - waiting.Seconds());
  }
});

namespace paper {

using Microsoft::WRL::ComPtr;

// A method that does nothing: S_OK, 0 or an empty structure.
#define TW_NOTHING(type, name, ...) \
  type STDMETHODCALLTYPE name(__VA_ARGS__) override { return type(); }
// One that no test here calls: a walk that does ends early instead of going on with a null object.
#define TW_REFUSED(name, ...) \
  HRESULT STDMETHODCALLTYPE name(__VA_ARGS__) override { return E_NOTIMPL; }

template <typename First, typename... Bases>
class Object : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, Microsoft::WRL::ChainInterfaces<First, Bases..., ID3D12Object>> {
 public:
  TW_REFUSED(GetPrivateData, REFGUID, UINT*, void*)
  TW_NOTHING(HRESULT, SetPrivateData, REFGUID, UINT, const void*)
  TW_NOTHING(HRESULT, SetPrivateDataInterface, REFGUID, const IUnknown*)
  TW_NOTHING(HRESULT, SetName, LPCWSTR)
};

template <typename First, typename... Bases>
class Child : public Object<First, Bases..., ID3D12DeviceChild> {
 public:
  explicit Child(ID3D12Device* device) : device_(device) {}
  HRESULT STDMETHODCALLTYPE GetDevice(REFIID iid, void** device) override { return device_->QueryInterface(iid, device); }

 private:
  ComPtr<ID3D12Device> device_;
};

class Pipeline final : public Child<ID3D12PipelineState, ID3D12Pageable> {
 public:
  using Child::Child;
  TW_REFUSED(GetCachedBlob, ID3DBlob**)
};

class RootSignature final : public Child<ID3D12RootSignature> {
 public:
  RootSignature(ID3D12Device* device, const std::string& bytes) : Child(device), bytes_(bytes) {}
  const std::string& Bytes() const { return bytes_; }

 private:
  std::string bytes_;
};

class StateProperties final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, ID3D12StateObjectProperties> {
 public:
  void* STDMETHODCALLTYPE GetShaderIdentifier(LPCWSTR) override { return identifier_.data(); }
  TW_NOTHING(UINT64, GetShaderStackSize, LPCWSTR)
  TW_NOTHING(UINT64, GetPipelineStackSize)
  TW_NOTHING(void, SetPipelineStackSize, UINT64)

 private:
  std::array<uint8_t, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES> identifier_ = {};
};

class StateObject final : public Child<ID3D12StateObject, ID3D12Pageable> {
 public:
  using Child::Child;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) noexcept override {
    return (iid == __uuidof(ID3D12StateObjectProperties)) ? properties_.CopyTo(iid, out) : Child::QueryInterface(iid, out);
  }

 private:
  ComPtr<StateProperties> properties_ = Microsoft::WRL::Make<StateProperties>();
};

class Allocator final : public Child<ID3D12CommandAllocator, ID3D12Pageable> {
 public:
  using Child::Child;
  TW_NOTHING(HRESULT, Reset)
};

class Fence final : public Child<ID3D12Fence, ID3D12Pageable> {
 public:
  Fence(ID3D12Device* device, UINT64 value) : Child(device), value_(value) {}
  UINT64 STDMETHODCALLTYPE GetCompletedValue() override { return value_; }
  HRESULT STDMETHODCALLTYPE SetEventOnCompletion(UINT64, HANDLE event) override { return (event == nullptr || SetEvent(event) != 0) ? S_OK : E_FAIL; }
  HRESULT STDMETHODCALLTYPE Signal(UINT64 value) override {
    value_ = value;
    return S_OK;
  }

 private:
  UINT64 value_;
};

class DescriptorHeap final : public Child<ID3D12DescriptorHeap, ID3D12Pageable> {
 public:
  DescriptorHeap(ID3D12Device* device, const D3D12_DESCRIPTOR_HEAP_DESC& desc) : Child(device), desc_(desc) {}
  D3D12_DESCRIPTOR_HEAP_DESC STDMETHODCALLTYPE GetDesc() override { return desc_; }
  TW_NOTHING(D3D12_CPU_DESCRIPTOR_HANDLE, GetCPUDescriptorHandleForHeapStart)
  TW_NOTHING(D3D12_GPU_DESCRIPTOR_HANDLE, GetGPUDescriptorHandleForHeapStart)

 private:
  D3D12_DESCRIPTOR_HEAP_DESC desc_;
};

// The memory of every large upload buffer, or of every large readback buffer: as much as the largest one, not as all that a test holds at
// once (4K pictures: 4 GB). It is only written, or only read: nothing copies from one to the other.
inline void* SharedMemory(D3D12_HEAP_TYPE heap, UINT64 bytes) {
  constexpr SIZE_T ADDRESSES = 1ull << 36;  // reserved alone: no memory
  static const std::array<void*, 2> places = {VirtualAlloc(nullptr, ADDRESSES, MEM_RESERVE, PAGE_READWRITE), VirtualAlloc(nullptr, ADDRESSES, MEM_RESERVE, PAGE_READWRITE)};
  return VirtualAlloc(places[(heap == D3D12_HEAP_TYPE_READBACK) ? 1 : 0], bytes, MEM_COMMIT, PAGE_READWRITE);  // what is there already stays
}

class Resource final : public Child<ID3D12Resource, ID3D12Pageable> {
 public:
  Resource(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE heap) : Child(device), desc_(desc) {
    constexpr UINT64 LARGE = 1ull << 20;  // smaller ones (constants, tables) keep what a test wrote: some read it again
    if (heap == D3D12_HEAP_TYPE_DEFAULT) return;
    if (desc.Width >= LARGE) {
      memory_ = SharedMemory(heap, desc.Width);
    } else {
      own_.resize(desc.Width);
      memory_ = own_.data();
    }
  }
  HRESULT STDMETHODCALLTYPE Map(UINT, const D3D12_RANGE*, void** data) override {
    if (memory_ == nullptr) return E_INVALIDARG;
    if (data != nullptr) *data = memory_;
    return S_OK;
  }
  TW_NOTHING(void, Unmap, UINT, const D3D12_RANGE*)
  D3D12_RESOURCE_DESC STDMETHODCALLTYPE GetDesc() override { return desc_; }
  D3D12_GPU_VIRTUAL_ADDRESS STDMETHODCALLTYPE GetGPUVirtualAddress() override { return 1ull << 32; }
  TW_REFUSED(WriteToSubresource, UINT, const D3D12_BOX*, const void*, UINT, UINT)
  TW_REFUSED(ReadFromSubresource, void*, UINT, UINT, UINT, const D3D12_BOX*)
  TW_REFUSED(GetHeapProperties, D3D12_HEAP_PROPERTIES*, D3D12_HEAP_FLAGS*)

 private:
  D3D12_RESOURCE_DESC desc_;
  std::vector<uint8_t> own_;
  void* memory_ = nullptr;
};

class Queue final : public Child<ID3D12CommandQueue, ID3D12Pageable> {
 public:
  using Child::Child;
  TW_NOTHING(void, UpdateTileMappings, ID3D12Resource*, UINT, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, ID3D12Heap*, UINT, const D3D12_TILE_RANGE_FLAGS*, const UINT*, const UINT*, D3D12_TILE_MAPPING_FLAGS)
  TW_NOTHING(void, CopyTileMappings, ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, D3D12_TILE_MAPPING_FLAGS)
  TW_NOTHING(void, ExecuteCommandLists, UINT, ID3D12CommandList* const*)
  TW_NOTHING(void, SetMarker, UINT, const void*, UINT)
  TW_NOTHING(void, BeginEvent, UINT, const void*, UINT)
  TW_NOTHING(void, EndEvent)
  HRESULT STDMETHODCALLTYPE Signal(ID3D12Fence* fence, UINT64 value) override { return fence->Signal(value); }
  TW_NOTHING(HRESULT, Wait, ID3D12Fence*, UINT64)
  TW_REFUSED(GetTimestampFrequency, UINT64*)
  TW_REFUSED(GetClockCalibration, UINT64*, UINT64*)
  TW_NOTHING(D3D12_COMMAND_QUEUE_DESC, GetDesc)
};

class List final : public Child<ID3D12GraphicsCommandList4, ID3D12GraphicsCommandList3, ID3D12GraphicsCommandList2, ID3D12GraphicsCommandList1, ID3D12GraphicsCommandList, ID3D12CommandList> {
 public:
  using Child::Child;
  TW_NOTHING(D3D12_COMMAND_LIST_TYPE, GetType)
  TW_NOTHING(HRESULT, Close)
  TW_NOTHING(HRESULT, Reset, ID3D12CommandAllocator*, ID3D12PipelineState*)
  TW_NOTHING(void, ClearState, ID3D12PipelineState*)
  TW_NOTHING(void, DrawInstanced, UINT, UINT, UINT, UINT)
  TW_NOTHING(void, DrawIndexedInstanced, UINT, UINT, UINT, INT, UINT)
  TW_NOTHING(void, Dispatch, UINT, UINT, UINT)
  TW_NOTHING(void, CopyBufferRegion, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT64)
  TW_NOTHING(void, CopyTextureRegion, const D3D12_TEXTURE_COPY_LOCATION*, UINT, UINT, UINT, const D3D12_TEXTURE_COPY_LOCATION*, const D3D12_BOX*)
  TW_NOTHING(void, CopyResource, ID3D12Resource*, ID3D12Resource*)
  TW_NOTHING(void, CopyTiles, ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, ID3D12Resource*, UINT64, D3D12_TILE_COPY_FLAGS)
  TW_NOTHING(void, ResolveSubresource, ID3D12Resource*, UINT, ID3D12Resource*, UINT, DXGI_FORMAT)
  TW_NOTHING(void, IASetPrimitiveTopology, D3D12_PRIMITIVE_TOPOLOGY)
  TW_NOTHING(void, RSSetViewports, UINT, const D3D12_VIEWPORT*)
  TW_NOTHING(void, RSSetScissorRects, UINT, const D3D12_RECT*)
  TW_NOTHING(void, OMSetBlendFactor, const FLOAT*)
  TW_NOTHING(void, OMSetStencilRef, UINT)
  TW_NOTHING(void, SetPipelineState, ID3D12PipelineState*)
  TW_NOTHING(void, ResourceBarrier, UINT, const D3D12_RESOURCE_BARRIER*)
  TW_NOTHING(void, ExecuteBundle, ID3D12GraphicsCommandList*)
  TW_NOTHING(void, SetDescriptorHeaps, UINT, ID3D12DescriptorHeap* const*)
  TW_NOTHING(void, SetComputeRootSignature, ID3D12RootSignature*)
  TW_NOTHING(void, SetGraphicsRootSignature, ID3D12RootSignature*)
  TW_NOTHING(void, SetComputeRootDescriptorTable, UINT, D3D12_GPU_DESCRIPTOR_HANDLE)
  TW_NOTHING(void, SetGraphicsRootDescriptorTable, UINT, D3D12_GPU_DESCRIPTOR_HANDLE)
  TW_NOTHING(void, SetComputeRoot32BitConstant, UINT, UINT, UINT)
  TW_NOTHING(void, SetGraphicsRoot32BitConstant, UINT, UINT, UINT)
  TW_NOTHING(void, SetComputeRoot32BitConstants, UINT, UINT, const void*, UINT)
  TW_NOTHING(void, SetGraphicsRoot32BitConstants, UINT, UINT, const void*, UINT)
  TW_NOTHING(void, SetComputeRootConstantBufferView, UINT, D3D12_GPU_VIRTUAL_ADDRESS)
  TW_NOTHING(void, SetGraphicsRootConstantBufferView, UINT, D3D12_GPU_VIRTUAL_ADDRESS)
  TW_NOTHING(void, SetComputeRootShaderResourceView, UINT, D3D12_GPU_VIRTUAL_ADDRESS)
  TW_NOTHING(void, SetGraphicsRootShaderResourceView, UINT, D3D12_GPU_VIRTUAL_ADDRESS)
  TW_NOTHING(void, SetComputeRootUnorderedAccessView, UINT, D3D12_GPU_VIRTUAL_ADDRESS)
  TW_NOTHING(void, SetGraphicsRootUnorderedAccessView, UINT, D3D12_GPU_VIRTUAL_ADDRESS)
  TW_NOTHING(void, IASetIndexBuffer, const D3D12_INDEX_BUFFER_VIEW*)
  TW_NOTHING(void, IASetVertexBuffers, UINT, UINT, const D3D12_VERTEX_BUFFER_VIEW*)
  TW_NOTHING(void, SOSetTargets, UINT, UINT, const D3D12_STREAM_OUTPUT_BUFFER_VIEW*)
  TW_NOTHING(void, OMSetRenderTargets, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*)
  TW_NOTHING(void, ClearDepthStencilView, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CLEAR_FLAGS, FLOAT, UINT8, UINT, const D3D12_RECT*)
  TW_NOTHING(void, ClearRenderTargetView, D3D12_CPU_DESCRIPTOR_HANDLE, const FLOAT*, UINT, const D3D12_RECT*)
  TW_NOTHING(void, ClearUnorderedAccessViewUint, D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const UINT*, UINT, const D3D12_RECT*)
  TW_NOTHING(void, ClearUnorderedAccessViewFloat, D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const FLOAT*, UINT, const D3D12_RECT*)
  TW_NOTHING(void, DiscardResource, ID3D12Resource*, const D3D12_DISCARD_REGION*)
  TW_NOTHING(void, BeginQuery, ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT)
  TW_NOTHING(void, EndQuery, ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT)
  TW_NOTHING(void, ResolveQueryData, ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT, UINT, ID3D12Resource*, UINT64)
  TW_NOTHING(void, SetPredication, ID3D12Resource*, UINT64, D3D12_PREDICATION_OP)
  TW_NOTHING(void, SetMarker, UINT, const void*, UINT)
  TW_NOTHING(void, BeginEvent, UINT, const void*, UINT)
  TW_NOTHING(void, EndEvent)
  TW_NOTHING(void, ExecuteIndirect, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64)
  TW_NOTHING(void, AtomicCopyBufferUINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT, ID3D12Resource* const*, const D3D12_SUBRESOURCE_RANGE_UINT64*)
  TW_NOTHING(void, AtomicCopyBufferUINT64, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT, ID3D12Resource* const*, const D3D12_SUBRESOURCE_RANGE_UINT64*)
  TW_NOTHING(void, OMSetDepthBounds, FLOAT, FLOAT)
  TW_NOTHING(void, SetSamplePositions, UINT, UINT, D3D12_SAMPLE_POSITION*)
  TW_NOTHING(void, ResolveSubresourceRegion, ID3D12Resource*, UINT, UINT, UINT, ID3D12Resource*, UINT, D3D12_RECT*, DXGI_FORMAT, D3D12_RESOLVE_MODE)
  TW_NOTHING(void, SetViewInstanceMask, UINT)
  TW_NOTHING(void, WriteBufferImmediate, UINT, const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER*, const D3D12_WRITEBUFFERIMMEDIATE_MODE*)
  TW_NOTHING(void, SetProtectedResourceSession, ID3D12ProtectedResourceSession*)
  TW_NOTHING(void, BeginRenderPass, UINT, const D3D12_RENDER_PASS_RENDER_TARGET_DESC*, const D3D12_RENDER_PASS_DEPTH_STENCIL_DESC*, D3D12_RENDER_PASS_FLAGS)
  TW_NOTHING(void, EndRenderPass)
  TW_NOTHING(void, InitializeMetaCommand, ID3D12MetaCommand*, const void*, SIZE_T)
  TW_NOTHING(void, ExecuteMetaCommand, ID3D12MetaCommand*, const void*, SIZE_T)
  TW_NOTHING(void, BuildRaytracingAccelerationStructure, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC*, UINT, const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC*)
  TW_NOTHING(void, EmitRaytracingAccelerationStructurePostbuildInfo, const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC*, UINT, const D3D12_GPU_VIRTUAL_ADDRESS*)
  TW_NOTHING(void, CopyRaytracingAccelerationStructure, D3D12_GPU_VIRTUAL_ADDRESS, D3D12_GPU_VIRTUAL_ADDRESS, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE)
  TW_NOTHING(void, SetPipelineState1, ID3D12StateObject*)
  TW_NOTHING(void, DispatchRays, const D3D12_DISPATCH_RAYS_DESC*)
};

class Device final : public Object<ID3D12Device5, ID3D12Device4, ID3D12Device3, ID3D12Device2, ID3D12Device1, ID3D12Device> {
 public:
  HRESULT STDMETHODCALLTYPE CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC*, REFIID iid, void** queue) override { return Made<Queue>(iid, queue); }
  HRESULT STDMETHODCALLTYPE CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE, REFIID iid, void** allocator) override { return Made<Allocator>(iid, allocator); }
  HRESULT STDMETHODCALLTYPE CreateComputePipelineState(const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc, REFIID iid, void** pipeline) override {
    pipelines_ahead::Note(desc->CS, (desc->pRootSignature != nullptr) ? std::string_view(static_cast<RootSignature*>(desc->pRootSignature)->Bytes()) : std::string_view());
    return Made<Pipeline>(iid, pipeline);
  }
  HRESULT STDMETHODCALLTYPE CreateStateObject(const D3D12_STATE_OBJECT_DESC* desc, REFIID iid, void** state_object) override {
    D3D12_SHADER_BYTECODE library = {};
    std::string_view root;
    for (const D3D12_STATE_SUBOBJECT& part : std::span(desc->pSubobjects, desc->NumSubobjects)) {
      if (part.Type == D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY) library = static_cast<const D3D12_DXIL_LIBRARY_DESC*>(part.pDesc)->DXILLibrary;
      if (part.Type == D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE) root = static_cast<RootSignature*>(static_cast<const D3D12_GLOBAL_ROOT_SIGNATURE*>(part.pDesc)->pGlobalRootSignature)->Bytes();
    }
    pipelines_ahead::Note(library, root, true);
    return Made<StateObject>(iid, state_object);
  }
  HRESULT STDMETHODCALLTYPE CreateCommandList(UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID iid, void** list) override { return Made<List>(iid, list); }
  HRESULT STDMETHODCALLTYPE CreateDescriptorHeap(const D3D12_DESCRIPTOR_HEAP_DESC* desc, REFIID iid, void** heap) override { return Made<DescriptorHeap>(iid, heap, *desc); }
  HRESULT STDMETHODCALLTYPE CreateRootSignature(UINT, const void* bytes, SIZE_T size, REFIID iid, void** root) override {
    return Made<RootSignature>(iid, root, std::string(static_cast<const char*>(bytes), size));
  }
  HRESULT STDMETHODCALLTYPE CreateFence(UINT64 value, D3D12_FENCE_FLAGS, REFIID iid, void** fence) override { return Made<Fence>(iid, fence, value); }
  HRESULT STDMETHODCALLTYPE CreateCommittedResource(const D3D12_HEAP_PROPERTIES* heap, D3D12_HEAP_FLAGS, const D3D12_RESOURCE_DESC* desc, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID iid, void** resource) override {
    return Made<Resource>(iid, resource, *desc, heap->Type);
  }
  // As the card with the Agility SDK beside the test: rays with opacity micromaps, and the shader model that is asked for.
  HRESULT STDMETHODCALLTYPE CheckFeatureSupport(D3D12_FEATURE feature, void* data, UINT) override {
    if (feature == D3D12_FEATURE_D3D12_OPTIONS5) {
      static_cast<D3D12_FEATURE_DATA_D3D12_OPTIONS5*>(data)->RaytracingTier = D3D12_RAYTRACING_TIER_1_2;
      return S_OK;
    }
    return (feature == D3D12_FEATURE_SHADER_MODEL) ? S_OK : E_NOTIMPL;
  }
  D3D12_RESOURCE_ALLOCATION_INFO STDMETHODCALLTYPE GetResourceAllocationInfo(UINT, UINT, const D3D12_RESOURCE_DESC* desc) override {
    UINT64 bytes = desc->Width;
    if (desc->Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) GetCopyableFootprints(desc, 0, UINT{desc->MipLevels} * desc->DepthOrArraySize, 0, nullptr, nullptr, nullptr, &bytes);
    return {.SizeInBytes = bytes, .Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT};
  }
  void STDMETHODCALLTYPE GetCopyableFootprints(const D3D12_RESOURCE_DESC* desc, UINT first, UINT count, UINT64 offset, D3D12_PLACED_SUBRESOURCE_FOOTPRINT* layouts, UINT* rows, UINT64* row_sizes, UINT64* total) override {
    struct Formats {
      DXGI_FORMAT last;
      UINT texel_bytes;
    };
    // In dxgiformat.h's order. What is not here (blocks of 4 x 4 texels, video) counts as the largest: a test's rows fit there too.
    static constexpr std::array<Formats, 12> SIZES = {{{DXGI_FORMAT_R32G32B32A32_SINT, 16}, {DXGI_FORMAT_R32G32B32_SINT, 12}, {DXGI_FORMAT_X32_TYPELESS_G8X24_UINT, 8}, {DXGI_FORMAT_X24_TYPELESS_G8_UINT, 4},
                                                       {DXGI_FORMAT_R16_SINT, 2}, {DXGI_FORMAT_A8_UNORM, 1}, {DXGI_FORMAT_R1_UNORM, 16}, {DXGI_FORMAT_G8R8_G8B8_UNORM, 4}, {DXGI_FORMAT_BC5_SNORM, 16},
                                                       {DXGI_FORMAT_B5G5R5A1_UNORM, 2}, {DXGI_FORMAT_B8G8R8X8_UNORM_SRGB, 4}, {DXGI_FORMAT_A4B4G4R4_UNORM, 16}}};
    const UINT texel_bytes = std::ranges::find_if(SIZES, [&](const Formats& formats) { return desc->Format <= formats.last; })->texel_bytes;
    const bool volume = desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D;
    UINT64 end = offset;
    for (UINT index = 0; index < count; ++index) {
      const UINT level = (first + index) % (std::max<UINT>)(desc->MipLevels, 1);
      const D3D12_SUBRESOURCE_FOOTPRINT footprint = {.Format = desc->Format,
                                                     .Width = (std::max)(static_cast<UINT>(desc->Width >> level), 1u),
                                                     .Height = (std::max)(desc->Height >> level, 1u),
                                                     .Depth = volume ? (std::max)(UINT{desc->DepthOrArraySize} >> level, 1u) : 1u,
                                                     .RowPitch = (((std::max)(static_cast<UINT>(desc->Width >> level), 1u) * texel_bytes) + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u)};
      const UINT64 begin = (end + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1ull);
      if (layouts != nullptr) layouts[index] = {.Offset = begin, .Footprint = footprint};
      if (rows != nullptr) rows[index] = footprint.Height;
      if (row_sizes != nullptr) row_sizes[index] = UINT64{footprint.Width} * texel_bytes;
      end = begin + (UINT64{footprint.RowPitch} * footprint.Height * footprint.Depth);
    }
    if (total != nullptr) *total = end - offset;
  }
  void STDMETHODCALLTYPE GetRaytracingAccelerationStructurePrebuildInfo(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS*, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO* sizes) override {
    *sizes = {.ResultDataMaxSizeInBytes = 1u << 16, .ScratchDataSizeInBytes = 1u << 16, .UpdateScratchDataSizeInBytes = 1u << 16};
  }

  TW_NOTHING(UINT, GetNodeCount)
  TW_REFUSED(CreateGraphicsPipelineState, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**)
  TW_NOTHING(UINT, GetDescriptorHandleIncrementSize, D3D12_DESCRIPTOR_HEAP_TYPE)
  TW_NOTHING(void, CreateConstantBufferView, const D3D12_CONSTANT_BUFFER_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE)
  TW_NOTHING(void, CreateShaderResourceView, ID3D12Resource*, const D3D12_SHADER_RESOURCE_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE)
  TW_NOTHING(void, CreateUnorderedAccessView, ID3D12Resource*, ID3D12Resource*, const D3D12_UNORDERED_ACCESS_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE)
  TW_NOTHING(void, CreateRenderTargetView, ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE)
  TW_NOTHING(void, CreateDepthStencilView, ID3D12Resource*, const D3D12_DEPTH_STENCIL_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE)
  TW_NOTHING(void, CreateSampler, const D3D12_SAMPLER_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE)
  TW_NOTHING(void, CopyDescriptors, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, D3D12_DESCRIPTOR_HEAP_TYPE)
  TW_NOTHING(void, CopyDescriptorsSimple, UINT, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_DESCRIPTOR_HEAP_TYPE)
  TW_NOTHING(D3D12_HEAP_PROPERTIES, GetCustomHeapProperties, UINT, D3D12_HEAP_TYPE)
  TW_REFUSED(CreateHeap, const D3D12_HEAP_DESC*, REFIID, void**)
  TW_REFUSED(CreatePlacedResource, ID3D12Heap*, UINT64, const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID, void**)
  TW_REFUSED(CreateReservedResource, const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID, void**)
  TW_REFUSED(CreateSharedHandle, ID3D12DeviceChild*, const SECURITY_ATTRIBUTES*, DWORD, LPCWSTR, HANDLE*)
  TW_REFUSED(OpenSharedHandle, HANDLE, REFIID, void**)
  TW_REFUSED(OpenSharedHandleByName, LPCWSTR, DWORD, HANDLE*)
  TW_NOTHING(HRESULT, MakeResident, UINT, ID3D12Pageable* const*)
  TW_NOTHING(HRESULT, Evict, UINT, ID3D12Pageable* const*)
  TW_NOTHING(HRESULT, GetDeviceRemovedReason)
  TW_REFUSED(CreateQueryHeap, const D3D12_QUERY_HEAP_DESC*, REFIID, void**)
  TW_NOTHING(HRESULT, SetStablePowerState, BOOL)
  TW_REFUSED(CreateCommandSignature, const D3D12_COMMAND_SIGNATURE_DESC*, ID3D12RootSignature*, REFIID, void**)
  TW_NOTHING(void, GetResourceTiling, ID3D12Resource*, UINT*, D3D12_PACKED_MIP_INFO*, D3D12_TILE_SHAPE*, UINT*, UINT, D3D12_SUBRESOURCE_TILING*)
  TW_NOTHING(LUID, GetAdapterLuid)
  TW_REFUSED(CreatePipelineLibrary, const void*, SIZE_T, REFIID, void**)
  TW_REFUSED(SetEventOnMultipleFenceCompletion, ID3D12Fence* const*, const UINT64*, UINT, D3D12_MULTIPLE_FENCE_WAIT_FLAGS, HANDLE)
  TW_NOTHING(HRESULT, SetResidencyPriority, UINT, ID3D12Pageable* const*, const D3D12_RESIDENCY_PRIORITY*)
  TW_REFUSED(CreatePipelineState, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void**)
  TW_REFUSED(OpenExistingHeapFromAddress, const void*, REFIID, void**)
  TW_REFUSED(OpenExistingHeapFromFileMapping, HANDLE, REFIID, void**)
  TW_REFUSED(EnqueueMakeResident, D3D12_RESIDENCY_FLAGS, UINT, ID3D12Pageable* const*, ID3D12Fence*, UINT64)
  TW_REFUSED(CreateCommandList1, UINT, D3D12_COMMAND_LIST_TYPE, D3D12_COMMAND_LIST_FLAGS, REFIID, void**)
  TW_REFUSED(CreateProtectedResourceSession, const D3D12_PROTECTED_RESOURCE_SESSION_DESC*, REFIID, void**)
  TW_REFUSED(CreateCommittedResource1, const D3D12_HEAP_PROPERTIES*, D3D12_HEAP_FLAGS, const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, ID3D12ProtectedResourceSession*, REFIID, void**)
  TW_REFUSED(CreateHeap1, const D3D12_HEAP_DESC*, ID3D12ProtectedResourceSession*, REFIID, void**)
  TW_REFUSED(CreateReservedResource1, const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, ID3D12ProtectedResourceSession*, REFIID, void**)
  TW_NOTHING(D3D12_RESOURCE_ALLOCATION_INFO, GetResourceAllocationInfo1, UINT, UINT, const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_ALLOCATION_INFO1*)
  TW_REFUSED(CreateLifetimeTracker, ID3D12LifetimeOwner*, REFIID, void**)
  TW_NOTHING(void, RemoveDevice)
  TW_REFUSED(EnumerateMetaCommands, UINT*, D3D12_META_COMMAND_DESC*)
  TW_REFUSED(EnumerateMetaCommandParameters, REFGUID, D3D12_META_COMMAND_PARAMETER_STAGE, UINT*, UINT*, D3D12_META_COMMAND_PARAMETER_DESC*)
  TW_REFUSED(CreateMetaCommand, REFGUID, UINT, const void*, SIZE_T, REFIID, void**)
  TW_NOTHING(D3D12_DRIVER_MATCHING_IDENTIFIER_STATUS, CheckDriverMatchingIdentifier, D3D12_SERIALIZED_DATA_TYPE, const D3D12_SERIALIZED_DATA_DRIVER_MATCHING_IDENTIFIER*)

 private:
  template <typename Type, typename... Arguments>
  HRESULT Made(REFIID iid, void** out, const Arguments&... arguments) {
    return Microsoft::WRL::Make<Type>(this, arguments...).CopyTo(iid, out);
  }
};

#undef TW_NOTHING
#undef TW_REFUSED

}  // namespace paper

// The graphics card's device; ahead of the card, the one of paper. No card = no device: D3D12CreateDevice(nullptr) would take the default adapter.
inline HRESULT CreateDevice(ID3D12Device5** device) {
  if (TranslatesAhead()) return Microsoft::WRL::Make<paper::Device>().CopyTo(device);
  const Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter = Adapter();
  const HRESULT made = (adapter != nullptr) ? D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(device)) : E_FAIL;
  if (SUCCEEDED(made)) pipelines_ahead::MakeListed(*device);
  return made;
}

}  // namespace tw_test
