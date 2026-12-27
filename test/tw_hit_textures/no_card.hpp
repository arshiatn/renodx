/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// D3D12 and DXGI as far as the hit textures' helper part (dlaa_helper/rt_hit_textures.hpp) calls them, in plain C++: no card and
// no driver, so a table of every state runs in seconds and always the same. What it checks by itself, whatever the class
// counts: no place given while what lies in it lives, nothing destroyed while a list that uses it is not done, every barrier
// from the state its texture is in, every copy between the states it needs. The methods nothing calls only fill the interface.
#pragma once

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iterator>
#include <map>
#include <mutex>
#include <tuple>
#include <vector>

namespace no_card {

struct Card {
  uint64_t bytes = 0;
  uint64_t others = 0;  // in use beside the heaps
  uint64_t budget = 0;  // what Windows lets this process use, 0: the whole card
  std::atomic<uint64_t> heap_bytes = 0;
  std::atomic<uint32_t> heaps = 0;  // alive
  std::atomic<uint32_t> heaps_made = 0;
  std::atomic<uint32_t> heaps_unused = 0;      // gone without a texture ever in them
  std::atomic<uint32_t> no_memory = 0;         // so many calls for a heap fail from now on
  std::atomic<uint64_t> heap_limit = 0;        // no heap above it, 0: none; or no more than it in all of them together
  std::atomic<bool> limit_all = false;
  std::atomic<uint32_t> refused = 0;           // by that limit
  uint32_t no_place = 0;                       // a bit for each of NO_PLACE: no texture of that format is made now
  uint64_t list = 0;                           // the one that is recorded
  std::atomic<uint64_t> completed = 0;         // the last one the card is done with
  std::atomic<uint32_t> destroyed_early = 0;
  uint32_t overlaps = 0;
  uint32_t wrong_barriers = 0;
  uint32_t wrong_copies = 0;
  uint32_t wrong_places = 0;     // not at their alignment
  std::vector<uint64_t> views;  // the descriptors written since the test cleared this
  std::vector<D3D12_WRITEBUFFERIMMEDIATE_PARAMETER> words;  // written by WriteBufferImmediate since then, in their order
};
constexpr DXGI_FORMAT NO_PLACE[] = {DXGI_FORMAT_BC1_TYPELESS, DXGI_FORMAT_BC3_TYPELESS, DXGI_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_B8G8R8X8_TYPELESS};

template <typename Interface>
struct Counted : Interface {
  std::atomic<ULONG> references = 1;
  virtual ~Counted() = default;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override {
    *object = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG left = --references;
    if (left == 0) {
      delete this;
    }
    return left;
  }
};
template <typename Interface>
struct Object : Counted<Interface> {
  HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT*, void*) override { return {}; }
  HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void*) override { return {}; }
  HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) override { return {}; }
  HRESULT STDMETHODCALLTYPE SetName(LPCWSTR) override { return {}; }
};
template <typename Interface>
struct Child : Object<Interface> {
  HRESULT STDMETHODCALLTYPE GetDevice(REFIID, void**) override { return {}; }
};

struct Heap final : Child<ID3D12Heap> {
  Card* card;
  D3D12_HEAP_DESC desc;
  std::map<uint64_t, uint64_t> places;  // of what lives in it: offset -> end
  bool used = false;
  Heap(Card* owner, const D3D12_HEAP_DESC& given) : card(owner), desc(given) {
    card->heap_bytes += desc.SizeInBytes;
    ++card->heaps;
    ++card->heaps_made;
  }
  ~Heap() override {
    card->heap_bytes -= desc.SizeInBytes;
    --card->heaps;
    card->heaps_unused += (used ? 0u : 1u);
  }
  D3D12_HEAP_DESC STDMETHODCALLTYPE GetDesc() override { return desc; }
};

