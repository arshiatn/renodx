/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * tests.cpp's card: a D3D12 device on the GPU, dxc from its folder, and passes on the root signature that
 * dlaa_helper/rt_rrg_constants.h describes: b0, b7, one table of t1, t2, t40-t48 and u0-u7, a null view where nothing is bound.
 * t49 besides: the random number of AMD's packing (amd_reference.hlsl), read by no shader of ours.
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../no_dialogs.hpp"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

namespace tw_rrg {

using Microsoft::WRL::ComPtr;

struct Texture {
  ComPtr<ID3D12Resource> resource;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  uint32_t width = 0;
  uint32_t height = 0;
};

// By register: "t40", "u0"; a structured buffer's `format` is DXGI_FORMAT_UNKNOWN, its `width` the elements, `height` their size.
using Bindings = std::map<std::string, const Texture*>;

struct Shader {
  std::string name;
  ComPtr<IDxcBlob> code;
  std::string listing;
  std::vector<std::string> registers;  // "t40 guide_normals"
  ComPtr<ID3D12PipelineState> pipeline;
};

class Card {
 public:
  bool Open(const std::string& dxc_folder) {
    if (LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) == nullptr) return false;
    const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
    if (dxc_module == nullptr) return false;
    const auto create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
    if (create == nullptr || FAILED(create(CLSID_DxcUtils, IID_PPV_ARGS(&utils_)))
        || FAILED(create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler_))) || FAILED(utils_->CreateDefaultIncludeHandler(&includes_))) {
      return false;
    }
    if (GetEnvironmentVariableA("RRG_TEST_DEBUG_LAYER", nullptr, 0) != 0) {
      ComPtr<ID3D12Debug> debug;
      if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) return false;
      debug->EnableDebugLayer();
    }
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
    if (adapter == nullptr || FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_)))) return false;
    device_->QueryInterface(IID_PPV_ARGS(&messages_));  // null without the debug layer
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (FAILED(device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue_)))
        || FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_)))
        || FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_)))
        || FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)))) {
      return false;
    }
    const std::array<D3D12_DESCRIPTOR_RANGE, 3> ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 2, .BaseShaderRegister = 1, .OffsetInDescriptorsFromTableStart = 0},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 10, .BaseShaderRegister = 40, .OffsetInDescriptorsFromTableStart = 2},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 8, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = 12},
    }};
    // AMD's DenoisingPrepare.cs.hlsl alone reads t0.
    const D3D12_DESCRIPTOR_RANGE depth_range = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 0};
    const std::array<D3D12_ROOT_PARAMETER, 4> parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 0}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 7}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = ranges.size(), .pDescriptorRanges = ranges.data()}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &depth_range}},
    }};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = parameters.size(), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors))
        || FAILED(device_->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root_)))) {
      return false;
    }
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = TABLE + 1, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap_)))) return false;
    constants_ = Buffer(2 * CONSTANTS, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    return constants_ != nullptr;
  }

  // `folder`: an include folder more (AMD's shaders). `text`: in place of the file's own (its includes stay the file's).
  // Empty `code` on an error, which is printed.
  Shader Compile(const std::string& path, const std::vector<std::string>& defines, const std::string& folder = "", const char* entry = "main", const std::string* text = nullptr) {
    Shader shader = {.name = path.substr(path.find_last_of('\\') + 1)};
    for (const std::string& define : defines) shader.name += " " + define;
    const auto wide = [](const std::string& text) { return std::wstring(text.begin(), text.end()); };
    ComPtr<IDxcBlobEncoding> source;
    if (FAILED(utils_->LoadFile(wide(path).c_str(), nullptr, &source))) {
      std::printf("no file %s\n", path.c_str());
      return shader;
    }
    std::vector<std::wstring> words = {wide(path), L"-T", L"cs_6_5", L"-E", wide(entry), L"-O3"};
    if (!folder.empty()) words.insert(words.end(), {L"-I", wide(folder)});
    for (const std::string& define : defines) words.insert(words.end(), {L"-D", wide(define)});
    std::vector<LPCWSTR> arguments;
    for (const std::wstring& word : words) arguments.push_back(word.c_str());
    DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    if (text != nullptr) source_buffer = {.Ptr = text->data(), .Size = text->size(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    compiler_->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes_.Get(), IID_PPV_ARGS(&result));
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("compile failed: %s\n%s\n", shader.name.c_str(), (errors != nullptr) ? errors->GetStringPointer() : "");
      return shader;
    }
    ComPtr<IDxcBlob> code;
    ComPtr<IDxcBlob> reflection_blob;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&code), nullptr);
    result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection_blob), nullptr);
    const DxcBuffer code_buffer = {.Ptr = code->GetBufferPointer(), .Size = code->GetBufferSize()};
    ComPtr<IDxcResult> disassembled;
    ComPtr<IDxcBlobUtf8> listing;
    if (SUCCEEDED(compiler_->Disassemble(&code_buffer, IID_PPV_ARGS(&disassembled)))
        && SUCCEEDED(disassembled->GetOutput(DXC_OUT_DISASSEMBLY, IID_PPV_ARGS(&listing), nullptr))) {
      shader.listing.assign(listing->GetStringPointer(), listing->GetStringLength());
    }
    const DxcBuffer reflection_buffer = {.Ptr = reflection_blob->GetBufferPointer(), .Size = reflection_blob->GetBufferSize()};
    ComPtr<ID3D12ShaderReflection> reflection;
    if (FAILED(utils_->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&reflection)))) return shader;
    D3D12_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(index, &bind);
      const char kind = (bind.Type == D3D_SIT_CBUFFER)                                                           ? 'b'
                        : (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED) ? 'u'
                                                                                                      : 't';
      shader.registers.push_back(kind + std::to_string(bind.BindPoint) + ((bind.Space != 0) ? "space " : " ") + bind.Name);
    }
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {
        .pRootSignature = root_.Get(), .CS = {.pShaderBytecode = code->GetBufferPointer(), .BytecodeLength = code->GetBufferSize()}};
    if (FAILED(device_->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&shader.pipeline)))) {
      std::printf("no pipeline: %s\n", shader.name.c_str());
      return shader;
    }
    shader.code = code;
    return shader;
  }

  Texture Make(uint32_t width, uint32_t height, DXGI_FORMAT format, const void* texels = nullptr) {
    Texture texture = {.format = format, .width = width, .height = height};
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    if (format == DXGI_FORMAT_UNKNOWN) {
      D3D12_RESOURCE_DESC desc = BufferDesc(static_cast<uint64_t>(width) * height);
      desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
      device_->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture.resource));
      return texture;
    }
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                      .Width = width,
                                      .Height = height,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .Format = format,
                                      .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    device_->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture.resource));
    if (texels == nullptr || texture.resource == nullptr) return texture;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    uint64_t total = 0;
    uint64_t row = 0;
    device_->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, &row, &total);
    const ComPtr<ID3D12Resource> staging = Buffer(total, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    uint8_t* mapped = nullptr;
    staging->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    for (uint32_t y = 0; y < height; ++y) std::memcpy(mapped + (static_cast<uint64_t>(y) * footprint.Footprint.RowPitch), static_cast<const uint8_t*>(texels) + (y * row), row);
    staging->Unmap(0, nullptr);
    const D3D12_TEXTURE_COPY_LOCATION target = {.pResource = texture.resource.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = staging.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list_->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
    Execute();
    return texture;
  }

  template <typename Texel>
  std::vector<Texel> Read(const Texture& texture) {
    const bool is_buffer = texture.format == DXGI_FORMAT_UNKNOWN;
    std::vector<Texel> texels(static_cast<size_t>(texture.width) * (is_buffer ? 1 : texture.height));
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    uint64_t total = static_cast<uint64_t>(texture.width) * texture.height;
    if (!is_buffer) {
      const D3D12_RESOURCE_DESC desc = texture.resource->GetDesc();
      device_->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    }
    const ComPtr<ID3D12Resource> staging = Buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    if (is_buffer) {
      list_->CopyBufferRegion(staging.Get(), 0, texture.resource.Get(), 0, total);
    } else {
      const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = texture.resource.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
      const D3D12_TEXTURE_COPY_LOCATION target = {.pResource = staging.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
      list_->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
    }
    Execute();
    uint8_t* mapped = nullptr;
    staging->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    if (is_buffer) {
      std::memcpy(texels.data(), mapped, total);
    } else {
      const size_t row = texture.width * sizeof(Texel);
      for (uint32_t y = 0; y < texture.height; ++y) std::memcpy(texels.data() + (static_cast<size_t>(y) * texture.width), mapped + (static_cast<uint64_t>(y) * footprint.Footprint.RowPitch), row);
    }
    staging->Unmap(0, nullptr);
    return texels;
  }

  // One pass, finished before it returns.
  template <typename Settings, typename Constants>
  void Run(const Shader& shader, const Settings& settings, const Constants& constants, const Bindings& bindings, uint32_t groups_x, uint32_t groups_y) {
    static_assert(sizeof(Constants) <= CONSTANTS);
    const std::vector<uint8_t> b0(reinterpret_cast<const uint8_t*>(&settings), reinterpret_cast<const uint8_t*>(&settings) + sizeof(Settings));
    ComPtr<ID3D12Resource> large = constants_;
    if (sizeof(Settings) > CONSTANTS) large = Buffer(sizeof(Settings), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    uint8_t* mapped = nullptr;
    large->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    std::memcpy(mapped, b0.data(), b0.size());
    large->Unmap(0, nullptr);
    constants_->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    std::memcpy(mapped + CONSTANTS, &constants, sizeof(Constants));
    constants_->Unmap(0, nullptr);
    const UINT step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto place = [&](uint32_t index) { return D3D12_CPU_DESCRIPTOR_HANDLE{heap_->GetCPUDescriptorHandleForHeapStart().ptr + (static_cast<SIZE_T>(index) * step)}; };
    const D3D12_SHADER_RESOURCE_VIEW_DESC no_input = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    const D3D12_UNORDERED_ACCESS_VIEW_DESC no_output = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    for (uint32_t index = 0; index <= TABLE; ++index) {
      const bool input = index < 12 || index == TABLE;
      const std::string name = (index == TABLE) ? "t0" : (index < 2) ? ("t" + std::to_string(index + 1)) : (index < 12) ? ("t" + std::to_string(index + 38)) : ("u" + std::to_string(index - 12));
      const auto found = bindings.find(name);
      ID3D12Resource* const resource = (found != bindings.end()) ? found->second->resource.Get() : nullptr;
      if (input) {
        device_->CreateShaderResourceView(resource, (resource != nullptr) ? nullptr : &no_input, place(index));
      } else if (resource != nullptr && found->second->format == DXGI_FORMAT_UNKNOWN) {
        const D3D12_UNORDERED_ACCESS_VIEW_DESC structured = {.ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = found->second->width, .StructureByteStride = found->second->height}};
        device_->CreateUnorderedAccessView(resource, nullptr, &structured, place(index));
      } else {
        device_->CreateUnorderedAccessView(resource, nullptr, (resource != nullptr) ? nullptr : &no_output, place(index));
      }
    }
    list_->SetDescriptorHeaps(1, heap_.GetAddressOf());
    list_->SetComputeRootSignature(root_.Get());
    list_->SetPipelineState(shader.pipeline.Get());
    list_->SetComputeRootConstantBufferView(0, large->GetGPUVirtualAddress());
    list_->SetComputeRootConstantBufferView(1, constants_->GetGPUVirtualAddress() + CONSTANTS);
    list_->SetComputeRootDescriptorTable(2, heap_->GetGPUDescriptorHandleForHeapStart());
    list_->SetComputeRootDescriptorTable(3, {heap_->GetGPUDescriptorHandleForHeapStart().ptr + (static_cast<UINT64>(TABLE) * step)});
    list_->Dispatch(groups_x, groups_y, 1);
    Execute();
  }

  bool Alive() { return !lost_ && device_->GetDeviceRemovedReason() == S_OK; }

  // The debug layer's errors so far (RRG_TEST_DEBUG_LAYER), each printed once.
  uint64_t LayerErrors() {
    if (messages_ == nullptr) return 0;
    uint64_t errors = 0;
    for (uint64_t index = 0; index < messages_->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages_->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* const message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      messages_->GetMessage(index, message, &size);
      if (message->Severity > D3D12_MESSAGE_SEVERITY_ERROR) continue;
      ++errors;
      std::printf("debug layer: %s\n", message->pDescription);
    }
    return errors;
  }
  bool HasLayer() const { return messages_ != nullptr; }

 private:
  static constexpr uint32_t TABLE = 20;
  static constexpr uint32_t CONSTANTS = 256;

  static D3D12_RESOURCE_DESC BufferDesc(uint64_t size) {
    return {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>((size + 255) & ~uint64_t{255}, 256), .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
  }

  ComPtr<ID3D12Resource> Buffer(uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = BufferDesc(size);
    ComPtr<ID3D12Resource> resource;
    device_->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  }

  void Execute() {
    if (FAILED(list_->Close())) lost_ = true;
    ID3D12CommandList* const lists[] = {list_.Get()};
    tw_test::EndIfAsked();
    if (!lost_) queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), ++fence_value_);
    fence_->SetEventOnCompletion(fence_value_, nullptr);
    allocator_->Reset();
    list_->Reset(allocator_.Get(), nullptr);
  }

  ComPtr<IDxcUtils> utils_;
  ComPtr<IDxcCompiler3> compiler_;
  ComPtr<IDxcIncludeHandler> includes_;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12InfoQueue> messages_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  ComPtr<ID3D12RootSignature> root_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12Resource> constants_;
  uint64_t fence_value_ = 0;
  bool lost_ = false;
};

}  // namespace tw_rrg
