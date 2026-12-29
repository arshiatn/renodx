/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// tests.cpp's D3D12: a device (../tw_device.hpp), buffers and textures, and compute passes whose bindings come from their
// reflection by name (one descriptor table; what is not given stays a null view).
#pragma once

#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "../tw_resource_pool.hpp"
#include "../tw_shader_cache.hpp"

namespace gpu {

using Microsoft::WRL::ComPtr;

[[noreturn]] inline void Fail(const std::string& what) {
  std::printf("FAIL setup: %s\n", what.c_str());
  std::exit(1);
}

struct View {
  ID3D12Resource* resource = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT elements = 1;
  UINT stride = 0;
  D3D12_GPU_VIRTUAL_ADDRESS scene = 0;  // of a ray structure; 0: Bind's own
};
using Views = std::map<std::string, View>;

struct Pass {
  ComPtr<ID3D12ShaderReflection> reflection;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12DescriptorHeap> heap;
  std::map<std::string, std::vector<uint8_t>> constants;  // each cbuffer's bytes, copied at every dispatch
};

class Device {
 public:
  explicit Device(const std::string& dxc_folder, D3D12_TEXTURE_ADDRESS_MODE past_edge = D3D12_TEXTURE_ADDRESS_MODE_WRAP) : past_edge_(past_edge) {
    if (LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) == nullptr) Fail("no dxil.dll in " + dxc_folder);
    const HMODULE dxc = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
    if (dxc == nullptr) Fail("no dxcompiler.dll in " + dxc_folder);
    const auto create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc, "DxcCreateInstance"));
    Check(create(CLSID_DxcUtils, IID_PPV_ARGS(&utils_)), "DxcUtils");
    Check(tw_test::CreateCompiler(create, dxc_folder, &compiler_), "DxcCompiler");
    Check(utils_->CreateDefaultIncludeHandler(&includes_), "include handler");
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
    if (adapter == nullptr) Fail("no adapter");
    Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device)), "device");
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    Check(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue_)), "queue");
    for (Slot& slot : slots_) {
      Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.allocator)), "allocator");
      slot.staging = Buffer(STAGING_BYTES, D3D12_HEAP_TYPE_UPLOAD);
      slot.staging->Map(0, nullptr, reinterpret_cast<void**>(&slot.mapped));
    }
    Check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slots_[0].allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
    Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "fence");
  }

  // Submits the list and starts the next one, without waiting. The resources (buffers, simultaneous-access textures) are back
  // in COMMON after it, so a list holds one use of each resource: a write kind or a read kind.
  void Execute() {
    Check(list->Close(), "close");
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked([&] { fence_->SetEventOnCompletion(fence_value_, nullptr); });
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), ++fence_value_);
    slots_[slot_].fence_value = fence_value_;
    slot_ = (slot_ + 1) % slots_.size();
    Slot& slot = slots_[slot_];
    if (fence_->GetCompletedValue() < slot.fence_value) fence_->SetEventOnCompletion(slot.fence_value, nullptr);
    slot.used = 0;
    slot.allocator->Reset();
    list->Reset(slot.allocator.Get(), nullptr);
  }

  // Execute, then until the graphics card has done all of it.
  void Finish() {
    Execute();
    fence_->SetEventOnCompletion(fence_value_, nullptr);
    Check(device->GetDeviceRemovedReason(), "device removed");
  }

  ComPtr<ID3D12Resource> Buffer(uint64_t size, D3D12_HEAP_TYPE heap = D3D12_HEAP_TYPE_DEFAULT) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>(size, 256), .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = (heap == D3D12_HEAP_TYPE_DEFAULT) ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
    const D3D12_RESOURCE_STATES state = (heap == D3D12_HEAP_TYPE_UPLOAD)     ? D3D12_RESOURCE_STATE_GENERIC_READ
                                        : (heap == D3D12_HEAP_TYPE_READBACK) ? D3D12_RESOURCE_STATE_COPY_DEST
                                                                             : D3D12_RESOURCE_STATE_COMMON;
    ComPtr<ID3D12Resource> resource;
    Check(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource)), "buffer");
    return resource;
  }

  ComPtr<ID3D12Resource> Texture(uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t slices = 1) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = slices, .MipLevels = 1, .Format = format, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> resource;
    Check(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource)), "texture");
    return resource;
  }

  // Records a copy of `size` bytes to a buffer's start.
  void Write(ID3D12Resource* target, const void* data, size_t size) {
    if (size == 0) return;
    const uint64_t offset = Stage(data, size);
    list->CopyBufferRegion(target, 0, slots_[slot_].staging.Get(), offset, size);
  }

  // A buffer in upload memory with `data`, kept by the caller.
  ComPtr<ID3D12Resource> Upload(const void* data, size_t size) {
    ComPtr<ID3D12Resource> resource = Buffer(size, D3D12_HEAP_TYPE_UPLOAD);
    void* mapped = nullptr;
    resource->Map(0, nullptr, &mapped);
    std::memcpy(mapped, data, size);
    resource->Unmap(0, nullptr);
    return resource;
  }

  // Records a copy of a whole texture.
  void WriteTexture(ID3D12Resource* target, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    std::vector<uint8_t> rows(total);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(rows.data() + y * footprint.Footprint.RowPitch, static_cast<const uint8_t*>(data) + y * desc.Width * texel_size, desc.Width * texel_size);
    }
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    ComPtr<ID3D12Resource> own;  // too large for the list's upload memory
    if (rows.size() > STAGING_BYTES) {
      own = Upload(rows.data(), rows.size());
    } else {
      footprint.Offset = Stage(rows.data(), rows.size());
    }
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = (own ? own : slots_[slot_].staging).Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    if (own) Finish();
  }

  template <typename T>
  std::vector<T> Read(ID3D12Resource* source, size_t count) {
    std::vector<T> values(count);
    const ComPtr<ID3D12Resource> readback = pool_.Buffer(device.Get(), count * sizeof(T), D3D12_HEAP_TYPE_READBACK);
    list->CopyBufferRegion(readback.Get(), 0, source, 0, count * sizeof(T));
    Finish();
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    std::memcpy(values.data(), mapped, count * sizeof(T));
    readback->Unmap(0, nullptr);
    return values;
  }

  template <typename T>
  std::vector<T> ReadTexture(ID3D12Resource* source) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    const ComPtr<ID3D12Resource> readback = pool_.Buffer(device.Get(), total, D3D12_HEAP_TYPE_READBACK);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Finish();
    std::vector<T> texels(static_cast<size_t>(desc.Width) * desc.Height);
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(texels.data() + y * desc.Width, static_cast<const uint8_t*>(mapped) + y * footprint.Footprint.RowPitch, desc.Width * sizeof(T));
    }
    readback->Unmap(0, nullptr);
    return texels;
  }

  // `includes`: the caller's own way to the files (faults planted in them); null: as they are.
  Pass Compile(const std::string& path, const std::string& entry, const std::vector<std::string>& flags, IDxcIncludeHandler* includes = nullptr) {
    Pass pass;
    ComPtr<IDxcBlobEncoding> source;
    Check(utils_->LoadFile(std::wstring(path.begin(), path.end()).c_str(), nullptr, &source), "no " + path);
    std::vector<std::wstring> wide = {std::wstring(path.begin(), path.end()), L"-T", L"cs_6_5", L"-E", std::wstring(entry.begin(), entry.end()), L"-O3", L"-enable-16bit-types"};
    for (const std::string& flag : flags) wide.emplace_back(flag.begin(), flag.end());
    std::vector<LPCWSTR> arguments;
    for (const std::wstring& argument : wide) arguments.push_back(argument.c_str());
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    compiler_->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), (includes != nullptr) ? includes : includes_.Get(), IID_PPV_ARGS(&result));
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      Fail(path + " " + entry + ": " + ((errors != nullptr) ? errors->GetStringPointer() : ""));
    }
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection), nullptr);
    const DxcBuffer reflection_buffer = {.Ptr = reflection->GetBufferPointer(), .Size = reflection->GetBufferSize()};
    Check(utils_->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&pass.reflection)), "reflection");
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    std::vector<D3D12_ROOT_PARAMETER> parameters(1);
    UINT descriptors = 0;
    ForEachBinding(pass, [&](const D3D12_SHADER_INPUT_BIND_DESC& bind) {
      if (bind.Type == D3D_SIT_CBUFFER) {
        parameters.push_back({.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space}});
        D3D12_SHADER_BUFFER_DESC desc = {};
        pass.reflection->GetConstantBufferByName(bind.Name)->GetDesc(&desc);
        pass.constants[bind.Name].resize((desc.Size + 255u) & ~255u);
        return;
      }
      if (bind.Type == D3D_SIT_SAMPLER) {
        samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = past_edge_, .AddressV = past_edge_, .AddressW = past_edge_, .MaxLOD = D3D12_FLOAT32_MAX, .ShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space});
        return;
      }
      const UINT count = std::max(bind.BindCount, 1u);
      ranges.push_back({.RangeType = IsWritten(bind) ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV : D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
                        .NumDescriptors = count,
                        .BaseShaderRegister = bind.BindPoint,
                        .RegisterSpace = bind.Space,
                        .OffsetInDescriptorsFromTableStart = descriptors});
      descriptors += count;
    });
    parameters[0] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                     .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data(), .NumStaticSamplers = static_cast<UINT>(samplers.size()), .pStaticSamplers = samplers.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> errors;
    Check(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors), "root signature " + entry);
    Check(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&pass.root)), "root signature " + entry);
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = pass.root.Get(), .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    Check(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&pass.pipeline)), "pipeline " + entry);
    const D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = std::max(descriptors, 1u), .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    Check(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pass.heap)), "heap");
    return pass;
  }

  template <typename Each>
  static void ForEachBinding(const Pass& pass, const Each& each) {
    D3D12_SHADER_DESC desc = {};
    pass.reflection->GetDesc(&desc);
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass.reflection->GetResourceBindingDesc(index, &bind);
      each(bind);
    }
  }

  static bool IsWritten(const D3D12_SHADER_INPUT_BIND_DESC& bind) {
    return bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS;
  }

  // Fills the pass's table; an array's elements are name[0], name[1]. `scene`: the acceleration structure.
  void Bind(Pass* pass, const Views& views, D3D12_GPU_VIRTUAL_ADDRESS scene = 0) {
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    ForEachBinding(*pass, [&](const D3D12_SHADER_INPUT_BIND_DESC& bind) {
      if (bind.Type == D3D_SIT_SAMPLER || bind.Type == D3D_SIT_CBUFFER) return;
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element, handle.ptr += step) {
        const auto found = views.find((bind.BindCount > 1) ? std::format("{}[{}]", bind.Name, element) : std::string(bind.Name));
        View view = (found != views.end()) ? found->second : View{};
        const bool is_buffer = bind.Dimension == D3D_SRV_DIMENSION_BUFFER || bind.Dimension == D3D_SRV_DIMENSION_UNKNOWN;
        const bool typed = bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_TEXTURE;
        const bool raw = bind.Type == D3D_SIT_UAV_RWBYTEADDRESS || bind.Type == D3D_SIT_BYTEADDRESS;
        if (typed && view.format == DXGI_FORMAT_UNKNOWN) {
          view.format = (bind.ReturnType == D3D_RETURN_TYPE_FLOAT || bind.ReturnType == D3D_RETURN_TYPE_UNORM) ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32_UINT;
          if (bind.ReturnType == D3D_RETURN_TYPE_SINT) view.format = DXGI_FORMAT_R32_SINT;
        }
        if (!typed) view.format = raw ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN;
        const UINT stride = (typed || raw) ? 0u : std::max(view.stride, (bind.NumSamples != 0 && bind.NumSamples != UINT_MAX) ? bind.NumSamples : 4u);
        if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
          const D3D12_SHADER_RESOURCE_VIEW_DESC desc = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
                                                        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                        .RaytracingAccelerationStructure = {.Location = (view.scene != 0) ? view.scene : scene}};
          device->CreateShaderResourceView(nullptr, &desc, handle);
        } else if (IsWritten(bind)) {
          D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = view.format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
          if (is_buffer) {
            desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
            desc.Buffer = {.NumElements = view.elements, .StructureByteStride = stride, .Flags = raw ? D3D12_BUFFER_UAV_FLAG_RAW : D3D12_BUFFER_UAV_FLAG_NONE};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray = {.ArraySize = (view.resource != nullptr) ? view.resource->GetDesc().DepthOrArraySize : 1u};
          }
          device->CreateUnorderedAccessView(view.resource, nullptr, &desc, handle);
        } else {
          D3D12_SHADER_RESOURCE_VIEW_DESC desc = {.Format = view.format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
          if (is_buffer) {
            desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            desc.Buffer = {.NumElements = view.elements, .StructureByteStride = stride, .Flags = raw ? D3D12_BUFFER_SRV_FLAG_RAW : D3D12_BUFFER_SRV_FLAG_NONE};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray = {.MipLevels = 1, .ArraySize = (view.resource != nullptr) ? view.resource->GetDesc().DepthOrArraySize : 1u};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) {
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            desc.TextureCube = {.MipLevels = (view.resource != nullptr) ? view.resource->GetDesc().MipLevels : 1u};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY) {
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
            desc.TextureCubeArray = {.MipLevels = 1, .NumCubes = 1};
          }
          device->CreateShaderResourceView(view.resource, &desc, handle);
        }
      }
    });
  }

  // A cbuffer variable by name; one the pass does not read is left out.
  template <typename T>
  static void Set(Pass* pass, const char* cbuffer, const char* name, const T& value) {
    if (!pass->constants.contains(cbuffer)) return;
    D3D12_SHADER_VARIABLE_DESC variable = {};
    if (FAILED(pass->reflection->GetConstantBufferByName(cbuffer)->GetVariableByName(name)->GetDesc(&variable))) Fail(std::format("no {}.{}", cbuffer, name));
    std::memcpy(pass->constants[cbuffer].data() + variable.StartOffset, &value, std::min<size_t>(sizeof(value), variable.Size));
  }

  // Records a dispatch after everything before it (`barrier`).
  void Dispatch(Pass* pass, uint32_t x, uint32_t y, uint32_t z, bool barrier = true) {
    if (barrier) {
      const D3D12_RESOURCE_BARRIER all = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
      list->ResourceBarrier(1, &all);
    }
    ID3D12DescriptorHeap* heaps[] = {pass->heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(pass->root.Get());
    list->SetPipelineState(pass->pipeline.Get());
    list->SetComputeRootDescriptorTable(0, pass->heap->GetGPUDescriptorHandleForHeapStart());
    UINT parameter = 1;
    ForEachBinding(*pass, [&](const D3D12_SHADER_INPUT_BIND_DESC& bind) {
      if (bind.Type != D3D_SIT_CBUFFER) return;
      const std::vector<uint8_t>& bytes = pass->constants[bind.Name];
      const uint64_t offset = Stage(bytes.data(), bytes.size());
      list->SetComputeRootConstantBufferView(parameter++, slots_[slot_].staging->GetGPUVirtualAddress() + offset);
    });
    list->Dispatch(x, y, z);
  }

  ComPtr<ID3D12Device5> device;
  ComPtr<ID3D12GraphicsCommandList4> list;

 private:
  static constexpr size_t STAGING_BYTES = 4u << 20u;
  struct Slot {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12Resource> staging;
    uint8_t* mapped = nullptr;
    size_t used = 0;
    uint64_t fence_value = 0;
  };

  static void Check(HRESULT result, const std::string& what) {
    if (FAILED(result)) Fail(std::format("{} ({:08X})", what, static_cast<uint32_t>(result)));
  }

  // Copies `data` into the list's upload memory: its offset there.
  uint64_t Stage(const void* data, size_t size) {
    Slot& slot = slots_[slot_];
    if (slot.used + size > STAGING_BYTES) Fail("a list's upload memory is full");
    const size_t offset = slot.used;
    std::memcpy(slot.mapped + offset, data, size);
    slot.used = (offset + size + 511u) & ~size_t{511u};
    return offset;
  }

  D3D12_TEXTURE_ADDRESS_MODE past_edge_;  // every sampler's
  ComPtr<IDxcUtils> utils_;
  tw_test::ResourcePool pool_;
  ComPtr<IDxcCompiler3> compiler_;
  ComPtr<IDxcIncludeHandler> includes_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12Fence> fence_;
  uint64_t fence_value_ = 0;
  std::array<Slot, 32> slots_;
  size_t slot_ = 0;
};

}  // namespace gpu