struct Resource final : Child<ID3D12Resource> {
  Card* card;
  D3D12_RESOURCE_DESC desc;
  D3D12_RESOURCE_STATES state;
  Microsoft::WRL::ComPtr<Heap> heap;
  uint64_t offset = 0;
  std::atomic<uint64_t> last_list = 0;  // that uses it
  std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> content;  // the test's: each mip's bytes are this texture's, version's and mip's
  Resource(Card* owner, const D3D12_RESOURCE_DESC& given, D3D12_RESOURCE_STATES first) : card(owner), desc(given), state(first) {}
  ~Resource() override {
    if (last_list > card->completed) {
      ++card->destroyed_early;
    }
    if (heap) {
      heap->places.erase(offset);
    }
  }
  D3D12_RESOURCE_DESC STDMETHODCALLTYPE GetDesc() override { return desc; }
  // Zeroes, one for all: no byte is written by anybody here.
  HRESULT STDMETHODCALLTYPE Map(UINT, const D3D12_RANGE*, void** data) override {
    static std::vector<uint8_t> zeroes(8u << 20u);
    *data = zeroes.data();
    return desc.Width <= zeroes.size() ? S_OK : E_OUTOFMEMORY;
  }
  D3D12_GPU_VIRTUAL_ADDRESS STDMETHODCALLTYPE GetGPUVirtualAddress() override { return 0x10000; }
  void STDMETHODCALLTYPE Unmap(UINT, const D3D12_RANGE*) override {}
  HRESULT STDMETHODCALLTYPE WriteToSubresource(UINT, const D3D12_BOX*, const void*, UINT, UINT) override { return {}; }
  HRESULT STDMETHODCALLTYPE ReadFromSubresource(void*, UINT, UINT, UINT, const D3D12_BOX*) override { return {}; }
  HRESULT STDMETHODCALLTYPE GetHeapProperties(D3D12_HEAP_PROPERTIES*, D3D12_HEAP_FLAGS*) override { return {}; }
};

struct DescriptorHeap final : Child<ID3D12DescriptorHeap> {
  D3D12_DESCRIPTOR_HEAP_DESC STDMETHODCALLTYPE GetDesc() override { return {}; }
  D3D12_CPU_DESCRIPTOR_HANDLE STDMETHODCALLTYPE GetCPUDescriptorHandleForHeapStart() override { return {}; }
  D3D12_GPU_DESCRIPTOR_HANDLE STDMETHODCALLTYPE GetGPUDescriptorHandleForHeapStart() override { return {}; }
};

