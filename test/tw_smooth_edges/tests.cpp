/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smooth Shadow Edges (R-2638) on the card at 4K: the helper's own shaders (rt_lift.hlsl, then every pass whose rays go to the sun or a torch) over a
// round tower (24 flat sides, 4 m across, 12 m high) and a helmet (16 sides, 12 cm across), painted round by their corners' normals in 8 bits. The
// picture is as wide as the thing, whatever the distance. One side looks 1 degree away from the light at its middle: its triangle is dark, its paint
// lit up to the next side. A pixel's error: (what its ray found x the paint's n.L) - the paint's n.L, in shares of the brightest place; its step: the
// error against the pixel beside and below. Every bar was written before the first run (GFRD's brief of 12-25).
//   T3  the sun 20 and 45 degrees up, 10, 100 and 1000 m away, rt_trace and the unified mode's primary, both values of the row: the mean error at most
//       0.1 %, no step over 1 %. The row off must show the edge this is about as large as the shape gives it (OFF_STEPS), else the test proves nothing: until
//       12-28 a step of 4 %, from a sum over a helmet twice as wide. PLANTED: (a) the small step
//       on the ray's side (1000 m); (b) the triangle's normal turned to the sun in rt_lift; (c) the lift of the pixel one whole side of the tower away, to
//       the left or to the right; (c2) the other slice of the lift's texture.
//   T4  the same tower and helmet, a torch 3 m from the side's middle: the torches' list, RTXDI, NEE-AT, the unified primary. The torch's falloff is left out:
//       the light of RTXDI and NEE-AT is taken against the same passes with every ray let through. PLANTED: (d) the triangle's own question left in
//       UnderLitFace; (e) the whole lift added to the place the light is worked out from, a torch 1 m away, with its falloff: the mean over 0.1 %.
//   T5  T4's torch by RTXDI with its history over 64 frames, the camera moving 1 cm a frame, in the band where the triangle looks away and the paint does not:
//       the mean light within 1 % of the same without reuse, the spread between pixels at most 1 % of that mean: the standard deviation of the difference
//       to the same film with every ray let through (the same random numbers). Not to the light without reuse: NVIDIA's reuse itself spreads by 3.4 %
//       there, its history comes from up to 3 pixels away and the light's normal has 8 bits. NVIDIA's neighbours are off for the spread: their weights
//       differ by the paint's angle over 32 pixels, with the row or without; with them on the mean alone is judged and the spread told.
//       PLANTED: (f) the last trace's slice cleared each frame: the spread over 50 %; (g) rt_di_initial's own surface without the lift: no light
//       (without reuse: a history brings in 3 % from the lit side's pixels beside the band).
//   T6  a flat wall, 4 x 3 m, its corners' normals 30 degrees out, a beam 20 cm proud of it, the sun 35 degrees over the wall's plane: by the rule not one
//       pixel of its shadow differs from the row off; NVIDIA's whole lift must differ (known: it loses shadow). PLANTED: the rule's share always 1.
//   T7  a wall of 5 cm and one of a single sheet, 4 x 3 m, corners 0, 15, 30 and 45 degrees out, a torch 2 m behind the middle: no pixel's torch ray says
//       "reached". PLANTED: UnderLitFace not asked: the torch shines through the sheet. No paint there sees that torch, so no lift acts; TOLD, without a
//       bar: a torch 30 cm beside the wall and 20 cm behind it, which the paint near the edge sees.
// Usage: smooth_edges.exe <repository> <dxc folder> <RTXDI Include folder> <RTXPT Shaders folder> [translate]
//   translate: the shaders alone, into the tests' store (no card ticket needed). TW_TEST_DEBUG_LAYER=1: with Direct3D's checks, their errors fail it.
#include <windows.h>

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include <DirectXPackedVector.h>

#include <Rtxdi/DI/ReSTIRDI.h>
#include <Rtxdi/DI/ReSTIRDIParameters.h>
#include <Rtxdi/RtxdiUtils.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_di_settings.hpp"
#include "../tw_device.hpp"
#include "../tw_resource_pool.hpp"
#include "../tw_shader_cache.hpp"

namespace {

using Microsoft::WRL::ComPtr;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;
using Rows = std::array<Float4, 4>;

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t PIXELS = WIDTH * HEIGHT;
constexpr uint32_t OFFSETS = 1024;
constexpr uint32_t LISTED_ROOM = 32768;  // rt_scene.hlsli's

// rt_scene.hlsli's words.
constexpr uint32_t SUN_SHADOWS = 1;
constexpr uint32_t RULE = 1;
constexpr uint32_t NVIDIA = 2;
constexpr uint32_t KEPT = 4;
constexpr uint32_t FRESH = 8;
constexpr uint32_t PARITY = 32768;  // PATH_AMBIENT_PARITY: checked against the shader's text at the start
// rt_di_surface.hlsli's.
constexpr uint32_t DI_HISTORY = 1;
constexpr uint32_t DI_NO_TEMPORAL = 8;
constexpr uint32_t DI_NO_SPATIAL = twattila::dlaa_helper::DI_NO_SPATIAL;

int failures = 0;

void Require(bool condition, std::string_view what) {
  if (!condition) throw std::runtime_error(std::string(what));
}
void Require(HRESULT result, std::string_view what) {
  if (FAILED(result)) throw std::runtime_error(std::format("{}: {:#010x}", what, static_cast<uint32_t>(result)));
}
void Bar(bool passed, const std::string& line) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", line.c_str());
  failures += passed ? 0 : 1;
}

// One text of a shader's file, there exactly once, that this build has otherwise.
struct Change {
  std::string_view file;
  std::string_view from;
  std::string to;
};

struct Shader {
  std::string file;  // in the repository
  std::vector<std::string_view> defines;
  std::vector<Change> changes;
};

// DXC's own include handler with a shader's changes.
class Includes final : public IDxcIncludeHandler {
 public:
  Includes(IDxcUtils* utils, IDxcIncludeHandler* files, const Shader& shader) : utils_(utils), files_(files), shader_(shader), applied_(shader.changes.size()) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    const HRESULT loaded = files_->LoadSource(name, source);
    return SUCCEEDED(loaded) ? Apply(name, source) : loaded;
  }
  HRESULT Apply(std::wstring_view name, IDxcBlob** source) {
    std::string text;
    for (size_t index = 0; index < shader_.changes.size(); ++index) {
      const Change& change = shader_.changes[index];
      if (!name.ends_with(std::wstring(change.file.begin(), change.file.end()))) continue;
      if (text.empty()) {
        text.assign(static_cast<const char*>((*source)->GetBufferPointer()), (*source)->GetBufferSize());
        std::erase(text, '\r');
      }
      const size_t at = text.find(change.from);
      if (at == std::string::npos || text.find(change.from, at + 1) != std::string::npos) {
        std::printf("a change's text is not once in %.*s: %.*s\n", static_cast<int>(change.file.size()), change.file.data(), static_cast<int>(change.from.size()), change.from.data());
        return E_FAIL;
      }
      text.replace(at, change.from.size(), change.to);
      applied_[index] = true;
    }
    if (text.empty()) return S_OK;
    ComPtr<IDxcBlobEncoding> changed;
    if (const HRESULT made = utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &changed); FAILED(made)) return made;
    (*source)->Release();
    *source = changed.Detach();
    return S_OK;
  }
  [[nodiscard]] bool Applied() const { return std::ranges::all_of(applied_, [](bool applied) { return applied; }); }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
    if (id != __uuidof(IDxcIncludeHandler) && id != __uuidof(IUnknown)) return E_NOINTERFACE;
    *object = this;
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }  // on the stack of the build that uses it
  ULONG STDMETHODCALLTYPE Release() override { return 1; }

 private:
  IDxcUtils* utils_;
  IDxcIncludeHandler* files_;
  const Shader& shader_;
  std::vector<bool> applied_;
};

struct Code {
  ComPtr<IDxcBlob> object;
  ComPtr<ID3D12ShaderReflection> reflection;
};

class Translator {
 public:
  Translator(const std::string& repository, const std::string& dxc_folder, const std::string& rtxdi, const std::string& rtxpt)
      : repository_(repository), rtxdi_(rtxdi.begin(), rtxdi.end()), rtxpt_(rtxpt.begin(), rtxpt.end()), dxc_folder_(dxc_folder) {
    Require(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr, "dxil.dll");
    const HMODULE library = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
    Require(library != nullptr, "dxcompiler.dll");
    create_ = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(library, "DxcCreateInstance"));
    Require(create_ != nullptr, "DxcCreateInstance");
  }

  // Any thread's.
  [[nodiscard]] bool Translate(const Shader& shader, Code* code) const {
    ComPtr<IDxcUtils> utils;
    ComPtr<IDxcCompiler3> compiler;
    ComPtr<IDxcIncludeHandler> files;
    ComPtr<IDxcBlobEncoding> file;
    const std::string path = repository_ + "\\" + shader.file;
    const std::wstring wide_path(path.begin(), path.end());
    if (FAILED(create_(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) || FAILED(tw_test::CreateCompiler(create_, dxc_folder_, &compiler))
        || FAILED(utils->CreateDefaultIncludeHandler(&files)) || FAILED(utils->LoadFile(wide_path.c_str(), nullptr, &file))) {
      std::printf("not read: %s\n", path.c_str());
      return false;
    }
    ComPtr<IDxcBlob> source = file;
    Includes handler(utils.Get(), files.Get(), shader);
    if (FAILED(handler.Apply(wide_path, source.GetAddressOf()))) return false;
    std::vector<std::wstring> defines;
    for (const std::string_view define : shader.defines) defines.emplace_back(define.begin(), define.end());
    std::vector<LPCWSTR> arguments = {wide_path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3", L"-I", rtxdi_.c_str(), L"-I", rtxpt_.c_str()};
    for (const std::wstring& define : defines) arguments.insert(arguments.end(), {L"-D", define.c_str()});
    const DxcBuffer buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    HRESULT status = E_FAIL;
    if (FAILED(compiler->Compile(&buffer, arguments.data(), static_cast<UINT32>(arguments.size()), &handler, IID_PPV_ARGS(&result))) || FAILED(result->GetStatus(&status))
        || FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      if (result != nullptr) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("%s does not compile: %s\n", shader.file.c_str(), (errors != nullptr) ? errors->GetStringPointer() : "");
      return false;
    }
    if (!handler.Applied()) {
      std::printf("%s: a change's file was not read\n", shader.file.c_str());
      return false;
    }
    ComPtr<IDxcBlob> reflection;
    if (FAILED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&code->object), nullptr)) || FAILED(result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection), nullptr))) return false;
    const DxcBuffer described = {.Ptr = reflection->GetBufferPointer(), .Size = reflection->GetBufferSize()};
    return SUCCEEDED(utils->CreateReflection(&described, IID_PPV_ARGS(&code->reflection)));
  }

 private:
  std::string repository_;
  std::wstring rtxdi_;
  std::wstring rtxpt_;
  std::string dxc_folder_;
  DxcCreateInstanceProc create_ = nullptr;
};

