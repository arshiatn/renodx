/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI in RTXDI's form (R-2377) on the GPU: the helper's own passes (dlaa_helper/rt_gi_temporal.hlsl, rt_gi_spatial.hlsl,
// rt_gi_final.hlsl, and rt_path.cs_6_5.hlsl with GI_RTXDI for the paths' part) over a flat ground of 1920 x 1080 bounce texels
// (a 4K view at half scale), their initial samples from samples.cs_6_5.hlsl.
// 0. The host's settings (rt_d3d12.hpp's source) are RTXPT 1.9.0's [REF Rtxpt\RTXDI\RtxdiApplicationSettings.cpp:80-112]; the
//    parts below run with the values read there.
// 1. The paths' stored sample under an open sky: 50 km along its ray, facing back, W one over its cosine density.
// 2. The furnace: light 1 from every direction is a bounce of 1 (64 frames, the last 32 judged), from the sky, and from a
//    ceiling of the scene 2 m up (each merge with its Jacobian, each visibility ray ending on it), 3 km wide: over texels 1400 m
//    from the origin, and over texels at the origin, whose samples lie far nearer to it than the ceiling's corners. One frame
//    without neighbours under a ceiling 0.1 m up is a bounce of 1 too: no light from right beside a surface is taken away.
// 3. A camera that moved by 8 texels: a texel without a sample of its own takes last frame's of the same place, a
//    permutation's 3 texels off at most; the history's M stops at 10 + this frame's 1.
// 4. Which sample a merge keeps: by its light x the surface's albedo x the cosine toward it.
// 5. The boiling filter at RTXPT's strength: a texel 34 times its group goes, one 22 times it stays.
// 6. The spatial neighbours: evenly over a disk of 32 render pixels, and the edge texels find theirs on the screen.
// 7. Behind a card that came in this frame, no kept sample arrives.
// 8. An infinite light stays its texel's: every reservoir finite, the furnace's 1 elsewhere.
// CONTROL: each mutant of MUTANTS (one term of the shaders wrong, replaced in the source as it is compiled) must fail its part.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <RTXDI-Library's Include>
#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include <Rtxdi/GI/ReSTIRGI.h>
#include <Rtxdi/RtxdiUtils.h>

#include "../../src/games/twattila/dlaa_helper/rt_reuse_bits.h"
#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;
using namespace twattila::dlaa_helper;  // GI_*

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t SCALE = 2;
constexpr uint32_t BOUNCE_WIDTH = WIDTH / SCALE;
constexpr uint32_t BOUNCE_HEIGHT = HEIGHT / SCALE;
constexpr size_t TEXELS = size_t{BOUNCE_WIDTH} * BOUNCE_HEIGHT;
constexpr float TEXEL = 0.02f;         // metres
constexpr float CAMERA_HEIGHT = 10.f;  // over the ground (y 0), looking straight down
constexpr uint32_t OFFSETS = 8192;

// rt_path.hlsli's path_flags.
constexpr uint32_t PATH_TRACING = 1u;
constexpr uint32_t PATH_GUIDES = 64u;
constexpr uint32_t PATH_REUSE = 1024u;
constexpr uint32_t PATH_REUSE_HISTORY = 2048u;
constexpr uint32_t PATH_REUSE_PARITY = 4096u;
constexpr uint32_t PATH_AMBIENT = 262144u;
constexpr uint32_t PATH_KEEP_CUBE = 1073741824u;

// samples.cs_6_5.hlsl's kinds.
enum class Sample : uint32_t { None, Sky, Ceiling, Own, Given, Plant, Broken };

// The cbuffer GiPass (rt_gi_bridge.hlsli; rt_d3d12.hpp GiPass).
struct GiPass {
  RTXDI_GITemporalResamplingParameters temporal;
  RTXDI_GISpatialResamplingParameters spatial;
  uint32_t block_row_pitch;
  uint32_t array_pitch;
  float boil_strength;
  uint32_t roles;
};

struct Float4 {
  float x, y, z, w;
};

struct Mutant {
  const char* name;
  const char* file;  // the shader source it changes
  std::string from;
  std::string to;
  int part;  // the part it must fail
};

// dxc's includes from disk, one mutant's text replaced in its file (counted: the tests stop where it no longer occurs once).
class Includes : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDxcIncludeHandler> {
 public:
  Includes(IDxcUtils* utils, IDxcIncludeHandler* files) : utils_(utils), files_(files) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    const HRESULT result = files_->LoadSource(name, source);
    const std::wstring path(name);
    if (FAILED(result) || mutant == nullptr || !path.ends_with(std::wstring(mutant->file, mutant->file + std::strlen(mutant->file)))) return result;
    std::string text(static_cast<const char*>((*source)->GetBufferPointer()), (*source)->GetBufferSize());
    (*source)->Release();
    *source = nullptr;
    const size_t at = text.find(mutant->from);
    if (at == std::string::npos || text.find(mutant->from, at + 1) != std::string::npos) return E_INVALIDARG;
    text.replace(at, mutant->from.size(), mutant->to);
    ++replaced;
    ComPtr<IDxcBlobEncoding> changed;
    if (FAILED(utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &changed))) return E_FAIL;
    *source = changed.Detach();
    return S_OK;
  }
  const Mutant* mutant = nullptr;
  int replaced = 0;

 private:
  ComPtr<IDxcUtils> utils_;
  ComPtr<IDxcIncludeHandler> files_;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI include folder>\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
  const std::string rtxdi_folder = argv[3];
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))));
  ComPtr<IDxcIncludeHandler> files;
  CHECK(SUCCEEDED(utils->CreateDefaultIncludeHandler(&files)));
  const ComPtr<Includes> includes = Microsoft::WRL::Make<Includes>(utils.Get(), files.Get());

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device5> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device))));
  D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
  CHECK(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5))));
  CHECK(options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1);
  D3D12_FEATURE_DATA_D3D12_OPTIONS1 options1 = {};
  CHECK(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &options1, sizeof(options1))));
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList4> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  uint64_t fence_value = 0;
  // The list recorded so far run to its end, then a new one open. A lost device ends the test.
  const auto execute = [&]() {
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    if (device->GetDeviceRemovedReason() != S_OK) {
      std::printf("FAIL: the device was lost (0x%08lX)\n", device->GetDeviceRemovedReason());
      std::exit(1);
    }
  };

  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                      .Width = std::max<uint64_t>(size, 256),
                                      .Height = 1,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                      .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto upload = [&](const void* data, size_t size) {
    ComPtr<ID3D12Resource> resource = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    void* mapped = nullptr;
    resource->Map(0, nullptr, &mapped);
    std::memcpy(mapped, data, size);
    resource->Unmap(0, nullptr);
    return resource;
  };
  // Simultaneous access: every state by promotion, one write state of a texture a list.
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                      .Width = width,
                                      .Height = height,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .Format = format,
                                      .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto fill = [&](ID3D12Resource* target, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    std::vector<uint8_t> rows(total);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(rows.data() + y * footprint.Footprint.RowPitch, static_cast<const uint8_t*>(data) + y * desc.Width * texel_size, desc.Width * texel_size);
    }
    const ComPtr<ID3D12Resource> staging = upload(rows.data(), rows.size());
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    execute();
  };
  // A texture's or a buffer's content as Ts, rows packed, after the work recorded so far.
  const auto read = [&]<typename T>(ID3D12Resource* source, std::vector<T>* values) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    const bool flat = desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    uint64_t total = desc.Width;
    if (!flat) device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    const ComPtr<ID3D12Resource> readback = buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    if (flat) {
      list->CopyBufferRegion(readback.Get(), 0, source, 0, total);
    } else {
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
      list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    execute();
    const size_t row_size = (flat ? size_t{desc.Width} : size_t{desc.Width} * sizeof(T));
    values->resize(row_size * (flat ? 1 : desc.Height) / sizeof(T));
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    for (uint32_t y = 0; y < (flat ? 1u : desc.Height); ++y) {
      std::memcpy(reinterpret_cast<uint8_t*>(values->data()) + y * row_size, static_cast<const uint8_t*>(mapped) + y * size_t{footprint.Footprint.RowPitch}, row_size);
    }
    readback->Unmap(0, nullptr);
  };

  // A scene of opaque quads (corner, two edges), solids' instance mask 1.
  struct Scene {
    ComPtr<ID3D12Resource> vertices;
    ComPtr<ID3D12Resource> blas;
    ComPtr<ID3D12Resource> instances;
    ComPtr<ID3D12Resource> tlas;
  };
  // A level plane at `y`, `half` metres each way around (x, z).
  const auto level_plane = [&](float x, float y, float z, float half) {
    Scene scene;
    const std::array<std::array<float, 3>, 6> corners = {{{x - half, y, z - half},
                                                          {x + half, y, z - half},
                                                          {x + half, y, z + half},
                                                          {x - half, y, z - half},
                                                          {x + half, y, z + half},
                                                          {x - half, y, z + half}}};
    scene.vertices = upload(corners.data(), sizeof(corners));
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                      .VertexCount = 6,
                      .VertexBuffer = {.StartAddress = scene.vertices->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
    const auto build = [&](D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs) {
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
      device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
      ComPtr<ID3D12Resource> built = buffer(sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                                            D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      const ComPtr<ID3D12Resource> scratch =
          buffer(sizes.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {.DestAccelerationStructureData = built->GetGPUVirtualAddress(),
                                                                       .Inputs = inputs,
                                                                       .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
      list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
      execute();
      return built;
    };
    scene.blas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
    D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = 0x01, .AccelerationStructure = scene.blas->GetGPUVirtualAddress()};
    instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
    scene.instances = upload(&instance, sizeof(instance));
    scene.tlas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                        .NumDescs = 1,
                        .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                        .InstanceDescs = scene.instances->GetGPUVirtualAddress()});
    return scene;
  };

  // A shader with its bindings from its reflection: the named ones bound to the given resources (one an array element), the
  // others null.
  struct Pass {
    ComPtr<ID3D12ShaderReflection> reflection;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12DescriptorHeap> heap;
    std::map<std::string, ComPtr<ID3D12Resource>> constants;
    std::map<std::string, uint8_t*> mapped;
  };
  const auto make_pass = [&](const std::string& file, const std::vector<std::wstring>& defines, Pass* pass) {
    *pass = {};
    const std::string narrow = repository + "\\" + file;
    const std::wstring path(narrow.begin(), narrow.end());
    const std::wstring rtxdi(rtxdi_folder.begin(), rtxdi_folder.end());
    ComPtr<IDxcBlob> source;
    if (FAILED(includes->LoadSource(path.c_str(), &source))) return false;
    std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3", L"-I", rtxdi.c_str()};
    for (const std::wstring& define : defines) arguments.insert(arguments.end(), {L"-D", define.c_str()});
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result));
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("%s does not compile: %s\n", file.c_str(), (errors != nullptr) ? errors->GetStringPointer() : "");
      return false;
    }
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection_blob;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection_blob), nullptr);
    const DxcBuffer reflection_buffer = {.Ptr = reflection_blob->GetBufferPointer(), .Size = reflection_blob->GetBufferSize()};
    if (FAILED(utils->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&pass->reflection)))) return false;
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    UINT descriptors = 0;
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) {
        samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
                            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .MaxLOD = D3D12_FLOAT32_MAX,
                            .ShaderRegister = bind.BindPoint,
                            .RegisterSpace = bind.Space});
        continue;
      }
      D3D12_DESCRIPTOR_RANGE_TYPE type = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      if (bind.Type == D3D_SIT_CBUFFER) type = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
      if (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED) type = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
      ranges.push_back({.RangeType = type, .NumDescriptors = std::max(bind.BindCount, 1u), .BaseShaderRegister = bind.BindPoint,
                        .RegisterSpace = bind.Space, .OffsetInDescriptorsFromTableStart = descriptors});
      descriptors += std::max(bind.BindCount, 1u);
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 1, .pParameters = &table, .NumStaticSamplers = static_cast<UINT>(samplers.size()),
                                                 .pStaticSamplers = samplers.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> root_errors;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))) return false;
    if (FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&pass->root)))) return false;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = pass->root.Get(),
                                                             .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    if (FAILED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pass->pipeline)))) return false;
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = std::max(descriptors, 1u),
                                                  .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    return SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&pass->heap)));
  };
  // The resources every pass may name (a pass takes the ones it has).
  std::map<std::string, std::vector<ID3D12Resource*>> bound;
  const auto bind_pass = [&](Pass* pass, ID3D12Resource* tlas) {
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) continue;
      const auto found = bound.find(bind.Name);
      const UINT components = ((bind.uFlags & D3D_SIF_TEXTURE_COMPONENTS) >> 2) + 1;
      DXGI_FORMAT null_format = DXGI_FORMAT_R32G32B32A32_FLOAT;
      if (bind.ReturnType == D3D_RETURN_TYPE_UINT) {
        null_format = (components == 1) ? DXGI_FORMAT_R32_UINT : ((components == 2) ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32G32B32A32_UINT);
      } else if (bind.ReturnType == D3D_RETURN_TYPE_UNORM) {
        null_format = DXGI_FORMAT_R8_UNORM;
      } else if (components == 1) {
        null_format = DXGI_FORMAT_R32_FLOAT;
      } else if (components == 2) {
        null_format = DXGI_FORMAT_R32G32_FLOAT;
      }
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element) {
        ID3D12Resource* const resource = (found != bound.end()) ? found->second.at(element) : nullptr;
        const bool is_texture = resource != nullptr && resource->GetDesc().Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        const DXGI_FORMAT format = is_texture ? resource->GetDesc().Format : null_format;
        const UINT stride = (bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_STRUCTURED) ? bind.NumSamples : 0;
        if (bind.Type == D3D_SIT_CBUFFER) {
          D3D12_SHADER_BUFFER_DESC cbuffer_desc = {};
          pass->reflection->GetConstantBufferByName(bind.Name)->GetDesc(&cbuffer_desc);
          const UINT size = (cbuffer_desc.Size + 255u) & ~255u;
          ComPtr<ID3D12Resource>& constants = pass->constants[bind.Name];
          constants = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
          constants->Map(0, nullptr, reinterpret_cast<void**>(&pass->mapped[bind.Name]));
          std::memset(pass->mapped[bind.Name], 0, size);
          const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = constants->GetGPUVirtualAddress(), .SizeInBytes = size};
          device->CreateConstantBufferView(&view, handle);
        } else if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
          const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
                                                        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                        .RaytracingAccelerationStructure = {.Location = tlas->GetGPUVirtualAddress()}};
          device->CreateShaderResourceView(nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWSTRUCTURED || (bind.Type == D3D_SIT_UAV_RWTYPED && bind.Dimension == D3D_SRV_DIMENSION_BUFFER)) {
          const UINT element_size = (stride != 0) ? stride : 8;  // the typed one bound: gi_offsets, float2
          const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {
              .Format = (stride != 0) ? DXGI_FORMAT_UNKNOWN : format,
              .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
              .Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / element_size) : 1u, .StructureByteStride = stride}};
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWTYPED) {
          const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else {
          D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
          if (bind.Type == D3D_SIT_BYTEADDRESS) {
            view.Format = DXGI_FORMAT_R32_TYPELESS;
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = 1, .Flags = D3D12_BUFFER_SRV_FLAG_RAW};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = 1};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray = {.MipLevels = 1, .ArraySize = 1};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            view.TextureCube = {.MipLevels = 1};
          }
          device->CreateShaderResourceView(resource, &view, handle);
        }
        handle.ptr += step;
      }
    }
  };
  // A cbuffer variable by name where the pass has it (the passes share Settings and Paths).
  const auto set = [](Pass* pass, const char* cbuffer, const char* name, const auto& value) {
    D3D12_SHADER_VARIABLE_DESC variable = {};
    if (FAILED(pass->reflection->GetConstantBufferByName(cbuffer)->GetVariableByName(name)->GetDesc(&variable))) {
      std::printf("FAIL: no %s.%s in the pass\n", cbuffer, name);
      std::exit(1);
    }
    std::memcpy(pass->mapped[cbuffer] + variable.StartOffset, &value, std::min<size_t>(sizeof(value), variable.Size));
  };
  const auto dispatch = [&](Pass* pass) {
    ID3D12DescriptorHeap* heaps[] = {pass->heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(pass->root.Get());
    list->SetPipelineState(pass->pipeline.Get());
    list->SetComputeRootDescriptorTable(0, pass->heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch((BOUNCE_WIDTH + 7) / 8, (BOUNCE_HEIGHT + 7) / 8, 1);
    execute();
  };

  // Part 0: the host's settings, from its source.
  std::ifstream host_file(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_d3d12.hpp", std::ios::binary);
  const std::string host((std::istreambuf_iterator<char>(host_file)), std::istreambuf_iterator<char>());
  bool settings_found = !host.empty();
  // The value after `field` in the statement `block` begins, its shipped one where a test switch may take it away
  // ("((gi_off & <bit>) == 0) ? <value> : 0").
  const auto host_value = [&](const char* block, const char* field) {
    const size_t start = host.find(block);
    const size_t at = (start != std::string::npos) ? host.find(field, start) : std::string::npos;
    if (at == std::string::npos || at > host.find(';', start)) {
      settings_found = false;
      std::printf("   rt_d3d12.hpp has no %s after %s\n", field, block);
      return std::string();
    }
    const std::string rest = host.substr(at + std::strlen(field), 120);
    return rest.starts_with("((gi_off") ? rest.substr(rest.find("? ") + 2) : rest;
  };
  const auto host_number = [&](const char* block, const char* field) { return std::strtof(host_value(block, field).c_str(), nullptr); };
  const auto host_mode = [&](const char* block) {
    return host_value(block, ".biasCorrectionMode = ").starts_with("RTXDI_GIBiasCorrectionMode::Basic") ? RTXDI_GIBiasCorrectionMode::Basic : RTXDI_GIBiasCorrectionMode::Off;
  };
  constexpr const char* TEMPORAL = "gi.SetTemporalResamplingParameters({";
  constexpr const char* SPATIAL = "gi.SetSpatialResamplingParameters({";
  const RTXDI_GITemporalResamplingParameters temporal = {.depthThreshold = host_number(TEMPORAL, ".depthThreshold = "),
                                                         .normalThreshold = host_number(TEMPORAL, ".normalThreshold = "),
                                                         .maxHistoryLength = static_cast<uint32_t>(host_number(TEMPORAL, ".maxHistoryLength = ")),
                                                         .enableFallbackSampling = static_cast<uint32_t>(host_number(TEMPORAL, ".enableFallbackSampling = ")),
                                                         .biasCorrectionMode = host_mode(TEMPORAL),
                                                         .maxReservoirAge = static_cast<uint32_t>(host_number(TEMPORAL, ".maxReservoirAge = ")),
                                                         .enablePermutationSampling = static_cast<uint32_t>(host_number(TEMPORAL, ".enablePermutationSampling = "))};
  const float spatial_pixels = host_number(SPATIAL, ".samplingRadius = ");
  const RTXDI_GISpatialResamplingParameters spatial = {.depthThreshold = host_number(SPATIAL, ".depthThreshold = "),
                                                       .normalThreshold = host_number(SPATIAL, ".normalThreshold = "),
                                                       .numSamples = static_cast<uint32_t>(host_number(SPATIAL, ".numSamples = ")),
                                                       .samplingRadius = spatial_pixels / SCALE,
                                                       .biasCorrectionMode = host_mode(SPATIAL)};
  const float boil_strength = host_number("const GiPass gi_pass = {", ".boil_strength = ");
  const auto part_settings = [&]() {
    const bool ours = temporal.depthThreshold == 0.1f && temporal.normalThreshold == 0.6f && temporal.maxHistoryLength == 10 && temporal.enableFallbackSampling == 1
                      && temporal.biasCorrectionMode == RTXDI_GIBiasCorrectionMode::Basic && temporal.maxReservoirAge == 50 && temporal.enablePermutationSampling == 1
                      && spatial.depthThreshold == 0.1f && spatial.normalThreshold == 0.5f && spatial.numSamples == 2 && spatial_pixels == 32.f
                      && spatial.biasCorrectionMode == RTXDI_GIBiasCorrectionMode::Basic && boil_strength == 0.35f
                      && host_value(SPATIAL, ".samplingRadius = ").starts_with("32.f / static_cast<float>(constants.bounce_scale)");
    std::printf("   temporal: depth %.2f, normal %.2f, history %u, fallback %u, age %u, permutation %u; spatial: depth %.2f, normal %.2f, samples %u, radius %.0f render pixels; "
                "boiling filter %.2f\n", temporal.depthThreshold, temporal.normalThreshold, temporal.maxHistoryLength, temporal.enableFallbackSampling, temporal.maxReservoirAge,
                temporal.enablePermutationSampling, spatial.depthThreshold, spatial.normalThreshold, spatial.numSamples, spatial_pixels, boil_strength);
    return settings_found && ours;
  };
  CHECK(settings_found);

  // The passes' roles as the host asks RTXDI's context for them.
  rtxdi::ReSTIRGIContext context({.RenderWidth = BOUNCE_WIDTH, .RenderHeight = BOUNCE_HEIGHT});
  context.SetResamplingMode(rtxdi::ReSTIRGI_ResamplingMode::TemporalAndSpatial);
  const RTXDI_GIBufferIndices indices = context.GetBufferIndices();
  const RTXDI_ReservoirBufferParameters layout = rtxdi::CalculateReservoirBufferParameters(BOUNCE_WIDTH, BOUNCE_HEIGHT, rtxdi::CheckerboardMode::Off);
  const uint32_t roles = ((OFFSETS - 1) << 16) | GI_FINAL_VISIBILITY | GI_FINAL_MIS | (indices.temporalResamplingInputBufferIndex != 0 ? GI_TEMPORAL_INPUT : 0u)
                         | (indices.temporalResamplingOutputBufferIndex != 0 ? GI_TEMPORAL_OUTPUT : 0u) | (indices.spatialResamplingInputBufferIndex != 0 ? GI_SPATIAL_INPUT : 0u)
                         | (indices.spatialResamplingOutputBufferIndex != 0 ? GI_SPATIAL_OUTPUT : 0u) | (indices.finalShadingInputBufferIndex != 0 ? GI_FINAL_INPUT : 0u);

  // The resources.
  const std::array<ComPtr<ID3D12Resource>, 2> samples = {texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT), texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT)};
  const std::array<ComPtr<ID3D12Resource>, 2> data = {texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT), texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT)};
  const std::array<ComPtr<ID3D12Resource>, 2> origins = {texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT), texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT)};
  const std::array<ComPtr<ID3D12Resource>, 2> surfaces = {texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32_UINT), texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32_UINT)};
  const ComPtr<ID3D12Resource> normals = texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> bounce = texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> positions = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> guide_normals = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> guide_albedo = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
  const ComPtr<ID3D12Resource> guide_roughness = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
  const ComPtr<ID3D12Resource> sun = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> reservoirs = buffer(uint64_t{layout.reservoirArrayPitch} * rtxdi::c_NumReSTIRGIReservoirBuffers * sizeof(RTXDI_PackedGIReservoir),
                                                   D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> offsets = buffer(uint64_t{OFFSETS} * 8, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  std::vector<float> offset_table(size_t{OFFSETS} * 2);
  {
    std::vector<uint8_t> pairs(offset_table.size());
    rtxdi::FillNeighborOffsetBuffer(pairs.data(), OFFSETS, ReSTIRDI_SpatialSamplingMode::LowDiscrepancy);
    std::ranges::transform(pairs, offset_table.begin(), [](uint8_t value) { return static_cast<float>(static_cast<int8_t>(value)) / 127.f; });
    const ComPtr<ID3D12Resource> staging = upload(offset_table.data(), offset_table.size() * 4);
    list->CopyBufferRegion(offsets.Get(), 0, staging.Get(), 0, offset_table.size() * 4);
    execute();
    // The camera's place (rt_scene.hlsli Camera) and an ambient cube, not even, its w's as Attila's.
    std::array<Float4, 16> sun_texels = {};
    sun_texels[1] = {0.f, CAMERA_HEIGHT, 0.f, 1.f};
    for (int face = 0; face < 6; ++face) sun_texels[3 + face] = {6.f, 6.f, 6.f, 1.f};
    sun_texels[5] = {10.f, 10.f, 10.f, 1.f};
    sun_texels[6] = {2.f, 2.f, 2.f, 1.f};
    sun_texels[4].w = 1.44f;
    fill(sun.Get(), sun_texels.data(), sizeof(Float4));
    const std::vector<Float4> up(size_t{WIDTH} * HEIGHT, {0.f, 1.f, 0.f, 0.f});
    fill(guide_normals.Get(), up.data(), sizeof(Float4));
    const std::vector<uint8_t> rough(size_t{WIDTH} * HEIGHT, 255);
    fill(guide_roughness.Get(), rough.data(), 1);
  }
  bound = {{"reuse_samples", {samples[0].Get(), samples[1].Get()}},
           {"reuse_data", {data[0].Get(), data[1].Get()}},
           {"surface_origins", {origins[0].Get(), origins[1].Get()}},
           {"gi_surfaces", {surfaces[0].Get(), surfaces[1].Get()}},
           {"surface_normal", {normals.Get()}},
           {"bounce", {bounce.Get()}},
           {"positions", {positions.Get()}},
           {"guide_normals", {guide_normals.Get()}},
           {"guide_albedo", {guide_albedo.Get()}},
           {"guide_roughness", {guide_roughness.Get()}},
           {"sun", {sun.Get()}},
           {"gi_reservoirs", {reservoirs.Get()}},
           {"gi_offsets", {offsets.Get()}}};
  const auto fill_albedo = [&](std::array<uint8_t, 4> albedo) {
    const std::vector<std::array<uint8_t, 4>> texels(size_t{WIDTH} * HEIGHT, albedo);
    fill(guide_albedo.Get(), texels.data(), 4);
  };
  fill_albedo({128, 128, 128, 255});

  Pass made;
  Pass temporal_pass;
  Pass spatial_pass;
  Pass final_pass;
  CHECK(make_pass("test\\tw_rt_gi\\samples.cs_6_5.hlsl", {}, &made));
  const std::string helper = "src\\games\\twattila\\dlaa_helper\\";
  const auto make_passes = [&]() {
    return make_pass(helper + "rt_gi_temporal.hlsl", {}, &temporal_pass) && make_pass(helper + "rt_gi_spatial.hlsl", {}, &spatial_pass)
           && make_pass(helper + "rt_gi_final.hlsl", {}, &final_pass);
  };

  const Scene far_below = level_plane(0.f, -100.f, 0.f, 1.f);  // nothing over the ground
  const Scene ceiling = level_plane(1400.f, 2.f, 10.f, 1500.f);
  const Scene near_ceiling = level_plane(0.f, 2.f, 10.f, 1500.f);
  const Scene low_ceiling = level_plane(0.f, 0.1f, 10.f, 1500.f);
  const Scene card = level_plane(0.f, 1.f, 10.f, 1500.f);

  // One run of frames. The camera stands over the ground's middle, its left edge at `left` (metres, in x); a frame's scene,
  // samples and settings by `step`.
  struct Step {
    Sample sample = Sample::Sky;
    float left = -0.5f * BOUNCE_WIDTH * TEXEL;
    float previous_left = -0.5f * BOUNCE_WIDTH * TEXEL;
    bool history = true;
    float plant = 1.f;
    std::array<float, 3> direction = {0.f, 1.f, 0.f};
    std::array<float, 3> light = {1.f, 1.f, 1.f};
    float ceiling = 2.f;                    // metres over the ground (Sample::Ceiling)
    uint32_t spatial_samples = UINT32_MAX;  // the host's
    float boil = -1.f;                      // the host's
  };
  uint32_t frame = 0;
  float positions_left = 1e30f;
  const Scene* bound_scene = nullptr;
  const auto run_frame = [&](const Scene& scene, const Step& step) {
    if (&scene != bound_scene) {
      for (Pass* pass : {&made, &temporal_pass, &spatial_pass, &final_pass}) bind_pass(pass, scene.tlas.Get());
      bound_scene = &scene;
    }
    if (positions_left != step.left) {
      positions_left = step.left;
      std::vector<Float4> points(size_t{WIDTH} * HEIGHT);
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          points[size_t{y} * WIDTH + x] = {step.left + (x + 0.5f) * TEXEL / SCALE, 0.f, (y + 0.5f) * TEXEL / SCALE, CAMERA_HEIGHT};
        }
      }
      fill(positions.Get(), points.data(), sizeof(Float4));
    }
    ++frame;
    const uint32_t parity = frame & 1u;
    // clip = (dot((p, 1), row 0), ...): x and z of the ground over the bounce's half size, z's up the screen; w the height under
    // the camera.
    const auto camera = [](float left) {
      constexpr float HALF_X = 0.5f * BOUNCE_WIDTH * TEXEL;
      constexpr float HALF_Z = 0.5f * BOUNCE_HEIGHT * TEXEL;
      return std::array<Float4, 4>{{{CAMERA_HEIGHT / HALF_X, 0.f, 0.f, -(left + HALF_X) * CAMERA_HEIGHT / HALF_X},
                                    {0.f, 0.f, -CAMERA_HEIGHT / HALF_Z, CAMERA_HEIGHT},
                                    {0.f, 0.f, 0.f, 1.f},
                                    {0.f, -1.f, 0.f, CAMERA_HEIGHT}}};
    };
    const GiPass gi_pass = [&] {
      GiPass filled = {.temporal = temporal, .spatial = spatial, .block_row_pitch = layout.reservoirBlockRowPitch, .array_pitch = layout.reservoirArrayPitch,
                       .boil_strength = (step.boil >= 0.f) ? step.boil : boil_strength, .roles = roles};
      filled.temporal.uniformRandomNumber = rtxdi::JenkinsHash(frame);
      if (step.spatial_samples != UINT32_MAX) filled.spatial.numSamples = step.spatial_samples;
      return filled;
    }();
    for (Pass* pass : {&made, &temporal_pass, &spatial_pass, &final_pass}) {
      set(pass, "Settings", "frame", frame);
      set(pass, "Settings", "width", WIDTH);
      set(pass, "Settings", "height", HEIGHT);
      set(pass, "Paths", "view_projection", camera(step.left));
      set(pass, "Paths", "previous_view_projection", camera(step.previous_left));
      set(pass, "Paths", "bounce_width", BOUNCE_WIDTH);
      set(pass, "Paths", "bounce_height", BOUNCE_HEIGHT);
      set(pass, "Paths", "bounce_scale", SCALE);
      set(pass, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_REUSE | PATH_AMBIENT | (step.history ? PATH_REUSE_HISTORY : 0u) | ((parity != 0) ? PATH_REUSE_PARITY : 0u));
      set(pass, "Paths", "bounce_range", 2000.f);
      set(pass, "Paths", "sky_range", 2000.f);
      if (pass != &made) std::memcpy(pass->mapped["GiPass"], &gi_pass, sizeof(gi_pass));
    }
    set(&made, "Samples", "sample_kind", step.sample);
    set(&made, "Samples", "ceiling_height", step.ceiling);
    set(&made, "Samples", "plant_scale", step.plant);
    set(&made, "Samples", "ground_left", step.left);
    set(&made, "Samples", "given_direction", step.direction);
    set(&made, "Samples", "texel_size", TEXEL);
    set(&made, "Samples", "given_light", step.light);
    for (Pass* pass : {&made, &temporal_pass, &spatial_pass, &final_pass}) dispatch(pass);
    return parity;
  };
  const auto mean_bounce = [&]() {
    std::vector<Float4> texels;
    read(bounce.Get(), &texels);
    double sum = 0.0;
    for (const Float4& texel : texels) sum += texel.y;
    return sum / static_cast<double>(texels.size());
  };
  // The furnace's mean over its last 32 of 64 frames.
  const auto furnace = [&](const Scene& scene, const Step& step) {
    double sum = 0.0;
    for (int index = 0; index < 64; ++index) {
      Step now = step;
      now.history = index > 0;
      run_frame(scene, now);
      if (index >= 32) sum += mean_bounce();
    }
    return sum / 32.0;
  };
  constexpr double FURNACE_TOLERANCE = 0.005;  // G-3's bar

  const auto part_paths = [&]() {
    Pass paths;
    if (!make_pass(helper + "rt_path.cs_6_5.hlsl", {L"GI_RTXDI", L"PATH_ONE_SAMPLE"}, &paths)) return false;
    bind_pass(&paths, far_below.tlas.Get());
    run_frame(far_below, {.sample = Sample::None, .history = false});  // the positions
    set(&paths, "Settings", "frame", frame);
    set(&paths, "Settings", "width", WIDTH);
    set(&paths, "Settings", "height", HEIGHT);
    set(&paths, "Paths", "bounce_width", BOUNCE_WIDTH);
    set(&paths, "Paths", "bounce_height", BOUNCE_HEIGHT);
    set(&paths, "Paths", "bounce_scale", SCALE);
    set(&paths, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_REUSE | PATH_AMBIENT | PATH_KEEP_CUBE);
    set(&paths, "Paths", "path_samples", 1u);
    set(&paths, "Paths", "path_bounces", 1u);
    set(&paths, "Paths", "bounce_range", 10.f);
    set(&paths, "Paths", "sky_range", 10.f);
    dispatch(&paths);
    std::vector<Float4> hits;
    std::vector<Float4> starts;
    std::vector<std::array<uint32_t, 4>> lights;
    read(samples[1].Get(), &hits);
    read(origins[0].Get(), &starts);
    read(data[1].Get(), &lights);
    double worst_distance = 0.0;
    double worst_weight = 0.0;
    double cosine_sum = 0.0;
    size_t dark = 0;
    for (size_t index = 0; index < TEXELS; ++index) {
      const double x = double{hits[index].x} - starts[index].x;
      const double y = double{hits[index].y} - starts[index].y;
      const double z = double{hits[index].z} - starts[index].z;
      const double length = std::sqrt(x * x + y * y + z * z);
      const double cosine = y / length;
      worst_distance = std::max(worst_distance, std::abs(length / 50000.0 - 1.0));
      worst_weight = std::max(worst_weight, std::abs(hits[index].w * cosine / PI - 1.0));
      cosine_sum += cosine;
      if ((lights[index][0] & 0xFFFFu) == 0u) ++dark;
    }
    const double cosine_mean = cosine_sum / TEXELS;
    std::printf("   off 50 km by %.2g at most, W x cosine / pi off 1 by %.2g at most, mean cosine %.4f (2 / 3), %zu without light\n", worst_distance, worst_weight, cosine_mean, dark);
    // The ground's rays reach 1e-3 of cosine now and then: float's own error of W there.
    return worst_distance < 1e-4 && worst_weight < 2e-2 && std::abs(cosine_mean - 2.0 / 3.0) < 2e-3 && dark == 0;
  };
  const auto part_furnace = [&]() {
    const double sky = furnace(far_below, {.sample = Sample::Sky});
    constexpr float FAR_LEFT = 1400.f - 0.5f * BOUNCE_WIDTH * TEXEL;
    const double under = furnace(ceiling, {.sample = Sample::Ceiling, .left = FAR_LEFT, .previous_left = FAR_LEFT});
    const double under_near = furnace(near_ceiling, {.sample = Sample::Ceiling});
    run_frame(low_ceiling, {.sample = Sample::Ceiling, .history = false, .ceiling = 0.1f, .spatial_samples = 0});
    const double under_low = mean_bounce();
    std::printf("   the sky %.5f, the ceiling %.5f, at the origin %.5f, 0.1 m up %.5f (1 +- %.3f)\n", sky, under, under_near, under_low, FURNACE_TOLERANCE);
    return std::ranges::all_of(std::array{sky, under, under_near, under_low}, [](double mean) { return std::abs(mean - 1.0) <= FURNACE_TOLERANCE; });
  };
  const auto part_motion = [&]() {
    constexpr int MOVED = 8;
    constexpr float LEFT = -0.5f * BOUNCE_WIDTH * TEXEL;
    run_frame(far_below, {.sample = Sample::Own, .history = false, .spatial_samples = 0});
    const uint32_t kept_set = run_frame(far_below, {.sample = Sample::None, .left = LEFT + MOVED * TEXEL, .previous_left = LEFT, .spatial_samples = 0});
    std::vector<Float4> hits;
    std::vector<Float4> starts;
    read(samples[kept_set].Get(), &hits);
    read(origins[kept_set].Get(), &starts);
    size_t found = 0;
    size_t wrong = 0;
    double farthest = 0.0;
    for (uint32_t y = 16; y < BOUNCE_HEIGHT - 16; ++y) {
      for (uint32_t x = 32; x < BOUNCE_WIDTH - 32; ++x) {
        const size_t index = size_t{y} * BOUNCE_WIDTH + x;
        if (!(hits[index].w > 0.f)) continue;
        ++found;
        const double off = std::max(std::abs(hits[index].x - starts[index].x), std::abs(hits[index].z - starts[index].z)) / TEXEL;
        farthest = std::max(farthest, off);
        wrong += (off > 3.5) ? 1 : 0;
      }
    }
    const double share = static_cast<double>(found) / (double{BOUNCE_HEIGHT - 32} * (BOUNCE_WIDTH - 64));
    // The history's length: this frame's one sample over the most a kept reservoir counts.
    uint32_t counted_set = 0;
    for (int index = 0; index < 24; ++index) counted_set = run_frame(far_below, {.sample = Sample::Own, .history = index > 0});
    std::vector<std::array<uint32_t, 4>> counts;
    read(data[counted_set].Get(), &counts);
    std::map<uint32_t, size_t> lengths;
    for (const std::array<uint32_t, 4>& texel : counts) ++lengths[(texel[1] >> 16) & 1023u];
    const auto longest = std::ranges::max_element(lengths, {}, &std::pair<const uint32_t, size_t>::second);
    std::printf("   %.4f of the texels find it, %.2f texels off at most (%zu past a permutation's); M %u in %.4f of them\n", share, farthest, wrong, longest->first,
                static_cast<double>(longest->second) / TEXELS);
    return share > 0.99 && wrong == 0 && longest->first == temporal.maxHistoryLength + 1;
  };
  const auto part_target = [&]() {
    struct Pair {
      const char* name;
      std::array<uint8_t, 4> albedo;
      Step kept;
      Step made;
      double expected;  // the share of texels that end on `made`
    };
    // A merge's weight is a sample's light x albedo x cosine x W, W a cosine ray's (pi / cosine): the cosine of the target alone
    // cancels it. The green light on the red surface: the albedo's floor of 0.01.
    // Without the boiling filter: it takes the few green ones, whose W is large.
    const float slant = std::sqrt(0.75f);
    const std::array<Pair, 2> pairs = {{{"even light, at a cosine of 0.5 and at 1", {128, 128, 128, 255}, {.sample = Sample::Given, .history = false, .direction = {slant, 0.5f, 0.f}, .spatial_samples = 0, .boil = 0.f},
                                         {.sample = Sample::Given, .spatial_samples = 0, .boil = 0.f}, 0.5},
                                        {"red and green light on a red surface", {255, 0, 0, 255}, {.sample = Sample::Given, .history = false, .direction = {slant, 0.5f, 0.f}, .light = {1.f, 0.f, 0.f}, .spatial_samples = 0, .boil = 0.f},
                                         {.sample = Sample::Given, .light = {0.f, 1.f, 0.f}, .spatial_samples = 0, .boil = 0.f}, 0.7152 * 0.01 / (0.7152 * 0.01 + 0.2126)}}};
    bool holds = true;
    for (const Pair& pair : pairs) {
      fill_albedo(pair.albedo);
      run_frame(far_below, pair.kept);
      const uint32_t kept_set = run_frame(far_below, pair.made);
      std::vector<Float4> hits;
      read(samples[kept_set].Get(), &hits);
      size_t new_one = 0;
      for (const Float4& hit : hits) new_one += (hit.y > 750.f) ? 1 : 0;
      const double share = static_cast<double>(new_one) / TEXELS;
      std::printf("   %s: the new sample in %.4f of the texels (%.4f)\n", pair.name, share, pair.expected);
      holds = holds && std::abs(share - pair.expected) < 0.003;
    }
    fill_albedo({128, 128, 128, 255});
    return holds;
  };
  const auto part_boil = [&]() {
    if (options1.WaveLaneCountMin < 32) {
      std::printf("   waves of %u lanes: RTXDI's filter needs 32, the pass skips it: not judged here\n", options1.WaveLaneCountMin);
      return true;
    }
    // The share of the planted groups' plants that are gone after the temporal pass.
    const auto gone = [&](float plant, float strength) {
      const uint32_t kept_set = run_frame(far_below, {.sample = Sample::Plant, .history = false, .plant = plant, .boil = strength});
      std::vector<Float4> hits;
      read(samples[kept_set].Get(), &hits);
      size_t plants = 0;
      size_t dropped = 0;
      for (uint32_t y = 5; y < BOUNCE_HEIGHT; y += 8) {
        for (uint32_t x = 3; x < BOUNCE_WIDTH; x += 16) {
          ++plants;
          dropped += (hits[size_t{y} * BOUNCE_WIDTH + x].w > 0.f) ? 0 : 1;
        }
      }
      return static_cast<double>(dropped) / static_cast<double>(plants);
    };
    const double strong = gone(34.f, -1.f);
    const double mild = gone(22.f, -1.f);
    const double off = gone(1000.f, 0.f);
    std::printf("   gone: 34 x the group %.4f (1), 22 x %.4f (0), 1000 x without the filter %.4f (0)\n", strong, mild, off);
    return strong == 1.0 && mild == 0.0 && off == 0.0;
  };
  const auto part_neighbours = [&]() {
    run_frame(far_below, {.sample = Sample::Own, .history = false});
    std::vector<RTXDI_PackedGIReservoir> stored;
    read(reservoirs.Get(), &stored);
    const auto pointer = [&](uint32_t x, uint32_t y) {
      const uint32_t array = (roles & GI_SPATIAL_OUTPUT) != 0u ? 1u : 0u;
      return size_t{array} * layout.reservoirArrayPitch + size_t{y / RTXDI_RESERVOIR_BLOCK_SIZE} * layout.reservoirBlockRowPitch
             + size_t{x / RTXDI_RESERVOIR_BLOCK_SIZE} * RTXDI_RESERVOIR_BLOCK_SIZE * RTXDI_RESERVOIR_BLOCK_SIZE + size_t{y % RTXDI_RESERVOIR_BLOCK_SIZE} * RTXDI_RESERVOIR_BLOCK_SIZE
             + x % RTXDI_RESERVOIR_BLOCK_SIZE;
    };
    struct Found {
      size_t texels = 0;
      size_t others = 0;
      double squares = 0.0;
      double farthest = 0.0;
    };
    Found inner;
    Found edge;
    for (uint32_t y = 0; y < BOUNCE_HEIGHT; ++y) {
      for (uint32_t x = 0; x < BOUNCE_WIDTH; ++x) {
        const bool at_edge = x < 2 || x >= BOUNCE_WIDTH - 2;
        if (!at_edge && (x < 24 || y < 24 || x >= BOUNCE_WIDTH - 24 || y >= BOUNCE_HEIGHT - 24)) continue;
        const RTXDI_PackedGIReservoir& reservoir = stored[pointer(x, y)];
        const double off_x = (reservoir.position[0] + 0.5 * BOUNCE_WIDTH * TEXEL) / TEXEL - (x + 0.5);
        const double off_y = reservoir.position[2] / TEXEL - (y + 0.5);
        const double squared = off_x * off_x + off_y * off_y;
        Found& found = at_edge ? edge : inner;
        ++found.texels;
        if (squared > 0.25) {
          ++found.others;
          found.squares += squared;
          found.farthest = std::max(found.farthest, std::sqrt(squared));
        }
      }
    }
    // Every table entry as often as any other, each cut to whole texels.
    double table_squares = 0.0;
    for (const float offset : offset_table) table_squares += std::pow(std::trunc(offset * spatial_pixels / SCALE), 2.0);
    const double table_spread = std::sqrt(table_squares / OFFSETS);
    const double share = static_cast<double>(inner.others) / static_cast<double>(inner.texels);
    const double edge_share = static_cast<double>(edge.others) / static_cast<double>(edge.texels);
    const double spread = std::sqrt(inner.squares / static_cast<double>(inner.others));
    std::printf("   a neighbour's sample in %.4f of the texels (2 / 3), at the left and right edges %.4f; %.3f texels off (rms; the table's %.3f), %.2f at most (16)\n", share, edge_share,
                spread, table_spread, inner.farthest);
    return std::abs(share - 2.0 / 3.0) < 0.01 && edge_share > 0.64 && std::abs(spread - table_spread) < 0.05 && inner.farthest < 16.1;
  };
  const auto part_card = [&]() {
    // Last frame's samples behind a card that is new; this frame's paths found nothing (the final shading takes the paths' own
    // sample as visible).
    const auto arriving = [&](const Scene& scene, Sample sample) {
      run_frame(ceiling, {.sample = sample, .history = false});
      run_frame(scene, {.sample = Sample::None});
      return mean_bounce();
    };
    const double sky = arriving(card, Sample::Sky);
    const double over = arriving(card, Sample::Ceiling);
    const double open = arriving(ceiling, Sample::Ceiling);
    std::printf("   arriving under it: the sky's %.7f, a ceiling's above it %.7f (0); without the card %.4f\n", sky, over, open);
    return sky < 1e-5 && over < 1e-5 && open > 0.4;  // the few nearly level rays pass the card's end
  };
  const auto part_broken = [&]() {
    double mean = 0.0;
    for (int index = 0; index < 16; ++index) run_frame(far_below, {.sample = Sample::Broken, .history = index > 0});
    std::vector<Float4> texels;
    read(bounce.Get(), &texels);
    size_t broken = 0;
    size_t counted = 0;
    for (size_t index = 0; index < TEXELS; ++index) {
      broken += std::isfinite(texels[index].y) ? 0 : 1;
      if ((index % BOUNCE_WIDTH) % 16 == 7 && (index / BOUNCE_WIDTH) % 16 == 7) continue;
      mean += texels[index].y;
      ++counted;
    }
    std::vector<RTXDI_PackedGIReservoir> stored;
    read(reservoirs.Get(), &stored);
    const size_t broken_stored = std::ranges::count_if(stored, [](const RTXDI_PackedGIReservoir& reservoir) {
      return !std::isfinite(reservoir.position[0]) || !std::isfinite(reservoir.position[1]) || !std::isfinite(reservoir.position[2]) || !std::isfinite(reservoir.weight);
    });
    mean /= static_cast<double>(counted);
    std::printf("   non-finite: %zu of the bounce, %zu of the reservoirs; the other texels' mean %.5f\n", broken, broken_stored, mean);
    return broken == 0 && broken_stored == 0 && std::abs(mean - 1.0) <= FURNACE_TOLERANCE;
  };

  const std::array<std::pair<const char*, std::function<bool()>>, 9> parts = {{{"0 the host's settings", part_settings},
                                                                               {"1 the paths' sample", part_paths},
                                                                               {"2 the furnace", part_furnace},
                                                                               {"3 the history's place", part_motion},
                                                                               {"4 the target", part_target},
                                                                               {"5 the boiling filter", part_boil},
                                                                               {"6 the neighbours", part_neighbours},
                                                                               {"7 the visibility", part_card},
                                                                               {"8 a broken sample", part_broken}}};
  int failures = 0;
  CHECK(make_passes());
  for (const auto& [name, part] : parts) {
    const bool passed = part();
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", name);
    failures += passed ? 0 : 1;
  }

  // One a part of the design (brief R-2377 2a-2f).
  const std::array<Mutant, 10> mutants = {{
      {"2a W pi for every ray", "rt_path.hlsli", "3.14159265f / cosine : 0.f;", "3.14159265f : 0.f;", 1},
      {"2a the sky at 500 m", "rt_path.hlsli", "GI_SKY_DISTANCE = 50000.f;", "GI_SKY_DISTANCE = 500.f;", 1},
      {"2b the motion turned round", "rt_gi_bridge.hlsli", "(before.xy / before.w - now.xy / now.w)", "(now.xy / now.w - before.xy / before.w)", 3},
      {"2c RTXDI's 0.2, not RTXPT's 0.35", "rt_gi_temporal.hlsl", "RTXDI_GIBoilingFilter(local.xy, gi_boil_strength, reservoir);",
       "RTXDI_GIBoilingFilter(local.xy, gi_boil_strength * 0.5714f, reservoir);", 5},
      {"2d the radius in render pixels", "rt_gi_spatial.hlsl", "    RTXDI_RandomSamplerState rng",
       "    RTXDI_GISpatialResamplingParameters gi_spatial = ::gi_spatial;\n    gi_spatial.samplingRadius *= (float)bounce_scale;\n    RTXDI_RandomSamplerState rng", 6},
      {"2e the target without the cosine", "rt_gi_bridge.hlsli", "Luminance(GiLobe(surface, to_sample / sample_distance) * sample_radiance)", "Luminance(surface.albedo * sample_radiance)", 4},
      {"2e the target without the albedo", "rt_gi_bridge.hlsli", "Luminance(GiLobe(surface, to_sample / sample_distance) * sample_radiance)",
       "Luminance(saturate(dot(surface.normal, to_sample / sample_distance)) * sample_radiance)", 4},
      {"2e the light faded from near", "rt_gi_bridge.hlsli", "sample_distance > FirstRange()) ? 0.f : 1.f;", "sample_distance > FirstRange()) ? 0.f : ContactShade(sample_distance);", 2},
      {"2f RTXPT's end of the visibility ray", "rt_gi_final.hlsl", "GI_VISIBILITY_END = 0.02f;", "GI_VISIBILITY_END = 1e-4f;", 2},
      // RTXPT's GIFinalShading.hlsl:100-103: the initial sample's share by the final sample's rough lobe.
      {"2f RTXPT's final MIS", "rt_gi_final.hlsl", "* GiInitialShare(surface, initial_direction);",
       "* pow(Luminance(GiLobe(surface, initial_direction)) / max(Luminance(GiLobe(surface, initial_direction) + GiLobe(surface, direction)), 1e-9f), 3.f);", 2},
  }};
  for (const Mutant& mutant : mutants) {
    includes->mutant = &mutant;
    includes->replaced = 0;
    CHECK(make_passes());
    bound_scene = nullptr;
    const bool passed = parts[mutant.part].second();
    includes->mutant = nullptr;
    CHECK(includes->replaced > 0);
    std::printf("%s CONTROL %s: part %s %s\n", passed ? "FAIL" : "PASS", mutant.name, parts[mutant.part].first, passed ? "still passes" : "fails");
    failures += passed ? 1 : 0;
  }
  std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
  return (failures == 0) ? 0 : 1;
}
