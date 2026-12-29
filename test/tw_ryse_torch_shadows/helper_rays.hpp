#pragma once
// The helper's own lamp rays on the graphics card: dlaa_helper/rt_lights.cs_6_5.hlsl compiled as build.ps1 compiles it, over a
// scene of opaque triangles, one frame, no history. The bindings come from its reflection as in test/tw_rt_open_sky; what is
// not given is null.
#include <windows.h>

#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

namespace helper_rays {

using Microsoft::WRL::ComPtr;

struct Request {
  std::vector<std::array<float, 3>> triangles;  // three corners each
  std::vector<std::array<float, 4>> positions;  // width x height
  uint32_t width = 0;
  uint32_t height = 0;
  std::array<float, 3> camera = {};
  std::vector<std::array<float, 4>> lights;
  uint32_t mask_width = 0;
  uint32_t mask_height = 0;
  uint32_t tile_row = 0;
  std::vector<LPCWSTR> defines;      // of another build of the shader ("LIGHTS_DI")
  float hdr_state = 0.f;             // the sun texture's texel 2 w (DiShadedFrame)
  uint32_t lights_in_bounce = 0;     // b3's word, where the build reads it
  std::array<float, 16> view_projection = {};  // b3's camera, for the surfaces' normals: the picture's axes and the view's in rows 0, 1 and 3
};

inline void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("the helper's rays: %s: 0x%08lx\n", what, static_cast<unsigned long>(result));
  throw std::runtime_error(what);
}

