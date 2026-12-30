/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module tests' D3D12 device: DXC through its API, a kernel's bindings by its reflection (every resource it
// names bound by name, the rest null, its cbuffers from bytes), uploads and reads back. A kernel is a compute shader or, as the helper runs the
// passes that walk paths, a ray generation shader by the helper's own code (rt_ray_generation.hpp).

#pragma once

#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/root_signature.hpp"
#include "../../src/games/twattila/dlaa_helper/rt_ray_generation.hpp"
#include "../tw_changed_includes.hpp"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "../tw_resource_pool.hpp"
#include "../tw_shader_cache.hpp"
#include "../tw_translate_ahead.hpp"
#include "./check.hpp"

namespace tw_rt_pt {

using Microsoft::WRL::ComPtr;

// `source`: the call's own words. A part that cannot go on says Check(false, its text); a verdict that is always false has its text from
// std::format. Ahead of the card no pass fails, so such an end came of a 0 that was read back, and the walk has not seen the whole part.
inline void Judged(std::string_view source, bool passed, const std::string& what) {
  if (source.starts_with("false, ") && !source.starts_with("false, std::format")) {
    tw_test::PartStopped(what);
  }
  Check(passed, what);
}
#define Check(...) tw_rt_pt::Judged(#__VA_ARGS__, __VA_ARGS__)
using tw_test::ChangedIncludes;
using tw_test::TextChange;
using Fault = TextChange;

// A view of a resource: its format, a buffer's elements and stride, a texture's slices (0: a plain 2D texture).
struct Bound {
  ID3D12Resource* resource = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT elements = 1;
  UINT stride = 0;
};

struct Kernel {
  ComPtr<ID3D12ShaderReflection> reflection;  // a compute shader's
  ComPtr<ID3D12LibraryReflection> library;    // a ray generation shader's
  std::vector<D3D12_SHADER_INPUT_BIND_DESC> bindings;  // their names are the reflection's
  std::map<std::string, UINT> constant_bytes;          // its cbuffers' sizes
  std::array<UINT, 3> group = {1, 1, 1};               // pixels a thread group (a ray generation shader has none)
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12StateObject> rays;  // a ray generation shader in the pipeline's place, and its record
  ComPtr<ID3D12Resource> record;
};

// The kernels' _omm form (build.ps1): shader model 6.9, rays that read opacity micromaps.
inline constexpr const char* MICROMAPS_DEFINE = "OPACITY_MICROMAPS";
// The dispatch on its way, for what is said when the card is lost. A thread its own: tw_rt_pt_reuse plays on several.
inline thread_local std::string sent_dispatch;
// The passes that walk paths as build.ps1 compiles them for the helper: a library with the ray generation shader RayGen.
inline constexpr const char* RAY_GENERATION_DEFINE = "PT_RAYGEN";
// A test's build whose sums and products are done one by one as written (dxc -Gis): the driver fuses none, so two sources that do
// the same sums give the same bits.
inline constexpr const char* STRICT_DEFINE = "TEST_STRICT_SUMS";

// A fault put into a build: `from` in the shader file `file` read as `to`. `found`: how often it stands there (0: not read yet).
struct Planted {
  std::string file;
  std::string from;
  std::string to;
  size_t found = 0;
};
// DXC's own include handler, the planted texts changed on the way.
class PlantingIncludes final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDxcIncludeHandler> {
 public:
  PlantingIncludes(IDxcUtils* utils, IDxcIncludeHandler* files, std::vector<Planted>* planted) : utils_(utils), files_(files), planted_(planted) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    ComPtr<IDxcBlob> read;
    if (const HRESULT loaded = files_->LoadSource(name, &read); FAILED(loaded)) return loaded;
    std::string text;
    for (Planted& plant : *planted_) {
      if (std::filesystem::path(name).filename() != plant.file) continue;
      if (text.empty()) {
        text.assign(static_cast<const char*>(read->GetBufferPointer()), read->GetBufferSize());
      }
      plant.found = 0;
      for (size_t at = text.find(plant.from); at != std::string::npos; at = text.find(plant.from, at + plant.to.size())) {
        text.replace(at, plant.from.size(), plant.to);
        ++plant.found;
      }
    }
    if (text.empty()) return read.CopyTo(source);
    ComPtr<IDxcBlobEncoding> changed;
    if (const HRESULT made = utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &changed); FAILED(made)) return made;
    return changed.CopyTo(source);
  }

 private:
  ComPtr<IDxcUtils> utils_;
  ComPtr<IDxcIncludeHandler> files_;
  std::vector<Planted>* planted_;
};