struct List final : Child<ID3D12GraphicsCommandList2> {
  Card* card;
  explicit List(Card* owner) : card(owner) {}
  void STDMETHODCALLTYPE ResourceBarrier(UINT count, const D3D12_RESOURCE_BARRIER* barriers) override {
    for (const auto& barrier : std::vector(barriers, barriers + count)) {
      if (barrier.Type != D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) continue;
      auto* resource = static_cast<Resource*>(barrier.Transition.pResource);
      resource->last_list = card->list;
      if (resource->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) continue;  // they decay to COMMON between lists
      card->wrong_barriers += (resource->state != barrier.Transition.StateBefore) ? 1u : 0u;
      resource->state = barrier.Transition.StateAfter;
    }
  }
  void STDMETHODCALLTYPE CopyTextureRegion(const D3D12_TEXTURE_COPY_LOCATION* to, UINT, UINT, UINT, const D3D12_TEXTURE_COPY_LOCATION* from, const D3D12_BOX*) override {
    const auto use = [this](const D3D12_TEXTURE_COPY_LOCATION& location, D3D12_RESOURCE_STATES needed) {
      auto* resource = static_cast<Resource*>(location.pResource);
      resource->last_list = card->list;
      if (location.Type == D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT) return;
      card->wrong_copies += (resource->state != needed || location.SubresourceIndex >= resource->desc.MipLevels) ? 1u : 0u;
    };
    use(*to, D3D12_RESOURCE_STATE_COPY_DEST);
    use(*from, D3D12_RESOURCE_STATE_COPY_SOURCE);
  }
  D3D12_COMMAND_LIST_TYPE STDMETHODCALLTYPE GetType() override { return {}; }
  HRESULT STDMETHODCALLTYPE Close() override { return {}; }
  HRESULT STDMETHODCALLTYPE Reset(ID3D12CommandAllocator*, ID3D12PipelineState*) override { return {}; }
  void STDMETHODCALLTYPE ClearState(ID3D12PipelineState*) override {}
  void STDMETHODCALLTYPE DrawInstanced(UINT, UINT, UINT, UINT) override {}
  void STDMETHODCALLTYPE DrawIndexedInstanced(UINT, UINT, UINT, INT, UINT) override {}
  void STDMETHODCALLTYPE Dispatch(UINT, UINT, UINT) override {}
  void STDMETHODCALLTYPE CopyBufferRegion(ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT64) override {}
  void STDMETHODCALLTYPE CopyResource(ID3D12Resource*, ID3D12Resource*) override {}
  void STDMETHODCALLTYPE CopyTiles(ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, ID3D12Resource*, UINT64, D3D12_TILE_COPY_FLAGS) override {}
  void STDMETHODCALLTYPE ResolveSubresource(ID3D12Resource*, UINT, ID3D12Resource*, UINT, DXGI_FORMAT) override {}
  void STDMETHODCALLTYPE IASetPrimitiveTopology(D3D12_PRIMITIVE_TOPOLOGY) override {}
  void STDMETHODCALLTYPE RSSetViewports(UINT, const D3D12_VIEWPORT*) override {}
  void STDMETHODCALLTYPE RSSetScissorRects(UINT, const D3D12_RECT*) override {}
  void STDMETHODCALLTYPE OMSetBlendFactor(const FLOAT*) override {}
  void STDMETHODCALLTYPE OMSetStencilRef(UINT) override {}
  void STDMETHODCALLTYPE SetPipelineState(ID3D12PipelineState*) override {}
  void STDMETHODCALLTYPE ExecuteBundle(ID3D12GraphicsCommandList*) override {}
  void STDMETHODCALLTYPE SetDescriptorHeaps(UINT, ID3D12DescriptorHeap*const*) override {}
  void STDMETHODCALLTYPE SetComputeRootSignature(ID3D12RootSignature*) override {}
  void STDMETHODCALLTYPE SetGraphicsRootSignature(ID3D12RootSignature*) override {}
  void STDMETHODCALLTYPE SetComputeRootDescriptorTable(UINT, D3D12_GPU_DESCRIPTOR_HANDLE) override {}
  void STDMETHODCALLTYPE SetGraphicsRootDescriptorTable(UINT, D3D12_GPU_DESCRIPTOR_HANDLE) override {}
  void STDMETHODCALLTYPE SetComputeRoot32BitConstant(UINT, UINT, UINT) override {}
  void STDMETHODCALLTYPE SetGraphicsRoot32BitConstant(UINT, UINT, UINT) override {}
  void STDMETHODCALLTYPE SetComputeRoot32BitConstants(UINT, UINT, const void*, UINT) override {}
  void STDMETHODCALLTYPE SetGraphicsRoot32BitConstants(UINT, UINT, const void*, UINT) override {}
  void STDMETHODCALLTYPE SetComputeRootConstantBufferView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override {}
  void STDMETHODCALLTYPE SetGraphicsRootConstantBufferView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override {}
  void STDMETHODCALLTYPE SetComputeRootShaderResourceView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override {}
  void STDMETHODCALLTYPE SetGraphicsRootShaderResourceView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override {}
  void STDMETHODCALLTYPE SetComputeRootUnorderedAccessView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override {}
  void STDMETHODCALLTYPE SetGraphicsRootUnorderedAccessView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) override {}
  void STDMETHODCALLTYPE IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW*) override {}
  void STDMETHODCALLTYPE IASetVertexBuffers(UINT, UINT, const D3D12_VERTEX_BUFFER_VIEW*) override {}
  void STDMETHODCALLTYPE SOSetTargets(UINT, UINT, const D3D12_STREAM_OUTPUT_BUFFER_VIEW*) override {}
  void STDMETHODCALLTYPE OMSetRenderTargets(UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*) override {}
  void STDMETHODCALLTYPE ClearDepthStencilView(D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CLEAR_FLAGS, FLOAT, UINT8, UINT, const D3D12_RECT*) override {}
  void STDMETHODCALLTYPE ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE, const FLOAT*, UINT, const D3D12_RECT*) override {}
  void STDMETHODCALLTYPE ClearUnorderedAccessViewUint(D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const UINT*, UINT, const D3D12_RECT*) override {}
  void STDMETHODCALLTYPE ClearUnorderedAccessViewFloat(D3D12_GPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, ID3D12Resource*, const FLOAT*, UINT, const D3D12_RECT*) override {}
  void STDMETHODCALLTYPE DiscardResource(ID3D12Resource*, const D3D12_DISCARD_REGION*) override {}
  void STDMETHODCALLTYPE BeginQuery(ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT) override {}
  void STDMETHODCALLTYPE EndQuery(ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT) override {}
  void STDMETHODCALLTYPE ResolveQueryData(ID3D12QueryHeap*, D3D12_QUERY_TYPE, UINT, UINT, ID3D12Resource*, UINT64) override {}
  void STDMETHODCALLTYPE SetPredication(ID3D12Resource*, UINT64, D3D12_PREDICATION_OP) override {}
  void STDMETHODCALLTYPE SetMarker(UINT, const void*, UINT) override {}
  void STDMETHODCALLTYPE BeginEvent(UINT, const void*, UINT) override {}
  void STDMETHODCALLTYPE EndEvent() override {}
  void STDMETHODCALLTYPE ExecuteIndirect(ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64) override {}
  void STDMETHODCALLTYPE AtomicCopyBufferUINT(ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT, ID3D12Resource*const*, const D3D12_SUBRESOURCE_RANGE_UINT64*) override {}
  void STDMETHODCALLTYPE AtomicCopyBufferUINT64(ID3D12Resource*, UINT64, ID3D12Resource*, UINT64, UINT, ID3D12Resource*const*, const D3D12_SUBRESOURCE_RANGE_UINT64*) override {}
  void STDMETHODCALLTYPE OMSetDepthBounds(FLOAT, FLOAT) override {}
  void STDMETHODCALLTYPE SetSamplePositions(UINT, UINT, D3D12_SAMPLE_POSITION*) override {}
  void STDMETHODCALLTYPE ResolveSubresourceRegion(ID3D12Resource*, UINT, UINT, UINT, ID3D12Resource*, UINT, D3D12_RECT*, DXGI_FORMAT, D3D12_RESOLVE_MODE) override {}
  void STDMETHODCALLTYPE SetViewInstanceMask(UINT) override {}
  void STDMETHODCALLTYPE WriteBufferImmediate(UINT count, const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER* words, const D3D12_WRITEBUFFERIMMEDIATE_MODE*) override {
    card->words.insert(card->words.end(), words, words + count);
  }
};