// A binding by its name in the shader: a texture's format, a buffer's elements and stride.
struct Bound {
  ID3D12Resource* resource = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT elements = 1;
  UINT stride = 0;
};
using Bindings = std::map<std::string, Bound>;

struct Pass {
  ComPtr<ID3D12ShaderReflection> reflection;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12DescriptorHeap> heap;
  std::map<std::string, ComPtr<ID3D12Resource>> constants;
  std::map<std::string, uint8_t*> mapped;

  // A constant by its name, wherever this pass has it.
  void Set(const char* name, const void* value, size_t size) {
    for (const auto& [buffer, bytes] : mapped) {
      D3D12_SHADER_VARIABLE_DESC variable = {};
      if (SUCCEEDED(reflection->GetConstantBufferByName(buffer.c_str())->GetVariableByName(name)->GetDesc(&variable))) {
        std::memcpy(bytes + variable.StartOffset, value, std::min<size_t>(size, variable.Size));
      }
    }
  }
  template <typename Value>
  void Set(const char* name, const Value& value) {
    Set(name, std::addressof(value), sizeof(value));
  }
};

class Card {
 public:
  Card() {
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
    Require(adapter != nullptr, "an adapter");
    if (GetEnvironmentVariableA("TW_TEST_DEBUG_LAYER", nullptr, 0) != 0) {
      ComPtr<ID3D12Debug> debug;
      Require(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "the debug layer");
      debug->EnableDebugLayer();
    }
    Require(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device_)), "the device");
    device_.As(&messages_);
    constexpr D3D12_COMMAND_QUEUE_DESC QUEUE = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    Require(device_->CreateCommandQueue(&QUEUE, IID_PPV_ARGS(&queue_)), "the queue");
    Require(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_)), "the allocator");
    Require(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_)), "the list");
    Require(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "the fence");
  }

  // The debug layer's errors, said here.
  [[nodiscard]] uint64_t LayerErrors() const {
    uint64_t errors = 0;
    for (uint64_t index = 0; messages_ != nullptr && index < messages_->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages_->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* const message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      if (FAILED(messages_->GetMessage(index, message, &size)) || message->Severity > D3D12_MESSAGE_SEVERITY_ERROR) continue;
      if (++errors <= 8) std::printf("  Direct3D: %s\n", message->pDescription);
    }
    return errors;
  }

  void Execute() {
    Require(list_->Close(), "the list's end");
    ID3D12CommandList* const lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), ++fence_value_);
    fence_->SetEventOnCompletion(fence_value_, nullptr);
    Require(device_->GetDeviceRemovedReason(), "the device");
    allocator_->Reset();
    list_->Reset(allocator_.Get(), nullptr);
    staging_.clear();
  }

  [[nodiscard]] ComPtr<ID3D12Resource> Texture(uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t slices = 1) const {
    constexpr D3D12_HEAP_PROPERTIES HEAP = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = slices, .MipLevels = 1,
                                      .Format = format, .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> texture;
    Require(device_->CreateCommittedResource(&HEAP, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture)), "a texture");
    return texture;
  }
  [[nodiscard]] ComPtr<ID3D12Resource> Buffer(uint64_t size, D3D12_RESOURCE_STATES state) const {
    constexpr D3D12_HEAP_PROPERTIES HEAP = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>(size, 256), .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    ComPtr<ID3D12Resource> buffer;
    Require(device_->CreateCommittedResource(&HEAP, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&buffer)), "a buffer");
    return buffer;
  }
  [[nodiscard]] ComPtr<ID3D12Resource> Upload(const void* data, size_t size) {
    ComPtr<ID3D12Resource> buffer = pool_.Buffer(device_.Get(), size, D3D12_HEAP_TYPE_UPLOAD);
    Write(buffer.Get(), data, size);
    return buffer;
  }
  static void Write(ID3D12Resource* upload, const void* data, size_t size) {
    void* mapped = nullptr;
    Require(upload->Map(0, nullptr, &mapped), "an upload buffer");
    std::memcpy(mapped, data, size);
    upload->Unmap(0, nullptr);
  }

  void Fill(ID3D12Resource* texture, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device_->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    std::vector<uint8_t> rows(total);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(rows.data() + (size_t{y} * footprint.Footprint.RowPitch), static_cast<const uint8_t*>(data) + (y * desc.Width * texel_size), desc.Width * texel_size);
    }
    staging_.push_back(Upload(rows.data(), rows.size()));
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = texture, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging_.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list_->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Execute();
  }

  void CopyBuffer(const void* data, size_t size, ID3D12Resource* to) {
    const ComPtr<ID3D12Resource> from = Upload(data, size);
    list_->CopyBufferRegion(to, 0, from.Get(), 0, size);
    Execute();
  }

  // A picture's slice 0 into another's `slice`.
  void Copy(ID3D12Resource* from, ID3D12Resource* to, uint32_t slice = 0) {
    const D3D12_TEXTURE_COPY_LOCATION target = {.pResource = to, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = slice};
    const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = from, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    list_->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
    Execute();
  }

  // Every pixel's first `Value` of its texel.
  template <typename Value>
  [[nodiscard]] std::vector<Value> Read(ID3D12Resource* texture, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device_->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    const ComPtr<ID3D12Resource> readback = pool_.Buffer(device_.Get(), total, D3D12_HEAP_TYPE_READBACK);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = texture, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    list_->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Execute();
    std::vector<Value> values(desc.Width * desc.Height);
    void* mapped = nullptr;
    Require(readback->Map(0, nullptr, &mapped), "a readback");
    for (uint32_t y = 0; y < desc.Height; ++y) {
      const uint8_t* const row = static_cast<const uint8_t*>(mapped) + (size_t{y} * footprint.Footprint.RowPitch);
      for (uint64_t x = 0; x < desc.Width; ++x) std::memcpy(&values[(y * desc.Width) + x], row + (x * texel_size), sizeof(Value));
    }
    readback->Unmap(0, nullptr);
    return values;
  }

  void Make(const Code& code, Pass* pass) const {
    pass->reflection = code.reflection;
    D3D12_SHADER_DESC desc = {};
    code.reflection->GetDesc(&desc);
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    UINT descriptors = 0;
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      code.reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) {
        samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .MaxLOD = D3D12_FLOAT32_MAX, .ShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space});
        continue;
      }
      const UINT count = std::max(bind.BindCount, 1u);
      D3D12_DESCRIPTOR_RANGE_TYPE type = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      if (bind.Type == D3D_SIT_CBUFFER) type = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
      if (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) type = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
      ranges.push_back({.RangeType = type, .NumDescriptors = count, .BaseShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space, .OffsetInDescriptorsFromTableStart = descriptors});
      descriptors += count;
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root = {.NumParameters = 1, .pParameters = &table, .NumStaticSamplers = static_cast<UINT>(samplers.size()), .pStaticSamplers = samplers.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> errors;
    Require(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors), "a root signature");
    Require(device_->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&pass->root)), "a root signature");
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = pass->root.Get(), .CS = {.pShaderBytecode = code.object->GetBufferPointer(), .BytecodeLength = code.object->GetBufferSize()}};
    Require(device_->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&pass->pipeline)), "a pipeline");
    const D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = std::max(descriptors, 1u), .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    Require(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pass->heap)), "a descriptor heap");
  }

  // Every view by its name (an array's element as name[i]), null ones for the others; the constants stay (0 at first).
  void Bind(Pass* pass, const Bindings& bindings) {
    D3D12_SHADER_DESC desc = {};
    pass->reflection->GetDesc(&desc);
    const UINT step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) continue;
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element, handle.ptr += step) {
        if (bind.Type == D3D_SIT_CBUFFER) {
          BindConstants(pass, bind.Name, handle);
          continue;
        }
        const auto found = bindings.find((bind.BindCount > 1) ? std::format("{}[{}]", bind.Name, element) : std::string(bind.Name));
        BindView(bind, (found != bindings.end()) ? found->second : Bound{}, handle);
      }
    }
  }

  void Dispatch(Pass* pass) {
    ID3D12DescriptorHeap* const heaps[] = {pass->heap.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    list_->SetComputeRootSignature(pass->root.Get());
    list_->SetPipelineState(pass->pipeline.Get());
    list_->SetComputeRootDescriptorTable(0, pass->heap->GetGPUDescriptorHandleForHeapStart());
    list_->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
    Execute();
  }

  // The structure of `triangles` (three corners each); of one instance of it, moved by `place`.
  [[nodiscard]] ComPtr<ID3D12Resource> BuildShape(std::span<const Float3> triangles) {
    const ComPtr<ID3D12Resource> vertices = Upload(triangles.data(), triangles.size_bytes());
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
                                                     .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = static_cast<UINT>(triangles.size()),
                                                                   .VertexBuffer = {.StartAddress = vertices->GetGPUVirtualAddress(), .StrideInBytes = sizeof(Float3)}}};
    return Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
  }
  [[nodiscard]] ComPtr<ID3D12Resource> BuildScene(ID3D12Resource* shape, const Float3& place) {
    D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = 0x01, .AccelerationStructure = shape->GetGPUVirtualAddress()};
    for (size_t axis = 0; axis < 3; ++axis) {
      instance.Transform[axis][axis] = 1.f;
      instance.Transform[axis][3] = place[axis];
    }
    const ComPtr<ID3D12Resource> instances = Upload(&instance, sizeof(instance));
    return Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                  .InstanceDescs = instances->GetGPUVirtualAddress()});
  }

 private:
  [[nodiscard]] ComPtr<ID3D12Resource> Build(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    device_->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    ComPtr<ID3D12Resource> built = Buffer(sizes.ResultDataMaxSizeInBytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    const ComPtr<ID3D12Resource> scratch = Buffer(sizes.ScratchDataSizeInBytes, D3D12_RESOURCE_STATE_COMMON);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {.DestAccelerationStructureData = built->GetGPUVirtualAddress(), .Inputs = inputs,
                                                                      .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    list_->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    Execute();
    return built;
  }

  void BindConstants(Pass* pass, const char* name, D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    D3D12_SHADER_BUFFER_DESC desc = {};
    pass->reflection->GetConstantBufferByName(name)->GetDesc(&desc);
    const UINT size = (desc.Size + 255u) & ~255u;
    ComPtr<ID3D12Resource>& constants = pass->constants[name];
    if (constants == nullptr) {
      constants = pool_.Buffer(device_.Get(), size, D3D12_HEAP_TYPE_UPLOAD);
      Require(constants->Map(0, nullptr, reinterpret_cast<void**>(&pass->mapped[name])), "a pass's constants");
    }
    const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = constants->GetGPUVirtualAddress(), .SizeInBytes = size};
    device_->CreateConstantBufferView(&view, handle);
  }

  void BindView(const D3D12_SHADER_INPUT_BIND_DESC& bind, const Bound& bound, D3D12_CPU_DESCRIPTOR_HANDLE handle) const {
    const bool in_buffer = bind.Dimension == D3D_SRV_DIMENSION_BUFFER || bind.Dimension == D3D_SRV_DIMENSION_BUFFEREX;
    const UINT slices = (bound.resource != nullptr) ? bound.resource->GetDesc().DepthOrArraySize : 1u;
    if (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
      D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = (bound.format != DXGI_FORMAT_UNKNOWN) ? bound.format : DXGI_FORMAT_R32_UINT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
      if (bind.Type == D3D_SIT_UAV_RWSTRUCTURED) {
        view = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = bound.elements, .StructureByteStride = std::max(bound.stride, 4u)}};
      } else if (bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
        view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = bound.elements, .Flags = D3D12_BUFFER_UAV_FLAG_RAW}};
      } else if (in_buffer) {
        view = {.Format = view.Format, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = bound.elements}};
      } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
        view = {.Format = view.Format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY, .Texture2DArray = {.ArraySize = slices}};
      }
      device_->CreateUnorderedAccessView(bound.resource, nullptr, &view, handle);
      return;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = (bound.format != DXGI_FORMAT_UNKNOWN) ? bound.format : DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                            .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    ID3D12Resource* resource = bound.resource;
    if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
      view.Format = DXGI_FORMAT_UNKNOWN;
      view.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
      view.RaytracingAccelerationStructure = {.Location = (resource != nullptr) ? resource->GetGPUVirtualAddress() : 0};
      resource = nullptr;
    } else if (bind.Type == D3D_SIT_STRUCTURED) {
      view.Format = DXGI_FORMAT_UNKNOWN;
      view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
      view.Buffer = {.NumElements = bound.elements, .StructureByteStride = std::max(bound.stride, 4u)};
    } else if (bind.Type == D3D_SIT_BYTEADDRESS) {
      view.Format = DXGI_FORMAT_R32_TYPELESS;
      view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
      view.Buffer = {.NumElements = bound.elements, .Flags = D3D12_BUFFER_SRV_FLAG_RAW};
    } else if (in_buffer) {
      view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
      view.Buffer = {.NumElements = bound.elements};
    } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
      view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
      view.Texture2DArray = {.MipLevels = 1, .ArraySize = slices};
    } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE3D) {
      view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
      view.Texture3D = {.MipLevels = 1};
    } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) {
      view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
      view.TextureCube = {.MipLevels = 1};
    }
    device_->CreateShaderResourceView(resource, &view, handle);
  }

  ComPtr<ID3D12Device5> device_;
  ComPtr<ID3D12InfoQueue> messages_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList4> list_;
  ComPtr<ID3D12Fence> fence_;
  uint64_t fence_value_ = 0;
  tw_test::ResourcePool pool_;
  std::vector<ComPtr<ID3D12Resource>> staging_;
};