// The light mask's texels, mask_width x mask_height; `kept_words`: the light history's too.
inline std::vector<uint32_t> Trace(const std::string& repository, const std::string& dxc_folder, const Request& request, std::vector<uint32_t>* kept_words = nullptr) {
  // The compiler: dxil.dll first, so dxcompiler.dll signs with the copy beside it.
  LoadLibraryA((dxc_folder + "\\dxil.dll").c_str());
  const HMODULE module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  const auto create = (module != nullptr) ? reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(module, "DxcCreateInstance")) : nullptr;
  Need(create != nullptr ? S_OK : E_FAIL, "dxcompiler.dll");
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  ComPtr<IDxcIncludeHandler> includes;
  Need(create(CLSID_DxcUtils, IID_PPV_ARGS(&utils)), "dxc utils");
  Need(create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)), "dxc compiler");
  Need(utils->CreateDefaultIncludeHandler(&includes), "dxc includes");
  const std::wstring path = std::wstring(repository.begin(), repository.end()) + L"\\src\\games\\twattila\\dlaa_helper\\rt_lights.cs_6_5.hlsl";
  ComPtr<IDxcBlobEncoding> source;
  Need(utils->LoadFile(path.c_str(), nullptr, &source), "rt_lights.cs_6_5.hlsl");
  std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3"};
  for (const LPCWSTR define : request.defines) arguments.insert(arguments.end(), {L"-D", define});
  const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
  ComPtr<IDxcResult> result;
  Need(compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result)), "compile");
  HRESULT status = E_FAIL;
  result->GetStatus(&status);
  if (FAILED(status)) {
    ComPtr<IDxcBlobUtf8> errors;
    result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
    std::printf("%s\n", errors ? errors->GetStringPointer() : "");
  }
  Need(status, "compile");
  ComPtr<IDxcBlob> object;
  ComPtr<IDxcBlob> reflection_blob;
  Need(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr), "object");
  Need(result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection_blob), nullptr), "reflection");
  const DxcBuffer reflection_buffer = {.Ptr = reflection_blob->GetBufferPointer(), .Size = reflection_blob->GetBufferSize()};
  ComPtr<ID3D12ShaderReflection> reflection;
  Need(utils->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&reflection)), "reflection");

  ComPtr<ID3D12Device5> device;
  Need(D3D12CreateDevice(tw_test::Adapter().Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device)), "device");
  D3D12_FEATURE_DATA_D3D12_OPTIONS5 options = {};
  device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options));
  Need(options.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1 ? S_OK : E_FAIL, "inline ray tracing");
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList4> list;
  ComPtr<ID3D12Fence> fence;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  Need(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)), "queue");
  Need(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "allocator");
  Need(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
  Need(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
  uint64_t fence_value = 0;
  const auto execute = [&] {
    Need(list->Close(), "list");
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    Need(queue->Signal(fence.Get(), ++fence_value), "signal");
    Need(fence->SetEventOnCompletion(fence_value, nullptr), "wait");
    Need(device->GetDeviceRemovedReason(), "the device");
    Need(allocator->Reset(), "allocator");
    Need(list->Reset(allocator.Get(), nullptr), "list");
  };
  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>(size, 256), .Height = 1, .DepthOrArraySize = 1,
                                      .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> made;
    Need(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made)), "buffer");
    return made;
  };
  const auto upload = [&](const void* data, size_t size) {
    const auto made = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    void* mapped = nullptr;
    Need(made->Map(0, nullptr, &mapped), "map");
    std::memcpy(mapped, data, size);
    made->Unmap(0, nullptr);
    return made;
  };
  // Simultaneous access: each state by promotion.
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .Format = format, .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> made;
    Need(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&made)), "texture");
    return made;
  };
  std::vector<ComPtr<ID3D12Resource>> staging;  // kept until their copies ran
  const auto fill = [&](ID3D12Resource* target, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    std::vector<uint8_t> rows(total);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(rows.data() + (size_t{y} * footprint.Footprint.RowPitch), static_cast<const uint8_t*>(data) + (y * desc.Width * texel_size), desc.Width * texel_size);
    }
    staging.push_back(upload(rows.data(), rows.size()));
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
  };

  // The scene: one opaque mesh, instance mask 1 (rt_d3d12.hpp's solids).
  const auto vertices = upload(request.triangles.data(), request.triangles.size() * 12);
  const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
      .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
      .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
      .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = static_cast<UINT>(request.triangles.size()),
                    .VertexBuffer = {.StartAddress = vertices->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
  std::vector<ComPtr<ID3D12Resource>> kept;
  const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    const auto structure = buffer(sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                                  D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    kept.push_back(buffer(sizes.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {.DestAccelerationStructureData = structure->GetGPUVirtualAddress(), .Inputs = inputs,
                                                                     .ScratchAccelerationStructureData = kept.back()->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    const D3D12_RESOURCE_BARRIER built = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = structure.Get()}};
    list->ResourceBarrier(1, &built);
    return structure;
  };
  const auto bottom = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
  D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = 0x01, .AccelerationStructure = bottom->GetGPUVirtualAddress()};
  instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
  const auto instances = upload(&instance, sizeof(instance));
  const auto top = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                          .InstanceDescs = instances->GetGPUVirtualAddress()});

  const auto positions = texture(request.width, request.height, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const auto sun = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const auto mask = texture(request.mask_width, request.mask_height, DXGI_FORMAT_R32_UINT);
  const auto history = texture(request.mask_width, request.mask_height, DXGI_FORMAT_R32_UINT);
  std::array<std::array<float, 4>, 16> sun_texels = {};
  sun_texels[1] = {request.camera[0], request.camera[1], request.camera[2], 1.f};
  sun_texels[2][3] = request.hdr_state;
  const std::vector<uint32_t> untouched(size_t{request.mask_width} * request.mask_height, 0x5A5A5A5Au);
  fill(positions.Get(), request.positions.data(), 16);
  fill(sun.Get(), sun_texels.data(), 16);
  fill(mask.Get(), untouched.data(), 4);
  fill(history.Get(), untouched.data(), 4);
  execute();

  // The pass: a table of all it binds.
  D3D12_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
  std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
  std::vector<D3D12_SHADER_INPUT_BIND_DESC> binds;
  UINT descriptors = 0;
  for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
    D3D12_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    if (bind.Type == D3D_SIT_SAMPLER) {
      samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                          .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .MaxLOD = D3D12_FLOAT32_MAX, .ShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space});
      continue;
    }
    const bool writes = bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS;
    const UINT count = std::max(bind.BindCount, 1u);
    ranges.push_back({.RangeType = (bind.Type == D3D_SIT_CBUFFER) ? D3D12_DESCRIPTOR_RANGE_TYPE_CBV : (writes ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV : D3D12_DESCRIPTOR_RANGE_TYPE_SRV),
                      .NumDescriptors = count, .BaseShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space, .OffsetInDescriptorsFromTableStart = descriptors});
    descriptors += count;
    binds.push_back(bind);
  }
  const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                      .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 1, .pParameters = &table, .NumStaticSamplers = static_cast<UINT>(samplers.size()), .pStaticSamplers = samplers.data()};
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3DBlob> root_errors;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12DescriptorHeap> heap;
  Need(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors), "root signature");
  Need(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)), "root signature");
  const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root.Get(), .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
  Need(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)), "pipeline");
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = descriptors, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  Need(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap)), "descriptors");

  const std::map<std::string, ID3D12Resource*> bound = {
      {"positions", positions.Get()}, {"sun", sun.Get()}, {"light_mask", mask.Get()}, {"light_history", history.Get()}};
  std::map<std::string, std::vector<uint8_t>> constants;
  const auto set = [&](const char* cbuffer, const char* name, const void* value, size_t size) {
    ID3D12ShaderReflectionConstantBuffer* described = reflection->GetConstantBufferByName(cbuffer);
    D3D12_SHADER_BUFFER_DESC buffer_desc = {};
    D3D12_SHADER_VARIABLE_DESC variable = {};
    Need(described->GetDesc(&buffer_desc), cbuffer);
    Need(described->GetVariableByName(name)->GetDesc(&variable), name);
    constants[cbuffer].resize((buffer_desc.Size + 255u) & ~255u);
    std::memcpy(constants[cbuffer].data() + variable.StartOffset, value, std::min<size_t>(size, variable.Size));
  };
  const auto set_uint = [&](const char* cbuffer, const char* name, uint32_t value) { set(cbuffer, name, &value, 4); };
  set_uint("Settings", "width", request.width);
  set_uint("Settings", "height", request.height);
  set_uint("Settings", "shadow_rays", 1);
  set_uint("Settings", "light_tile_row", request.tile_row);
  const std::vector<uint8_t> all_new(128, 0xFF);
  set("Lights", "lights", request.lights.data(), request.lights.size() * 16);
  set("Lights", "light_previous", all_new.data(), all_new.size());
  set_uint("Lights", "light_count", static_cast<uint32_t>(request.lights.size()));

  set("Paths", "view_projection", request.view_projection.data(), sizeof(request.view_projection));
  if (request.lights_in_bounce != 0) {
    set_uint("Paths", "lights_in_bounce", request.lights_in_bounce);
  }

  size_t matched = 0;
  D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
  for (const D3D12_SHADER_INPUT_BIND_DESC& bind : binds) {
    const auto found = bound.find(bind.Name);
    ID3D12Resource* resource = (found != bound.end()) ? found->second : nullptr;
    matched += (resource != nullptr) ? 1 : 0;
    const UINT components = ((bind.uFlags & D3D_SIF_TEXTURE_COMPONENTS) >> 2) + 1;
    DXGI_FORMAT format = (components == 1) ? DXGI_FORMAT_R32_FLOAT : ((components == 2) ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT);
    if (bind.ReturnType == D3D_RETURN_TYPE_UINT) format = (components == 1) ? DXGI_FORMAT_R32_UINT : ((components == 2) ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32G32B32A32_UINT);
    if (bind.ReturnType == D3D_RETURN_TYPE_UNORM) format = DXGI_FORMAT_R8_UNORM;
    if (resource != nullptr) format = resource->GetDesc().Format;
    for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element) {
      if (bind.Type == D3D_SIT_CBUFFER) {
        D3D12_SHADER_BUFFER_DESC buffer_desc = {};
        reflection->GetConstantBufferByName(bind.Name)->GetDesc(&buffer_desc);
        auto& bytes = constants[bind.Name];
        bytes.resize((buffer_desc.Size + 255u) & ~255u);
        kept.push_back(upload(bytes.data(), bytes.size()));
        const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = kept.back()->GetGPUVirtualAddress(), .SizeInBytes = static_cast<UINT>(bytes.size())};
        device->CreateConstantBufferView(&view, handle);
      } else if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
        const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
                                                      .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                      .RaytracingAccelerationStructure = {.Location = top->GetGPUVirtualAddress()}};
        device->CreateShaderResourceView(nullptr, &view, handle);
      } else if (bind.Type == D3D_SIT_UAV_RWTYPED) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
        if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
          view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
          view.Buffer = {.NumElements = 1};
        }
        device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
      } else {
        D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                .Texture2D = {.MipLevels = 1}};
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
      handle.ptr += device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
  }
  Need(matched == bound.size() ? S_OK : E_FAIL, "its bindings' names");
  ID3D12DescriptorHeap* heaps[] = {heap.Get()};
  list->SetDescriptorHeaps(1, heaps);
  list->SetComputeRootSignature(root.Get());
  list->SetPipelineState(pipeline.Get());
  list->SetComputeRootDescriptorTable(0, heap->GetGPUDescriptorHandleForHeapStart());
  list->Dispatch((request.width + 7) / 8, (request.height + 7) / 8, 1);
  execute();

  const auto read = [&](ID3D12Resource* source) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    const auto readback = buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    execute();
    std::vector<uint32_t> texels(size_t{request.mask_width} * request.mask_height);
    void* mapped = nullptr;
    Need(readback->Map(0, nullptr, &mapped), "map");
    for (uint32_t y = 0; y < request.mask_height; ++y) {
      std::memcpy(texels.data() + (size_t{y} * request.mask_width), static_cast<const uint8_t*>(mapped) + (size_t{y} * footprint.Footprint.RowPitch), size_t{request.mask_width} * 4);
    }
    readback->Unmap(0, nullptr);
    return texels;
  };
  if (kept_words != nullptr) {
    *kept_words = read(history.Get());
  }
  return read(mask.Get());
}

}  // namespace helper_rays