struct Device final : Object<ID3D12Device> {
  Card* card;
  explicit Device(Card* owner) : card(owner) {}
  UINT STDMETHODCALLTYPE GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE) override { return 32; }
  HRESULT STDMETHODCALLTYPE CheckFeatureSupport(D3D12_FEATURE feature, void* data, UINT) override {
    if (feature != D3D12_FEATURE_D3D12_OPTIONS8) return E_INVALIDARG;
    static_cast<D3D12_FEATURE_DATA_D3D12_OPTIONS8*>(data)->UnalignedBlockTexturesSupported = TRUE;
    return S_OK;
  }
  // The mips' bytes, in whole placements: the small one only where less than the large one is taken.
  D3D12_RESOURCE_ALLOCATION_INFO STDMETHODCALLTYPE GetResourceAllocationInfo(UINT, UINT, const D3D12_RESOURCE_DESC* desc) override {
    uint64_t bytes = 0;
    const bool blocks = desc->Format == DXGI_FORMAT_BC1_TYPELESS || desc->Format == DXGI_FORMAT_BC3_TYPELESS;
    const uint64_t unit_bytes = (desc->Format == DXGI_FORMAT_BC1_TYPELESS ? 8 : (blocks ? 16 : 4));
    for (uint32_t mip = 0; mip < desc->MipLevels; ++mip) {
      const uint64_t width = std::max<uint64_t>(desc->Width >> mip, 1);
      const uint64_t height = std::max<uint64_t>(desc->Height >> mip, 1);
      bytes += (blocks ? ((width + 3) / 4) * ((height + 3) / 4) : width * height) * unit_bytes;
    }
    const uint64_t unit = (desc->Alignment == D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT && bytes < D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT) ? D3D12_SMALL_RESOURCE_PLACEMENT_ALIGNMENT
                                                                                                                                         : D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    return {.SizeInBytes = (bytes + unit - 1) / unit * unit, .Alignment = unit};
  }
  HRESULT STDMETHODCALLTYPE CreateCommittedResource(const D3D12_HEAP_PROPERTIES*, D3D12_HEAP_FLAGS, const D3D12_RESOURCE_DESC* desc, D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE*, REFIID,
                                                    void** made) override {
    *made = static_cast<ID3D12Resource*>(new Resource(card, *desc, state));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateHeap(const D3D12_HEAP_DESC* desc, REFIID, void** made) override {
    if (card->no_memory != 0) {
      --card->no_memory;
      return E_OUTOFMEMORY;
    }
    if (card->heap_limit != 0 && (card->limit_all ? card->heap_bytes.load() : uint64_t{0}) + desc->SizeInBytes > card->heap_limit) {
      ++card->refused;
      return E_OUTOFMEMORY;
    }
    *made = static_cast<ID3D12Heap*>(new Heap(card, *desc));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreatePlacedResource(ID3D12Heap* heap, UINT64 offset, const D3D12_RESOURCE_DESC* desc, D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE*, REFIID, void** made) override {
    for (uint32_t format = 0; format < std::size(NO_PLACE); ++format) {
      if ((card->no_place & (1u << format)) != 0 && desc->Format == NO_PLACE[format]) return E_OUTOFMEMORY;
    }
    auto* resource = new Resource(card, *desc, state);
    resource->heap = static_cast<Heap*>(heap);
    resource->offset = offset;
    resource->content.resize(desc->MipLevels);
    card->wrong_places += (offset % GetResourceAllocationInfo(0, 1, desc).Alignment != 0) ? 1u : 0u;
    const uint64_t end = offset + GetResourceAllocationInfo(0, 1, desc).SizeInBytes;
    auto& places = resource->heap->places;
    const auto after = places.lower_bound(offset);
    card->overlaps += (end > resource->heap->desc.SizeInBytes || (after != places.end() && after->first < end) || (after != places.begin() && std::prev(after)->second > offset)) ? 1u : 0u;
    places[offset] = end;
    resource->heap->used = true;
    *made = static_cast<ID3D12Resource*>(resource);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OpenSharedHandleByName(LPCWSTR, DWORD, HANDLE* handle) override {
    *handle = CreateEventW(nullptr, TRUE, FALSE, nullptr);  // any handle: the class closes it
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OpenSharedHandle(HANDLE, REFIID, void** page) override {
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = 1024, .Height = 1024, .DepthOrArraySize = 1, .MipLevels = 1, .Format = DXGI_FORMAT_R16G16B16A16_UINT};
    *page = static_cast<ID3D12Resource*>(new Resource(card, desc, D3D12_RESOURCE_STATE_COMMON));
    return S_OK;
  }
  void STDMETHODCALLTYPE GetCopyableFootprints(const D3D12_RESOURCE_DESC*, UINT, UINT count, UINT64, D3D12_PLACED_SUBRESOURCE_FOOTPRINT* places, UINT*, UINT64*, UINT64* bytes) override {
    std::fill_n(places, count, D3D12_PLACED_SUBRESOURCE_FOOTPRINT{});
    *bytes = 1u << 20u;
  }
  UINT STDMETHODCALLTYPE GetNodeCount() override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC*, REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE, REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateGraphicsPipelineState(const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateComputePipelineState(const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateCommandList(UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateDescriptorHeap(const D3D12_DESCRIPTOR_HEAP_DESC*, REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateRootSignature(UINT, const void*, SIZE_T, REFIID, void**) override { return {}; }
  void STDMETHODCALLTYPE CreateConstantBufferView(const D3D12_CONSTANT_BUFFER_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override {}
  void STDMETHODCALLTYPE CreateShaderResourceView(ID3D12Resource*, const D3D12_SHADER_RESOURCE_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE place) override { card->views.push_back(place.ptr / 32); }
  void STDMETHODCALLTYPE CreateUnorderedAccessView(ID3D12Resource*, ID3D12Resource*, const D3D12_UNORDERED_ACCESS_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override {}
  void STDMETHODCALLTYPE CreateRenderTargetView(ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override {}
  void STDMETHODCALLTYPE CreateDepthStencilView(ID3D12Resource*, const D3D12_DEPTH_STENCIL_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override {}
  void STDMETHODCALLTYPE CreateSampler(const D3D12_SAMPLER_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE) override {}
  void STDMETHODCALLTYPE CopyDescriptors(UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, const UINT*, D3D12_DESCRIPTOR_HEAP_TYPE) override {}
  void STDMETHODCALLTYPE CopyDescriptorsSimple(UINT, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_DESCRIPTOR_HEAP_TYPE) override {}
  D3D12_HEAP_PROPERTIES STDMETHODCALLTYPE GetCustomHeapProperties(UINT, D3D12_HEAP_TYPE) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateReservedResource(const D3D12_RESOURCE_DESC*, D3D12_RESOURCE_STATES, const D3D12_CLEAR_VALUE*, REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateSharedHandle(ID3D12DeviceChild*, const SECURITY_ATTRIBUTES*, DWORD, LPCWSTR, HANDLE*) override { return {}; }
  HRESULT STDMETHODCALLTYPE MakeResident(UINT, ID3D12Pageable*const*) override { return {}; }
  HRESULT STDMETHODCALLTYPE Evict(UINT, ID3D12Pageable*const*) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateFence(UINT64, D3D12_FENCE_FLAGS, REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE GetDeviceRemovedReason() override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateQueryHeap(const D3D12_QUERY_HEAP_DESC*, REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE SetStablePowerState(BOOL) override { return {}; }
  HRESULT STDMETHODCALLTYPE CreateCommandSignature(const D3D12_COMMAND_SIGNATURE_DESC*, ID3D12RootSignature*, REFIID, void**) override { return {}; }
  void STDMETHODCALLTYPE GetResourceTiling(ID3D12Resource*, UINT*, D3D12_PACKED_MIP_INFO*, D3D12_TILE_SHAPE*, UINT*, UINT, D3D12_SUBRESOURCE_TILING*) override {}
  LUID STDMETHODCALLTYPE GetAdapterLuid() override { return {}; }
};

struct Adapter final : Counted<IDXGIAdapter3> {
  Card* card;
  explicit Adapter(Card* owner) : card(owner) {}
  HRESULT STDMETHODCALLTYPE GetDesc(DXGI_ADAPTER_DESC* desc) override {
    *desc = {.DedicatedVideoMemory = card->bytes};
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE QueryVideoMemoryInfo(UINT, DXGI_MEMORY_SEGMENT_GROUP, DXGI_QUERY_VIDEO_MEMORY_INFO* info) override {
    *info = {.Budget = (card->budget != 0 ? card->budget : card->bytes), .CurrentUsage = card->others + card->heap_bytes};
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void*) override { return {}; }
  HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) override { return {}; }
  HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT*, void*) override { return {}; }
  HRESULT STDMETHODCALLTYPE GetParent(REFIID, void**) override { return {}; }
  HRESULT STDMETHODCALLTYPE EnumOutputs(UINT, IDXGIOutput**) override { return {}; }
  HRESULT STDMETHODCALLTYPE CheckInterfaceSupport(REFGUID, LARGE_INTEGER*) override { return {}; }
  HRESULT STDMETHODCALLTYPE GetDesc1(DXGI_ADAPTER_DESC1*) override { return {}; }
  HRESULT STDMETHODCALLTYPE GetDesc2(DXGI_ADAPTER_DESC2*) override { return {}; }
  HRESULT STDMETHODCALLTYPE RegisterHardwareContentProtectionTeardownStatusEvent(HANDLE, DWORD*) override { return {}; }
  void STDMETHODCALLTYPE UnregisterHardwareContentProtectionTeardownStatus(DWORD) override {}
  HRESULT STDMETHODCALLTYPE SetVideoMemoryReservation(UINT, DXGI_MEMORY_SEGMENT_GROUP, UINT64) override { return {}; }
  HRESULT STDMETHODCALLTYPE RegisterVideoMemoryBudgetChangeNotificationEvent(HANDLE, DWORD*) override { return {}; }
  void STDMETHODCALLTYPE UnregisterVideoMemoryBudgetChangeNotification(DWORD) override {}
};

}  // namespace no_card