// ---- The shapes

struct Shape {
  std::vector<Float3> corners;  // three a triangle, metres
  std::vector<Float3> normals;  // a corner's, of the paint
  void Quad(const std::array<Float3, 4>& places, const std::array<Float3, 4>& painted) {
    for (const size_t corner : {0, 1, 2, 0, 2, 3}) {
      corners.push_back(places[corner]);
      normals.push_back(painted[corner]);
    }
  }
};

// A round thing's `sides` flat sides around the y axis: one of them looks to the camera (-z).
Shape Round(int sides, float width, float height) {
  Shape shape;
  const auto around = [&](double side) {
    const double angle = side * 2.0 * std::numbers::pi / sides;
    return Float3{static_cast<float>(std::sin(angle)), 0.f, static_cast<float>(-std::cos(angle))};
  };
  for (int side = 0; side < sides; ++side) {
    const Float3 left = around(side - 0.5);
    const Float3 right = around(side + 0.5);
    const auto at = [&](const Float3& way, float y) { return Float3{0.5f * width * way[0], y, 0.5f * width * way[2]}; };
    shape.Quad({at(left, -0.5f * height), at(right, -0.5f * height), at(right, 0.5f * height), at(left, 0.5f * height)}, {left, right, right, left});
  }
  return shape;
}

// A wall of 4 x 3 m in the plane z = 0, painted `degrees` out at its corners; `thick`: its other side and rims too.
Shape Wall(double degrees, float thick) {
  constexpr float X = 2.f;
  constexpr float Y = 1.5f;
  const auto out = static_cast<float>(std::sin(degrees * std::numbers::pi / 180.0));
  const auto straight = static_cast<float>(std::cos(degrees * std::numbers::pi / 180.0));
  constexpr std::array<std::array<float, 2>, 4> WAYS = {{{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}}};
  Shape shape;
  for (const float z : (thick > 0.f) ? std::vector<float>{0.f, thick} : std::vector<float>{0.f}) {
    std::array<Float3, 4> places;
    std::array<Float3, 4> painted;
    for (size_t corner = 0; corner < 4; ++corner) {
      places[corner] = {X * WAYS[corner][0], Y * WAYS[corner][1], z};
      painted[corner] = {out * WAYS[corner][0] * 0.8f, out * WAYS[corner][1] * 0.6f, (z == 0.f) ? -straight : straight};
    }
    shape.Quad(places, painted);
  }
  for (size_t corner = 0; thick > 0.f && corner < 4; ++corner) {
    const auto& [x0, y0] = WAYS[corner];
    const auto& [x1, y1] = WAYS[(corner + 1) % 4];
    const Float3 rim = {0.5f * (x0 + x1), 0.5f * (y0 + y1), 0.f};
    shape.Quad({{{X * x0, Y * y0, 0.f}, {X * x1, Y * y1, 0.f}, {X * x1, Y * y1, thick}, {X * x0, Y * y0, thick}}}, {rim, rim, rim, rim});
  }
  return shape;
}

// A beam across the wall, 20 cm high and proud of it.
void AddBeam(Shape* shape) {
  constexpr float X = 2.f;
  constexpr float LOW = 0.5f;
  constexpr float HIGH = 0.7f;
  constexpr float PROUD = -0.2f;
  constexpr Float3 FRONT = {0.f, 0.f, -1.f};
  constexpr Float3 UP = {0.f, 1.f, 0.f};
  constexpr Float3 DOWN = {0.f, -1.f, 0.f};
  shape->Quad({{{-X, LOW, PROUD}, {X, LOW, PROUD}, {X, HIGH, PROUD}, {-X, HIGH, PROUD}}}, {FRONT, FRONT, FRONT, FRONT});
  shape->Quad({{{-X, HIGH, PROUD}, {X, HIGH, PROUD}, {X, HIGH, 0.f}, {-X, HIGH, 0.f}}}, {UP, UP, UP, UP});
  shape->Quad({{{-X, LOW, PROUD}, {X, LOW, PROUD}, {X, LOW, 0.f}, {-X, LOW, 0.f}}}, {DOWN, DOWN, DOWN, DOWN});
}

// ---- The shaders