class Gpu {
 public:
  std::vector<Planted> planted;  // in what is compiled from here on: a picture keeps the kernels it has

  // D3D12\D3D12Core.dll in the current folder (run.ps1 lays it there): the Agility SDK's runtime, as in the helper; without
  // it Windows' own. RENODX_TW_D3D12_DEBUG set (d3d12SDKLayers.dll beside it): the debug layer, its messages printed at the end.
  bool Create(const std::string& dxc_folder) {
    if (LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) == nullptr) return false;
    const HMODULE dxc = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
    if (dxc == nullptr) return false;
    const auto create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc, "DxcCreateInstance"));
    if (FAILED(create(CLSID_DxcUtils, IID_PPV_ARGS(&utils_))) || FAILED(tw_test::CreateCompiler(create, dxc_folder, &compiler_))
        || FAILED(utils_->CreateDefaultIncludeHandler(&includes_))) {
      return false;
    }
    wchar_t folder[MAX_PATH] = {};
    GetCurrentDirectoryW(MAX_PATH, folder);
    const std::filesystem::path agility = std::filesystem::path(folder) / L"D3D12";
    ComPtr<ID3D12SDKConfiguration1> configuration;
    ComPtr<ID3D12DeviceFactory> factory;
    constexpr UINT AGILITY_SDK_VERSION = 621;
    if (!tw_test::TranslatesAhead() && std::filesystem::exists(agility / L"D3D12Core.dll") && SUCCEEDED(D3D12GetInterface(CLSID_D3D12SDKConfiguration, IID_PPV_ARGS(&configuration)))
        && SUCCEEDED(configuration->CreateDeviceFactory(AGILITY_SDK_VERSION, (agility.string() + "\\").c_str(), IID_PPV_ARGS(&factory)))) {
      if (ComPtr<ID3D12Debug> debug; GetEnvironmentVariableW(L"RENODX_TW_D3D12_DEBUG", nullptr, 0) != 0 && SUCCEEDED(factory->GetConfigurationInterface(CLSID_D3D12Debug, IID_PPV_ARGS(&debug)))) {
        debug->EnableDebugLayer();
      }
      // D3D12's own record of a wrong address (DRED).
      if (ComPtr<ID3D12DeviceRemovedExtendedDataSettings> record; SUCCEEDED(factory->GetConfigurationInterface(CLSID_D3D12DeviceRemovedExtendedData, IID_PPV_ARGS(&record)))) {
        record->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
      }
      if (const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter(); adapter != nullptr) {
        factory->CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device_));
        if (device_ != nullptr) tw_test::pipelines_ahead::MakeListed(device_.Get());
      }
    }
    if (device_ == nullptr && FAILED(tw_test::CreateDevice(&device_))) return false;
    if (!tw_test::TranslatesAhead()) {  // for Memory()
      if (const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter(); adapter != nullptr) adapter.As(&adapter_);
    }
    if (SUCCEEDED(device_.As(&messages_))) {
      // Not faults: a buffer's first state (it always starts in COMMON) and the older CheckFeatureSupport.
      std::array<D3D12_MESSAGE_ID, 2> notices = {static_cast<D3D12_MESSAGE_ID>(1328), static_cast<D3D12_MESSAGE_ID>(989)};
      D3D12_MESSAGE_SEVERITY information = D3D12_MESSAGE_SEVERITY_INFO;
      D3D12_INFO_QUEUE_FILTER filter = {.DenyList = {.NumSeverities = 1, .pSeverityList = &information, .NumIDs = static_cast<UINT>(notices.size()), .pIDList = notices.data()}};
      messages_->PushStorageFilter(&filter);
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
    device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5));
    if (options5.RaytracingTier < D3D12_RAYTRACING_TIER_1_1) return false;
    D3D12_FEATURE_DATA_SHADER_MODEL model = {.HighestShaderModel = D3D_SHADER_MODEL_6_9};
    has_micromaps_ = options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_2 && SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))) && model.HighestShaderModel >= D3D_SHADER_MODEL_6_9;
    const D3D12_COMMAND_QUEUE_DESC queue = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    return SUCCEEDED(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_)))
           && SUCCEEDED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_)))
           && SUCCEEDED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_)))
           && SUCCEEDED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)));
  }

  bool HasMicromaps() const { return has_micromaps_; }

  // The debug layer's warnings and errors so far (none without it).
  void PrintMessages() const {
    if (messages_ == nullptr) return;
    size_t bad = 0;
    const UINT64 stored = messages_->GetNumStoredMessages();
    for (UINT64 index = 0; index < stored; ++index) {
      SIZE_T size = 0;
      messages_->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      if (FAILED(messages_->GetMessage(index, message, &size)) || message->Severity > D3D12_MESSAGE_SEVERITY_WARNING) continue;
      if (++bad <= 20) std::printf("D3D12 %d: %s\n", static_cast<int>(message->ID), message->pDescription);
    }
    std::printf("D3D12's debug layer: %llu messages, %zu of them warnings or errors\n", stored, bad);
  }

  ID3D12Device5* Device() const { return device_.Get(); }
  ID3D12GraphicsCommandList4* List() const { return list_.Get(); }

  // What this program holds of the card's own memory, and what Windows lets it hold.
  std::string Memory() const {
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    if (adapter_ == nullptr || FAILED(adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) return "video memory not known";
    return std::format("video memory {} of {} MB", info.CurrentUsage >> 20, info.Budget >> 20);
  }

  // Runs what is recorded and waits for it.
  bool Execute() {
    if (FAILED(list_->Close())) return false;
    const uint64_t sent = GetTickCount64();
    ID3D12CommandList* lists[] = {list_.Get()};
    tw_test::EndIfAsked();
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), ++fence_value_);
    tw_test::WaitForCard(fence_.Get(), fence_value_);
    allocator_->Reset();
    list_->Reset(allocator_.Get(), nullptr);
    kept_.clear();
    const HRESULT lost = device_->GetDeviceRemovedReason();
    if (lost == S_OK) return true;
    // Nothing can be asked of the card any more, and the resources made from now on are null: the program would fall elsewhere, without a word.
    std::printf("FAIL the card has taken the device away: 0x%08X at %s, %llu ms after it was sent (2000 and more: it hung); %s\n", static_cast<unsigned>(lost), sent_dispatch.c_str(), GetTickCount64() - sent, Memory().c_str());
    ComPtr<ID3D12DeviceRemovedExtendedData> record;
    D3D12_DRED_PAGE_FAULT_OUTPUT fault = {};
    if (SUCCEEDED(device_.As(&record)) && SUCCEEDED(record->GetPageFaultAllocationOutput(&fault))) std::printf("wrong address 0x%llX\n", fault.PageFaultVA);
    std::fflush(stdout);
    std::_Exit(3);
  }

  ComPtr<ID3D12Resource> Buffer(uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state,
                                D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>(size, 256), .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    Refused(device_->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource)));
    return resource;
  }

  // A buffer the CPU has filled, read where it lies.
  ComPtr<ID3D12Resource> Upload(const void* data, size_t size) {
    ComPtr<ID3D12Resource> resource = pool_.Buffer(device_.Get(), size, D3D12_HEAP_TYPE_UPLOAD);
    void* mapped = nullptr;
    resource->Map(0, nullptr, &mapped);
    std::memcpy(mapped, data, size);
    resource->Unmap(0, nullptr);
    return resource;
  }

  // A buffer the kernels write.
  ComPtr<ID3D12Resource> Writable(uint64_t size) {
    return Buffer(size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  }

  ComPtr<ID3D12Resource> Texture(uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t slices = 1, uint16_t mips = 1) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = slices, .MipLevels = mips, .Format = format, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> resource;
    Refused(device_->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource)));
    return resource;
  }

  // Tight rows into a texture's slice (or subresource, where it has MIPs).
  void Fill(ID3D12Resource* target, uint32_t slice, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device_->GetCopyableFootprints(&desc, slice, 1, 0, &footprint, nullptr, nullptr, &total);
    std::vector<uint8_t> rows(total);
    const size_t row_size = size_t{footprint.Footprint.Width} * texel_size;
    for (uint32_t y = 0; y < footprint.Footprint.Height; ++y) {
      std::memcpy(rows.data() + (size_t{y} * footprint.Footprint.RowPitch), static_cast<const uint8_t*>(data) + (y * row_size), row_size);
    }
    kept_.push_back(Upload(rows.data(), rows.size()));
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = slice};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = kept_.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list_->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    // The next pass is recorded in the same list (Picture::Run's sun, with the camera's eye): without this it reads, now and
    // then, what the texture held before.
    D3D12_RESOURCE_BARRIER filled = Transition(target, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
    filled.Transition.Subresource = slice;
    list_->ResourceBarrier(1, &filled);
  }

  template <typename T = uint8_t>
  std::vector<T> ReadTexture(ID3D12Resource* source, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device_->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    const ComPtr<ID3D12Resource> readback = pool_.Buffer(device_.Get(), total, D3D12_HEAP_TYPE_READBACK);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    list_->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    const size_t row_size = desc.Width * texel_size;
    std::vector<T> texels(row_size * desc.Height / sizeof(T));
    if (!Execute()) return {};
    uint8_t* mapped = nullptr;
    readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(reinterpret_cast<uint8_t*>(texels.data()) + (y * row_size), mapped + (size_t{y} * footprint.Footprint.RowPitch), row_size);
    }
    readback->Unmap(0, nullptr);
    return texels;
  }

  std::vector<uint8_t> ReadBuffer(ID3D12Resource* source, uint64_t size) {
    const ComPtr<ID3D12Resource> readback = pool_.Buffer(device_.Get(), size, D3D12_HEAP_TYPE_READBACK);
    const D3D12_RESOURCE_BARRIER to_copy = Transition(source, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const D3D12_RESOURCE_BARRIER back = Transition(source, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list_->ResourceBarrier(1, &to_copy);
    list_->CopyBufferRegion(readback.Get(), 0, source, 0, size);
    list_->ResourceBarrier(1, &back);
    std::vector<uint8_t> bytes(size);
    if (!Execute()) return {};
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    std::memcpy(bytes.data(), mapped, size);
    readback->Unmap(0, nullptr);
    return bytes;
  }

  // A shader as build.ps1 compiles the module's (-O3, 16-bit types, RTXDI's headers), a compute shader or with RAY_GENERATION_DEFINE a ray
  // generation shader, its root signature one table of what its reflection names. `changes`: planted faults, in the shader's own file or in one it includes.
  bool Compile(const std::string& path, const std::string& include, const std::vector<std::string>& defines, Kernel* kernel, const std::vector<TextChange>& changes = {}) {
    const bool micromaps = std::ranges::find(defines, MICROMAPS_DEFINE) != defines.end();
    const std::wstring wide_path(path.begin(), path.end());
    const std::wstring wide_include(include.begin(), include.end());
    std::vector<std::wstring> wide_defines;
    for (const std::string& define : defines) wide_defines.emplace_back(define.begin(), define.end());
    const bool ray_generation = std::ranges::find(defines, RAY_GENERATION_DEFINE) != defines.end();
    const bool materials = std::ranges::find(defines, "RT_HIT_MATERIALS") != defines.end();
    const std::wstring target = std::wstring(ray_generation ? L"lib_6_" : L"cs_6_") + (micromaps ? L"9" : (materials ? L"6" : L"5"));
    std::vector<LPCWSTR> arguments = {wide_path.c_str(), L"-T", target.c_str(), L"-O3", L"-enable-16bit-types", L"-I", wide_include.c_str()};
    if (!ray_generation) {
      arguments.insert(arguments.end(), {L"-E", L"main"});
    }
    const bool strict = std::ranges::find(defines, STRICT_DEFINE) != defines.end();
    if (strict) {
      arguments.push_back(L"-Gis");
    }
    for (const std::wstring& define : wide_defines) {
      arguments.push_back(L"-D");
      arguments.push_back(define.c_str());
    }
    ComPtr<IDxcIncludeHandler> includes = Microsoft::WRL::Make<ChangedIncludes>(utils_.Get(), includes_.Get(), changes);
    if (!planted.empty()) includes = Microsoft::WRL::Make<PlantingIncludes>(utils_.Get(), includes.Get(), &planted);
    ComPtr<IDxcBlob> source;
    if (FAILED(includes->LoadSource(wide_path.c_str(), &source))) {
      std::printf("no file, or a fault without its line: %s\n", path.c_str());
      return false;
    }
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    compiler_->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result));
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("compile failed: %s\n", (errors != nullptr) ? errors->GetStringPointer() : "");
      return false;
    }
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection;
    if (FAILED(result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection), nullptr)) || FAILED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr))) return false;
    const DxcBuffer reflection_buffer = {.Ptr = reflection->GetBufferPointer(), .Size = reflection->GetBufferSize()};
    // What the shader names, of a compute shader's or a library function's reflection.
    const auto read = [&](auto* from, auto desc) {
      from->GetDesc(&desc);
      kernel->bindings.resize(desc.BoundResources);
      for (UINT index = 0; index < desc.BoundResources; ++index) {
        D3D12_SHADER_INPUT_BIND_DESC& bind = kernel->bindings[index];
        from->GetResourceBindingDesc(index, &bind);
        if (bind.Type != D3D_SIT_CBUFFER) continue;
        D3D12_SHADER_BUFFER_DESC constants = {};
        from->GetConstantBufferByName(bind.Name)->GetDesc(&constants);
        kernel->constant_bytes[bind.Name] = constants.Size;
      }
    };
    if (ray_generation) {
      if (FAILED(utils_->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&kernel->library)))) return false;
      D3D12_LIBRARY_DESC functions = {};
      kernel->library->GetDesc(&functions);
      if (functions.FunctionCount != 1) {
        std::printf("not one ray generation shader in %s: %u\n", path.c_str(), functions.FunctionCount);
        return false;
      }
      read(kernel->library->GetFunctionByIndex(0), D3D12_FUNCTION_DESC{});
    } else {
      if (FAILED(utils_->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&kernel->reflection)))) return false;
      read(kernel->reflection.Get(), D3D12_SHADER_DESC{});
      kernel->reflection->GetThreadGroupSize(&kernel->group[0], &kernel->group[1], &kernel->group[2]);
    }
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    UINT descriptors = 0;
    for (const D3D12_SHADER_INPUT_BIND_DESC& bind : kernel->bindings) {
      if (bind.Type == D3D_SIT_SAMPLER) {
        samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .MaxLOD = D3D12_FLOAT32_MAX, .ShaderRegister = bind.BindPoint});
        continue;
      }
      D3D12_DESCRIPTOR_RANGE_TYPE type = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      if (bind.Type == D3D_SIT_CBUFFER) {
        type = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
      } else if (Writes(bind.Type)) {
        type = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
      }
      ranges.push_back({.RangeType = type, .NumDescriptors = std::max(bind.BindCount, 1u), .BaseShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space, .OffsetInDescriptorsFromTableStart = descriptors});
      descriptors += std::max(bind.BindCount, 1u);
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC desc = {.NumParameters = 1, .pParameters = &table, .NumStaticSamplers = static_cast<UINT>(samplers.size()), .pStaticSamplers = samplers.data(), .Flags = D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED};
    if (const HRESULT made = twattila::dlaa_helper::MakeRootSignature(device_.Get(), desc, &kernel->root); FAILED(made)) {
      std::printf("no root signature of %s: 0x%08X\n", path.c_str(), static_cast<unsigned>(made));
      return false;
    }
    if (ray_generation) {
      kernel->record = Buffer(twattila::dlaa_helper::RAY_RECORD, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
      uint8_t* record = nullptr;
      if (FAILED(kernel->record->Map(0, nullptr, reinterpret_cast<void**>(&record)))) return false;
      HRESULT made = E_FAIL;
      tw_test::in_driver.Enter();
      kernel->rays = twattila::dlaa_helper::MakeRayGeneration(device_.Get(), kernel->root.Get(),
                                                              {static_cast<const unsigned char*>(object->GetBufferPointer()), object->GetBufferSize()}, L"RayGen", record, &made);
      tw_test::in_driver.Leave();
      kernel->record->Unmap(0, nullptr);
      if (kernel->rays == nullptr) {
        std::printf("no state object of %s: 0x%08X\n", path.c_str(), static_cast<unsigned>(made));
      }
      return kernel->rays != nullptr;
    }
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = kernel->root.Get(),
                                                        .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    const HRESULT made = tw_test::MakePipeline(device_.Get(), pipeline, &kernel->pipeline);
    if (FAILED(made)) {
      std::printf("no pipeline of %s: 0x%08X\n", path.c_str(), static_cast<unsigned>(made));
    }
    return SUCCEEDED(made);
  }

  // Dispatches `kernel` with its resources by name (an array's elements as name[i]) and its cbuffers' bytes, and waits. `groups`: thread groups, a
  // ray generation shader's rays.
  bool Run(const Kernel& kernel, const std::map<std::string, Bound>& bound, const std::map<std::string, std::vector<uint8_t>>& constants,
           const std::vector<UINT>& groups) {
    UINT descriptors = 0;
    for (const auto& bind : kernel.bindings) descriptors += std::max(bind.BindCount, 1u);
    ID3D12DescriptorHeap* const heap = pool_.Descriptors(device_.Get(), std::max(descriptors, 1u));
    if (heap == nullptr) return false;
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
    const UINT step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (const auto& bind : kernel.bindings) {
      if (bind.Type == D3D_SIT_SAMPLER) continue;
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element) {
        const auto found = bound.find((bind.BindCount > 1) ? std::format("{}[{}]", bind.Name, element) : std::string(bind.Name));
        const Bound view = (found != bound.end() ? found->second : Bound{});
        if (bind.Type == D3D_SIT_CBUFFER) {
          std::vector<uint8_t> bytes((kernel.constant_bytes.at(bind.Name) + 255u) & ~255u);
          if (const auto given = constants.find(bind.Name); given != constants.end()) {
            std::memcpy(bytes.data(), given->second.data(), std::min(bytes.size(), given->second.size()));
          }
          kept_.push_back(Upload(bytes.data(), bytes.size()));
          const D3D12_CONSTANT_BUFFER_VIEW_DESC cbv = {.BufferLocation = kept_.back()->GetGPUVirtualAddress(), .SizeInBytes = static_cast<UINT>(bytes.size())};
          device_->CreateConstantBufferView(&cbv, handle);
        } else if (Writes(bind.Type)) {
          CreateWritableView(bind, view, handle);
        } else {
          CreateReadableView(bind, view, handle);
        }
        handle.ptr += step;
      }
    }
    ID3D12DescriptorHeap* heaps[] = {heap, pool_.MaskSamplers(device_.Get())};
    list_->SetDescriptorHeaps(2, heaps);
    list_->SetComputeRootSignature(kernel.root.Get());
    list_->SetComputeRootDescriptorTable(0, heap->GetGPUDescriptorHandleForHeapStart());
    if (kernel.rays != nullptr) {
      twattila::dlaa_helper::DispatchRayGeneration(list_.Get(), kernel.rays.Get(), kernel.record.Get(), 0, groups[0], groups[1]);
    } else {
      list_->SetPipelineState(kernel.pipeline.Get());
      list_->Dispatch(groups[0], groups[1], groups[2]);
    }
    return Execute();
  }

 private:
  // A resource the card refuses would be bound as nothing, without a word.
  void Refused(HRESULT made) const {
    if (SUCCEEDED(made)) return;
    std::printf("FAIL a resource was refused: 0x%08X after %s; %s\n", static_cast<unsigned>(made), sent_dispatch.c_str(), Memory().c_str());
    std::fflush(stdout);
    std::_Exit(5);
  }

  static bool Writes(D3D_SHADER_INPUT_TYPE type) {
    return type == D3D_SIT_UAV_RWTYPED || type == D3D_SIT_UAV_RWSTRUCTURED || type == D3D_SIT_UAV_RWBYTEADDRESS;
  }

  static D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    return {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
            .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
  }

  void CreateWritableView(const D3D12_SHADER_INPUT_BIND_DESC& bind, const Bound& view, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = (view.format != DXGI_FORMAT_UNKNOWN ? view.format : DXGI_FORMAT_R32_UINT),
                                             .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    if (bind.Type == D3D_SIT_UAV_RWSTRUCTURED) {
      desc = {.ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = view.elements, .StructureByteStride = std::max(view.stride, 4u)}};
    } else if (bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
      desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = view.elements, .Flags = D3D12_BUFFER_UAV_FLAG_RAW}};
    } else if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
      desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
      desc.Buffer = {.NumElements = view.elements};
    } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
      desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
      desc.Texture2DArray = {.ArraySize = 1};
    }
    device_->CreateUnorderedAccessView(view.resource, nullptr, &desc, handle);
  }

  void CreateReadableView(const D3D12_SHADER_INPUT_BIND_DESC& bind, const Bound& view, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = {.Format = (view.format != DXGI_FORMAT_UNKNOWN ? view.format : DXGI_FORMAT_R32_UINT),
                                            .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                            .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                            .Texture2D = {.MipLevels = (view.resource != nullptr ? view.resource->GetDesc().MipLevels : 1u)}};
    ID3D12Resource* resource = view.resource;
    if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
      desc = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
              .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
              .RaytracingAccelerationStructure = {.Location = (resource != nullptr ? resource->GetGPUVirtualAddress() : 0)}};
      resource = nullptr;
    } else if (bind.Type == D3D_SIT_STRUCTURED) {
      desc = {.ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Buffer = {.NumElements = view.elements, .StructureByteStride = std::max(view.stride, 4u)}};
    } else if (bind.Type == D3D_SIT_BYTEADDRESS) {
      desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Buffer = {.NumElements = view.elements, .Flags = D3D12_BUFFER_SRV_FLAG_RAW}};
    } else if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
      desc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
      desc.Buffer = {.NumElements = view.elements};
    } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
      desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
      desc.Texture2DArray = {.MipLevels = 1, .ArraySize = (resource != nullptr ? resource->GetDesc().DepthOrArraySize : 1u)};
    } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) {
      desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
      desc.TextureCube = {.MipLevels = (resource != nullptr ? resource->GetDesc().MipLevels : 1u)};
    } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY) {
      desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
      desc.TextureCubeArray = {.MipLevels = 1, .NumCubes = 1};
    }
    device_->CreateShaderResourceView(resource, &desc, handle);
  }

  ComPtr<IDxcUtils> utils_;
  ComPtr<IDxcCompiler3> compiler_;
  ComPtr<IDxcIncludeHandler> includes_;
  ComPtr<IDXGIAdapter3> adapter_;
  ComPtr<ID3D12Device5> device_;
  ComPtr<ID3D12InfoQueue> messages_;
  bool has_micromaps_ = false;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList4> list_;
  ComPtr<ID3D12Fence> fence_;
  uint64_t fence_value_ = 0;
  tw_test::ResourcePool pool_;
  std::vector<ComPtr<ID3D12Resource>> kept_;  // the recorded commands' uploads
};

}  // namespace tw_rt_pt