enum ShaderIndex : size_t {
  CAMERA,
  LIFT,
  TRACE,
  UNIFIED,
  LIGHTS,
  INITIAL,
  TEMPORAL,
  SPATIAL,
  SHADE,
  NEEAT,
  REACHED,
  REACHED_REUSE,
  INITIAL_OPEN,  // every ray let through: the light a pixel would have
  TEMPORAL_OPEN,
  SPATIAL_OPEN,
  SHADE_OPEN,
  NEEAT_OPEN,
  LIFT_TURNED,        // (b)
  TRACE_RAY_SIDE,     // (a)
  TRACE_SIDE_LEFT,    // (c)
  TRACE_SIDE_RIGHT,
  TRACE_EIGHT_PIXELS,  // told, no fault to find
  TRACE_OTHER_SLICE,  // (c2)
  LIGHTS_OWN_FACE,    // (d)
  INITIAL_OWN_FACE,
  SHADE_OWN_FACE,
  NEEAT_OWN_FACE,
  INITIAL_LIFTED_PLACE,  // (e)
  SHADE_LIFTED_PLACE,
  INITIAL_NO_LIFT,  // (g)
  TRACE_WHOLE_SHARE,  // T6
  LIGHTS_NOT_ASKED,   // T7
  REACHED_NOT_ASKED,
  SHADERS,
};

constexpr uint32_t TOWER_SIDES = 24;
constexpr float TOWER_WIDTH = 4.f;

std::vector<Shader> MakeShaders() {
  const std::string helper = "src\\games\\twattila\\dlaa_helper\\";
  const std::string own = "test\\tw_smooth_edges\\";
  const std::vector<std::string_view> di = {"PATH_REGIR", "PATH_DI"};
  const std::vector<std::string_view> di_reuse = {"PATH_REGIR", "PATH_DI", "DI_CONSERVATIVE"};
  const Change pick = {"rt_neeat_first.hlsl", "NeeatPick pick = NeeatPickLight(light_sampler, first, rng);",
                       "NeeatPick pick = (NeeatPick)0; float point_chance; pick.arriving = first.LightAt(0u, 0.5f, pick.light_point, point_chance);"};
  const Change weight = {"rt_neeat_first.hlsl", "light += pick.arriving * NeeatWeight(light_sampler, pick, path, rng);", "light += pick.arriving;"};
  const Change every_ray = {"rt_di_surface.hlsli", "if (!(light_distance > LIGHT_RAY_FLOOR)) return true;\n  if (UnderLitFace(", "return true;\n  if (UnderLitFace("};  // DiVisible's
  const Change every_side = {"rt_scene.hlsli", "return UnderFace(face, toward) && !(LiftShare(face.lift, face.normal, toward) > 0.f);", "return false;"};
  const Change own_face = {"rt_scene.hlsli", "return UnderFace(face, toward) && !(LiftShare(face.lift, face.normal, toward) > 0.f);", "return UnderFace(face, toward);"};
  const Change lifted_place = {"rt_rtxdi_bridge.hlsli", "  surface.position = position.xyz;\n  surface.depth = position.w;",
                               "  surface.position = position.xyz + surface.face.lift;\n  surface.depth = position.w;"};
  const auto lift_from = [](int pixels) {
    return Change{"rt_camera.hlsli", "terminator_lift[uint3(pixel, LiftSlice(last))]", std::format("terminator_lift[uint3(uint2(int2(pixel) + int2({}, 0)), LiftSlice(last))]", pixels)};
  };
  const auto side_pixels = static_cast<int>(std::lround(std::sin(std::numbers::pi / TOWER_SIDES) * WIDTH));

  std::vector<Shader> shaders(SHADERS);
  shaders[CAMERA] = {own + "camera.hlsl"};
  shaders[LIFT] = {helper + "rt_lift.hlsl", {"TEST_LIFT_BY_RAY"}};
  shaders[TRACE] = {helper + "rt_trace.cs_6_5.hlsl"};
  shaders[UNIFIED] = {helper + "rt_pt_primary.cs_6_5.hlsl", {"PATH_REGIR", "LIGHTS_DI"}};
  shaders[LIGHTS] = {helper + "rt_lights.cs_6_5.hlsl"};
  shaders[INITIAL] = {helper + "rt_di_initial.hlsl", di_reuse};
  shaders[TEMPORAL] = {helper + "rt_di_temporal.hlsl", di_reuse};
  shaders[SPATIAL] = {helper + "rt_di_spatial.hlsl", di_reuse};
  shaders[SHADE] = {helper + "rt_di_shade.hlsl", di};
  shaders[NEEAT] = {helper + "rt_neeat_first.hlsl",
                    {"PATH_REGIR", "PATH_DI", "TARGET_D3D12", "RTXPT_NEE_TOTAL_CANDIDATE_SAMPLE_COUNT=3", "RTXPT_NEE_FULL_SAMPLE_COUNT=2"},
                    {pick, weight}};
  shaders[REACHED] = {own + "reached.hlsl", di};
  shaders[REACHED_REUSE] = {own + "reached.hlsl", di_reuse};
  const auto changed = [&](ShaderIndex from, const std::vector<Change>& changes) {
    Shader shader = shaders[from];
    shader.changes.insert(shader.changes.end(), changes.begin(), changes.end());
    return shader;
  };
  shaders[INITIAL_OPEN] = changed(INITIAL, {every_ray, every_side});
  shaders[TEMPORAL_OPEN] = changed(TEMPORAL, {every_ray, every_side});
  shaders[SPATIAL_OPEN] = changed(SPATIAL, {every_ray, every_side});
  shaders[SHADE_OPEN] = changed(SHADE, {every_ray, every_side});
  shaders[NEEAT_OPEN] = changed(NEEAT, {every_ray, every_side});
  shaders[LIFT_TURNED] = changed(LIFT, {{"rt_lift.hlsl", "barycentrics), face.normal);", "barycentrics), face.normal * ((dot(face.normal, sun[uint2(0, 0)].xyz) < 0.f) ? -1.f : 1.f));"}});
  shaders[TRACE_RAY_SIDE] = changed(TRACE, {{"rt_scene.hlsli", "OffsetRay(start, face.normal, face.normal)", "OffsetRay(start, face.normal, toward)"}});
  shaders[TRACE_SIDE_LEFT] = changed(TRACE, {lift_from(-side_pixels)});
  shaders[TRACE_SIDE_RIGHT] = changed(TRACE, {lift_from(side_pixels)});
  shaders[TRACE_EIGHT_PIXELS] = changed(TRACE, {lift_from(8)});
  shaders[TRACE_OTHER_SLICE] = changed(TRACE, {{"rt_camera.hlsli", "if ((smooth_edges & SMOOTH_EDGES_KEPT) == 0u) return 0u;", "if ((smooth_edges & SMOOTH_EDGES_KEPT) == 0u) return 1u;"}});
  shaders[LIGHTS_OWN_FACE] = changed(LIGHTS, {own_face});
  shaders[INITIAL_OWN_FACE] = changed(INITIAL, {own_face});
  shaders[SHADE_OWN_FACE] = changed(SHADE, {own_face});
  shaders[NEEAT_OWN_FACE] = changed(NEEAT, {own_face});
  shaders[INITIAL_LIFTED_PLACE] = changed(INITIAL, {lifted_place});
  shaders[SHADE_LIFTED_PLACE] = changed(SHADE, {lifted_place});
  shaders[INITIAL_NO_LIFT] = changed(INITIAL, {{"rt_di_initial.hlsl", "surface.face.lift = LiftOf(id.xy, false, surface.face, start - start_place.xyz);", ""}});
  shaders[TRACE_WHOLE_SHARE] = changed(TRACE, {{"rt_scene.hlsli", "if ((smooth_edges & 3u) == SMOOTH_EDGES_NVIDIA) return 1.f;", "return 1.f;"}});
  shaders[LIGHTS_NOT_ASKED] = changed(LIGHTS, {every_side});
  shaders[REACHED_NOT_ASKED] = changed(REACHED, {every_side});
  for (Shader& shader : shaders) shader.defines.push_back("SMOOTH_EDGES_BUILD");  // rt_scene.hlsli smooth_edges: 0 in every other build
  return shaders;
}

// ---- The picture and what its passes say

// rt_hit_materials.hlsli's records of the one thing: an entry of the scene, its surface (a RIGID mesh's words), the trace's own.
struct HitEntry {
  std::array<uint32_t, 16> instance;
  uint32_t surface;
  std::array<uint32_t, 3> lights;
  std::array<Float4, 3> rows;
};
struct HitSurface {
  uint32_t material, blend, flags, layout;
  std::array<uint32_t, 28> others;
};
using HitCorners = std::array<uint32_t, 24>;
constexpr uint32_t LAYOUT_RIGID = 1;

struct ListedTorch {
  Float3 place;
  float reach;
  Float3 colour;
  uint32_t kind;
};

struct Light {
  bool torch = false;
  Float3 at = {};  // the way toward the sun; the torch's place
};

struct Errors {  // in per cent of the brightest place
  double mean = 0.0;
  double step = 0.0;
};
std::string Told(const Errors& errors) { return std::format("mean {:.3f} step {:.2f}", errors.mean, errors.step); }
bool Smooth(const Errors& errors) { return errors.mean <= 0.1 && errors.step <= 1.0; }

class Picture {
 public:
  Picture(Card* card, std::vector<Pass>* passes) : card_(card), passes_(passes) {
    using twattila::dlaa_helper::HISTORY_R;
    for (ComPtr<ID3D12Resource>* const texture : {std::addressof(positions_), std::addressof(last_positions_), std::addressof(truth_)}) *texture = card->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    for (ComPtr<ID3D12Resource>* const texture : {std::addressof(normals_), std::addressof(mask_), std::addressof(lights_history_[0]), std::addressof(lights_history_[1]), std::addressof(di_history_[0]), std::addressof(di_history_[1]), std::addressof(reached_)}) {
      *texture = card->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT);
    }
    last_normals_ = card->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT, 3);
    for (ComPtr<ID3D12Resource>* const texture : {std::addressof(surface_), std::addressof(last_surface_)}) *texture = card->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
    for (ComPtr<ID3D12Resource>* const texture : {std::addressof(lights_[0]), std::addressof(lights_[1]), std::addressof(origins_[0]), std::addressof(origins_[1])}) *texture = card->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    for (size_t slices = 1; slices <= 2; ++slices) lifts_[slices - 1] = card->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, static_cast<uint16_t>(slices));
    visibility_ = card->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
    ambient_ = card->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
    share_ = card->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
    sun_ = card->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    for (ComPtr<ID3D12Resource>* const texture : {std::addressof(members_), std::addressof(lights_members_)}) *texture = card->Texture(WIDTH / 8, HEIGHT / 8, DXGI_FORMAT_R32G32B32A32_UINT);
    card->Fill(members_.Get(), std::vector<std::array<uint32_t, 4>>(size_t{WIDTH / 8} * (HEIGHT / 8), {1u, 0u, 0u, 0u}).data(), 16);
    layout_ = rtxdi::CalculateReservoirBufferParameters(WIDTH, HEIGHT, rtxdi::CheckerboardMode::Off);
    reservoirs_ = card->Buffer(uint64_t{layout_.reservoirArrayPitch} * rtxdi::c_NumReSTIRDIReservoirBuffers * sizeof(RTXDI_PackedDIReservoir), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    last_sun_ = card->Buffer(4 * sizeof(Float4), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    std::array<uint8_t, OFFSETS * 2> offset_bytes = {};
    rtxdi::FillNeighborOffsetBuffer(offset_bytes.data(), OFFSETS, ReSTIRDI_SpatialSamplingMode::StratifiedLowDiscrepancy);
    std::vector<std::array<float, 2>> offsets(OFFSETS);
    for (size_t index = 0; index < offset_bytes.size(); ++index) offsets[index / 2][index % 2] = static_cast<float>(static_cast<int8_t>(offset_bytes[index])) / 127.f;
    offsets_ = card->Buffer(offsets.size() * sizeof(offsets[0]), D3D12_RESOURCE_STATE_COMMON);
    card->CopyBuffer(offsets.data(), offsets.size() * sizeof(offsets[0]), offsets_.Get());
    constexpr std::array<uint32_t, 4> NO_RECORD = {};
    records_ = card->Upload(NO_RECORD.data(), sizeof(NO_RECORD));
    torches_ = card->Upload(std::vector<ListedTorch>(size_t{LISTED_ROOM} * 2).data(), sizeof(ListedTorch) * LISTED_ROOM * 2);
    std::vector<uint32_t> maps(size_t{LISTED_ROOM} * 2, 0xFFFFFFFFu);
    maps[0] = maps[LISTED_ROOM] = 0;
    maps_ = card->Upload(maps.data(), maps.size() * sizeof(uint32_t));
    HitEntry entry = {.surface = 1, .rows = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}}};
    entries_ = card->Upload(&entry, sizeof(entry));
    const std::array<HitSurface, 2> surfaces = {{{}, {.layout = LAYOUT_RIGID}}};
    surfaces_ = card->Upload(surfaces.data(), sizeof(surfaces));
    constexpr std::array<uint32_t, 16> FRAME = {};  // entries_first 0
    hit_frame_ = card->Upload(FRAME.data(), sizeof(FRAME));
    di_flags_ = twattila::dlaa_helper::DiHistoryFlags(HISTORY_R);
  }

  void Show(const Shape& shape) {
    shape_ = card_->BuildShape(shape.corners);
    corners_ = card_->Upload(shape.corners.data(), shape.corners.size() * sizeof(Float3));
    triangles_ = static_cast<UINT>(shape.corners.size() / 3);
    std::vector<HitCorners> words(triangles_);
    for (size_t corner = 0; corner < shape.normals.size(); ++corner) {
      uint32_t packed = 0;
      for (size_t axis = 0; axis < 3; ++axis) packed |= static_cast<uint32_t>(std::lround(((shape.normals[corner][axis] * 0.5f) + 0.5f) * 255.f)) << (axis * 8);
      words[corner / 3][((corner % 3) * 8) + 5] = packed;  // high.y
    }
    corner_words_ = card_->Upload(words.data(), words.size() * sizeof(HitCorners));
    scene_ = last_scene_ = nullptr;
  }

  // The thing's nearest side `away` metres before the eye, moved by `place`; the picture `across` metres wide there; the light.
  void Look(float away, const Float3& place, float across, const Light& light) {
    last_scene_ = scene_;
    scene_ = card_->BuildScene(shape_.Get(), place);
    if (last_scene_ == nullptr) last_scene_ = scene_;
    away_ = away;
    spacing_ = across / WIDTH;
    light_ = light;
    std::array<Float4, 16> texels = {};
    if (!light.torch) texels[0] = {light.at[0], light.at[1], light.at[2], 1.f};
    texels[1] = {0.f, 0.f, 0.f, 1.f};
    texels[2] = {1.f, 1.f, 1.f, 1.f};  // the game's HDR state is there
    card_->Fill(sun_.Get(), texels.data(), sizeof(Float4));
    last_torch_ = torch_;
    torch_ = {.place = light.at, .reach = 20.f, .colour = {10.f, 10.f, 10.f}};
    std::vector<ListedTorch> both(size_t{LISTED_ROOM} * 2);
    both[0] = torch_;
    both[LISTED_ROOM] = last_torch_;
    Card::Write(torches_.Get(), both.data(), both.size() * sizeof(ListedTorch));
    Run(CAMERA);
  }

  // One pass over the picture. `edges`: b0's last word.
  void Run(ShaderIndex shader, uint32_t edges = 0) {
    using namespace twattila::dlaa_helper;
    Pass* const pass = &(*passes_)[shader];
    const bool di = shader != LIGHTS && shader != UNIFIED && shader != LIGHTS_OWN_FACE && shader != LIGHTS_NOT_ASKED;
    const std::array<ComPtr<ID3D12Resource>, 2>& history = (di ? di_history_ : lights_history_);
    ID3D12Resource* const lift = lifts_[((edges & KEPT) != 0) ? 1 : 0].Get();
    card_->Bind(pass, {
        {"scene", {scene_.Get()}},
        {"scene_previous", {last_scene_.Get()}},
        {"smoke_scene", {scene_.Get()}},
        {"position_pool", {corners_.Get(), DXGI_FORMAT_R32_TYPELESS, triangles_ * 9}},
        {"hit_corners", {corner_words_.Get(), DXGI_FORMAT_UNKNOWN, triangles_, sizeof(HitCorners)}},
        {"hit_entries", {entries_.Get(), DXGI_FORMAT_UNKNOWN, 1, sizeof(HitEntry)}},
        {"hit_surfaces", {surfaces_.Get(), DXGI_FORMAT_UNKNOWN, 2, sizeof(HitSurface)}},
        {"hit_frame", {hit_frame_.Get(), DXGI_FORMAT_UNKNOWN, 1, 64}},
        {"records", {records_.Get(), DXGI_FORMAT_R32G32B32A32_UINT, 1}},
        {"positions", {positions_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
        {"ambient_positions", {last_positions_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
        {"geo_normals", {normals_.Get(), DXGI_FORMAT_R32_UINT}},
        {"previous_geo_normals", {last_normals_.Get(), DXGI_FORMAT_R32_UINT}},
        {"light_surface", {surface_.Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
        {"light_surface_previous", {last_surface_.Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
        {"truth", {truth_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
        {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
        {"terminator_lift", {lift, DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"terminator_lift_written", {lift, DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"visibility", {visibility_.Get(), DXGI_FORMAT_R8_UNORM}},
        {"ambient", {ambient_.Get(), DXGI_FORMAT_R8_UNORM}},
        {"light_mask", {mask_.Get(), DXGI_FORMAT_R32_UINT}},
        {"light_history[0]", {history[0].Get(), DXGI_FORMAT_R32_UINT}},
        {"light_history[1]", {history[1].Get(), DXGI_FORMAT_R32_UINT}},
        {"di_members", {(di ? members_ : lights_members_).Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
        {"lights_all", {torches_.Get(), DXGI_FORMAT_UNKNOWN, LISTED_ROOM * 2, sizeof(ListedTorch)}},
        {"light_maps", {maps_.Get(), DXGI_FORMAT_R32_UINT, LISTED_ROOM * 2}},
        {"di_reservoirs", {reservoirs_.Get(), DXGI_FORMAT_UNKNOWN, layout_.reservoirArrayPitch * rtxdi::c_NumReSTIRDIReservoirBuffers, sizeof(RTXDI_PackedDIReservoir)}},
        {"di_offsets", {offsets_.Get(), DXGI_FORMAT_R32G32_FLOAT, OFFSETS}},
        {"di_origin[0]", {origins_[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"di_origin[1]", {origins_[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"di_last_sun", {last_sun_.Get(), DXGI_FORMAT_UNKNOWN, 4, sizeof(Float4)}},
        {"di_light[0]", {lights_[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"di_light[1]", {lights_[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"sun_share", {share_.Get(), DXGI_FORMAT_R16G16_FLOAT}},
        {"reached", {reached_.Get(), DXGI_FORMAT_R32_UINT}},
    });
    pass->Set("size", std::array<uint32_t, 2>{WIDTH, HEIGHT});
    pass->Set("spacing", spacing_);
    pass->Set("away", away_);
    pass->Set("light", Float4{light_.at[0], light_.at[1], light_.at[2], light_.torch ? 1.f : 0.f});
    pass->Set("frame", frame_);
    pass->Set("flags", SUN_SHADOWS);
    pass->Set("width", WIDTH);
    pass->Set("height", HEIGHT);
    pass->Set("shadow_rays", 1u);
    pass->Set("settings_last", edges);
    pass->Set("path_flags", (frame_ % 2 == 0) ? PARITY : 0u);
    // A place's picture; the last trace's from today's place: the camera moved by -step_.
    const float across = 2.f * away_ / (spacing_ * WIDTH);
    const float up = 2.f * away_ / (spacing_ * HEIGHT);
    pass->Set("view_projection", Rows{{{across, 0.f, 0.f, 0.f}, {0.f, up, 0.f, 0.f}, {0.f, 0.f, 1.f, -0.1f}, {0.f, 0.f, 1.f, 0.f}}});
    pass->Set("previous_view_projection", Rows{{{across, 0.f, 0.f, -across * step_[0]}, {0.f, up, 0.f, -up * step_[1]}, {0.f, 0.f, 1.f, -0.1f - step_[2]}, {0.f, 0.f, 1.f, -step_[2]}}});
    pass->Set("trace_step", Float4{step_[0], step_[1], step_[2], 1.f});
    const uint32_t count = light_.torch ? 1 : 0;
    pass->Set("lights", Float4{torch_.place[0], torch_.place[1], torch_.place[2], torch_.reach});
    pass->Set("light_colours", Float4{torch_.colour[0], torch_.colour[1], torch_.colour[2], 1.f});
    pass->Set("light_count", count);
    pass->Set("listed_lights", count);
    pass->Set("listed_first", 0u);
    pass->Set("listed_lights_last", count);
    pass->Set("di_block_row_pitch", layout_.reservoirBlockRowPitch);
    pass->Set("di_array_pitch", layout_.reservoirArrayPitch);
    pass->Set("di_flags", di_flags_ | di_mode_);
    pass->Set("di_offset_mask", OFFSETS - 1);
    const uint32_t shuffled = frame_ * 2654435761u;
    pass->Set("di_settings", MakeDiParameters(TORCHES_ONLY, HISTORY_R, di_mode_, {.reservoirs = layout_, .arrays = Arrays(), .permutation_random = shuffled}));
    card_->Dispatch(pass);
  }

  // The torch's light by RTXDI's four passes (`first`, `last`: the builds of the first and the shading), into light().
  void Memory(ShaderIndex first, ShaderIndex last, uint32_t mode, uint32_t edges) {
    di_mode_ = mode;
    const bool open = first == INITIAL_OPEN;
    for (const ShaderIndex step : {first, open ? TEMPORAL_OPEN : TEMPORAL, open ? SPATIAL_OPEN : SPATIAL, last}) Run(step, edges);
  }

  // The camera one step on: this trace's surfaces are the last trace's.
  void NextFrame(const Float3& step) {
    card_->Copy(positions_.Get(), last_positions_.Get());
    card_->Copy(normals_.Get(), last_normals_.Get(), 2);
    card_->Copy(surface_.Get(), last_surface_.Get());
    step_ = step;
    ++frame_;
    last_array_ = Arrays().shadingInputBufferIndex;
  }
  void Start() {
    step_ = {};
    frame_ = 1;
    last_array_ = 0;
    di_mode_ = 0;
  }

  // Today's truth, once a Look.
  void Judge() {
    truths_ = card_->Read<std::array<float, 4>>(truth_.Get(), sizeof(Float4));
    brightest_ = 0.f;
    for (const auto& truth : truths_) brightest_ = std::max(brightest_, truth[0]);
  }
  [[nodiscard]] const std::vector<std::array<float, 4>>& truths() const { return truths_; }

  // `seen`: each pixel's share of the light that arrives.
  template <typename Seen>
  [[nodiscard]] Errors Off(const Seen& seen) const {
    std::vector<float> errors(PIXELS);
    double sum = 0.0;
    size_t count = 0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (truths_[pixel][3] == 0.f) continue;
      const float lit = std::max(truths_[pixel][0], 0.f);
      errors[pixel] = (lit > 0.f) ? (static_cast<float>(seen(pixel)) - 1.f) * lit / brightest_ : 0.f;
      sum += std::abs(errors[pixel]);
      ++count;
    }
    Require(count > PIXELS / 4, "the thing fills a quarter of the picture");
    float step = 0.f;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (truths_[pixel][3] == 0.f) continue;
      if (pixel % WIDTH + 1 < WIDTH && truths_[pixel + 1][3] != 0.f) step = std::max(step, std::abs(errors[pixel] - errors[pixel + 1]));
      if (pixel + WIDTH < PIXELS && truths_[pixel + WIDTH][3] != 0.f) step = std::max(step, std::abs(errors[pixel] - errors[pixel + WIDTH]));
    }
    return {.mean = 100.0 * sum / static_cast<double>(count), .step = 100.0 * step};
  }

  [[nodiscard]] std::vector<uint8_t> SunSeen() { return card_->Read<uint8_t>(visibility_.Get(), 1); }
  [[nodiscard]] std::vector<uint32_t> TorchBits() { return card_->Read<uint32_t>(mask_.Get(), 4); }
  [[nodiscard]] std::vector<uint32_t> Reached() { return card_->Read<uint32_t>(reached_.Get(), 4); }
  // The first light texture's red.
  [[nodiscard]] std::vector<float> LightSeen() {
    const std::vector<uint16_t> halves = card_->Read<uint16_t>(lights_[0].Get(), 8);
    std::vector<float> light(halves.size());
    DirectX::PackedVector::XMConvertHalfToFloatStream(light.data(), sizeof(float), halves.data(), sizeof(uint16_t), halves.size());
    return light;
  }

 private:
  Card* card_;
  std::vector<Pass>* passes_;
  ComPtr<ID3D12Resource> positions_, last_positions_, truth_, normals_, last_normals_, surface_, last_surface_, mask_, reached_, visibility_, ambient_, share_, sun_, members_, lights_members_;
  std::array<ComPtr<ID3D12Resource>, 2> lights_history_, di_history_, lights_, origins_, lifts_;
  ComPtr<ID3D12Resource> reservoirs_, last_sun_, offsets_, records_, torches_, maps_, entries_, surfaces_, hit_frame_;
  ComPtr<ID3D12Resource> shape_, corners_, corner_words_, scene_, last_scene_;
  RTXDI_ReservoirBufferParameters layout_ = {};
  UINT triangles_ = 0;
  float away_ = 0.f;
  float spacing_ = 0.f;
  Light light_;
  ListedTorch torch_ = {};
  ListedTorch last_torch_ = {};
  Float3 step_ = {};
  uint32_t frame_ = 1;
  [[nodiscard]] RTXDI_DIBufferIndices Arrays() const { return twattila::dlaa_helper::DiPages{.held = rtxdi::c_NumReSTIRDIReservoirBuffers, .last_output = last_array_}.Indices(); }
  uint32_t last_array_ = 0;
  uint32_t di_flags_ = 0;
  uint32_t di_mode_ = 0;
  std::vector<std::array<float, 4>> truths_;
  float brightest_ = 0.f;
};

// ---- The parts

constexpr float ONE_DEGREE = 0.017452406f;

struct RoundThing {
  std::string_view name;
  int sides;
  float width;
  float height;
  [[nodiscard]] float Nearest() const { return 0.5f * width * static_cast<float>(std::cos(std::numbers::pi / sides)); }  // its side's middle before its axis
};
constexpr std::array<RoundThing, 2> THINGS = {{{"tower", TOWER_SIDES, TOWER_WIDTH, 12.f}, {"helmet", 16, 0.12f, 0.36f}}};
constexpr std::array<float, 3> DISTANCES = {10.f, 100.f, 1000.f};
// T3's step with the row off, percent, by thing, height of the sun and distance: worked out from Round, JustBehind and the ray's start alone (off the side by
// distance / 65536 [NV: vk_lod_clusters render_shading.glsl:548-562], from 1 cm along itself on [NV: RTXDI FullSample RAB_VisibilityTest.hlsli:84]). That 1 cm
// passes the next edge of a small thing seen from near: 3.49 there, 17.85 with a ray from 0 on, 1.95 with vk_lod_clusters' 1 mm x (1 + distance).
constexpr std::array<double, 12> OFF_STEPS = {10.93, 11.18, 11.34, 10.65, 10.91, 10.96, 3.49, 9.08, 17.85, 7.08, 12.61, 17.47};
constexpr double OFF_STEP_ERROR = 0.1;  // two pixels of the paint's slope over a side of the helmet

// The way toward a light that the side at the camera looks 1 degree away from, `degrees` up.
Float3 JustBehind(double degrees) {
  const auto up = static_cast<float>(std::sin(degrees * std::numbers::pi / 180.0));
  return {std::sqrt(1.f - (up * up) - (ONE_DEGREE * ONE_DEGREE)), up, ONE_DEGREE};
}

void TestSun(Picture* picture) {
  size_t cell = 0;
  double worst_off = 0.0;
  std::array<Errors, 6> planted = {};       // by fault, the largest at any distance
  std::array<Errors, 6> planted_far = {};   // at 1000 m
  constexpr std::array<std::pair<ShaderIndex, ShaderIndex>, 6> FAULTS = {{{LIFT, TRACE_RAY_SIDE}, {LIFT_TURNED, TRACE}, {LIFT, TRACE_SIDE_LEFT}, {LIFT, TRACE_SIDE_RIGHT}, {LIFT, TRACE_OTHER_SLICE}, {LIFT, TRACE_EIGHT_PIXELS}}};
  const auto larger = [](Errors* worst, const Errors& errors) { *worst = {.mean = std::max(worst->mean, errors.mean), .step = std::max(worst->step, errors.step)}; };
  for (const RoundThing& thing : THINGS) {
    picture->Show(Round(thing.sides, thing.width, thing.height));
    for (const double degrees : {20.0, 45.0}) {
      for (const float away : DISTANCES) {
        picture->Start();
        picture->Look(away, {0.f, 0.f, away + thing.Nearest()}, thing.width, {.at = JustBehind(degrees)});
        picture->Judge();
        const auto seen = [&](ShaderIndex shader, uint32_t edges) {
          picture->Run(shader, edges);
          const std::vector<uint8_t> visibility = picture->SunSeen();
          return picture->Off([&](size_t pixel) { return visibility[pixel] / 255.0; });
        };
        std::string line = std::format("T3 {} {:g} degrees up, {:g} m:", thing.name, degrees, away);
        const Errors off = seen(TRACE, 0);
        worst_off = std::max(worst_off, std::abs(off.step - OFF_STEPS[cell++]));
        line += std::format(" off {};", Told(off));
        bool smooth = true;
        for (const uint32_t edges : {RULE, NVIDIA}) {
          picture->Run(LIFT, edges);
          for (const ShaderIndex shader : {TRACE, UNIFIED}) {
            const Errors errors = seen(shader, edges);
            smooth = smooth && Smooth(errors);
            line += std::format(" {} {} {};", (edges == RULE) ? "rule" : "NVIDIA's", (shader == TRACE) ? "trace" : "unified", Told(errors));
          }
        }
        Bar(smooth, line);
        if (&thing != THINGS.data() || degrees != 20.0) continue;
        for (size_t fault = 0; fault < FAULTS.size(); ++fault) {
          picture->Run(FAULTS[fault].first, RULE);
          const Errors errors = seen(FAULTS[fault].second, RULE);
          larger(&planted[fault], errors);
          if (away == 1000.f) planted_far[fault] = errors;
        }
      }
    }
  }
  Bar(cell == OFF_STEPS.size() && worst_off <= OFF_STEP_ERROR, std::format("T3 the row off shows the edge everywhere as the shape gives it: its step at most {:.2f} % off the sum", worst_off));
  Bar(!Smooth(planted_far[0]), std::format("T3 PLANTED (a) the step on the ray's side is found at 1000 m: {}", Told(planted_far[0])));
  Bar(!Smooth(planted[1]), std::format("T3 PLANTED (b) the triangle's normal turned to the sun is found: {}", Told(planted[1])));
  Bar(!Smooth(planted[2]) || !Smooth(planted[3]), std::format("T3 PLANTED (c) the lift one side away is found: left {}, right {} (told: 8 pixels away {})", Told(planted[2]), Told(planted[3]), Told(planted[5])));
  Bar(!Smooth(planted[4]), std::format("T3 PLANTED (c2) the other slice is found: {}", Told(planted[4])));
}

// The share of the torch's light that a pass lets through at each pixel, by the same pass with every ray let through.
std::vector<float> Share(const std::vector<float>& light, const std::vector<float>& open) {
  std::vector<float> share(light.size());
  for (size_t pixel = 0; pixel < light.size(); ++pixel) share[pixel] = (open[pixel] > 0.f) ? light[pixel] / open[pixel] : 1.f;  // the light model's own 0
  return share;
}

void TestTorch(Picture* picture) {
  constexpr uint32_t ALONE = DI_NO_TEMPORAL | DI_NO_SPATIAL;
  constexpr std::array<std::string_view, 4> WAYS = {"list", "RTXDI", "NEE-AT", "unified"};
  std::array<double, 4> least_off = {1e9, 1e9, 1e9, 1e9};
  std::array<Errors, 3> planted = {};
  size_t dark = 0;  // pixels the paint has light at and the passes without a ray none
  for (const RoundThing& thing : THINGS) {
    picture->Show(Round(thing.sides, thing.width, thing.height));
    const auto look = [&](float away, float from_wall) {
      const Float3 way = JustBehind(20.0);
      picture->Start();
      picture->Look(away, {0.f, 0.f, away + thing.Nearest()}, thing.width, {.torch = true, .at = {way[0] * from_wall, way[1] * from_wall, away + (way[2] * from_wall)}});
      picture->Judge();
    };
    const auto memory = [&](ShaderIndex first, ShaderIndex last, uint32_t edges) {
      picture->Memory(first, last, ALONE, edges);
      return picture->LightSeen();
    };
    const auto nee = [&](ShaderIndex shader, uint32_t edges) {
      picture->Run(shader, edges);
      return picture->LightSeen();
    };
    const auto bits = [&](ShaderIndex shader, uint32_t edges) {
      picture->Run(shader, edges);
      const std::vector<uint32_t> mask = picture->TorchBits();
      return picture->Off([&](size_t pixel) { return static_cast<double>(mask[pixel] & 1u); });
    };
    const auto off_by = [&](const std::vector<float>& light, const std::vector<float>& open) {
      const std::vector<float> share = Share(light, open);
      return picture->Off([&](size_t pixel) { return static_cast<double>(share[pixel]); });
    };
    for (const float away : DISTANCES) {
      look(away, 3.f);
      const std::vector<float> open_memory = memory(INITIAL_OPEN, SHADE_OPEN, 0);
      const std::vector<float> open_nee = nee(NEEAT_OPEN, 0);
      // The paint is lit past what 8 bits of its normal lose, and the passes know it.
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (picture->truths()[pixel][3] != 0.f && picture->truths()[pixel][0] > 0.02f && (open_memory[pixel] <= 0.f || open_nee[pixel] <= 0.f)) ++dark;
      }
      const auto every_way = [&](uint32_t edges) {
        if (edges != 0) picture->Run(LIFT, edges);
        return std::array<Errors, 4>{bits(LIGHTS, edges), off_by(memory(INITIAL, SHADE, edges), open_memory), off_by(nee(NEEAT, edges), open_nee), bits(UNIFIED, edges)};
      };
      std::string line = std::format("T4 {} {:g} m:", thing.name, away);
      const std::array<Errors, 4> off = every_way(0);
      for (size_t way = 0; way < WAYS.size(); ++way) {
        least_off[way] = std::min(least_off[way], off[way].step);
        line += std::format(" off {} {};", WAYS[way], Told(off[way]));
      }
      bool smooth = true;
      for (const uint32_t edges : {RULE, NVIDIA}) {
        const std::array<Errors, 4> errors = every_way(edges);
        for (size_t way = 0; way < WAYS.size(); ++way) {
          smooth = smooth && Smooth(errors[way]);
          line += std::format(" {} {} {};", (edges == RULE) ? "rule" : "NVIDIA's", WAYS[way], Told(errors[way]));
        }
      }
      Bar(smooth, line);
      if (&thing == THINGS.data() && away == DISTANCES[0]) {
        picture->Run(LIFT, RULE);
        planted = {bits(LIGHTS_OWN_FACE, RULE), off_by(memory(INITIAL_OWN_FACE, SHADE_OWN_FACE, RULE), open_memory), off_by(nee(NEEAT_OWN_FACE, RULE), open_nee)};
      }
    }
    if (&thing != THINGS.data()) continue;
    // With the falloff, 1 m away: the light itself against the light of the place, in shares of the brightest.
    look(DISTANCES[0], 1.f);
    const std::vector<float> open = memory(INITIAL_OPEN, SHADE_OPEN, 0);
    picture->Run(LIFT, RULE);
    const auto apart = [&](const std::vector<float>& light) {
      const float brightest = std::ranges::max(open);
      double sum = 0.0;
      size_t count = 0;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (picture->truths()[pixel][3] == 0.f) continue;
        sum += std::abs(light[pixel] - open[pixel]);
        ++count;
      }
      return 100.0 * sum / static_cast<double>(count) / brightest;
    };
    const double kept_place = apart(memory(INITIAL, SHADE, RULE));
    const double lifted_place = apart(memory(INITIAL_LIFTED_PLACE, SHADE_LIFTED_PLACE, RULE));
    Bar(kept_place <= 0.1, std::format("T4 the light and its falloff are the place's own, a torch 1 m away: mean {:.4f} %", kept_place));
    Bar(lifted_place > 0.1, std::format("T4 PLANTED (e) the light worked out from the lifted place is found: mean {:.4f} %", lifted_place));
  }
  Bar(dark == 0, std::format("T4 the passes without a ray light every painted pixel: {} dark", dark));
  for (size_t way = 0; way < WAYS.size(); ++way) Bar(least_off[way] >= 4.0, std::format("T4 the row off shows the edge, {}: its step at least {:.2f} %", WAYS[way], least_off[way]));
  for (size_t way = 0; way < planted.size(); ++way) Bar(!Smooth(planted[way]), std::format("T4 PLANTED (d) the triangle's own question is found, {}: {}", WAYS[way], Told(planted[way])));
}

void TestReuse(Picture* picture) {
  constexpr uint32_t SHOWN_FRAMES = 64;
  constexpr float STEP = 0.01f;
  constexpr float AWAY = 10.f;
  constexpr uint32_t ALONE = DI_NO_TEMPORAL | DI_NO_SPATIAL;
  const RoundThing& thing = THINGS[0];
  picture->Show(Round(thing.sides, thing.width, thing.height));
  struct Band {
    double mean = 0.0;      // of the light without reuse
    double spread = 0.0;    // in shares of that light's
    double reference = 0.0;
    size_t pixels = 0;
  };
  std::vector<float> open;  // the last film with every ray let through
  const auto film = [&](ShaderIndex first, uint32_t mode, uint32_t more_edges) {
    picture->Start();
    for (uint32_t frame = 0; frame < SHOWN_FRAMES; ++frame) {
      if (frame != 0) picture->NextFrame({-STEP, 0.f, 0.f});
      const float x = STEP * (0.5f * SHOWN_FRAMES - static_cast<float>(frame));
      const Float3 way = JustBehind(20.0);
      picture->Look(AWAY, {x, 0.f, AWAY + thing.Nearest()}, thing.width, {.torch = true, .at = {x + (way[0] * 3.f), way[1] * 3.f, AWAY + (way[2] * 3.f)}});
      const uint32_t edges = RULE | KEPT | ((frame == 0) ? FRESH : more_edges);
      picture->Run(LIFT, edges);
      picture->Memory(first, (first == INITIAL_OPEN) ? SHADE_OPEN : SHADE, mode | ((frame != 0) ? DI_HISTORY : 0u), edges);
    }
    picture->Judge();
    const std::vector<float> light = picture->LightSeen();
    if (first == INITIAL_OPEN) {
      open = light;
    }
    picture->Memory(INITIAL, SHADE, ALONE, RULE | KEPT);
    const std::vector<float> alone = picture->LightSeen();
    Band band;
    double difference = 0.0;
    double to_open = 0.0;
    double squares = 0.0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const auto& truth = picture->truths()[pixel];
      if (truth[3] == 0.f || truth[1] > 0.f || truth[0] <= 0.f) continue;
      const double apart = double{light[pixel]} - open[pixel];
      band.reference += alone[pixel];
      difference += double{light[pixel]} - alone[pixel];
      to_open += apart;
      squares += apart * apart;
      ++band.pixels;
    }
    const auto count = static_cast<double>(band.pixels);
    band.reference /= count;
    band.mean = 1.0 + (difference / count / band.reference);
    band.spread = std::sqrt(std::max((squares / count) - (to_open / count * to_open / count), 0.0)) / band.reference;
    return band;
  };
  const auto told = [](const Band& band) { return std::format("mean {:.4f} of the light without reuse, spread to the open film {:.2f} % ({} pixels, {:.4f})", band.mean, 100.0 * band.spread, band.pixels, band.reference); };
  film(INITIAL_OPEN, DI_NO_SPATIAL, 0);
  const Band history = film(INITIAL, DI_NO_SPATIAL, 0);
  Bar(history.pixels > 100000 && history.reference > 0.0 && std::abs(history.mean - 1.0) <= 0.01 && history.spread <= 0.01, "T5 RTXDI's history in the band: " + told(history));
  const Band cleared = film(INITIAL, DI_NO_SPATIAL, FRESH);
  Bar(cleared.spread > 0.5, "T5 PLANTED (f) the last trace's lift cleared is found: " + told(cleared));
  const Band no_lift = film(INITIAL_NO_LIFT, ALONE, 0);
  Bar(no_lift.mean < 0.01, "T5 PLANTED (g) the first pick without the lift is found: " + told(no_lift));
  film(INITIAL_OPEN, 0, 0);
  const Band neighbours = film(INITIAL, 0, 0);
  Bar(std::abs(neighbours.mean - 1.0) <= 0.01, "T5 with its neighbours too (the spread told): " + told(neighbours));
}

void TestBeam(Picture* picture) {
  constexpr float AWAY = 10.f;
  Shape shape = Wall(30.0, 0.f);
  AddBeam(&shape);
  picture->Show(shape);
  picture->Start();
  const double over = 35.0 * std::numbers::pi / 180.0;
  picture->Look(AWAY, {0.f, 0.f, AWAY}, 4.2f, {.at = {0.f, static_cast<float>(std::cos(over)), static_cast<float>(-std::sin(over))}});
  picture->Judge();
  const auto seen = [&](ShaderIndex shader, uint32_t edges) {
    if (edges != 0) picture->Run(LIFT, edges);
    picture->Run(shader, edges);
    return picture->SunSeen();
  };
  const std::vector<uint8_t> off = seen(TRACE, 0);
  const auto others = [&](const std::vector<uint8_t>& visibility) {
    size_t count = 0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) count += (picture->truths()[pixel][3] != 0.f && visibility[pixel] != off[pixel]) ? 1u : 0u;
    return count;
  };
  size_t shadowed = 0;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) shadowed += (picture->truths()[pixel][3] != 0.f && off[pixel] == 0) ? 1u : 0u;
  const size_t rule = others(seen(TRACE, RULE));
  const size_t unified = others(seen(UNIFIED, RULE));
  Bar(shadowed > 100000 && rule == 0 && unified == 0, std::format("T6 a beam's shadow by the rule is the one without the row: {} and {} pixels differ, {} in shadow", rule, unified, shadowed));
  const size_t nvidia = others(seen(TRACE, NVIDIA));
  Bar(nvidia != 0, std::format("T6 NVIDIA's whole lift loses shadow there (known): {} pixels", nvidia));
  const size_t whole = others(seen(TRACE_WHOLE_SHARE, RULE));
  Bar(whole != 0, std::format("T6 PLANTED the share always 1 is found: {} pixels", whole));
}

void TestWalls(Picture* picture) {
  constexpr float AWAY = 10.f;
  std::array<size_t, 2> planted = {};
  for (const float thick : {0.05f, 0.f}) {
    size_t reached = 0;
    size_t pixels = 0;
    for (const double degrees : {0.0, 15.0, 30.0, 45.0}) {
      picture->Show(Wall(degrees, thick));
      picture->Start();
      picture->Look(AWAY, {0.f, 0.f, AWAY}, 4.2f, {.torch = true, .at = {0.f, 0.f, AWAY + 2.f}});
      picture->Judge();
      const auto count = [&](const std::vector<uint32_t>& words) {
        size_t lit = 0;
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) lit += (picture->truths()[pixel][3] != 0.f) ? words[pixel] & 1u : 0u;
        return lit;
      };
      const auto by_bits = [&](ShaderIndex shader, uint32_t edges) {
        picture->Run(shader, edges);
        return count(picture->TorchBits());
      };
      const auto by_rays = [&](ShaderIndex shader, uint32_t edges) {
        picture->Run(shader, edges);
        return count(picture->Reached());
      };
      for (const uint32_t edges : {RULE, NVIDIA}) {
        picture->Run(LIFT, edges);
        reached += by_bits(LIGHTS, edges) + by_bits(UNIFIED, edges) + by_rays(REACHED, edges) + by_rays(REACHED_REUSE, edges);
      }
      for (const auto& truth : picture->truths()) pixels += (truth[3] != 0.f) ? 1u : 0u;
      if (thick == 0.f) {
        planted[0] += by_bits(LIGHTS_NOT_ASKED, RULE);
        planted[1] += by_rays(REACHED_NOT_ASKED, RULE);
      }
      if (degrees == 45.0) {
        picture->Look(AWAY, {0.f, 0.f, AWAY}, 4.2f, {.torch = true, .at = {2.3f, 0.f, AWAY + 0.2f}});
        std::array<size_t, 3> beside = {};  // off, the rule, NVIDIA's
        for (const uint32_t edges : {0u, RULE, NVIDIA}) {
          picture->Run(LIFT, edges);
          beside[edges] = by_bits(LIGHTS, edges);
        }
        std::printf("TOLD %s\n", std::format("T7 a torch beside the edge of a wall of {:g} cm, behind it: {} rays reach it with the row off, {} by the rule, {} by NVIDIA's",
                                              100.f * thick, beside[0], beside[RULE], beside[NVIDIA])
                                      .c_str());
      }
    }
    Bar(reached == 0 && pixels > 1000000, std::format("T7 a wall {} keeps the torch behind it: {} rays reach it, {} pixels", (thick > 0.f) ? "of 5 cm" : "of one sheet", reached, pixels));
  }
  Bar(planted[0] != 0 && planted[1] != 0, std::format("T7 PLANTED the triangle's side not asked: the torch shines through the sheet at {} and {} pixels", planted[0], planted[1]));
}

}  // namespace

int main(int count, char** arguments) {
  try {
    Require(count >= 5, "smooth_edges.exe <repository> <dxc folder> <RTXDI Include folder> <RTXPT Shaders folder> [translate]");
    const std::string repository = arguments[1];
    const std::string camera = tw_test::shader_cache::ReadBytes(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_camera.hlsli");
    Require(camera.find(std::format("PATH_AMBIENT_PARITY = {}u;", PARITY)) != std::string::npos, "PATH_AMBIENT_PARITY is another bit now");
    const Translator translator(repository, arguments[2], arguments[3], arguments[4]);
    const std::vector<Shader> shaders = MakeShaders();
    std::vector<Code> codes(shaders.size());
    std::atomic_size_t untranslated = 0;
    tw_test::InParallel(shaders.size(), [&](size_t index) {
      if (!translator.Translate(shaders[index], &codes[index])) ++untranslated;
    }, 6);
    std::printf("%zu shaders, %zu do not compile\n", shaders.size(), untranslated.load());
    if (untranslated != 0) return 1;
    if (count > 5 && std::string_view(arguments[5]) == "translate") return 0;
    Card card;
    std::vector<Pass> passes(shaders.size());
    for (size_t index = 0; index < passes.size(); ++index) card.Make(codes[index], &passes[index]);
    Picture picture(&card, &passes);
    TestSun(&picture);
    TestTorch(&picture);
    TestReuse(&picture);
    TestBeam(&picture);
    TestWalls(&picture);
    if (GetEnvironmentVariableA("TW_TEST_DEBUG_LAYER", nullptr, 0) != 0) {
      const uint64_t errors = card.LayerErrors();
      Bar(errors == 0, std::format("Direct3D's checks: {} errors", errors));
    }
  } catch (const std::exception& error) {
    std::printf("FAIL %s\n", error.what());
    ++failures;
  }
  std::printf("%s: %d bars missed\n", (failures == 0) ? "PASS" : "FAIL", failures);
  return (failures == 0) ? 0 : 1;
}
