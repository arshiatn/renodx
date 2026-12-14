// The helper's rays on surfaces nothing stands over and on the sky (reference suite step 0, review I5 and I4; DEBUG44 (d)),
// on the GPU: its own shaders (dlaa_helper/rt_path.cs_6_5.hlsl and rt_fog.cs_6_5.hlsl compiled as build.ps1 compiles them)
// over planes in a scene of their own.
// 1. Specular occlusion (ReflectPixel, -D REFLECT, Specular Occlusion without reflections: every roughness) on an open
//    ground plane, per roughness and view (n.v), with both lobes (ReflectAlpha; PATH_SQUARED_LOBE). Today: the share of
//    the lobe's samples above the horizon, P(n.l > 0) under GGX visible normals (expected from Heitz 2018's sampler, as
//    pbrt-v4's TrowbridgeReitzDistribution::Sample_wm, on a 2048 x 2048 grid, and checked by a quadrature over the GGX
//    distribution itself). Exact: 1.
// 2. Under a roof (a plane 1 m above the ground): Specular Occlusion 0 where it is traced (roughness > 0.75; CONTROL: the
//    rays meet what stands over them), and the reflections' share of samples that met a surface (roughness <= 0.75),
//    today P(n.l > 0), exact 1 (the game's sky fills the rest under the roof).
// 3. Path-Traced Ambient's sky (PathTraceTexel, Path-Traced Ambient with the kept cube) on open surfaces of 30 normals: the
//    bounce over OpenSky(n), under the harness's cube (quality_mode.hpp), a uniform cube (CONTROL: 1 either way),
//    HARNESS_SKY's coloured cube and one brighter on +x (a sun side). Today: E_cos[cube] / Q16[cube], the cosine mean over
//    SkyCalibration's 16 fixed directions; E_cos in closed form ((1 + n_a^2) / 8 +- n_a / 4 of each face, checked by a
//    stratified integral). Exact: 1.
// 4. The fog's sky texels (dlaa_helper/rt_fog.cs_6_5.hlsl with FOG_LIGHTS): the same view all sky, then all a wall 1000 m
//    away (past FOG_RANGE), a roof shading part of each march from the sun and two lights. Today: a sky texel sun 1, no
//    glow. Exact: the wall's values (the same march), within the storage's rounding, for every glow arm (X, M, PX, REF)
//    by d_r970_glow_1214e 6.6 (a)'s flip rule and rules T, R and P, read through the FOG_GLOW_TESTS hook.
// 5. Wave 3's fixes (the same in either mode: fixed values hold, each control fails them): ReuseTexel's Jacobian behind
//    a thin card (X06) and its target past FirstRange (X02); StoredHalf's f16 stores (X11, f16_store.cs_6_5.hlsl);
//    rt_trace.cs_6_5.hlsl's sun ray through cloth at its 1e4 m limit (X12).
// 6. The glow's shader unit (d_r970_glow_1214e 6.6 (c) (i)-(viii) and d_r970_rrg4r_fix_1214's (ix); exact only): every glow
//    arm's mean against a CPU quadrature over texel sets in part 4's view (frames doubled to a 0.1 % standard error), the
//    hook's records ((iii), (v), (vi)), PX's own rules, a NaN light, and the mean rule's self-test.
//    RENODX_TW_GLOW_UNIT_FRAMES=n: n frames a mean case (a WARP smoke run, never a pass); RENODX_TW_GLOW_CASES=iii,v,...:
//    those cases only (self, i, ii, iii, iv, v, vi, viii, ix; mutant runs, never a pass). RENODX_TW_GLOW_ARMS=X,M,PX,REF:
//    those arms only in parts 4 and 6 (never a pass).
// Parts 1-3 and 5: |measured - expected| within 4 standard errors (texel-frames independent) + the storage's rounding.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> [exact | now] [parts: digits, default 123456]
// exact (default; the helper since its fixes): the exact values must hold, and today's must fail somewhere (CONTROL).
// now: the old helper's values must hold, and the exact ones must fail somewhere in each part (CONTROL: the bias seen).
#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <numeric>
#include <string>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr double PI = 3.14159265358979323846;
// The game's 4K view (R-631): every part's texels. Parts 1-3 split it into a patch a cell (its outer ring left out of the
// sums, rows or columns past the last cell left empty); a patch spans PATCH metres either way whatever its pixels (32
// pixels 1 mm apart before 4K), so the surfaces and the expectations stay those of the 32 x 32 patches.
constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr double PATCH = 0.032;
constexpr uint32_t SO_SAMPLES = 8;    // path_samples of the specular occlusion's runs
constexpr uint32_t SO_FRAMES = 16;
constexpr uint32_t SKY_SAMPLES = 8;   // path_samples of the sky's runs
constexpr uint32_t SKY_FRAMES = 8;
constexpr float CAMERA_HEIGHT = 10.f;  // over the ground (part 1 and 2)

// The helper's GGX width of a roughness (rt_path.hlsli ReflectAlpha), for both lobes.
double ReflectAlpha(double roughness, bool squared) {
  if (squared) return std::max(roughness * roughness, 0.0064);
  const double gloss = 1.0 - roughness;
  return 0.0064 / std::max(gloss * gloss, 0.0625);
}

struct Vec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

Vec3 Normalize(const Vec3& v) {
  const double length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  return {v.x / length, v.y / length, v.z / length};
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

double Dot(const Vec3& a, const Vec3& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

// A cube's six faces (+x, -x, +y, -y, +z, -z) of one channel by a direction (rt_path.hlsli AmbientCube).
double CubeAt(const std::array<double, 6>& faces, const Vec3& d) {
  return d.x * d.x * faces[(d.x < 0.0) ? 1 : 0] + d.y * d.y * faces[(d.y < 0.0) ? 3 : 2] + d.z * d.z * faces[(d.z < 0.0) ? 5 : 4];
}

struct Stats {
  double sum = 0.0;
  double squares = 0.0;
  double count = 0.0;
  double Mean() const { return sum / count; }
  // The mean's standard error over independent texel-frames.
  double Error() const { return std::sqrt(std::max(squares / count - Mean() * Mean(), 0.0) / std::max(count - 1.0, 1.0)); }
  void Add(double value) {
    sum += value;
    squares += value * value;
    count += 1.0;
  }
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <dxc folder> [exact | now] [parts]\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
  const bool expect_exact = argc <= 3 || std::string(argv[3]) != "now";
  // [parts]: the parts to run (digits; default all), e.g. 4 for the fog alone.
  const std::string parts = (argc > 4) ? argv[4] : "123456";
  const auto run_part = [&](char part) { return parts.find(part) != std::string::npos; };
  int failures = 0;
#define CHECK(x)                                                \
  do {                                                          \
    if (!(x)) {                                                 \
      std::printf("FAIL line %d: %s\n", __LINE__, #x);          \
      return 1;                                                 \
    }                                                           \
  } while (false)

  // The compiler: dxil.dll first, so dxcompiler.dll signs with the copy beside it.
  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))));
  ComPtr<IDxcIncludeHandler> includes;
  CHECK(SUCCEEDED(utils->CreateDefaultIncludeHandler(&includes)));

  // The GPU with inline ray tracing. A null adapter fails here: D3D12CreateDevice(nullptr) would take the default one.
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device5> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device))));
  D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
  CHECK(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5))));
  CHECK(options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1);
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
  // The list recorded so far run to its end, then a new one open.
  const auto execute = [&]() {
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    return device->GetDeviceRemovedReason() == S_OK;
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
  // Textures share every state by promotion (simultaneous access): each list uses one write state of a texture at most.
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
  std::vector<ComPtr<ID3D12Resource>> staging;  // upload buffers kept until their copies ran
  const auto fill = [&](ID3D12Resource* target, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    std::vector<uint8_t> rows(total);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(rows.data() + y * footprint.Footprint.RowPitch, static_cast<const uint8_t*>(data) + y * desc.Width * texel_size, desc.Width * texel_size);
    }
    staging.push_back(upload(rows.data(), rows.size()));
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
  };
  // A texture's texels (texel_size bytes each, rows packed), after the work recorded so far.
  const auto read = [&](ID3D12Resource* source, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    ComPtr<ID3D12Resource> readback = buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::vector<uint8_t> texels(static_cast<size_t>(desc.Width) * desc.Height * texel_size);
    if (!execute()) return texels;
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(texels.data() + y * desc.Width * texel_size, static_cast<const uint8_t*>(mapped) + y * footprint.Footprint.RowPitch,
                  desc.Width * texel_size);
    }
    readback->Unmap(0, nullptr);
    return texels;
  };

  // A scene of opaque triangles (solids' instance mask 1, as rt_d3d12.hpp's): its BLAS and TLAS.
  struct Scene {
    ComPtr<ID3D12Resource> vertices;
    ComPtr<ID3D12Resource> blas;
    ComPtr<ID3D12Resource> instances;
    ComPtr<ID3D12Resource> tlas;
    ComPtr<ID3D12Resource> scratch;
  };
  const auto build_scene = [&](const std::vector<std::array<float, 3>>& triangle_vertices) {
    Scene scene;
    scene.vertices = upload(triangle_vertices.data(), triangle_vertices.size() * 12);
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                      .VertexCount = static_cast<UINT>(triangle_vertices.size()),
                      .VertexBuffer = {.StartAddress = scene.vertices->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS bottom = {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                                                                   .NumDescs = 1,
                                                                   .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                                                   .pGeometryDescs = &geometry};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bottom_sizes = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&bottom, &bottom_sizes);
    scene.blas = buffer(bottom_sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceID = 0, .InstanceMask = 0x01, .AccelerationStructure = scene.blas->GetGPUVirtualAddress()};
    instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
    scene.instances = upload(&instance, sizeof(instance));
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS top = {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                                                                .NumDescs = 1,
                                                                .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                                                .InstanceDescs = scene.instances->GetGPUVirtualAddress()};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO top_sizes = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&top, &top_sizes);
    scene.tlas = buffer(top_sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    scene.scratch = buffer(std::max(bottom_sizes.ScratchDataSizeInBytes, top_sizes.ScratchDataSizeInBytes), D3D12_HEAP_TYPE_DEFAULT,
                           D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bottom_build = {.DestAccelerationStructureData = scene.blas->GetGPUVirtualAddress(),
                                                                             .Inputs = bottom,
                                                                             .ScratchAccelerationStructureData = scene.scratch->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&bottom_build, 0, nullptr);
    const D3D12_RESOURCE_BARRIER built = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = scene.blas.Get()}};
    list->ResourceBarrier(1, &built);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC top_build = {.DestAccelerationStructureData = scene.tlas->GetGPUVirtualAddress(),
                                                                          .Inputs = top,
                                                                          .ScratchAccelerationStructureData = scene.scratch->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&top_build, 0, nullptr);
    execute();
    return scene;
  };
  // Two triangles of the quad around `centre` spanned by +-`u` and +-`v`.
  const auto quad = [](std::vector<std::array<float, 3>>* triangle_vertices, const Vec3& centre, const Vec3& u, const Vec3& v) {
    const auto corner = [&](double a, double b) {
      return std::array<float, 3>{static_cast<float>(centre.x + a * u.x + b * v.x), static_cast<float>(centre.y + a * u.y + b * v.y),
                                  static_cast<float>(centre.z + a * u.z + b * v.z)};
    };
    triangle_vertices->insert(triangle_vertices->end(), {corner(-1, -1), corner(1, -1), corner(1, 1), corner(-1, -1), corner(1, 1), corner(-1, 1)});
  };

  // A pass of the helper's: its shader `file` (dlaa_helper's) with `defines`, its bindings from its reflection; the named
  // ones bound to the given resources, the others null.
  struct Pass {
    ComPtr<ID3D12ShaderReflection> reflection;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12DescriptorHeap> heap;
    std::map<std::string, ComPtr<ID3D12Resource>> constants;  // by cbuffer name, persistently mapped upload buffers
    std::map<std::string, uint8_t*> mapped;
  };
  const auto make_pass = [&](const wchar_t* file, const std::vector<std::wstring>& defines, Pass* pass) {
    const std::wstring path = std::wstring(repository.begin(), repository.end()) + L"\\src\\games\\twattila\\dlaa_helper\\" + file;
    ComPtr<IDxcBlobEncoding> source;
    if (FAILED(utils->LoadFile(path.c_str(), nullptr, &source))) return false;
    std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3"};
    for (const std::wstring& define : defines) arguments.insert(arguments.end(), {L"-D", define.c_str()});
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result));
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("compile failed: %s\n", (errors != nullptr) ? errors->GetStringPointer() : "");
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
      if (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
        type = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
      }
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
  // The views: `bound` by name (a texture, or for an acceleration structure its TLAS), the rest null of their kind; the
  // cbuffers as zeros (set with set_constant). A `bound` name the shader does not have ends the test.
  const auto bind_pass = [&](Pass* pass, const std::map<std::string, ID3D12Resource*>& bound) {
    size_t matched = 0;
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) continue;
      const auto found = bound.find(bind.Name);
      ID3D12Resource* resource = (found != bound.end()) ? found->second : nullptr;
      if (found != bound.end()) ++matched;
      const UINT components = ((bind.uFlags & D3D_SIF_TEXTURE_COMPONENTS) >> 2) + 1;
      DXGI_FORMAT format = DXGI_FORMAT_R32G32B32A32_FLOAT;
      if (bind.ReturnType == D3D_RETURN_TYPE_UINT) {
        format = (components == 1) ? DXGI_FORMAT_R32_UINT : ((components == 2) ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32G32B32A32_UINT);
      } else if (bind.ReturnType == D3D_RETURN_TYPE_UNORM) {
        format = DXGI_FORMAT_R8_UNORM;
      } else if (components == 1) {
        format = DXGI_FORMAT_R32_FLOAT;
      } else if (components == 2) {
        format = DXGI_FORMAT_R32G32_FLOAT;
      }
      if (resource != nullptr && resource->GetDesc().Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) format = resource->GetDesc().Format;
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element) {
        if (bind.Type == D3D_SIT_CBUFFER) {
          ID3D12ShaderReflectionConstantBuffer* cbuffer = pass->reflection->GetConstantBufferByName(bind.Name);
          D3D12_SHADER_BUFFER_DESC cbuffer_desc = {};
          cbuffer->GetDesc(&cbuffer_desc);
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
                                                        .RaytracingAccelerationStructure = {.Location = bound.at("scene")->GetGPUVirtualAddress()}};
          device->CreateShaderResourceView(nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWSTRUCTURED) {
          // NumSamples holds a structured buffer's stride.
          const UINT elements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / bind.NumSamples) : 1u;
          const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_UNKNOWN,
                                                         .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                         .Buffer = {.NumElements = elements, .StructureByteStride = bind.NumSamples}};
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWTYPED) {
          D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
          if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
            view.Buffer.NumElements = 1;
          }
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else {
          D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
          if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = 1};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray = {.MipLevels = 1, .ArraySize = 1};
          }
          device->CreateShaderResourceView(resource, &view, handle);
        }
        handle.ptr += step;
      }
    }
    if (matched != bound.size()) {
      std::printf("FAIL: %zu of %zu bound names in the pass:", matched, bound.size());
      for (const auto& [name, resource] : bound) {
        D3D12_SHADER_INPUT_BIND_DESC bind = {};
        if (FAILED(pass->reflection->GetResourceBindingDescByName(name.c_str(), &bind))) {
          std::printf(" %s", name.c_str());
        }
      }
      std::printf(" missing\n");
      std::exit(1);
    }
  };
  // A cbuffer variable by name (its bytes); a name the shader does not have ends the test.
  const auto set_constant = [](Pass* pass, const char* cbuffer, const char* name, const void* value, size_t size) {
    D3D12_SHADER_VARIABLE_DESC variable = {};
    if (FAILED(pass->reflection->GetConstantBufferByName(cbuffer)->GetVariableByName(name)->GetDesc(&variable)) || pass->mapped[cbuffer] == nullptr) {
      std::printf("FAIL: no %s.%s in the pass\n", cbuffer, name);
      std::exit(1);
    }
    std::memcpy(pass->mapped[cbuffer] + variable.StartOffset, value, std::min<size_t>(size, variable.Size));
  };
  const auto set_uint = [&](Pass* pass, const char* cbuffer, const char* name, uint32_t value) { set_constant(pass, cbuffer, name, &value, 4); };
  const auto set_float = [&](Pass* pass, const char* cbuffer, const char* name, float value) { set_constant(pass, cbuffer, name, &value, 4); };
  const auto dispatch = [&](Pass* pass, uint32_t width, uint32_t height) {
    ID3D12DescriptorHeap* heaps[] = {pass->heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(pass->root.Get());
    list->SetPipelineState(pass->pipeline.Get());
    list->SetComputeRootDescriptorTable(0, pass->heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    return execute();
  };
  const auto half_at = [](const std::vector<uint8_t>& texels, size_t index) {
    uint16_t value;
    std::memcpy(&value, texels.data() + index * 2, 2);
    return static_cast<double>(DirectX::PackedVector::XMConvertHalfToFloat(value));
  };
  // A check's line: measured against today's and the exact value; `expected_now` / `exact` judged within `tolerance`.
  struct Verdict {
    bool now_holds = true;
    bool exact_holds = true;
  };
  const auto judge = [&](Verdict* verdict, const char* line, double measured, double now, double exact, double tolerance) {
    const bool now_ok = std::abs(measured - now) <= tolerance;
    const bool exact_ok = std::abs(measured - exact) <= tolerance;
    verdict->now_holds = verdict->now_holds && now_ok;
    verdict->exact_holds = verdict->exact_holds && exact_ok;
    std::printf("%s measured %.4f today %.4f exact %.4f (+-%.4f)%s%s\n", line, measured, now, exact, tolerance, now_ok ? "" : " [not today's]",
                exact_ok ? "" : " [not exact]");
  };
  // Each part: the expected set must hold everywhere, the other must fail somewhere (CONTROL).
  const auto conclude = [&](const char* part, const Verdict& verdict, bool other_must_fail) {
    const bool holds = expect_exact ? verdict.exact_holds : verdict.now_holds;
    const bool other = expect_exact ? verdict.now_holds : verdict.exact_holds;
    std::printf("%s %s: %s values hold %s; CONTROL the %s values %s\n", holds ? "PASS" : "FAIL", part, expect_exact ? "exact" : "today's",
                holds ? "everywhere" : "NOT everywhere", expect_exact ? "today's" : "exact", other ? "hold everywhere" : "fail somewhere");
    if (!holds || (other_must_fail && other)) ++failures;
  };

  // P(n.l > 0) of a GGX lobe of width `alpha` seen at n.v `view_cosine` under visible-normal sampling: Heitz 2018's
  // sampler (pbrt-v4 Sample_wm's) over a midpoint grid of (u1, u2), which it maps onto the visible normals' density.
  const auto above_horizon = [](double alpha, double view_cosine) {
    constexpr int GRID = 2048;
    const Vec3 view = {std::sqrt(1.0 - view_cosine * view_cosine), 0.0, view_cosine};
    const Vec3 stretched = Normalize({alpha * view.x, alpha * view.y, view.z});
    const double length_squared = stretched.x * stretched.x + stretched.y * stretched.y;
    const Vec3 t1 = (length_squared > 0.0) ? Vec3{-stretched.y / std::sqrt(length_squared), stretched.x / std::sqrt(length_squared), 0.0} : Vec3{1.0, 0.0, 0.0};
    const Vec3 t2 = Cross(stretched, t1);
    const double s = 0.5 * (1.0 + stretched.z);
    int64_t above = 0;
    for (int i = 0; i < GRID; ++i) {
      const double r = std::sqrt((i + 0.5) / GRID);
      for (int j = 0; j < GRID; ++j) {
        const double phi = 2.0 * PI * (j + 0.5) / GRID;
        const double p1 = r * std::cos(phi);
        const double p2 = (1.0 - s) * std::sqrt(1.0 - p1 * p1) + s * r * std::sin(phi);
        const double pz = std::sqrt(std::max(0.0, 1.0 - p1 * p1 - p2 * p2));
        const Vec3 h = Normalize({alpha * (p1 * t1.x + p2 * t2.x + pz * stretched.x), alpha * (p1 * t1.y + p2 * t2.y + pz * stretched.y),
                                  std::max(0.0, p1 * t1.z + p2 * t2.z + pz * stretched.z)});
        above += 2.0 * Dot(view, h) * h.z - view.z > 0.0;
      }
    }
    return static_cast<double>(above) / (double{GRID} * GRID);
  };
  // The same over the GGX distribution itself: tan^2(theta_h) = alpha^2 xi / (1 - xi) makes D(h) cos(theta_h) uniform in
  // (xi, phi); the visible normals' density over it G1(v) max(v.h, 0) / (v.z h.z); xi = 1 - (1 - t)^2 takes out its
  // 1 / sqrt(1 - xi) end. Returns the probability and the density's integral (1).
  const auto above_horizon_quadrature = [](double alpha, double view_cosine) {
    constexpr int GRID = 2048;
    const Vec3 view = {std::sqrt(1.0 - view_cosine * view_cosine), 0.0, view_cosine};
    const double g1 = 2.0 * view.z / (view.z + std::sqrt(alpha * alpha + (1.0 - alpha * alpha) * view.z * view.z));
    double above = 0.0;
    double total = 0.0;
    for (int i = 0; i < GRID; ++i) {
      const double t = (i + 0.5) / GRID;
      const double xi = 1.0 - (1.0 - t) * (1.0 - t);
      const double tan_theta = alpha * std::sqrt(xi / (1.0 - xi));
      const double cos_theta = 1.0 / std::sqrt(1.0 + tan_theta * tan_theta);
      const double sin_theta = tan_theta * cos_theta;
      for (int j = 0; j < GRID; ++j) {
        const double phi = 2.0 * PI * (j + 0.5) / GRID;
        const Vec3 h = {sin_theta * std::cos(phi), sin_theta * std::sin(phi), cos_theta};
        const double weight = g1 * std::max(Dot(view, h), 0.0) / (view.z * h.z) * 2.0 * (1.0 - t);
        total += weight;
        if (2.0 * Dot(view, h) * h.z - view.z > 0.0) above += weight;
      }
    }
    return std::array<double, 2>{above / (double{GRID} * GRID), total / (double{GRID} * GRID)};
  };

  // Parts 1 and 2: ReflectPixel. Columns: roughness; rows: n.v. A patch a cell, on the ground (y 0) around the camera's
  // foot at the distance that gives its n.v, each at its own azimuth.
  const std::array<double, 6> roughnesses = {0.0, 0.25, 0.5, 0.75, 0.85, 1.0};
  const std::array<double, 7> view_cosines = {0.999, 0.7, 0.5, 0.3, 0.2, 0.1, 0.05};
  if (run_part('1')) {
    const uint32_t cell_width = WIDTH / static_cast<uint32_t>(roughnesses.size());
    const uint32_t cell_height = HEIGHT / static_cast<uint32_t>(view_cosines.size());
    std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
    std::vector<std::array<float, 4>> normals(positions.size(), {0.f, 1.f, 0.f, 0.f});
    std::vector<float> roughness(positions.size());
    const Vec3 camera = {0.0, CAMERA_HEIGHT, 0.0};
    for (uint32_t row = 0; row < view_cosines.size(); ++row) {
      const double reach = CAMERA_HEIGHT * std::sqrt(1.0 / (view_cosines[row] * view_cosines[row]) - 1.0);
      for (uint32_t column = 0; column < roughnesses.size(); ++column) {
        const double azimuth = (column + 0.5) * 2.0 * PI / roughnesses.size() + row * 0.1;
        const Vec3 radial = {std::cos(azimuth), 0.0, std::sin(azimuth)};
        const Vec3 tangent = {-std::sin(azimuth), 0.0, std::cos(azimuth)};
        for (uint32_t y = 0; y < cell_height; ++y) {
          for (uint32_t x = 0; x < cell_width; ++x) {
            const double a = (x - (cell_width - 1) * 0.5) * PATCH / cell_width;
            const double b = (y - (cell_height - 1) * 0.5) * PATCH / cell_height;
            const Vec3 at = {radial.x * reach + tangent.x * a + radial.x * b, 0.0, radial.z * reach + tangent.z * a + radial.z * b};
            const size_t index = size_t{row * cell_height + y} * WIDTH + column * cell_width + x;
            const Vec3 to_camera = {camera.x - at.x, camera.y - at.y, camera.z - at.z};
            positions[index] = {static_cast<float>(at.x), 0.f, static_cast<float>(at.z), static_cast<float>(std::sqrt(Dot(to_camera, to_camera)))};
            roughness[index] = static_cast<float>(roughnesses[column]);
          }
        }
      }
    }
    std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
    sun[1] = {static_cast<float>(camera.x), static_cast<float>(camera.y), static_cast<float>(camera.z), 1.f};
    ComPtr<ID3D12Resource> positions_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> normals_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> roughness_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
    ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> meta_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);  // the helper's format
    ComPtr<ID3D12Resource> accumulated_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    fill(positions_texture.Get(), positions.data(), 16);
    fill(normals_texture.Get(), normals.data(), 16);
    fill(roughness_texture.Get(), roughness.data(), 4);
    fill(sun_texture.Get(), sun.data(), 16);
    CHECK(execute());
    // The open ground, and with a roof 1 m over it.
    std::vector<std::array<float, 3>> ground;
    quad(&ground, {0.0, 0.0, 0.0}, {5000.0, 0.0, 0.0}, {0.0, 0.0, 5000.0});
    std::vector<std::array<float, 3>> roofed = ground;
    quad(&roofed, {0.0, 1.0, 0.0}, {5000.0, 0.0, 0.0}, {0.0, 0.0, 5000.0});
    const Scene open_scene = build_scene(ground);
    const Scene roofed_scene = build_scene(roofed);

    // The expectations per lobe, roughness and view: P(n.l > 0), its two ways within 5e-4 of each other.
    std::array<std::array<std::array<double, 7>, 6>, 2> above = {};
    for (int squared = 0; squared < 2; ++squared) {
      for (size_t column = 0; column < roughnesses.size(); ++column) {
        for (size_t row = 0; row < view_cosines.size(); ++row) {
          if (roughnesses[column] < 0.05) {
            above[squared][column][row] = 1.0;  // a mirror's one ray: n.l = n.v
            continue;
          }
          const double alpha = ReflectAlpha(roughnesses[column], squared != 0);
          const double sampled = above_horizon(alpha, view_cosines[row]);
          const auto [integrated, density] = above_horizon_quadrature(alpha, view_cosines[row]);
          CHECK(std::abs(density - 1.0) < 1e-3 && std::abs(sampled - integrated) < 5e-4);
          above[squared][column][row] = sampled;
        }
      }
    }
    std::printf("expectations: Heitz 2018's sampler and the GGX quadrature agree within 5e-4 at every cell; densities 1 within 1e-3\n");

    Pass reflect;
    CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT"}, &reflect));
    constexpr uint32_t PATH_REFLECTIONS = 2u;
    constexpr uint32_t PATH_SPECULAR_OCCLUSION = 4u;
    constexpr uint32_t PATH_GUIDES = 64u;
    constexpr uint32_t PATH_SQUARED_LOBE = 536870912u;
    Verdict open_verdict;
    Verdict roof_verdict;
    for (int run = 0; run < 4; ++run) {
      const bool roof = run >= 2;
      const bool squared = (run & 1) != 0;
      bind_pass(&reflect, {{"scene", (roof ? roofed_scene : open_scene).tlas.Get()},
                           {"positions", positions_texture.Get()},
                           {"sun", sun_texture.Get()},
                           {"guide_normals", normals_texture.Get()},
                           {"guide_roughness", roughness_texture.Get()},
                           {"specular_meta", meta_texture.Get()},
                           {"specular_accumulated", accumulated_texture.Get()}});
      set_uint(&reflect, "Settings", "width", WIDTH);
      set_uint(&reflect, "Settings", "height", HEIGHT);
      set_uint(&reflect, "Paths", "path_flags", PATH_GUIDES | PATH_SPECULAR_OCCLUSION | (roof ? PATH_REFLECTIONS : 0u) | (squared ? PATH_SQUARED_LOBE : 0u));
      set_uint(&reflect, "Paths", "path_samples", SO_SAMPLES);
      set_uint(&reflect, "Paths", "path_bounces", 0);
      set_float(&reflect, "Paths", "bounce_range", 10.f);
      // The harness's 10 m open; under the roof every ray up meets it.
      set_float(&reflect, "Paths", "reflection_range", roof ? 1.0e4f : 10.f);
      std::array<std::array<Stats, 7>, 6> cells = {};
      for (uint32_t frame = 1; frame <= SO_FRAMES; ++frame) {
        set_uint(&reflect, "Settings", "frame", frame);
        CHECK(dispatch(&reflect, WIDTH, HEIGHT));
        const std::vector<uint8_t> meta = read(meta_texture.Get(), 4);
        const std::vector<uint8_t> accumulated = read(accumulated_texture.Get(), 8);
        for (uint32_t y = 0; y < HEIGHT; ++y) {
          for (uint32_t x = 0; x < WIDTH; ++x) {
            if (x % cell_width == 0 || x % cell_width == cell_width - 1 || y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
            if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
            const size_t index = size_t{y} * WIDTH + x;
            const size_t column = x / cell_width;
            // Traced (roughness <= 0.75 with reflections): the share that met a surface; else the open share.
            const bool traced = roof && roughnesses[column] <= 0.75;
            cells[column][y / cell_height].Add(traced ? half_at(accumulated, index * 4 + 3) : half_at(meta, index * 2));
          }
        }
      }
      for (size_t column = 0; column < roughnesses.size(); ++column) {
        for (size_t row = 0; row < view_cosines.size(); ++row) {
          const bool traced = roof && roughnesses[column] <= 0.75;
          const double p = above[squared ? 1 : 0][column][row];
          char line[160];
          std::snprintf(line, sizeof(line), "%s %s lobe r %.2f n.v %.3f alpha %.4f %s:", roof ? "roof" : "open", squared ? "squared" : "default",
                        roughnesses[column], view_cosines[row], (roughnesses[column] < 0.05) ? 0.0 : ReflectAlpha(roughnesses[column], squared),
                        traced ? "share met" : "specular occlusion");
          const double tolerance = 4.0 * cells[column][row].Error() + 1e-3;
          if (!roof) {
            judge(&open_verdict, line, cells[column][row].Mean(), p, 1.0, tolerance);
          } else if (traced) {
            judge(&roof_verdict, line, cells[column][row].Mean(), p, 1.0, tolerance);
          } else {
            // CONTROL: under the roof nothing is open, today and exact.
            Verdict control;
            judge(&control, line, cells[column][row].Mean(), 0.0, 0.0, tolerance);
            if (!control.now_holds) ++failures;
          }
        }
      }
    }
    conclude("1 specular occlusion on the open ground", open_verdict, true);
    conclude("2 the reflections' share under a roof", roof_verdict, true);
  }

  // Part 3: PathTraceTexel's sky on open surfaces. A patch a normal, 100 m from the camera against its normal, on its own
  // quad (2 m), the patches apart beyond the 10 m the paths look.
  if (run_part('3')) {
    std::vector<Vec3> surface_normals = {{1.0, 0.0, 0.0}, {-1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, {0.0, 1.0, 0.0}, {0.0, -1.0, 0.0}};
    for (const double tilt : {15.0, 30.0, 45.0, 60.0, 75.0}) {
      for (const double azimuth : {0.0, 30.0, 45.0, 60.0, 90.0}) {
        const double t = tilt * PI / 180.0;
        const double a = azimuth * PI / 180.0;
        surface_normals.push_back({std::sin(t) * std::cos(a), std::cos(t), std::sin(t) * std::sin(a)});
      }
    }
    constexpr uint32_t COLUMNS = 8;
    const uint32_t rows = (static_cast<uint32_t>(surface_normals.size()) + COLUMNS - 1) / COLUMNS;
    const uint32_t cell_width = WIDTH / COLUMNS;
    const uint32_t cell_height = HEIGHT / rows;
    std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT, {0.f, 0.f, 0.f, 0.f});
    std::vector<std::array<float, 4>> normals(positions.size(), {0.f, 0.f, 0.f, 0.f});
    std::vector<std::array<float, 3>> quads;
    std::vector<Vec3> shown_normals;  // the guide normals as the shader normalizes them (float)
    for (size_t patch = 0; patch < surface_normals.size(); ++patch) {
      const Vec3 n = surface_normals[patch];
      const Vec3 u = Normalize(Cross((std::abs(n.y) < 0.9) ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0}, n));
      const Vec3 v = Cross(n, u);
      const Vec3 centre = {-100.0 * n.x, -100.0 * n.y, -100.0 * n.z};
      quad(&quads, centre, {u.x, u.y, u.z}, {v.x, v.y, v.z});
      const std::array<float, 4> normal = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z), 0.f};
      const float length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
      shown_normals.push_back({normal[0] / length, normal[1] / length, normal[2] / length});
      for (uint32_t y = 0; y < cell_height; ++y) {
        for (uint32_t x = 0; x < cell_width; ++x) {
          const double s = (x - (cell_width - 1) * 0.5) * PATCH / cell_width;
          const double r = (y - (cell_height - 1) * 0.5) * PATCH / cell_height;
          const Vec3 at = {centre.x + u.x * s + v.x * r, centre.y + u.y * s + v.y * r, centre.z + u.z * s + v.z * r};
          const size_t index = size_t{(patch / COLUMNS) * cell_height + y} * WIDTH + (patch % COLUMNS) * cell_width + x;
          positions[index] = {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z), static_cast<float>(std::sqrt(Dot(at, at)))};
          normals[index] = normal;
        }
      }
    }
    ComPtr<ID3D12Resource> positions_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> normals_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    // the helper's format
    ComPtr<ID3D12Resource> bounce_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    fill(positions_texture.Get(), positions.data(), 16);
    fill(normals_texture.Get(), normals.data(), 16);
    CHECK(execute());
    const Scene scene = build_scene(quads);
    Pass paths;
    CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {}, &paths));
    bind_pass(&paths, {{"scene", scene.tlas.Get()},
                       {"positions", positions_texture.Get()},
                       {"sun", sun_texture.Get()},
                       {"guide_normals", normals_texture.Get()},
                       {"bounce", bounce_texture.Get()}});
    constexpr uint32_t PATH_GUIDES = 64u;
    constexpr uint32_t PATH_AMBIENT = 262144u;
    constexpr uint32_t PATH_KEEP_CUBE = 1073741824u;
    set_uint(&paths, "Settings", "width", WIDTH);
    set_uint(&paths, "Settings", "height", HEIGHT);
    set_uint(&paths, "Paths", "bounce_width", WIDTH);
    set_uint(&paths, "Paths", "bounce_height", HEIGHT);
    set_uint(&paths, "Paths", "bounce_scale", 1);
    set_uint(&paths, "Paths", "path_flags", PATH_GUIDES | PATH_AMBIENT | PATH_KEEP_CUBE);
    set_uint(&paths, "Paths", "path_samples", SKY_SAMPLES);
    set_uint(&paths, "Paths", "path_bounces", 1);
    set_float(&paths, "Paths", "bounce_range", 10.f);
    set_float(&paths, "Paths", "sky_range", 10.f);

    // The cubes (+x, -x, +y, -y, +z, -z) a channel each, and their scale; Attila's y x 4 stretch on (texel 6's w 1).
    struct Cube {
      const char* name;
      std::array<std::array<double, 6>, 3> faces;
      double scale;
      bool control;  // every face the same: no quadrature error
    };
    const std::array<Cube, 4> cubes = {{
        {"harness (quality_mode.hpp)", {{{6, 6, 10, 2, 6, 6}, {6, 6, 10, 2, 6, 6}, {6, 6, 10, 2, 6, 6}}}, 1.44, false},
        {"uniform (CONTROL)", {{{6, 6, 6, 6, 6, 6}, {6, 6, 6, 6, 6, 6}, {6, 6, 6, 6, 6, 6}}}, 1.44, true},
        {"HARNESS_SKY", {{{0.5, 0.5, 0.4, 0.3, 0.5, 0.5}, {0.6, 0.6, 0.6, 0.25, 0.6, 0.6}, {0.8, 0.8, 1.2, 0.2, 0.8, 0.8}}}, 1.0, false},
        {"sun side (+x 8, -x 4)", {{{8, 4, 10, 2, 6, 6}, {8, 4, 10, 2, 6, 6}, {8, 4, 10, 2, 6, 6}}}, 1.44, false},
    }};
    Verdict sky_verdict;
    for (const Cube& cube : cubes) {
      std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
      sun[1] = {0.f, 0.f, 0.f, 1.f};  // the camera
      for (int face = 0; face < 6; ++face) {
        sun[3 + face] = {static_cast<float>(cube.faces[0][face]), static_cast<float>(cube.faces[1][face]), static_cast<float>(cube.faces[2][face]), 1.f};
      }
      sun[4][3] = static_cast<float>(cube.scale);
      fill(sun_texture.Get(), sun.data(), 16);
      CHECK(execute());
      std::vector<std::array<Stats, 3>> measured(surface_normals.size());
      for (uint32_t frame = 1; frame <= SKY_FRAMES; ++frame) {
        set_uint(&paths, "Settings", "frame", frame);
        CHECK(dispatch(&paths, WIDTH, HEIGHT));
        const std::vector<uint8_t> bounce = read(bounce_texture.Get(), 8);
        for (size_t patch = 0; patch < surface_normals.size(); ++patch) {
          for (uint32_t y = 1; y + 1 < cell_height; ++y) {
            for (uint32_t x = 1; x + 1 < cell_width; ++x) {
              const size_t index =
                  size_t{(patch / COLUMNS) * cell_height + y} * WIDTH + (patch % COLUMNS) * cell_width + x;
              for (int channel = 0; channel < 3; ++channel) measured[patch][channel].Add(half_at(bounce, index * 4 + channel));
            }
          }
        }
      }
      for (size_t patch = 0; patch < surface_normals.size(); ++patch) {
        const Vec3 n = shown_normals[patch];
        // SkyCalibration's 16 directions (rt_scene.hlsli CosineDirection, in float as the shader).
        const std::array<float, 3> nf = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)};
        const std::array<float, 3> helper = (std::abs(nf[1]) < 0.999f) ? std::array<float, 3>{0.f, 1.f, 0.f} : std::array<float, 3>{1.f, 0.f, 0.f};
        std::array<float, 3> tangent = {helper[1] * nf[2] - helper[2] * nf[1], helper[2] * nf[0] - helper[0] * nf[2], helper[0] * nf[1] - helper[1] * nf[0]};
        const float tangent_length = std::sqrt(tangent[0] * tangent[0] + tangent[1] * tangent[1] + tangent[2] * tangent[2]);
        for (float& component : tangent) component /= tangent_length;
        const std::array<float, 3> bitangent = {nf[1] * tangent[2] - nf[2] * tangent[1], nf[2] * tangent[0] - nf[0] * tangent[2], nf[0] * tangent[1] - nf[1] * tangent[0]};
        std::array<double, 3> quadrature = {};
        for (uint32_t ray = 0; ray < 16; ++ray) {
          const float u = (ray + 0.5f) / 16.f;
          const float v = ray * 0.618034f - std::floor(ray * 0.618034f);
          const float radius = std::sqrt(u);
          const float angle = 6.2831853f * v;
          const float up = std::sqrt(std::clamp(1.f - u, 0.f, 1.f));
          const Vec3 direction = Normalize({tangent[0] * radius * std::cos(angle) + bitangent[0] * radius * std::sin(angle) + nf[0] * up,
                                            tangent[1] * radius * std::cos(angle) + bitangent[1] * radius * std::sin(angle) + nf[1] * up,
                                            tangent[2] * radius * std::cos(angle) + bitangent[2] * radius * std::sin(angle) + nf[2] * up});
          for (int channel = 0; channel < 3; ++channel) quadrature[channel] += CubeAt(cube.faces[channel], direction) / 16.0;
        }
        const Vec3 stretched = Normalize({n.x, 4.0 * n.y, n.z});
        for (int channel = 0; channel < 3; ++channel) {
          const auto& faces = cube.faces[channel];
          // The cosine mean over the hemisphere: face a+ by (1 + n_a^2) / 8 + n_a / 4, a- by (1 + n_a^2) / 8 - n_a / 4.
          const auto share = [](double component, double sign) { return (1.0 + component * component) / 8.0 + sign * component / 4.0; };
          const double cosine_mean = faces[0] * share(n.x, 1.0) + faces[1] * share(n.x, -1.0) + faces[2] * share(n.y, 1.0) + faces[3] * share(n.y, -1.0)
                                     + faces[4] * share(n.z, 1.0) + faces[5] * share(n.z, -1.0);
          if (patch < 5 && channel == 0) {
            // The closed form against a stratified cosine integral (512 x 512).
            double integral = 0.0;
            const Vec3 helper_axis = (std::abs(n.y) < 0.9) ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0};
            const Vec3 t = Normalize(Cross(helper_axis, n));
            const Vec3 b = Cross(n, t);
            for (int i = 0; i < 512; ++i) {
              for (int j = 0; j < 512; ++j) {
                const double radius = std::sqrt((i + 0.5) / 512.0);
                const double angle = 2.0 * PI * (j + 0.5) / 512.0;
                const double up = std::sqrt(1.0 - radius * radius);
                integral += CubeAt(faces, {t.x * radius * std::cos(angle) + b.x * radius * std::sin(angle) + n.x * up,
                                           t.y * radius * std::cos(angle) + b.y * radius * std::sin(angle) + n.y * up,
                                           t.z * radius * std::cos(angle) + b.z * radius * std::sin(angle) + n.z * up});
              }
            }
            CHECK(std::abs(integral / (512.0 * 512.0) - cosine_mean) < 1e-4 * cosine_mean);
          }
          const double open_sky = CubeAt(faces, stretched) * cube.scale;
          const double now = cosine_mean / quadrature[channel];
          const Stats& stats = measured[patch][channel];
          char line[200];
          std::snprintf(line, sizeof(line), "sky %s n (%.3f %.3f %.3f) channel %d: bounce / OpenSky", cube.name, n.x, n.y, n.z, channel);
          const double tolerance = 4.0 * stats.Error() / open_sky + 1e-3;
          if (cube.control) {
            Verdict control;
            judge(&control, line, stats.Mean() / open_sky, now, 1.0, tolerance);
            if (!control.now_holds || !control.exact_holds) ++failures;
          } else {
            judge(&sky_verdict, line, stats.Mean() / open_sky, now, 1.0, tolerance);
          }
        }
      }
    }
    std::printf("sky: E_cos closed form within 1e-4 of the stratified integral at the five axis normals\n");
    conclude("3 Path-Traced Ambient's sky on open surfaces", sky_verdict, true);
  }

  // Part 4: the fog's sky texels (rt_fog.cs_6_5.hlsl: the sun's shafts and, with FOG_LIGHTS, the torches' glow along each
  // camera ray, FOG_RANGE 400 m). The same view twice: every pixel the sky, then every pixel a wall 1000 m away (past
  // FOG_RANGE: the same march). A roof 30 m up over the first 300 m shades part of each march from the sun and the two
  // lights. Today: a sky texel sun 1, no glow. Exact: the wall's values (the same rays), within the storage's rounding,
  // for each glow arm (d_r970_glow_1214e 6.6 (a)): X (the default build), M, PX and the reference, each through its hook
  // build (FOG_GLOW_TESTS) too, judged by the flip rule and rules T, R and P (dated 2026-12-14, before any run).
  if (run_part('4') || run_part('6')) {
    // The fog a quarter of the view each way (960 x 540).
    constexpr uint32_t FOG_FRAMES = 4;
    const uint32_t fog_width = (WIDTH + 3) / 4;
    const uint32_t fog_height = (HEIGHT + 3) / 4;
    // The camera 2 m up, turned 20 degrees left and 10 up, 60 degrees high, jittered 0.3 px; its registers as rows on
    // column vectors (rt_camera.hlsli ClipOf), w the view depth.
    const Vec3 camera = {0.0, 2.0, 0.0};
    const double yaw = -20.0 * PI / 180.0;
    const double pitch = 10.0 * PI / 180.0;
    const Vec3 forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const Vec3 right = Normalize(Cross({0.0, 1.0, 0.0}, forward));
    const Vec3 up = Cross(forward, right);
    const double focal = 1.0 / std::tan(30.0 * PI / 180.0);
    const double aspect = double{WIDTH} / HEIGHT;
    const double jitter_x = 0.3 * 2.0 / WIDTH;
    const auto row = [&](const Vec3& axis, double scale) {
      return std::array<float, 4>{static_cast<float>(axis.x * scale), static_cast<float>(axis.y * scale), static_cast<float>(axis.z * scale),
                                  static_cast<float>(-Dot(axis, camera) * scale)};
    };
    std::array<std::array<float, 4>, 4> view_projection = {row(right, focal / aspect), row(up, focal), row(forward, 0.5), row(forward, 1.0)};
    for (int component = 0; component < 4; ++component) view_projection[0][component] += static_cast<float>(jitter_x) * view_projection[3][component];
    // A pixel's camera ray (through its centre, as rt_positions unprojects).
    const auto pixel_direction = [&](uint32_t x, uint32_t y) {
      const double ndc_x = (x + 0.5) / WIDTH * 2.0 - 1.0;
      const double ndc_y = 1.0 - (y + 0.5) / HEIGHT * 2.0;
      const double view_x = (ndc_x - jitter_x) * aspect / focal;
      const double view_y = ndc_y / focal;
      return Normalize({right.x * view_x + up.x * view_y + forward.x, right.y * view_x + up.y * view_y + forward.y,
                        right.z * view_x + up.z * view_y + forward.z});
    };
    // The wall's positions: each pixel's ray 1000 m out.
    std::vector<std::array<float, 4>> wall(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const Vec3 direction = pixel_direction(x, y);
        const std::array<float, 3> at = {static_cast<float>(camera.x + direction.x * 1000.0), static_cast<float>(camera.y + direction.y * 1000.0),
                                         static_cast<float>(camera.z + direction.z * 1000.0)};
        const float dx = at[0] - static_cast<float>(camera.x);
        const float dy = at[1] - static_cast<float>(camera.y);
        const float dz = at[2] - static_cast<float>(camera.z);
        wall[size_t{y} * WIDTH + x] = {at[0], at[1], at[2], std::sqrt(dx * dx + dy * dy + dz * dz)};
      }
    }
    const std::vector<std::array<float, 4>> sky(wall.size(), {0.f, 0.f, 0.f, 0.f});
    ComPtr<ID3D12Resource> wall_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> sky_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> fog_texture = texture(fog_width, fog_height, DXGI_FORMAT_R8_UNORM);              // the helper's formats
    ComPtr<ID3D12Resource> fog_lights_texture = texture(fog_width, fog_height, DXGI_FORMAT_R16G16B16A16_FLOAT);
    std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
    const Vec3 toward_sun = Normalize({0.3, 1.0, 0.2});
    sun[0] = {static_cast<float>(toward_sun.x), static_cast<float>(toward_sun.y), static_cast<float>(toward_sun.z), 1.f};
    sun[1] = {static_cast<float>(camera.x), static_cast<float>(camera.y), static_cast<float>(camera.z), 1.f};
    fill(wall_texture.Get(), wall.data(), 16);
    fill(sky_texture.Get(), sky.data(), 16);
    fill(sun_texture.Get(), sun.data(), 16);
    CHECK(execute());
    std::vector<std::array<float, 3>> roof;
    quad(&roof, {0.0, 30.0, 150.0}, {40.0, 0.0, 0.0}, {0.0, 0.0, 150.0});
    const Scene roof_scene = build_scene(roof);
    constexpr uint32_t FOG_LIGHTS = 512u;
    using Row = std::array<float, 4>;
    // A fog dispatch's inputs: the positions, the scene, the sun texture and the lights (at most 32 read).
    struct GlowScene {
      ID3D12Resource* positions = nullptr;
      ID3D12Resource* tlas = nullptr;
      ID3D12Resource* sun = nullptr;
      std::vector<Row> lights;
      std::vector<Row> colours;
      std::array<uint32_t, 32> kinds = {};  // rt_scene.hlsli light_kinds: a byte a light, 1 linear (0: smooth)
    };
    // The hook's forced fields (below 0: the shipped value).
    struct Forced {
      float xi = -1.f;
      float eta = -1.f;
      float cap = -1.f;
      float ray = -1.f;
    };
    const std::vector<Row> roof_lights = {{0.f, 25.f, 80.f, 120.f}, {-20.f, 5.f, 200.f, 60.f}};
    const std::vector<Row> roof_colours = {{8.f, 5.f, 2.f, 0.f}, {3.f, 3.f, 6.f, 0.f}};
    const GlowScene wall_scene = {.positions = wall_texture.Get(), .tlas = roof_scene.tlas.Get(), .sun = sun_texture.Get(), .lights = roof_lights,
                                  .colours = roof_colours};
    const GlowScene sky_scene = {.positions = sky_texture.Get(), .tlas = roof_scene.tlas.Get(), .sun = sun_texture.Get(), .lights = roof_lights,
                                 .colours = roof_colours};

    // The hook's records (rt_fog.cs_6_5.hlsl FOG_GLOW_TESTS): per texel and sample two rows (k, t, ta, tb),
    // (n_k, C_(k-1), C_k, u_i), and per texel the ray branch's (direction, range); each cleared to its sentinel (k -1,
    // range -1) before every dispatch.
    constexpr uint32_t GLOW_SAMPLES = 8;  // rt_fog.cs_6_5.hlsl FOG_GLOW_SAMPLES
    const size_t fog_texels = size_t{fog_width} * fog_height;
    const uint64_t samples_size = fog_texels * GLOW_SAMPLES * 2 * sizeof(Row);
    const uint64_t rays_size = fog_texels * sizeof(Row);
    ComPtr<ID3D12Resource> samples_buffer = buffer(samples_size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ComPtr<ID3D12Resource> rays_buffer = buffer(rays_size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    ComPtr<ID3D12Resource> samples_sentinel = upload(std::vector<Row>(samples_size / sizeof(Row), Row{-1.f, 0.f, 0.f, 0.f}).data(), samples_size);
    ComPtr<ID3D12Resource> rays_sentinel = upload(std::vector<Row>(rays_size / sizeof(Row), Row{0.f, 0.f, 0.f, -1.f}).data(), rays_size);
    CHECK(samples_buffer != nullptr && rays_buffer != nullptr && samples_sentinel != nullptr && rays_sentinel != nullptr);
    const auto read_buffer = [&](ID3D12Resource* source, uint64_t offset, uint64_t size) {
      ComPtr<ID3D12Resource> readback = buffer(size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
      list->CopyBufferRegion(readback.Get(), 0, source, offset, size);
      std::vector<uint8_t> bytes(size);
      if (!execute()) return bytes;
      void* mapped = nullptr;
      readback->Map(0, nullptr, &mapped);
      std::memcpy(bytes.data(), mapped, size);
      readback->Unmap(0, nullptr);
      return bytes;
    };
    const auto row_at = [](const std::vector<uint8_t>& bytes, size_t index) {
      Row value;
      std::memcpy(value.data(), bytes.data() + index * sizeof(Row), sizeof(Row));
      return value;
    };
    const auto has_binding = [](Pass* pass, const char* name) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      return SUCCEEDED(pass->reflection->GetResourceBindingDescByName(name, &bind));
    };
    // One frame of the fog: its raw planes (R8 sun share, RGBA16F glow) and, with `records` in a hook build, its records
    // (forced.ray >= 0: every texel's ray is the sky's expression, rule T's twin).
    struct FogRun {
      std::vector<uint8_t> shares;
      std::vector<uint8_t> glow;
      std::vector<uint8_t> samples;
      std::vector<uint8_t> rays;
    };
    // record_size > 0: the sample record's bytes [record_offset, + record_size) only, cleared and read.
    const auto fog_run = [&](Pass* pass, const GlowScene& glow_scene, uint32_t frame, const Forced& forced, bool records, uint64_t record_offset = 0,
                             uint64_t record_size = 0) {
      std::map<std::string, ID3D12Resource*> bound = {{"scene", glow_scene.tlas}, {"positions", glow_scene.positions}, {"sun", glow_scene.sun},
                                                      {"fog", fog_texture.Get()}, {"fog_lights", fog_lights_texture.Get()}};
      const bool records_samples = records && has_binding(pass, "fog_glow_samples");
      const bool records_rays = records && has_binding(pass, "fog_glow_ray");
      if (records_samples) bound["fog_glow_samples"] = samples_buffer.Get();
      if (records_rays) bound["fog_glow_ray"] = rays_buffer.Get();
      bind_pass(pass, bound);
      set_uint(pass, "Settings", "width", WIDTH);
      set_uint(pass, "Settings", "height", HEIGHT);
      set_uint(pass, "Settings", "frame", frame);
      set_uint(pass, "Settings", "flags", FOG_LIGHTS);
      set_constant(pass, "Lights", "lights", glow_scene.lights.data(), glow_scene.lights.size() * sizeof(Row));
      set_uint(pass, "Lights", "light_count", static_cast<uint32_t>(glow_scene.lights.size()));
      set_constant(pass, "Lights", "light_colours", glow_scene.colours.data(), glow_scene.colours.size() * sizeof(Row));
      set_constant(pass, "Lights", "light_kinds", glow_scene.kinds.data(), sizeof(glow_scene.kinds));
      // (Today's fog has no camera registers: its sky needs none.)
      if (pass->mapped.contains("Paths")) set_constant(pass, "Paths", "view_projection", view_projection.data(), sizeof(view_projection));
      if (pass->mapped.contains("FogGlowTests")) {
        set_float(pass, "FogGlowTests", "forced_xi", forced.xi);
        set_float(pass, "FogGlowTests", "forced_eta", forced.eta);
        set_float(pass, "FogGlowTests", "forced_cap", forced.cap);
        set_float(pass, "FogGlowTests", "forced_ray", forced.ray);
      }
      const uint64_t cleared = ((record_size > 0) ? record_size : samples_size);
      if (records_samples) list->CopyBufferRegion(samples_buffer.Get(), record_offset, samples_sentinel.Get(), record_offset, cleared);
      if (records_rays) list->CopyBufferRegion(rays_buffer.Get(), 0, rays_sentinel.Get(), 0, rays_size);
      FogRun run;
      if (!execute() || !dispatch(pass, fog_width, fog_height)) return run;
      run.shares = read(fog_texture.Get(), 1);
      run.glow = read(fog_lights_texture.Get(), 8);
      if (records_samples) run.samples = read_buffer(samples_buffer.Get(), record_offset, cleared);
      if (records_rays) run.rays = read_buffer(rays_buffer.Get(), 0, rays_size);
      return run;
    };
    const auto bits_of = [](float value) {
      uint32_t bits;
      std::memcpy(&bits, &value, 4);
      return bits;
    };
    // The record's invariants (d_r970_glow 3.9), checked before any rule reads it, over the texels the record holds (the
    // whole buffer, or whole rows read back): every texel here is glowing, so a sentinel row, a u_i outside its stratum, a
    // u_i outside its light's [C_(k-1), C_k) or an n_k not its rows' count is a broken record. The last-light rule
    // (d_r970_rrg4r_fix S11): the texel's highest picked light may hold u_i >= C_k when its C_k is within 2^-20 of 1 (the
    // running sum rounded below 1). Returns false at the first broken texel (its index in the record).
    const auto record_holds = [&](const std::vector<uint8_t>& samples, size_t* broken_texel) {
      const size_t record_texels = samples.size() / (GLOW_SAMPLES * 2 * sizeof(Row));
      for (size_t texel = 0; texel < record_texels; ++texel) {
        std::array<int, 34> counts = {};
        int highest = -1;
        bool no_light = false;
        for (uint32_t sample = 0; sample < GLOW_SAMPLES; ++sample) {
          const float k = row_at(samples, (texel * GLOW_SAMPLES + sample) * 2)[0];
          const bool known = k == std::floor(k) && k >= 0.f && k <= 33.f;
          if (!known) {
            *broken_texel = texel;
            return false;
          }
          ++counts[static_cast<int>(k)];
          if (k < 32.f) highest = std::max(highest, static_cast<int>(k));
          no_light = no_light || k == 33.f;
        }
        if (no_light && counts[33] != static_cast<int>(GLOW_SAMPLES)) {
          *broken_texel = texel;
          return false;
        }
        for (uint32_t sample = 0; sample < GLOW_SAMPLES; ++sample) {
          const size_t index = (texel * GLOW_SAMPLES + sample) * 2;
          const int k = static_cast<int>(row_at(samples, index)[0]);
          const Row cdf = row_at(samples, index + 1);
          const float u = cdf[3];
          bool holds = u >= static_cast<float>(sample) / GLOW_SAMPLES && u < static_cast<float>(sample + 1) / GLOW_SAMPLES;
          if (k < 32) {
            const bool last_light = k == highest && cdf[2] >= 1.f - 9.5367432e-7f;
            holds = holds && cdf[1] <= u && (u < cdf[2] || last_light) && cdf[0] == static_cast<float>(counts[k]);
          }
          if (!holds) {
            *broken_texel = texel;
            return false;
          }
        }
      }
      return true;
    };

    struct GlowArm {
      const char* label;
      std::vector<std::wstring> defines;
      bool picks;          // writes the sample record (REF has no picks)
      double model_misses; // the same-pick class's expected misses a run (C, d_r970_glow 6.6 (a))
    };
    std::vector<GlowArm> arms = {{"glow arm X", {}, true, 1.02}, {"glow arm M", {L"FOG_GLOW_ARM_M"}, true, 0.40},
                                 {"glow arm PX", {L"FOG_GLOW_ARM_PX"}, true, 1.02}, {"glow arm REF", {L"FOG_GLOW_REFERENCE"}, false, 0.95}};
    // RENODX_TW_GLOW_ARMS (e.g. "X,REF"): those arms only (rrg-4m's mutant runs); never a pass of the part.
    bool arms_filtered = false;
    if (char value[64] = {}; GetEnvironmentVariableA("RENODX_TW_GLOW_ARMS", value, sizeof(value)) > 0) {
      const std::string wanted = std::string(",") + value + ",";
      std::erase_if(arms, [&](const GlowArm& arm) { return wanted.find("," + std::string(arm.label).substr(9) + ",") == std::string::npos; });
      arms_filtered = true;
    }
    // Today's helper (now): its one glow, no arms and no hook.
    if (!expect_exact) arms.resize(1);
    if (run_part('4')) {
      // One frame of an arm: the plain pair, the hook pair (the plain pair's records) and the forced-ray twin.
      struct FrameRuns {
        FogRun plain_wall;
        FogRun plain_sky;
        FogRun hook_wall;
        FogRun hook_sky;
        FogRun forced_wall;
        FogRun forced_sky;
      };
      // An arm's run (d_r970_glow 6.6 (a)): what its frames gave, read by arm_word after the last frame.
      struct ArmTally {
        std::vector<std::string> invalid;  // why the arm's rules cannot be read
        double sun_apart = 0.0;            // the sky texels' sun share from the wall's, at most
        double glow_apart = 0.0;           // the glow's, relative to the wall's
        double darkest_wall = 1.0;
        double brightest_wall = 0.0;
        size_t not_today = 0;
        size_t not_exact = 0;
        size_t flips = 0;
        size_t flip_fails = 0;
        size_t check1_fails = 0;
        size_t dropped = 0;
        size_t twin_differ = 0;
        size_t ray_fails = 0;
        size_t same_pick_glow = 0;
        size_t same_pick_share = 0;
        size_t same_pick_fails = 0;
        double largest_flip_gap = 0.0;
        double largest_same_pick_c = 0.0;
        double largest_ray_gap = 0.0;
        size_t largest_ray_texel = 0;
        bool forced_sky_is_plain = true;
        std::map<size_t, int> same_pick_texels;  // rule P: texel -> its same-pick texel-frames
      };
      // One frame into the tally; `quiet`: no record prints (the self-test's crafted frames).
      const auto judge_frame = [&](const GlowArm& arm, uint32_t frame, const FrameRuns& runs, bool quiet, ArmTally* tally) {
        const FogRun& at_wall = runs.plain_wall;
        const FogRun& at_sky = runs.plain_sky;
        const FogRun& hook_wall = runs.hook_wall;
        const FogRun& hook_sky = runs.hook_sky;
        // A texel-frame's values and record rows, both sides (a FAIL's or rule P's print).
        const auto print = [&](const char* why, size_t texel, const FogRun& sky_side, const FogRun& wall_side) {
          if (quiet) return;
          std::printf("  %s: frame %u texel (%zu, %zu); sky share %u glow (%.6g %.6g %.6g), wall share %u glow (%.6g %.6g %.6g)\n", why, frame,
                      texel % fog_width, texel / fog_width, sky_side.shares[texel], half_at(sky_side.glow, texel * 4), half_at(sky_side.glow, texel * 4 + 1),
                      half_at(sky_side.glow, texel * 4 + 2), wall_side.shares[texel], half_at(wall_side.glow, texel * 4), half_at(wall_side.glow, texel * 4 + 1),
                      half_at(wall_side.glow, texel * 4 + 2));
          if (sky_side.samples.empty() || wall_side.samples.empty()) return;
          for (uint32_t sample = 0; sample < GLOW_SAMPLES; ++sample) {
            const size_t index = (texel * GLOW_SAMPLES + sample) * 2;
            const Row sky_pick = row_at(sky_side.samples, index);
            const Row sky_cdf = row_at(sky_side.samples, index + 1);
            const Row wall_pick = row_at(wall_side.samples, index);
            const Row wall_cdf = row_at(wall_side.samples, index + 1);
            std::printf("    sample %u sky (k %g t %.9g ta %.9g tb %.9g n %g C %.9g %.9g u %.9g) wall (k %g t %.9g ta %.9g tb %.9g n %g C %.9g %.9g u %.9g)\n",
                        sample, sky_pick[0], sky_pick[1], sky_pick[2], sky_pick[3], sky_cdf[0], sky_cdf[1], sky_cdf[2], sky_cdf[3], wall_pick[0],
                        wall_pick[1], wall_pick[2], wall_pick[3], wall_cdf[0], wall_cdf[1], wall_cdf[2], wall_cdf[3]);
          }
        };
        if (expect_exact) {
          // The hook only writes: its fog and glow equal the plain build's bit for bit, else no rule reads it.
          if (hook_wall.shares != at_wall.shares || hook_wall.glow != at_wall.glow || hook_sky.shares != at_sky.shares || hook_sky.glow != at_sky.glow) {
            tally->invalid.push_back("frame " + std::to_string(frame) + ": the hook build's fog or glow is not the plain build's");
          }
          size_t broken = 0;
          if (arm.picks && (!record_holds(hook_wall.samples, &broken) || !record_holds(hook_sky.samples, &broken))) {
            tally->invalid.push_back("frame " + std::to_string(frame) + ": a broken record at texel " + std::to_string(broken));
          }
          // Rule R: the plain pair's two rays (the ray record, before forced_ray) within 2^-20, in double from the floats.
          for (size_t texel = 0; texel < fog_texels; ++texel) {
            const Row wall_ray = row_at(hook_wall.rays, texel);
            const Row sky_ray = row_at(hook_sky.rays, texel);
            if (wall_ray[3] < 0.f || sky_ray[3] < 0.f) {
              tally->invalid.push_back("frame " + std::to_string(frame) + ": a ray record left at its sentinel, texel " + std::to_string(texel));
              break;
            }
            double gap = 0.0;
            for (int axis = 0; axis < 3; ++axis) gap += (double{sky_ray[axis]} - double{wall_ray[axis]}) * (double{sky_ray[axis]} - double{wall_ray[axis]});
            gap = std::sqrt(gap);
            if (gap > tally->largest_ray_gap) {
              tally->largest_ray_gap = gap;
              tally->largest_ray_texel = texel;
            }
            // 2^-20 [OURS: about 4.5 x a correct arm's largest gap, C 2.09e-7; d_r970_glow 6.6 (a) rule R].
            tally->ray_fails += (gap > 9.5367431640625e-7) ? 1 : 0;
          }
          // Rule T: the forced-ray twin, sky and wall, byte for byte on every texel (fog, glow, every record row).
          tally->forced_sky_is_plain = tally->forced_sky_is_plain && runs.forced_sky.shares == at_sky.shares && runs.forced_sky.glow == at_sky.glow;
          for (size_t texel = 0; texel < fog_texels; ++texel) {
            bool equal = runs.forced_sky.shares[texel] == runs.forced_wall.shares[texel] &&
                         std::memcmp(runs.forced_sky.glow.data() + texel * 8, runs.forced_wall.glow.data() + texel * 8, 8) == 0;
            if (arm.picks) {
              const size_t first_row = texel * GLOW_SAMPLES * 2 * sizeof(Row);
              equal = equal && std::memcmp(runs.forced_sky.samples.data() + first_row, runs.forced_wall.samples.data() + first_row, GLOW_SAMPLES * 2 * sizeof(Row)) == 0;
            }
            if (!equal && tally->twin_differ < 4) {
              print("rule T: the forced twin differs", texel, runs.forced_sky, runs.forced_wall);
            }
            tally->twin_differ += equal ? 0 : 1;
          }
        }
        for (size_t texel = 0; texel < fog_texels; ++texel) {
          const double wall_share = at_wall.shares[texel] / 255.0;
          const double sky_share = at_sky.shares[texel] / 255.0;
          tally->darkest_wall = std::min(tally->darkest_wall, wall_share);
          tally->brightest_wall = std::max(tally->brightest_wall, half_at(at_wall.glow, texel * 4));
          // The share: a step of R8_UNORM; the glow: two of FP16's steps.
          bool today = std::abs(sky_share - 1.0) <= 0.5 / 255.0;
          const bool share_miss = std::abs(sky_share - wall_share) > 1.5 / 255.0;
          bool glow_miss = false;
          tally->sun_apart = std::max(tally->sun_apart, std::abs(sky_share - wall_share));
          for (int channel = 0; channel < 3; ++channel) {
            const double sky_glow = half_at(at_sky.glow, texel * 4 + channel);
            const double wall_glow = half_at(at_wall.glow, texel * 4 + channel);
            today = today && sky_glow == 0.0;
            glow_miss = glow_miss || std::abs(sky_glow - wall_glow) > 2e-3 * wall_glow + 1e-5;
            tally->glow_apart = std::max(tally->glow_apart, std::abs(sky_glow - wall_glow) / std::max(wall_glow, 1e-5));
          }
          tally->not_today += today ? 0 : 1;
          tally->not_exact += (share_miss || glow_miss) ? 1 : 0;
          if (!expect_exact) continue;
          // The plain pair's picks, from the hook pair's records (equal to the plain pair's by the check above).
          bool picks_differ = false;
          bool same_coins = true;
          bool check1 = true;
          bool flip_edges = true;
          double flip_gap = 0.0;
          if (arm.picks) {
            for (uint32_t sample = 0; sample < GLOW_SAMPLES; ++sample) {
              const size_t index = (texel * GLOW_SAMPLES + sample) * 2;
              const Row wall_pick = row_at(hook_wall.samples, index);
              const Row sky_pick = row_at(hook_sky.samples, index);
              const Row wall_cdf = row_at(hook_wall.samples, index + 1);
              const Row sky_cdf = row_at(hook_sky.samples, index + 1);
              if (wall_pick[0] == 32.f || sky_pick[0] == 32.f) {
                if (tally->dropped < 4) {
                  print("k 32: a dropped sample", texel, hook_sky, hook_wall);
                }
                ++tally->dropped;
              }
              same_coins = same_coins && bits_of(wall_cdf[3]) == bits_of(sky_cdf[3]);
              if (wall_pick[0] == sky_pick[0]) {
                if (wall_pick[0] >= 32.f) continue;
                // Check 1: the same light's edges within 2^-16 on both sides [OURS, d_r970_glow 6.6 (a)].
                const double apart = std::max(std::abs(double{wall_cdf[1]} - sky_cdf[1]), std::abs(double{wall_cdf[2]} - sky_cdf[2]));
                tally->largest_same_pick_c = std::max(tally->largest_same_pick_c, apart);
                check1 = check1 && apart <= 1.52587890625e-5;
                continue;
              }
              picks_differ = true;
              // The flip rule's item 3: a the lower light (side P), b the higher (side Q); u_i between Q's C_(b-1) and
              // P's C_a, within 2^-16.
              if (wall_pick[0] >= 32.f || sky_pick[0] >= 32.f) {
                flip_edges = false;
                continue;
              }
              const bool sky_lower = sky_pick[0] < wall_pick[0];
              const double lower_end = sky_lower ? sky_cdf[2] : wall_cdf[2];
              const double higher_start = sky_lower ? wall_cdf[1] : sky_cdf[1];
              const double u = sky_cdf[3];
              flip_edges = flip_edges && higher_start <= u && u < lower_end && lower_end - higher_start <= 1.52587890625e-5;
              flip_gap = std::max(flip_gap, lower_end - higher_start);
            }
            if (!check1) {
              if (tally->check1_fails < 4) {
                print("check 1: the same pick's C apart > 2^-16", texel, hook_sky, hook_wall);
              }
              ++tally->check1_fails;
            }
          }
          if (!share_miss && !glow_miss) continue;
          if (picks_differ) {
            // A flip passes only as a CDF-boundary flip; no flip excuses a share miss.
            if (!share_miss && same_coins && flip_edges && check1) {
              ++tally->flips;
              tally->largest_flip_gap = std::max(tally->largest_flip_gap, flip_gap);
            } else {
              if (tally->flip_fails < 8) {
                print("FAIL flip rule", texel, hook_sky, hook_wall);
              }
              ++tally->flip_fails;
            }
            continue;
          }
          // Rule P: a same-pick miss (REF: any miss), the coins and check 1 holding; the run's count and each texel's
          // once are read after the frames.
          if (arm.picks && !(same_coins && check1)) {
            if (tally->same_pick_fails < 8) {
              print("FAIL rule P (coins or check 1)", texel, hook_sky, hook_wall);
            }
            ++tally->same_pick_fails;
            continue;
          }
          // Printed while the run is inside rule P's count (a FAIL's first 32 too, not a fault's every texel-frame).
          if (tally->same_pick_glow + tally->same_pick_share < 32) {
            const FogRun& sky_side = (arm.picks ? hook_sky : at_sky);
            const FogRun& wall_side = (arm.picks ? hook_wall : at_wall);
            print("rule P: a same-pick miss", texel, sky_side, wall_side);
          }
          tally->same_pick_glow += glow_miss ? 1 : 0;
          tally->same_pick_share += share_miss ? 1 : 0;
          ++tally->same_pick_texels[texel];
        }
      };
      // The run's word: INVALID, FAIL (its lines into `failed`) or PASS.
      const auto arm_word = [](const ArmTally& tally, std::vector<std::string>* failed) {
        size_t same_pick_count = 0;
        size_t repeated_texels = 0;
        for (const auto& [texel, count] : tally.same_pick_texels) {
          same_pick_count += static_cast<size_t>(count);
          repeated_texels += (count > 1) ? 1 : 0;
        }
        if (tally.dropped > 0) failed->push_back(std::to_string(tally.dropped) + " samples with k 32 (dropped)");
        if (tally.check1_fails > 0) failed->push_back("check 1 on " + std::to_string(tally.check1_fails) + " texel-frames");
        if (tally.flip_fails > 0) failed->push_back("the flip rule on " + std::to_string(tally.flip_fails) + " texel-frames");
        if (tally.twin_differ > 0) failed->push_back("rule T: the forced twin differs on " + std::to_string(tally.twin_differ) + " texel-frames");
        if (tally.ray_fails > 0) failed->push_back("rule R: " + std::to_string(tally.ray_fails) + " texel-frames' rays more than 2^-20 apart");
        if (tally.same_pick_fails > 0) failed->push_back("rule P's coins or check 1 on " + std::to_string(tally.same_pick_fails) + " texel-frames");
        // 31 [OURS: the design's 2^-16 of the run's 2 073 600 texel-frames; d_r970_glow 6.6 (a) rule P item 3].
        if (same_pick_count > 31) failed->push_back("rule P: " + std::to_string(same_pick_count) + " same-pick misses (at most 31)");
        if (repeated_texels > 0) failed->push_back("rule P: " + std::to_string(repeated_texels) + " texels with two same-pick misses");
        const char* word = (!tally.invalid.empty() ? "INVALID" : (failed->empty() ? "PASS" : "FAIL"));
        return std::string(word);
      };
      Verdict fog_verdict;
      double darkest_wall = 1.0;
      double brightest_wall = 0.0;
      std::map<std::string, FrameRuns> first_frames;  // the self-test's base: X's and REF's frame 1
      for (const GlowArm& arm : arms) {
        Pass plain;
        Pass hooked;
        CHECK(make_pass(L"rt_fog.cs_6_5.hlsl", arm.defines, &plain));
        std::vector<std::wstring> hook_defines = arm.defines;
        hook_defines.push_back(L"FOG_GLOW_TESTS");
        if (expect_exact) CHECK(make_pass(L"rt_fog.cs_6_5.hlsl", hook_defines, &hooked));
        ArmTally tally;
        for (uint32_t frame = 1; frame <= FOG_FRAMES; ++frame) {
          FrameRuns runs = {.plain_wall = fog_run(&plain, wall_scene, frame, {}, false), .plain_sky = fog_run(&plain, sky_scene, frame, {}, false)};
          if (expect_exact) {
            runs.hook_wall = fog_run(&hooked, wall_scene, frame, {}, true);
            runs.hook_sky = fog_run(&hooked, sky_scene, frame, {}, true);
            runs.forced_wall = fog_run(&hooked, wall_scene, frame, {.ray = 0.f}, true);
            runs.forced_sky = fog_run(&hooked, sky_scene, frame, {.ray = 0.f}, true);
            CHECK(!runs.hook_wall.glow.empty() && !runs.hook_sky.glow.empty() && !runs.forced_wall.glow.empty() && !runs.forced_sky.glow.empty());
          }
          // A lost device leaves a run's planes empty (fog_run): stop before judge_frame indexes them (Fable rrg-4r N11).
          CHECK(!runs.plain_wall.glow.empty() && !runs.plain_sky.glow.empty());
          judge_frame(arm, frame, runs, false, &tally);
          const bool kept = expect_exact && frame == 1 && (std::string(arm.label) == "glow arm X" || std::string(arm.label) == "glow arm REF");
          if (kept) {
            first_frames[arm.label] = std::move(runs);
          }
        }
        darkest_wall = std::min(darkest_wall, tally.darkest_wall);
        brightest_wall = std::max(brightest_wall, tally.brightest_wall);
        fog_verdict.now_holds = fog_verdict.now_holds && tally.not_today == 0;
        std::printf("fog %s: %u x %u texels x %u frames; sky texels against the wall's: sun share %.4f apart at most, glow %.5f (relative); "
                    "%zu texel-frames not today's (sun 1, no glow), %zu outside today's tolerance\n",
                    arm.label, fog_width, fog_height, FOG_FRAMES, tally.sun_apart, tally.glow_apart, tally.not_today, tally.not_exact);
        if (!expect_exact) {
          fog_verdict.exact_holds = fog_verdict.exact_holds && tally.not_exact == 0;
          continue;
        }
        std::vector<std::string> failed;
        const std::string word = arm_word(tally, &failed);
        size_t same_pick_count = 0;
        for (const auto& [texel, count] : tally.same_pick_texels) same_pick_count += static_cast<size_t>(count);
        std::printf("%s %s: flips %zu (largest gap %.3g), largest same-pick C apart %.3g; same-pick misses %zu (glow %zu, share %zu; model %.2f glow, "
                    "0-0.28 share); rule R's largest gap %.3g at texel (%zu, %zu); forced sky = plain sky %s; rule T differs on %zu texel-frames\n",
                    word.c_str(), arm.label, tally.flips, tally.largest_flip_gap, tally.largest_same_pick_c, same_pick_count, tally.same_pick_glow,
                    tally.same_pick_share, arm.model_misses, tally.largest_ray_gap, tally.largest_ray_texel % fog_width, tally.largest_ray_texel / fog_width,
                    tally.forced_sky_is_plain ? "yes" : "no", tally.twin_differ);
        for (const std::string& line : tally.invalid) std::printf("  INVALID %s: %s\n", arm.label, line.c_str());
        for (const std::string& line : failed) std::printf("  FAIL %s: %s\n", arm.label, line.c_str());
        fog_verdict.exact_holds = fog_verdict.exact_holds && word == "PASS";
      }
      // The rules' self-test (d_r970_glow 6.6 (c)'s data cases 2-7, 11, 18 and 25-30, 33): crafted frames from X's and
      // REF's frame 1, each judged alone (one frame, or two for case 27), each giving the word named.
      if (expect_exact && !arms_filtered && first_frames.contains("glow arm X") && first_frames.contains("glow arm REF")) {
        const GlowArm& arm_x = arms[0];
        const GlowArm& arm_ref = arms.back();
        // A clean base: the sky's planes set to the wall's (plain and hook alike), so no texel-frame misses.
        const auto clean = [&](const FrameRuns& base) {
          FrameRuns runs = base;
          runs.plain_sky.shares = runs.plain_wall.shares;
          runs.plain_sky.glow = runs.plain_wall.glow;
          runs.hook_sky.shares = runs.plain_wall.shares;
          runs.hook_sky.glow = runs.plain_wall.glow;
          return runs;
        };
        const FrameRuns base_x = clean(first_frames["glow arm X"]);
        const FrameRuns base_ref = clean(first_frames["glow arm REF"]);
        const auto set_row = [](std::vector<uint8_t>* bytes, size_t index, const Row& value) { std::memcpy(bytes->data() + index * sizeof(Row), value.data(), sizeof(Row)); };
        // A same-pick miss at `texel`: the sky's glow x 1.1 (plain and hook).
        const auto miss = [&](FrameRuns* runs, size_t texel) {
          for (int channel = 0; channel < 3; ++channel) {
            const uint16_t value = DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(half_at(runs->plain_wall.glow, texel * 4 + channel) * 1.1));
            std::memcpy(runs->plain_sky.glow.data() + (texel * 4 + channel) * 2, &value, 2);
            std::memcpy(runs->hook_sky.glow.data() + (texel * 4 + channel) * 2, &value, 2);
          }
        };
        // The record's n_k recounted on a texel (after a crafted pick).
        const auto recount = [&](std::vector<uint8_t>* samples, size_t texel) {
          std::array<int, 34> counts = {};
          for (uint32_t sample = 0; sample < GLOW_SAMPLES; ++sample) ++counts[static_cast<int>(row_at(*samples, (texel * GLOW_SAMPLES + sample) * 2)[0])];
          for (uint32_t sample = 0; sample < GLOW_SAMPLES; ++sample) {
            const size_t index = (texel * GLOW_SAMPLES + sample) * 2;
            Row cdf = row_at(*samples, index + 1);
            cdf[0] = static_cast<float>(counts[static_cast<int>(row_at(*samples, index)[0])]);
            set_row(samples, index + 1, cdf);
          }
        };
        // Texels with a bright wall glow in both arms, equal picks below 32 on both sides at every sample and u_0 above 1e-3.
        std::vector<size_t> texels;
        for (size_t texel = 0; texel < fog_texels && texels.size() < 40; ++texel) {
          bool usable = half_at(base_x.plain_wall.glow, texel * 4) > 0.05 && half_at(base_ref.plain_wall.glow, texel * 4) > 0.05 &&
                        row_at(base_x.hook_sky.samples, texel * GLOW_SAMPLES * 2 + 1)[3] > 1e-3f;
          for (uint32_t sample = 0; sample < GLOW_SAMPLES && usable; ++sample) {
            const float k = row_at(base_x.hook_sky.samples, (texel * GLOW_SAMPLES + sample) * 2)[0];
            usable = k < 32.f && k == row_at(base_x.hook_wall.samples, (texel * GLOW_SAMPLES + sample) * 2)[0];
          }
          if (usable) texels.push_back(texel);
        }
        CHECK(texels.size() >= 32);
        // A flip at sample 0 of `texel`: the wall picks light 0 (side P), the sky light 1 (side Q); the edge's two versions
        // `gap` apart around u_0.
        const auto flip = [&](FrameRuns* runs, size_t texel, double gap) {
          const size_t index = texel * GLOW_SAMPLES * 2;
          const float u = row_at(runs->hook_sky.samples, index + 1)[3];
          Row wall_pick = row_at(runs->hook_wall.samples, index);
          Row sky_pick = row_at(runs->hook_sky.samples, index);
          wall_pick[0] = 0.f;
          sky_pick[0] = 1.f;
          set_row(&runs->hook_wall.samples, index, wall_pick);
          set_row(&runs->hook_sky.samples, index, sky_pick);
          set_row(&runs->hook_wall.samples, index + 1, {0.f, 0.f, static_cast<float>(u + 0.5 * gap), u});
          set_row(&runs->hook_sky.samples, index + 1, {0.f, static_cast<float>(u - 0.5 * gap), 1.f, u});
          recount(&runs->hook_wall.samples, texel);
          recount(&runs->hook_sky.samples, texel);
        };
        const auto word_of = [&](const GlowArm& arm, const std::vector<const FrameRuns*>& frames) {
          ArmTally tally;
          uint32_t frame = 1;
          for (const FrameRuns* runs : frames) {
            judge_frame(arm, frame, *runs, true, &tally);
            frame += 2;
          }
          std::vector<std::string> failed;
          return arm_word(tally, &failed);
        };
        size_t case_failures = 0;
        const auto expect = [&](const char* name, const std::string& got, const char* wanted) {
          const bool holds = got == wanted;
          case_failures += holds ? 0 : 1;
          std::printf("  self-test %s: %s (expected %s)%s\n", name, got.c_str(), wanted, holds ? "" : " MISMATCH");
        };
        const double TWO_15 = 3.0517578125e-5;
        const double TWO_17 = 7.62939453125e-6;
        expect("base X (clean)", word_of(arm_x, {&base_x}), "PASS");
        expect("base REF (clean)", word_of(arm_ref, {&base_ref}), "PASS");
        // 2. a miss with one differing pick: gap 2^-15 FAIL, 2^-17 PASS.
        for (const auto& [gap, wanted] : {std::pair{TWO_15, "FAIL"}, std::pair{TWO_17, "PASS"}}) {
          FrameRuns runs = base_x;
          flip(&runs, texels[0], gap);
          miss(&runs, texels[0]);
          expect((gap > TWO_17) ? "2 flip gap 2^-15" : "2 flip gap 2^-17", word_of(arm_x, {&runs}), wanted);
        }
        // 3. same-pick C apart by 2^-15 (values inside tolerance) FAIL; 2^-17 PASS.
        for (const auto& [gap, wanted] : {std::pair{TWO_15, "FAIL"}, std::pair{TWO_17, "PASS"}}) {
          FrameRuns runs = base_x;
          const size_t index = texels[1] * GLOW_SAMPLES * 2 + 1;
          Row cdf = row_at(runs.hook_sky.samples, index);
          cdf[2] = static_cast<float>(cdf[2] + gap);
          set_row(&runs.hook_sky.samples, index, cdf);
          expect((gap > TWO_17) ? "3 same-pick C 2^-15" : "3 same-pick C 2^-17", word_of(arm_x, {&runs}), wanted);
        }
        // 4. a real flip plus a second differing pick far from any edge.
        {
          FrameRuns runs = base_x;
          flip(&runs, texels[2], TWO_17);
          const size_t index = (texels[2] * GLOW_SAMPLES + 1) * 2;
          const float u = row_at(runs.hook_sky.samples, index + 1)[3];
          set_row(&runs.hook_wall.samples, index, {0.f, 0.f, 0.f, 0.f});
          set_row(&runs.hook_sky.samples, index, {1.f, 0.f, 0.f, 0.f});
          set_row(&runs.hook_wall.samples, index + 1, {0.f, 0.f, u + 0.1f, u});
          set_row(&runs.hook_sky.samples, index + 1, {0.f, u - 0.01f, 1.f, u});
          recount(&runs.hook_wall.samples, texels[2]);
          recount(&runs.hook_sky.samples, texels[2]);
          miss(&runs, texels[2]);
          expect("4 flip + a far pick", word_of(arm_x, {&runs}), "FAIL");
        }
        // 5. a real flip plus a share miss.
        {
          FrameRuns runs = base_x;
          flip(&runs, texels[3], TWO_17);
          miss(&runs, texels[3]);
          runs.plain_sky.shares[texels[3]] = static_cast<uint8_t>(runs.plain_sky.shares[texels[3]] ^ 4u);
          runs.hook_sky.shares[texels[3]] = runs.plain_sky.shares[texels[3]];
          expect("5 flip + share miss", word_of(arm_x, {&runs}), "FAIL");
        }
        // 6. a differing pick with u_i within 2^-16 of C = 0 (P's light a its whole stratum, Q's light b from 0), or of
        // Q's far edge C_b; neither is the flip's edge.
        {
          FrameRuns runs = base_x;
          const size_t index = texels[4] * GLOW_SAMPLES * 2;
          flip(&runs, texels[4], TWO_17);
          const float near_zero = 3.814697265625e-6f;  // 2^-18
          set_row(&runs.hook_wall.samples, index + 1, {1.f, 0.f, 0.3f, near_zero});
          set_row(&runs.hook_sky.samples, index + 1, {1.f, 0.f, 0.6f, near_zero});
          recount(&runs.hook_wall.samples, texels[4]);
          recount(&runs.hook_sky.samples, texels[4]);
          miss(&runs, texels[4]);
          expect("6 u near C = 0", word_of(arm_x, {&runs}), "FAIL");
          runs = base_x;
          flip(&runs, texels[4], TWO_17);
          const float u = row_at(runs.hook_sky.samples, index + 1)[3];
          set_row(&runs.hook_wall.samples, index + 1, {1.f, 0.f, u + 0.05f, u});
          set_row(&runs.hook_sky.samples, index + 1, {1.f, u - 0.05f, static_cast<float>(u + 3.814697265625e-6), u});
          recount(&runs.hook_wall.samples, texels[4]);
          recount(&runs.hook_sky.samples, texels[4]);
          miss(&runs, texels[4]);
          expect("6 u near Q's far edge", word_of(arm_x, {&runs}), "FAIL");
        }
        // 7. k 32 on either side: on a missing texel-frame and on one inside tolerance.
        for (const bool sky_side : {false, true}) {
          for (const bool missing : {true, false}) {
            FrameRuns runs = base_x;
            std::vector<uint8_t>* samples = sky_side ? &runs.hook_sky.samples : &runs.hook_wall.samples;
            set_row(samples, (texels[5] * GLOW_SAMPLES + 3) * 2, {32.f, 0.f, 0.f, 0.f});
            recount(samples, texels[5]);
            if (missing) {
              miss(&runs, texels[5]);
            }
            const std::string name = std::string("7 k 32 on the ") + (sky_side ? "sky" : "wall") + (missing ? ", a miss" : ", inside tolerance");
            expect(name.c_str(), word_of(arm_x, {&runs}), "FAIL");
          }
        }
        // 11. one flipped bit in the hook build's fog.
        {
          FrameRuns runs = base_x;
          runs.hook_sky.shares[texels[6]] ^= 1u;
          expect("11 a hook fog bit", word_of(arm_x, {&runs}), "INVALID");
        }
        // 18. a real flip whose u_i differs by 1 ulp between sky and wall.
        {
          FrameRuns runs = base_x;
          flip(&runs, texels[7], TWO_17);
          const size_t index = texels[7] * GLOW_SAMPLES * 2 + 1;
          Row cdf = row_at(runs.hook_sky.samples, index);
          cdf[3] = std::nextafter(cdf[3], 1.f);
          set_row(&runs.hook_sky.samples, index, cdf);
          miss(&runs, texels[7]);
          expect("18 flip, u 1 ulp apart", word_of(arm_x, {&runs}), "FAIL");
        }
        // 25. rule T data: one bit of the forced wall run's glow, of its fog, one record t 1 ulp off; all equal PASS.
        {
          FrameRuns runs = base_x;
          runs.forced_wall.glow[texels[8] * 8] ^= 1u;
          expect("25 T: a forced glow bit", word_of(arm_x, {&runs}), "FAIL");
          runs = base_x;
          runs.forced_wall.shares[texels[8]] ^= 1u;
          expect("25 T: a forced fog bit", word_of(arm_x, {&runs}), "FAIL");
          runs = base_x;
          const size_t index = texels[8] * GLOW_SAMPLES * 2;
          Row pick = row_at(runs.forced_wall.samples, index);
          pick[1] = std::nextafter(pick[1], 1e9f);
          set_row(&runs.forced_wall.samples, index, pick);
          expect("25 T: a forced record t 1 ulp", word_of(arm_x, {&runs}), "FAIL");
        }
        // 26. 31 same-pick misses on 31 texels PASS; 32 FAIL.
        for (const size_t count : {size_t{31}, size_t{32}}) {
          FrameRuns runs = base_x;
          for (size_t i = 0; i < count; ++i) miss(&runs, texels[i]);
          expect((count == 31) ? "26 31 same-pick misses" : "26 32 same-pick misses", word_of(arm_x, {&runs}), (count == 31) ? "PASS" : "FAIL");
        }
        // 27. two same-pick misses on one texel (frames 1 and 3) FAIL; on two texels PASS.
        {
          FrameRuns first = base_x;
          FrameRuns second = base_x;
          miss(&first, texels[9]);
          miss(&second, texels[9]);
          expect("27 one texel twice", word_of(arm_x, {&first, &second}), "FAIL");
          second = base_x;
          miss(&second, texels[10]);
          expect("27 two texels once", word_of(arm_x, {&first, &second}), "PASS");
        }
        // 28. one same-pick miss whose u_i differs by 1 ulp FAIL; whose same-pick C lie 2^-15 apart FAIL.
        {
          FrameRuns runs = base_x;
          miss(&runs, texels[11]);
          const size_t index = (texels[11] * GLOW_SAMPLES + 2) * 2 + 1;
          Row cdf = row_at(runs.hook_sky.samples, index);
          cdf[3] = std::nextafter(cdf[3], 0.f);
          set_row(&runs.hook_sky.samples, index, cdf);
          expect("28 miss, u 1 ulp apart", word_of(arm_x, {&runs}), "FAIL");
          runs = base_x;
          miss(&runs, texels[11]);
          cdf = row_at(runs.hook_sky.samples, index);
          cdf[2] = static_cast<float>(cdf[2] + TWO_15);
          set_row(&runs.hook_sky.samples, index, cdf);
          expect("28 miss, C 2^-15 apart", word_of(arm_x, {&runs}), "FAIL");
        }
        // 29. one same-pick miss, items 2-4 holding, T broken on another texel-frame.
        {
          FrameRuns runs = base_x;
          miss(&runs, texels[12]);
          runs.forced_wall.glow[texels[13] * 8] ^= 1u;
          expect("29 miss + T broken", word_of(arm_x, {&runs}), "FAIL");
        }
        // 30. REF: one glow miss PASS; 32 FAIL.
        for (const size_t count : {size_t{1}, size_t{32}}) {
          FrameRuns runs = base_ref;
          for (size_t i = 0; i < count; ++i) miss(&runs, texels[i]);
          expect((count == 1) ? "30 REF one miss" : "30 REF 32 misses", word_of(arm_ref, {&runs}), (count == 1) ? "PASS" : "FAIL");
        }
        // 33. rule R data: one texel's rays 2^-19 apart FAIL; every texel's 2^-21 PASS; one texel at the sentinel INVALID.
        {
          FrameRuns runs = base_x;
          Row ray = row_at(runs.hook_wall.rays, texels[14]);
          ray[0] = static_cast<float>(ray[0] + 1.9073486328125e-6);
          set_row(&runs.hook_sky.rays, texels[14], ray);
          expect("33 R: one ray 2^-19 off", word_of(arm_x, {&runs}), "FAIL");
          runs = base_x;
          for (size_t texel = 0; texel < fog_texels; ++texel) {
            Row wall_ray = row_at(runs.hook_wall.rays, texel);
            wall_ray[0] = static_cast<float>(wall_ray[0] + 4.76837158203125e-7);
            set_row(&runs.hook_sky.rays, texel, wall_ray);
          }
          expect("33 R: every ray 2^-21 off", word_of(arm_x, {&runs}), "PASS");
          runs = base_x;
          set_row(&runs.hook_sky.rays, texels[14], {0.f, 0.f, 0.f, -1.f});
          expect("33 R: a sentinel ray", word_of(arm_x, {&runs}), "INVALID");
        }
        std::printf("%s 4 the rules' self-test: %zu cases off\n", (case_failures == 0) ? "PASS" : "FAIL", case_failures);
        failures += (case_failures == 0) ? 0 : 1;
      }
      // The scene shades and lights the marches (else the parts' values would agree by nothing there).
      CHECK(darkest_wall < 0.9 && brightest_wall > 0.01);
      std::printf("fog: the wall's sun share down to %.4f, its glow (red) up to %.4f\n", darkest_wall, brightest_wall);
      if (arms_filtered) {
        std::printf("FAIL 4: RENODX_TW_GLOW_ARMS set (a mutant run), never a pass\n");
        ++failures;
      }
      conclude("4 the fog's sky texels", fog_verdict, true);
    }
    // Part 6: the glow's shader unit (d_r970_glow_1214e 6.6 (c) (i)-(viii), with d_r970_rrg4r_fix_1214's (ix) and changes
    // [OURS: unit cases; no source gives them]) in part 4's view, every arm, no sun, nothing smoked. A case that reads a mean
    // takes it over a texel set fixed by a geometric rule (under 1024 texels: INVALID), against each texel's CPU quadrature
    // of 3.1's estimand (Gauss-Legendre, the CPU's own segment-quad visibility; never the shader's F or J), from 1024 frames
    // doubled until every set's standard error is <= 0.1 % (frames 1, 2, ... cumulative; cap 16384, then INVALID); a judged
    // mean within 0.5 %. RENODX_TW_GLOW_UNIT_FRAMES=n: a smoke run of n frames a mean case (WARP), printed SMOKE and never a
    // pass. RENODX_TW_GLOW_CASES (e.g. "iii,v"): those cases only (mutant runs); never a pass.
    if (run_part('6') && expect_exact) {
      uint32_t smoke_frames = 0;
      if (char value[16] = {}; GetEnvironmentVariableA("RENODX_TW_GLOW_UNIT_FRAMES", value, sizeof(value)) > 0) {
        smoke_frames = static_cast<uint32_t>(std::strtoul(value, nullptr, 10));
      }
      std::string wanted_cases;
      if (char value[64] = {}; GetEnvironmentVariableA("RENODX_TW_GLOW_CASES", value, sizeof(value)) > 0) {
        wanted_cases = std::string(",") + value + ",";
      }
      const auto run_case = [&](const char* id) { return wanted_cases.empty() || wanted_cases.find(std::string(",") + id + ",") != std::string::npos; };
      bool units_hold = true;
      bool units_valid = true;
      const auto unit_line = [&](bool valid, bool holds, const std::string& line) {
        units_valid = units_valid && valid;
        units_hold = units_hold && holds;
        std::printf("%s %s\n", !valid ? "INVALID" : (holds ? "PASS" : "FAIL"), line.c_str());
      };
      // The mean rule over named texel sets (texel, reference, h / w).
      struct TexelSet {
        std::string name;
        std::vector<size_t> texels;
        std::vector<double> reference;
        std::vector<double> h_over_w;
      };
      struct MeanWord {
        bool valid = false;
        bool holds = false;
        uint32_t frames = 0;
        std::string line;
      };
      // The mean rule (6.6 (c)): a set under 1024 texels is INVALID; frames from 1024, doubled until every set's SE <= 0.1 %
      // (the per-frame set means' standard deviation / sqrt(frames), over the reference mean; cap 16384, then INVALID); a
      // judged set's mean within 0.5 % of its reference. add_frame(frame, &sums, &spikes) adds one frame's per-set glow sums
      // (lum3) and largest texel values: a case's dispatch, or the self-test's crafted frames. `smoke` > 0: that many frames,
      // never judged. One word a set.
      const auto mean_rule = [&](const std::string& name, const std::vector<TexelSet>& sets, uint32_t smoke, const auto& add_frame) {
        std::vector<MeanWord> words;
        for (const TexelSet& set : sets) {
          if (set.texels.size() < 1024) {
            words.push_back({.line = name + " set " + set.name + ": " + std::to_string(set.texels.size()) + " texels (< 1024)"});
          }
        }
        if (!words.empty()) return words;
        std::vector<double> reference(sets.size(), 0.0);
        for (size_t index = 0; index < sets.size(); ++index) {
          reference[index] = std::accumulate(sets[index].reference.begin(), sets[index].reference.end(), 0.0) / sets[index].texels.size();
        }
        std::vector<double> mean_sum(sets.size(), 0.0);
        std::vector<double> mean_squares(sets.size(), 0.0);
        std::vector<double> total(sets.size(), 0.0);
        std::vector<double> spike(sets.size(), 0.0);
        const auto standard_error = [&](size_t index, uint32_t frames) {
          const double mean = mean_sum[index] / frames;
          const double variance = std::max(mean_squares[index] / frames - mean * mean, 0.0) * frames / std::max(frames - 1.0, 1.0);
          return std::sqrt(variance / frames) / reference[index];
        };
        uint32_t frames = 0;
        uint32_t target = ((smoke > 0) ? smoke : 1024);
        std::vector<double> sums(sets.size(), 0.0);
        while (true) {
          for (; frames < target; ++frames) {
            std::fill(sums.begin(), sums.end(), 0.0);
            add_frame(frames + 1, &sums, &spike);
            for (size_t index = 0; index < sets.size(); ++index) {
              const double mean = sums[index] / sets[index].texels.size();
              mean_sum[index] += mean;
              mean_squares[index] += mean * mean;
              total[index] += sums[index];
            }
          }
          if (smoke > 0) break;
          bool settled = true;
          for (size_t index = 0; index < sets.size(); ++index) settled = settled && standard_error(index, frames) <= 1e-3;
          if (settled || frames >= 16384) break;
          target = frames * 2;
        }
        for (size_t index = 0; index < sets.size(); ++index) {
          const TexelSet& set = sets[index];
          const double reference_sum = std::accumulate(set.reference.begin(), set.reference.end(), 0.0);
          double squares = 0.0;
          double weighted_h = 0.0;
          for (size_t i = 0; i < set.texels.size(); ++i) {
            squares += set.reference[i] * set.reference[i];
            weighted_h += set.reference[i] * set.h_over_w[i];
          }
          const double mean = mean_sum[index] / frames;
          const double error = standard_error(index, frames);
          char line[400];
          std::snprintf(line, sizeof(line), "%s set %s: %zu texels, glow-weighted h / w %.3f, N_eff %.0f, spike %.2e; %u frames, SE %.4f %%; "
                        "mean / reference %.5f (bar 0.5 %%)%s", name.c_str(), set.name.c_str(), set.texels.size(), weighted_h / reference_sum,
                        reference_sum * reference_sum / squares, spike[index] / std::max(total[index], 1e-30), frames, 100.0 * error,
                        mean / reference[index], (smoke > 0) ? " SMOKE (not judged)" : "");
          words.push_back({.valid = smoke == 0 && error <= 1e-3, .holds = std::abs(mean / reference[index] - 1.0) <= 5e-3, .frames = frames, .line = line});
        }
        return words;
      };
      // The mean rule's self-test (6.6 (c) data cases 12 and 13; d_r970_rrg4r_fix M4): crafted frames whose set mean is
      // 1 + offset + spread (-1)^frame against a reference of 1 (SE = spread / sqrt(frames - 1) at an even count), each
      // giving the word and the frame count named. CPU only.
      if (run_case("self")) {
        const auto word_of = [&](size_t texels, double offset, double spread) {
          TexelSet set = {.name = "crafted"};
          set.texels.resize(texels);
          set.reference.assign(texels, 1.0);
          set.h_over_w.assign(texels, 0.5);
          const MeanWord word = mean_rule("self-test", {set}, 0, [&](uint32_t frame, std::vector<double>* sums, std::vector<double>*) {
            const double sign = (((frame & 1u) != 0u) ? 1.0 : -1.0);
            (*sums)[0] = static_cast<double>(texels) * (1.0 + offset + sign * spread);
          })[0];
          return std::string(!word.valid ? "INVALID" : (word.holds ? "PASS" : "FAIL")) + " at " + std::to_string(word.frames);
        };
        size_t cases_off = 0;
        const auto expect = [&](const char* name, const std::string& got, const char* wanted) {
          const bool holds = got == wanted;
          cases_off += holds ? 0 : 1;
          std::printf("  self-test %s: %s (expected %s)%s\n", name, got.c_str(), wanted, holds ? "" : " MISMATCH");
        };
        const double frames_1023 = std::sqrt(1023.0);
        expect("12 a set of 1023 texels", word_of(1023, 0.0, 0.0), "INVALID at 0");
        expect("12 a set of 1024 texels", word_of(1024, 0.0, 0.0), "PASS at 1024");
        expect("13 SE 0.101 % at 1024 frames", word_of(1024, 0.0, 0.00101 * frames_1023), "PASS at 2048");
        expect("13 SE 0.099 % at 1024 frames", word_of(1024, 0.0, 0.00099 * frames_1023), "PASS at 1024");
        expect("13 SE above 0.1 % at 16384 frames", word_of(1024, 0.0, 0.2), "INVALID at 16384");
        expect("13 a FAIL at SE <= 0.1 % is final", word_of(1024, 0.01, 0.0), "FAIL at 1024");
        expect("the bar: 0.49 % off", word_of(1024, 0.0049, 0.0), "PASS at 1024");
        expect("the bar: 0.51 % off", word_of(1024, -0.0051, 0.0), "FAIL at 1024");
        unit_line(true, cases_off == 0, "the mean rule's self-test (data cases 12, 13): " + std::to_string(cases_off) + " cases off");
      }
      // No sun (its w 0), and a scene of one far triangle where nothing blocks.
      std::vector<std::array<float, 4>> dark_sun = sun;
      dark_sun[0][3] = 0.f;
      ComPtr<ID3D12Resource> dark_sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
      fill(dark_sun_texture.Get(), dark_sun.data(), 16);
      // A wall 30 m along every pixel's ray ((viii)).
      std::vector<std::array<float, 4>> near_wall(size_t{WIDTH} * HEIGHT);
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const Vec3 direction = pixel_direction(x, y);
          const std::array<float, 3> at = {static_cast<float>(camera.x + direction.x * 30.0), static_cast<float>(camera.y + direction.y * 30.0),
                                           static_cast<float>(camera.z + direction.z * 30.0)};
          const float dx = at[0] - static_cast<float>(camera.x);
          const float dy = at[1] - static_cast<float>(camera.y);
          const float dz = at[2] - static_cast<float>(camera.z);
          near_wall[size_t{y} * WIDTH + x] = {at[0], at[1], at[2], std::sqrt(dx * dx + dy * dy + dz * dz)};
        }
      }
      ComPtr<ID3D12Resource> near_wall_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      fill(near_wall_texture.Get(), near_wall.data(), 16);
      CHECK(execute());
      std::vector<std::array<float, 3>> far_triangle;
      quad(&far_triangle, {0.0, -5000.0, -5000.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0});
      const Scene open_scene = build_scene(far_triangle);

      // The CPU side. A light: its point, reach (max(w, 1e-3)), colour and falloff (smooth unless linear).
      struct CpuLight {
        Vec3 at;
        double reach = 1.0;
        std::array<double, 3> colour = {};
        bool linear = false;
      };
      // An occluder quad: centre, half-axes (as `quad`).
      struct CpuQuad {
        Vec3 centre;
        Vec3 u;
        Vec3 v;
      };
      const auto lum3 = [](double r, double g, double b) { return (r + 2.0 * g + b) / 4.0; };
      // 32-point Gauss-Legendre nodes and weights on [-1, 1] (Newton on P_32).
      constexpr int GAUSS = 32;
      std::array<double, GAUSS> gauss_x = {};
      std::array<double, GAUSS> gauss_w = {};
      for (int i = 0; i < GAUSS; ++i) {
        double x = std::cos(PI * (i + 0.75) / (GAUSS + 0.5));
        double derivative = 1.0;
        for (int iteration = 0; iteration < 100; ++iteration) {
          double p0 = 1.0;
          double p1 = x;
          for (int n = 2; n <= GAUSS; ++n) {
            const double p2 = ((2.0 * n - 1.0) * x * p1 - (n - 1.0) * p0) / n;
            p0 = p1;
            p1 = p2;
          }
          derivative = GAUSS * (x * p1 - p0) / (x * x - 1.0);
          const double step = p1 / derivative;
          x -= step;
          if (std::abs(step) < 1e-16) break;
        }
        gauss_x[i] = x;
        gauss_w[i] = 2.0 / ((1.0 - x * x) * derivative * derivative);
      }
      // A texel's camera ray (its pixel's, as the shader's) and range / last on a sky (0) or a wall `wall_distance` out.
      struct CpuRay {
        Vec3 direction;
        double range = 400.0;  // rt_fog.cs_6_5.hlsl FOG_RANGE
        double last = 400.0;
      };
      const auto texel_ray = [&](size_t texel, double wall_distance) {
        const uint32_t x = std::min(static_cast<uint32_t>(texel % fog_width) * 4 + 2, WIDTH - 1);
        const uint32_t y = std::min(static_cast<uint32_t>(texel / fog_width) * 4 + 2, HEIGHT - 1);
        CpuRay ray = {.direction = pixel_direction(x, y)};
        if (wall_distance > 0.0) {
          ray.range = std::min(wall_distance, 400.0);
          ray.last = wall_distance - std::min(0.0029994224 + wall_distance * 0.001, 0.5 * wall_distance);  // SurfaceOffset
        }
        return ray;
      };
      // One light's chord on a ray: s0, h, [ta, tb] (empty: tb <= ta).
      struct CpuChord {
        double s0 = 0.0;
        double h = 0.0;
        double ta = 0.0;
        double tb = 0.0;
      };
      const auto chord_of = [&](const CpuRay& ray, const CpuLight& light) {
        const Vec3 v = {light.at.x - camera.x, light.at.y - camera.y, light.at.z - camera.z};
        CpuChord chord = {.s0 = Dot(v, ray.direction)};
        const Vec3 off = {v.x - chord.s0 * ray.direction.x, v.y - chord.s0 * ray.direction.y, v.z - chord.s0 * ray.direction.z};
        chord.h = std::sqrt(Dot(off, off));
        if (chord.h >= light.reach) return chord;
        const double half = std::sqrt((light.reach - chord.h) * (light.reach + chord.h));
        chord.ta = std::max(chord.s0 - half, 0.0);
        chord.tb = std::min(chord.s0 + half, ray.range);
        return chord;
      };
      // The integral of one light's falloff x visibility over its chord: split at s0 and at every visibility edge (256
      // probes, each change bisected to 1e-10 m), 32-point Gauss-Legendre on each piece; `edges` counts the changes (a
      // case's set rule reads it). Visibility: the segment from camera + direction x min(t, last) toward the light, stopping
      // LIGHT_CLEARANCE before it (at most half the way: the shader's shadow ray), against the quads (Moller-Trumbore on
      // their two triangles).
      const auto light_integral = [&](const CpuRay& ray, const CpuLight& light, const std::vector<CpuQuad>& quads, int* edges) {
        const CpuChord chord = chord_of(ray, light);
        *edges = 0;
        if (chord.tb <= chord.ta) return 0.0;
        const auto visible = [&](double t) {
          if (quads.empty()) return true;
          const double clamped = std::min(t, ray.last);
          const Vec3 from = {camera.x + ray.direction.x * clamped, camera.y + ray.direction.y * clamped, camera.z + ray.direction.z * clamped};
          const Vec3 to = {light.at.x - from.x, light.at.y - from.y, light.at.z - from.z};
          const double length = std::sqrt(Dot(to, to));
          if (length <= 1e-3) return false;
          const double reach = length - std::min(0.5, 0.5 * length);
          const Vec3 direction = {to.x / length, to.y / length, to.z / length};
          for (const CpuQuad& occluder : quads) {
            const auto corner = [&](double a, double b) {
              return Vec3{occluder.centre.x + a * occluder.u.x + b * occluder.v.x, occluder.centre.y + a * occluder.u.y + b * occluder.v.y,
                          occluder.centre.z + a * occluder.u.z + b * occluder.v.z};
            };
            const std::array<std::array<Vec3, 3>, 2> triangles = {{{corner(-1, -1), corner(1, -1), corner(1, 1)}, {corner(-1, -1), corner(1, 1), corner(-1, 1)}}};
            for (const auto& triangle : triangles) {
              const Vec3 edge1 = {triangle[1].x - triangle[0].x, triangle[1].y - triangle[0].y, triangle[1].z - triangle[0].z};
              const Vec3 edge2 = {triangle[2].x - triangle[0].x, triangle[2].y - triangle[0].y, triangle[2].z - triangle[0].z};
              const Vec3 p = Cross(direction, edge2);
              const double determinant = Dot(edge1, p);
              if (std::abs(determinant) < 1e-14) continue;
              const Vec3 offset = {from.x - triangle[0].x, from.y - triangle[0].y, from.z - triangle[0].z};
              const double a = Dot(offset, p) / determinant;
              if (a < 0.0 || a > 1.0) continue;
              const Vec3 q = Cross(offset, edge1);
              const double b = Dot(direction, q) / determinant;
              if (b < 0.0 || a + b > 1.0) continue;
              const double t_hit = Dot(edge2, q) / determinant;
              if (t_hit > 0.0 && t_hit < reach) return false;
            }
          }
          return true;
        };
        std::vector<double> cuts = {chord.ta};
        constexpr int PROBES = 256;
        bool before = visible(chord.ta);
        double previous = chord.ta;
        for (int probe = 1; probe <= PROBES; ++probe) {
          const double t = chord.ta + (chord.tb - chord.ta) * probe / PROBES;
          const bool now = visible(t);
          if (now != before) {
            double low = previous;
            double high = t;
            while (high - low > 1e-10) {
              const double middle = 0.5 * (low + high);
              if (visible(middle) == before) {
                low = middle;
              } else {
                high = middle;
              }
            }
            cuts.push_back(0.5 * (low + high));
            ++*edges;
            before = now;
          }
          previous = t;
        }
        cuts.push_back(chord.tb);
        if (chord.s0 > chord.ta && chord.s0 < chord.tb) cuts.push_back(chord.s0);
        std::sort(cuts.begin(), cuts.end());
        double sum = 0.0;
        for (size_t piece = 0; piece + 1 < cuts.size(); ++piece) {
          const double a = cuts[piece];
          const double b = cuts[piece + 1];
          if (b <= a || !visible(0.5 * (a + b))) continue;
          for (int i = 0; i < GAUSS; ++i) {
            const double t = 0.5 * (a + b) + 0.5 * (b - a) * gauss_x[i];
            const double closeness = std::clamp(1.0 - std::sqrt(chord.h * chord.h + (t - chord.s0) * (t - chord.s0)) / light.reach, 0.0, 1.0);
            sum += 0.5 * (b - a) * gauss_w[i] * (light.linear ? closeness : (closeness * closeness));
          }
        }
        return sum;
      };
      const auto rows_of = [](const std::vector<CpuLight>& case_lights) {
        std::vector<Row> rows;
        for (const CpuLight& light : case_lights) rows.push_back({static_cast<float>(light.at.x), static_cast<float>(light.at.y), static_cast<float>(light.at.z), static_cast<float>(light.reach)});
        return rows;
      };
      const auto colours_of = [](const std::vector<CpuLight>& case_lights) {
        std::vector<Row> rows;
        for (const CpuLight& light : case_lights) rows.push_back({static_cast<float>(light.colour[0]), static_cast<float>(light.colour[1]), static_cast<float>(light.colour[2]), 0.f});
        return rows;
      };
      // rt_scene.hlsli light_kinds: a byte a light, 1 linear (bridge RT_LIGHT_*).
      const auto kinds_of = [](const std::vector<CpuLight>& case_lights) {
        std::array<uint32_t, 32> kinds = {};
        for (size_t light = 0; light < case_lights.size(); ++light) {
          if (case_lights[light].linear) kinds[light >> 2] |= 1u << ((light & 3u) * 8u);
        }
        return kinds;
      };
      const auto glow_lum3 = [&](const std::vector<uint8_t>& glow, size_t texel) {
        return lum3(half_at(glow, texel * 4), half_at(glow, texel * 4 + 1), half_at(glow, texel * 4 + 2));
      };

      // The arms' builds: plain and hook, compiled once.
      std::vector<Pass> plain_passes(arms.size());
      std::vector<Pass> hook_passes(arms.size());
      for (size_t index = 0; index < arms.size(); ++index) {
        CHECK(make_pass(L"rt_fog.cs_6_5.hlsl", arms[index].defines, &plain_passes[index]));
        std::vector<std::wstring> hook_defines = arms[index].defines;
        hook_defines.push_back(L"FOG_GLOW_TESTS");
        CHECK(make_pass(L"rt_fog.cs_6_5.hlsl", hook_defines, &hook_passes[index]));
      }
      // An arm's index, arms.size() when RENODX_TW_GLOW_ARMS left it out (its cases are skipped: a filtered run never passes).
      const auto arm_index = [&](const char* label) {
        for (size_t index = 0; index < arms.size(); ++index) {
          if (std::string(arms[index].label) == label) return index;
        }
        return arms.size();
      };

      const auto judge_means = [&](const std::string& case_name, size_t arm, const GlowScene& glow_scene, const std::vector<TexelSet>& sets) {
        const auto add_frame = [&](uint32_t frame, std::vector<double>* sums, std::vector<double>* spikes) {
          const FogRun run = fog_run(&plain_passes[arm], glow_scene, frame, {}, false);
          if (run.glow.empty()) {
            std::printf("FAIL: the device was lost\n");
            std::exit(1);
          }
          for (size_t index = 0; index < sets.size(); ++index) {
            for (const size_t texel : sets[index].texels) {
              const double value = glow_lum3(run.glow, texel);
              (*sums)[index] += value;
              (*spikes)[index] = std::max((*spikes)[index], value);
            }
          }
        };
        for (const MeanWord& word : mean_rule(case_name + " " + arms[arm].label, sets, smoke_frames, add_frame)) unit_line(word.valid, word.holds, word.line);
      };
      // A case's sets from a rule: set index by texel (-1: none), its h / w for the print; each texel's reference glow
      // (lum3) over its range.
      const auto sets_by_rule = [&](const std::vector<std::string>& names, double wall_distance, const std::vector<CpuLight>& case_lights,
                                    const std::vector<CpuQuad>& quads, const auto& rule) {
        std::vector<TexelSet> sets(names.size());
        for (size_t index = 0; index < names.size(); ++index) sets[index].name = names[index];
        for (size_t texel = 0; texel < fog_texels; ++texel) {
          const CpuRay ray = texel_ray(texel, wall_distance);
          double h_over_w = 0.0;
          const int index = rule(ray, &h_over_w);
          if (index < 0) continue;
          double reference = 0.0;
          for (const CpuLight& light : case_lights) {
            int edges = 0;
            reference += lum3(light.colour[0], light.colour[1], light.colour[2]) * light_integral(ray, light, quads, &edges);
          }
          sets[index].texels.push_back(texel);
          sets[index].reference.push_back(reference / ray.range);
          sets[index].h_over_w.push_back(h_over_w);
        }
        return sets;
      };
      const auto centre_direction = pixel_direction(fog_width / 2 * 4 + 2, fog_height / 2 * 4 + 2);

      // (i) one light 50 m out, reach 10, sky behind: every texel whose ray holds the whole chord; smooth, and linear
      // (d_r970_rrg4r_fix S1: the linear F, J and slope). (vii): REF too.
      if (run_case("i")) {
        for (const bool linear : {false, true}) {
          const std::vector<CpuLight> case_lights = {{.at = {camera.x + forward.x * 50.0, camera.y + forward.y * 50.0, camera.z + forward.z * 50.0},
                                                      .reach = 10.0, .colour = {3.0, 2.0, 1.0}, .linear = linear}};
          const GlowScene glow_scene = {.positions = sky_texture.Get(), .tlas = open_scene.tlas.Get(), .sun = dark_sun_texture.Get(),
                                        .lights = rows_of(case_lights), .colours = colours_of(case_lights), .kinds = kinds_of(case_lights)};
          const std::vector<TexelSet> sets = sets_by_rule({"whole chord"}, 0.0, case_lights, {}, [&](const CpuRay& ray, double* h_over_w) {
            const CpuChord chord = chord_of(ray, case_lights[0]);
            *h_over_w = chord.h / case_lights[0].reach;
            return (chord.h < case_lights[0].reach && chord.s0 - std::sqrt(100.0 - chord.h * chord.h) > 0.0 && chord.tb < ray.range) ? 0 : -1;
          });
          for (size_t arm = 0; arm < arms.size(); ++arm) judge_means(linear ? "(i) full chord, linear" : "(i) full chord", arm, glow_scene, sets);
        }
      }
      // (ii) 32 lights, reach 5, colour (3, 2, 1) x 512, 200 m out toward the centres of 8 x 4 screen cells, 400 m sky
      // rays: three sets by h / w (T_0.3 [0.2, 0.4], T_0.89 [0.86, 0.93), T_0.93 [0.93, 0.99]); a texel in two
      // reaches is in none. (vii): REF too.
      std::vector<CpuLight> cell_lights;
      for (uint32_t cell_y = 0; cell_y < 4; ++cell_y) {
        for (uint32_t cell_x = 0; cell_x < 8; ++cell_x) {
          const Vec3 toward = pixel_direction((2 * cell_x + 1) * WIDTH / 16, (2 * cell_y + 1) * HEIGHT / 8);
          cell_lights.push_back({.at = {camera.x + toward.x * 200.0, camera.y + toward.y * 200.0, camera.z + toward.z * 200.0}, .reach = 5.0,
                                 .colour = {1536.0, 1024.0, 512.0}});
        }
      }
      const GlowScene cells_scene = {.positions = sky_texture.Get(), .tlas = open_scene.tlas.Get(), .sun = dark_sun_texture.Get(),
                                     .lights = rows_of(cell_lights), .colours = colours_of(cell_lights)};
      if (run_case("ii")) {
        size_t in_two = 0;
        const std::vector<TexelSet> sets = sets_by_rule({"T_0.3", "T_0.89", "T_0.93"}, 0.0, cell_lights, {}, [&](const CpuRay& ray, double* h_over_w) {
          int within = 0;
          for (const CpuLight& light : cell_lights) {
            const CpuChord chord = chord_of(ray, light);
            if (chord.tb <= chord.ta) continue;
            ++within;
            *h_over_w = chord.h / light.reach;
          }
          in_two += (within > 1) ? 1 : 0;
          if (within != 1) return -1;
          if (*h_over_w >= 0.2 && *h_over_w <= 0.4) return 0;
          if (*h_over_w >= 0.86 && *h_over_w < 0.93) return 1;
          return (*h_over_w >= 0.93 && *h_over_w <= 0.99) ? 2 : -1;
        });
        std::printf("(ii) texels within two reaches: %zu (left out)\n", in_two);
        for (size_t arm = 0; arm < arms.size(); ++arm) judge_means("(ii) short chords", arm, cells_scene, sets);
        // Printed, no bar: the hook's [ta, tb] against the CPU's chord, over its length (X's record, frame 1); the hook
        // build's frame equals the plain build's (3.9), else INVALID.
        if (const size_t x_arm = arm_index("glow arm X"); x_arm < arms.size()) {
          const FogRun run = fog_run(&hook_passes[x_arm], cells_scene, 1, {}, true);
          const FogRun plain = fog_run(&plain_passes[x_arm], cells_scene, 1, {}, false);
          CHECK(!run.glow.empty() && !plain.glow.empty());
          if (run.glow != plain.glow || run.shares != plain.shares) unit_line(false, false, "(ii)'s print: the hook build's frame 1 is not the plain build's");
          for (const TexelSet& set : sets) {
            double largest = 0.0;
            for (const size_t texel : set.texels) {
              const Row pick = row_at(run.samples, texel * GLOW_SAMPLES * 2);
              if (pick[0] >= 32.f) continue;
              const CpuChord chord = chord_of(texel_ray(texel, 0.0), cell_lights[static_cast<size_t>(pick[0])]);
              largest = std::max(largest, std::max(std::abs(pick[2] - chord.ta), std::abs(pick[3] - chord.tb)) / (chord.tb - chord.ta));
            }
            std::printf("(ii) set %s: the hook's [ta, tb] against the CPU chord, largest gap / length %.3e\n", set.name.c_str(), largest);
          }
        }
      }
      // (viii) a half-shadowed chord, every arm: one light (reach 5) 1.5 m off the centre texel's ray at s0, a wall 30 m
      // out; an occluder quad 0.75 m off the ray (0.75 m from the light: past LIGHT_CLEARANCE) hides it from the ray beyond
      // t_e, at a share of the centre texel's chord; every texel whose chord the occluder cuts. s0 15 m, t_e at 0.25 and
      // 0.75 (smooth) and at 0.25 linear (d_r970_rrg4r_fix S1); s0 27 m, t_e at 0.25, the wall inside the chord (the
      // centre texel's [22.2, 31.8] clipped at the range 30; min(t, last) read: S2).
      if (run_case("viii")) {
        const Vec3 world_up = {0.0, 1.0, 0.0};
        const Vec3 off_ray = Normalize({world_up.x - centre_direction.x * Dot(world_up, centre_direction),
                                        world_up.y - centre_direction.y * Dot(world_up, centre_direction),
                                        world_up.z - centre_direction.z * Dot(world_up, centre_direction)});
        const Vec3 side = Cross(centre_direction, off_ray);
        const double half_chord = std::sqrt(25.0 - 1.5 * 1.5);
        struct HalfShadowed {
          double s0;
          double share;
          bool linear;
          const char* name;
        };
        for (const HalfShadowed& config : {HalfShadowed{15.0, 0.25, false, "(viii) half-shadowed at 0.25"}, HalfShadowed{15.0, 0.75, false, "(viii) half-shadowed at 0.75"},
                                           HalfShadowed{15.0, 0.25, true, "(viii) half-shadowed at 0.25, linear"},
                                           HalfShadowed{27.0, 0.25, false, "(viii) wall inside the chord, half-shadowed at 0.25"}}) {
          const std::vector<CpuLight> case_lights = {{.at = {camera.x + centre_direction.x * config.s0 + off_ray.x * 1.5, camera.y + centre_direction.y * config.s0 + off_ray.y * 1.5,
                                                             camera.z + centre_direction.z * config.s0 + off_ray.z * 1.5},
                                                      .reach = 5.0, .colour = {3.0, 2.0, 1.0}, .linear = config.linear}};
          const double chord_start = config.s0 - half_chord;
          const double edge = chord_start + config.share * (std::min(config.s0 + half_chord, 30.0) - chord_start);
          const double cut = 0.5 * (edge + config.s0);  // where the segment from the edge's point to the light crosses 0.75 m
          const std::vector<CpuQuad> quads = {{.centre = {camera.x + centre_direction.x * (cut + 20.0) + off_ray.x * 0.75,
                                                          camera.y + centre_direction.y * (cut + 20.0) + off_ray.y * 0.75,
                                                          camera.z + centre_direction.z * (cut + 20.0) + off_ray.z * 0.75},
                                               .u = {centre_direction.x * 20.0, centre_direction.y * 20.0, centre_direction.z * 20.0},
                                               .v = {side.x * 20.0, side.y * 20.0, side.z * 20.0}}};
          std::vector<std::array<float, 3>> occluder;
          quad(&occluder, quads[0].centre, quads[0].u, quads[0].v);
          const Scene occluder_scene = build_scene(occluder);
          const GlowScene glow_scene = {.positions = near_wall_texture.Get(), .tlas = occluder_scene.tlas.Get(), .sun = dark_sun_texture.Get(),
                                        .lights = rows_of(case_lights), .colours = colours_of(case_lights), .kinds = kinds_of(case_lights)};
          size_t clipped = 0;
          const std::vector<TexelSet> sets = sets_by_rule({"cut chords"}, 30.0, case_lights, quads, [&](const CpuRay& ray, double* h_over_w) {
            int edges = 0;
            light_integral(ray, case_lights[0], quads, &edges);
            const CpuChord chord = chord_of(ray, case_lights[0]);
            *h_over_w = chord.h / case_lights[0].reach;
            clipped += (edges > 0 && chord.tb >= ray.range) ? 1 : 0;
            return (edges > 0) ? 0 : -1;
          });
          std::printf("%s: %zu of the set's texels end their chord at the wall\n", config.name, clipped);
          for (size_t arm = 0; arm < arms.size(); ++arm) judge_means(config.name, arm, glow_scene, sets);
        }
      }
      // (iv)'s pair (also (v)'s, (vi)'s and (ix)'s): a light blocked along its whole chord (a 1.2 m box around it) beside a
      // visible one, both reach 8, 40 m out and 6 m apart.
      std::vector<CpuLight> pair_lights = {{.at = {camera.x + forward.x * 40.0 + right.x * 3.0, camera.y + forward.y * 40.0 + right.y * 3.0, camera.z + forward.z * 40.0 + right.z * 3.0},
                                            .reach = 8.0, .colour = {3.0, 2.0, 1.0}},
                                           {.at = {camera.x + forward.x * 40.0 - right.x * 3.0, camera.y + forward.y * 40.0 - right.y * 3.0, camera.z + forward.z * 40.0 - right.z * 3.0},
                                            .reach = 8.0, .colour = {3.0, 2.0, 1.0}}};
      const Vec3 blocked = pair_lights[1].at;
      const std::vector<CpuQuad> box = {{.centre = {blocked.x + 0.6, blocked.y, blocked.z}, .u = {0.0, 0.6, 0.0}, .v = {0.0, 0.0, 0.6}},
                                        {.centre = {blocked.x - 0.6, blocked.y, blocked.z}, .u = {0.0, 0.6, 0.0}, .v = {0.0, 0.0, 0.6}},
                                        {.centre = {blocked.x, blocked.y + 0.6, blocked.z}, .u = {0.6, 0.0, 0.0}, .v = {0.0, 0.0, 0.6}},
                                        {.centre = {blocked.x, blocked.y - 0.6, blocked.z}, .u = {0.6, 0.0, 0.0}, .v = {0.0, 0.0, 0.6}},
                                        {.centre = {blocked.x, blocked.y, blocked.z + 0.6}, .u = {0.6, 0.0, 0.0}, .v = {0.0, 0.6, 0.0}},
                                        {.centre = {blocked.x, blocked.y, blocked.z - 0.6}, .u = {0.6, 0.0, 0.0}, .v = {0.0, 0.6, 0.0}}};
      std::vector<std::array<float, 3>> box_triangles;
      for (const CpuQuad& face : box) quad(&box_triangles, face.centre, face.u, face.v);
      const Scene box_scene = build_scene(box_triangles);
      const GlowScene pair_scene = {.positions = sky_texture.Get(), .tlas = box_scene.tlas.Get(), .sun = dark_sun_texture.Get(),
                                    .lights = rows_of(pair_lights), .colours = colours_of(pair_lights)};
      // (iv): PX equals the visible light's own mean every frame (the blocked adds exactly 0) where the visible one is big
      // (CPU p >= 0.2), within 2^-10 where its h / w <= 0.93 [OURS, float rules (d_r970_rrg4r_fix S6): a toward-zero FP16
      // store reaches 8.5e-4 at (3, 2, 1), J's float32 error 5e-5 at h / w 0.93; past 0.93 J's float error grows to 14 % at
      // h / w 0.994, a float effect, not the rule's]; on the same texels at every h / w, each frame within one FP16 step of
      // frame 1's value (S6: J's float error cancels there); X's and PX's means within 0.5 %. Texels: rays across both
      // chords, outside the box, the visible light seen along its whole chord.
      if (run_case("iv")) {
        std::vector<double> visible_alone(fog_texels, -1.0);  // the visible light's own reference where the texel is in the set
        std::vector<double> big_share(fog_texels, 0.0);       // the visible light's CPU pick probability
        const std::vector<TexelSet> sets = sets_by_rule({"both chords"}, 0.0, pair_lights, box, [&](const CpuRay& ray, double* h_over_w) {
          const CpuChord seen = chord_of(ray, pair_lights[0]);
          const CpuChord hidden = chord_of(ray, pair_lights[1]);
          if (seen.tb <= seen.ta || hidden.tb <= hidden.ta || hidden.h < 1.1) return -1;
          int edges = 0;
          if (light_integral(ray, pair_lights[1], box, &edges) != 0.0) return -1;
          light_integral(ray, pair_lights[0], box, &edges);
          if (edges > 0) return -1;
          *h_over_w = seen.h / pair_lights[0].reach;
          return 0;
        });
        for (size_t i = 0; i < sets[0].texels.size(); ++i) {
          const size_t texel = sets[0].texels[i];
          const CpuRay ray = texel_ray(texel, 0.0);
          int edges = 0;
          const double seen = light_integral(ray, pair_lights[0], {}, &edges);
          const double hidden = light_integral(ray, pair_lights[1], {}, &edges);
          visible_alone[texel] = sets[0].reference[i];
          big_share[texel] = seen / (seen + hidden);
        }
        for (const char* label : {"glow arm X", "glow arm PX"}) {
          if (const size_t arm = arm_index(label); arm < arms.size()) judge_means("(iv) blocked beside visible", arm, pair_scene, sets);
        }
        if (const size_t px = arm_index("glow arm PX"); px < arms.size()) {
          size_t judged = 0;
          size_t off = 0;
          size_t steady_judged = 0;
          size_t unsteady = 0;
          double worst = 0.0;
          size_t worst_texel = 0;
          std::vector<std::array<uint16_t, 3>> first_bits(sets[0].texels.size());
          const uint32_t frames = ((smoke_frames > 0) ? smoke_frames : 1024);
          for (uint32_t frame = 1; frame <= frames; ++frame) {
            const FogRun run = fog_run(&plain_passes[px], pair_scene, frame, {}, false);
            CHECK(!run.glow.empty());
            for (size_t i = 0; i < sets[0].texels.size(); ++i) {
              const size_t texel = sets[0].texels[i];
              if (big_share[texel] < 0.2) continue;
              bool steady = true;
              for (int channel = 0; channel < 3; ++channel) {
                uint16_t bits = 0;
                std::memcpy(&bits, run.glow.data() + texel * 8 + channel * 2, 2);
                if (frame == 1) {
                  first_bits[i][channel] = bits;
                } else {
                  steady = steady && std::abs(int{bits} - int{first_bits[i][channel]}) <= 1;
                }
              }
              if (frame > 1) {
                ++steady_judged;
                unsteady += steady ? 0 : 1;
              }
              if (sets[0].h_over_w[i] > 0.93) continue;
              ++judged;
              const double ratio = glow_lum3(run.glow, texel) / visible_alone[texel];
              if (std::abs(ratio - 1.0) > worst) {
                worst = std::abs(ratio - 1.0);
                worst_texel = texel;
              }
              off += (std::abs(ratio - 1.0) > 9.765625e-4) ? 1 : 0;  // 2^-10: FP16's storage and J's float error
            }
          }
          const CpuRay worst_ray = texel_ray(worst_texel, 0.0);
          std::printf("(iv) PX's worst texel (%zu, %zu): the visible light's p %.4f, h %.4f, its chord [%.4f, %.4f]; the hidden light's h %.4f\n",
                      worst_texel % fog_width, worst_texel / fog_width, big_share[worst_texel], chord_of(worst_ray, pair_lights[0]).h,
                      chord_of(worst_ray, pair_lights[0]).ta, chord_of(worst_ray, pair_lights[0]).tb, chord_of(worst_ray, pair_lights[1]).h);
          char line[300];
          std::snprintf(line, sizeof(line), "(iv) PX: the visible light's own mean every frame where it is big: %zu texel-frames, %zu off by more "
                        "than 2^-10 (worst %.2e)%s", judged, off, worst, (smoke_frames > 0) ? " SMOKE (not judged)" : "");
          unit_line(smoke_frames == 0 && judged > 0, off == 0, line);
          std::snprintf(line, sizeof(line), "(iv) PX: within one FP16 step of its frame-1 value every frame where the visible light is big (every h / w): "
                        "%zu texel-frames, %zu off%s", steady_judged, unsteady, (smoke_frames > 0) ? " SMOKE (not judged)" : "");
          unit_line(smoke_frames == 0 && steady_judged > 0, unsteady == 0, line);
        }
      }
      // (iii) near passes: lights (reach 1) 20 m along three texels' rays at h 1 mm, 5 cm and 0.999: every frame finite;
      // every sample's t inside [ta, tb] (the hook's record, every arm with a pdf); X every frame <= (Q / R) max(c / lum),
      // PX x (1 + m / N) (d_r970_rrg4r_fix M1), M's largest printed; the hook build's un-forced frames equal the plain
      // build's bit for bit and the record's invariants hold on every hooked frame (M3), else INVALID. The same at a forced
      // cap of 2 (X, PX) and at a forced eta of 0 and 1 - 2^-24 (X, M, PX: y = 0 and 1 on each light's end samples, where M's
      // clamp acts, S4; 4 frames [OURS: every frame puts y at both ends of every light]): t inside and finite, no mean or
      // bound read there.
      if (run_case("iii")) {
        std::vector<CpuLight> near_lights;
        const std::array<std::pair<int, double>, 3> passes = {{{0, 0.001}, {40, 0.05}, {-40, 0.999}}};
        for (const auto& [shift, h] : passes) {
          const Vec3 toward = pixel_direction((fog_width / 2 + shift) * 4 + 2, fog_height / 2 * 4 + 2);
          const Vec3 world_up = {0.0, 1.0, 0.0};
          const Vec3 off_ray = Normalize({world_up.x - toward.x * Dot(world_up, toward), world_up.y - toward.y * Dot(world_up, toward),
                                          world_up.z - toward.z * Dot(world_up, toward)});
          near_lights.push_back({.at = {camera.x + toward.x * 20.0 + off_ray.x * h, camera.y + toward.y * 20.0 + off_ray.y * h, camera.z + toward.z * 20.0 + off_ray.z * h},
                                 .reach = 1.0, .colour = {3.0, 2.0, 1.0}});
        }
        const GlowScene near_scene = {.positions = sky_texture.Get(), .tlas = open_scene.tlas.Get(), .sun = dark_sun_texture.Get(),
                                      .lights = rows_of(near_lights), .colours = colours_of(near_lights)};
        // The texels with a chord: X's bound (Q / R) max(c / lum) per channel, and PX's factor 1 + m / N with m = min(big
        // runs, small runs) of the texel's lights with a chord in light order, big = N p_k >= 1 + 2^-16 (PX's rule). A light
        // within the float window of the margin counts either way, the largest m kept [OURS: float rule: the CPU's p_k against
        // the shader's float32 one: J's float32 error, at most 1.7e-5 m a light (Fable rrg-4r N12), doubled, plus the CDF's
        // 2^-20].
        std::vector<size_t> chord_texels;
        std::vector<std::array<double, 3>> bound;
        std::vector<double> px_factor;
        size_t mixed_texels = 0;
        for (size_t texel = 0; texel < fog_texels; ++texel) {
          const CpuRay ray = texel_ray(texel, 0.0);
          double total = 0.0;
          double luminances = 0.0;
          std::array<double, 3> ratio = {};
          std::vector<double> weights;  // q_k of the lights with a chord, in light order
          for (const CpuLight& light : near_lights) {
            const CpuChord chord = chord_of(ray, light);
            if (chord.tb <= chord.ta) continue;
            int edges = 0;
            const double luminance = 0.2126 * light.colour[0] + 0.7152 * light.colour[1] + 0.0722 * light.colour[2];
            weights.push_back(luminance * light_integral(ray, light, {}, &edges));
            total += weights.back();
            luminances += luminance;
            for (int channel = 0; channel < 3; ++channel) ratio[channel] = std::max(ratio[channel], light.colour[channel] / luminance);
          }
          if (total <= 0.0) continue;
          const double window = GLOW_SAMPLES * (9.5367431640625e-7 + 2.0 * 1.7e-5 * luminances / total);
          std::vector<int> kinds;  // 1 big, 0 small, -1 either
          for (const double q : weights) {
            const double over = GLOW_SAMPLES * q / total - (1.0 + 1.52587890625e-5);
            kinds.push_back((over >= window) ? 1 : ((over < -window) ? 0 : -1));
          }
          const size_t either = static_cast<size_t>(std::count(kinds.begin(), kinds.end(), -1));
          CHECK(either <= 16);
          size_t m = 0;
          for (uint32_t choice = 0; choice < (1u << either); ++choice) {
            std::array<size_t, 2> runs = {};
            int previous = -1;
            uint32_t bit = 0;
            for (const int kind : kinds) {
              int resolved = kind;
              if (kind < 0) {
                resolved = static_cast<int>((choice >> bit) & 1u);
                ++bit;
              }
              runs[resolved] += (resolved != previous) ? 1 : 0;
              previous = resolved;
            }
            m = std::max(m, std::min(runs[0], runs[1]));
          }
          mixed_texels += (m > 0) ? 1 : 0;
          chord_texels.push_back(texel);
          bound.push_back({total / ray.range * ratio[0], total / ray.range * ratio[1], total / ray.range * ratio[2]});
          px_factor.push_back(1.0 + static_cast<double>(m) / GLOW_SAMPLES);
        }
        const size_t first_row = chord_texels.front() / fog_width;
        const size_t last_row = chord_texels.back() / fog_width;
        const uint64_t record_offset = first_row * fog_width * GLOW_SAMPLES * 2 * sizeof(Row);
        const uint64_t record_size = (last_row - first_row + 1) * fog_width * GLOW_SAMPLES * 2 * sizeof(Row);
        std::printf("(iii) %zu texels with a chord (%zu with m > 0: PX's bound x (1 + m / N) there), rows %zu-%zu read back\n", chord_texels.size(),
                    mixed_texels, first_row, last_row);
        struct NearRun {
          float cap;
          float eta;
          const char* name;
        };
        for (size_t arm = 0; arm < arms.size(); ++arm) {
          const std::string label = arms[arm].label;
          const bool inverts = label == "glow arm X" || label == "glow arm PX";
          const bool has_pdf = arms[arm].picks;  // X, M, PX
          for (const NearRun& near_run : {NearRun{-1.f, -1.f, ""}, NearRun{2.f, -1.f, " at a forced cap of 2"}, NearRun{-1.f, 0.f, " at a forced eta of 0"},
                                          NearRun{-1.f, 1.f - 5.9604644775390625e-8f, " at a forced eta of 1 - 2^-24"}}) {
            const bool forced_cap = near_run.cap > 0.f;
            const bool forced_eta = near_run.eta >= 0.f;
            if ((forced_cap && !inverts) || (forced_eta && !has_pdf)) continue;
            const bool unforced = !forced_cap && !forced_eta;
            size_t not_finite = 0;
            size_t outside = 0;
            size_t over = 0;
            size_t twin_differ = 0;
            size_t record_broken = 0;
            double largest_share = 0.0;  // the largest glow / its arm's bound (M: / X's bound, printed)
            const uint32_t frames = (forced_eta ? 4 : ((smoke_frames > 0) ? smoke_frames : 1024));
            for (uint32_t frame = 1; frame <= frames; ++frame) {
              // The record (pick arms) over the chord texels' rows only, its sentinel there.
              const FogRun run = fog_run(&hook_passes[arm], near_scene, frame, {.eta = near_run.eta, .cap = near_run.cap}, arms[arm].picks, record_offset,
                                         record_size);
              CHECK(!run.glow.empty());
              if (unforced) {
                const FogRun plain = fog_run(&plain_passes[arm], near_scene, frame, {}, false);
                CHECK(!plain.glow.empty());
                twin_differ += (plain.glow != run.glow || plain.shares != run.shares) ? 1 : 0;
              }
              for (size_t texel = 0; texel < fog_texels; ++texel) {
                for (int channel = 0; channel < 3; ++channel) not_finite += std::isfinite(half_at(run.glow, texel * 4 + channel)) ? 0 : 1;
              }
              if (unforced && (inverts || has_pdf)) {
                for (size_t i = 0; i < chord_texels.size(); ++i) {
                  const double factor = ((label == "glow arm PX") ? px_factor[i] : 1.0);
                  for (int channel = 0; channel < 3; ++channel) {
                    const double value = half_at(run.glow, chord_texels[i] * 4 + channel);
                    // Slack [OURS: float rules (d_r970_rrg4r_fix S5)]: 2^-9 relative, 4 x FP16's half step (the store's
                    // rounding); 1e-6 absolute, about 4 x J's float32 error's reach into the bound here (2 lights x 2.14 x
                    // 1.7e-5 m / 400 m x 1.40 = 2.6e-7; Fable rrg-4r N10 / N12).
                    over += (inverts && value > bound[i][channel] * factor * (1.0 + 1.953125e-3) + 1e-6) ? 1 : 0;
                    largest_share = std::max(largest_share, value / (bound[i][channel] * factor));
                  }
                }
              }
              if (!arms[arm].picks) continue;
              size_t broken = 0;
              record_broken += record_holds(run.samples, &broken) ? 0 : 1;
              for (const size_t texel : chord_texels) {
                for (uint32_t sample = 0; sample < GLOW_SAMPLES; ++sample) {
                  const Row pick = row_at(run.samples, ((texel - first_row * fog_width) * GLOW_SAMPLES + sample) * 2);
                  if (pick[0] >= 32.f) continue;
                  not_finite += std::isfinite(pick[1]) ? 0 : 1;
                  outside += (pick[1] < pick[2] || pick[1] > pick[3]) ? 1 : 0;
                }
              }
            }
            const std::string share_text = ((unforced && (inverts || has_pdf)) ? std::to_string(largest_share) : std::string("-"));
            char line[400];
            std::snprintf(line, sizeof(line), "(iii) near passes %s%s: %u frames; %zu not finite, %zu samples' t outside [ta, tb], %zu channels over "
                          "the bound (largest glow / bound %s%s); hook = plain on %s, record %s%s", label.c_str(), near_run.name, frames, not_finite,
                          outside, over, share_text.c_str(), (label == "glow arm M") ? ", X's bound, printed" : "",
                          unforced ? ((twin_differ == 0) ? "every frame" : "NOT every frame") : "- (forced)",
                          !arms[arm].picks ? "-" : ((record_broken == 0) ? "holds" : "BROKEN"),
                          (!forced_eta && smoke_frames > 0) ? " SMOKE (not judged)" : "");
            unit_line((forced_eta || smoke_frames == 0) && twin_differ == 0 && record_broken == 0, not_finite == 0 && outside == 0 && over == 0, line);
          }
        }
      }
      // (v) PX: at a forced xi of 0 and 1 - 2^-20, every big light (CPU p >= 0.13 on (iv)'s pair, the box gone from the
      // reading: n_k counts the picks) gets >= 1 sample, the record's invariants holding (else INVALID, M3); and with no big
      // light (32 lights 1 m apart 40 m out, reach 10: CPU p < 0.12 for every light) PX's glow is X's bit for bit (stands
      // in for the PX-S row).
      if (const size_t px = arm_index("glow arm PX"); run_case("v") && px < arms.size() && arm_index("glow arm X") < arms.size()) {
        size_t judged = 0;
        size_t missed = 0;
        bool records_hold = true;
        for (const float xi : {0.f, 1.f - 9.5367431640625e-7f}) {
          const FogRun run = fog_run(&hook_passes[px], pair_scene, 1, {.xi = xi}, true);
          CHECK(!run.glow.empty());
          size_t broken = 0;
          records_hold = records_hold && record_holds(run.samples, &broken);
          for (size_t texel = 0; texel < fog_texels; ++texel) {
            const CpuRay ray = texel_ray(texel, 0.0);
            double q_sum = 0.0;
            std::array<double, 2> q = {};
            for (size_t light = 0; light < 2; ++light) {
              int edges = 0;
              q[light] = light_integral(ray, pair_lights[light], {}, &edges);
              q_sum += q[light];
            }
            for (size_t light = 0; light < 2 && q_sum > 0.0; ++light) {
              if (q[light] / q_sum < 0.13) continue;
              ++judged;
              bool picked = false;
              for (uint32_t sample = 0; sample < GLOW_SAMPLES; ++sample) picked = picked || row_at(run.samples, (texel * GLOW_SAMPLES + sample) * 2)[0] == static_cast<float>(light);
              missed += picked ? 0 : 1;
            }
          }
        }
        unit_line(judged > 0 && records_hold, missed == 0, "(v) PX: big lights at a forced xi of 0 and 1 - 2^-20: " + std::to_string(judged) + " judged, " +
                                                              std::to_string(missed) + " without a sample; record " + (records_hold ? "holds" : "BROKEN"));
        std::vector<CpuLight> crowd;
        for (int row_index = 0; row_index < 4; ++row_index) {
          for (int column = 0; column < 8; ++column) {
            const double x = column - 3.5;
            const double y = row_index - 1.5;
            crowd.push_back({.at = {camera.x + forward.x * 40.0 + right.x * x + up.x * y, camera.y + forward.y * 40.0 + right.y * x + up.y * y,
                                    camera.z + forward.z * 40.0 + right.z * x + up.z * y},
                             .reach = 10.0, .colour = {3.0, 2.0, 1.0}});
          }
        }
        const GlowScene crowd_scene = {.positions = sky_texture.Get(), .tlas = open_scene.tlas.Get(), .sun = dark_sun_texture.Get(),
                                       .lights = rows_of(crowd), .colours = colours_of(crowd)};
        const FogRun as_x = fog_run(&plain_passes[arm_index("glow arm X")], crowd_scene, 1, {}, false);
        const FogRun as_px = fog_run(&plain_passes[px], crowd_scene, 1, {}, false);
        CHECK(!as_x.glow.empty() && !as_px.glow.empty());
        size_t compared = 0;
        size_t differ = 0;
        for (size_t texel = 0; texel < fog_texels; ++texel) {
          const CpuRay ray = texel_ray(texel, 0.0);
          std::vector<double> q;
          for (const CpuLight& light : crowd) {
            int edges = 0;
            q.push_back(light_integral(ray, light, {}, &edges));
          }
          const double q_sum = std::accumulate(q.begin(), q.end(), 0.0);
          if (q_sum <= 0.0 || *std::max_element(q.begin(), q.end()) / q_sum >= 0.12) continue;
          ++compared;
          differ += (std::memcmp(as_x.glow.data() + texel * 8, as_px.glow.data() + texel * 8, 8) != 0) ? 1 : 0;
        }
        unit_line(compared >= 1024, differ == 0, "(v) PX without a big light = X bit for bit: " + std::to_string(compared) + " texels, " +
                                                     std::to_string(differ) + " differ");
      }
      // (vi) floats at a forced xi of 1 - 2^-20 and 1 - 2^-24 (Random's largest, which the clamp maps), every pick arm, on
      // (ii)'s and (iv)'s scenes: the record's invariants (no k 32, the n_k, the last-light rule, every u_i in its stratum)
      // and u_i = (i + min(xi, 1 - 2^-20)) / N bit for bit.
      for (size_t arm = 0; arm < arms.size() && run_case("vi"); ++arm) {
        if (!arms[arm].picks) continue;
        for (const GlowScene* glow_scene : {&cells_scene, &pair_scene}) {
          for (const float xi : {1.f - 9.5367431640625e-7f, 1.f - 5.9604644775390625e-8f}) {
            const FogRun run = fog_run(&hook_passes[arm], *glow_scene, 1, {.xi = xi}, true);
            CHECK(!run.glow.empty());
            size_t broken = 0;
            const bool holds = record_holds(run.samples, &broken);
            size_t dropped_samples = 0;
            size_t u_off = 0;
            const float clamped = std::min(xi, 1.f - 9.5367431640625e-7f);
            for (size_t texel = 0; texel < fog_texels; ++texel) {
              for (uint32_t sample = 0; sample < GLOW_SAMPLES; ++sample) {
                const size_t index = (texel * GLOW_SAMPLES + sample) * 2;
                dropped_samples += (row_at(run.samples, index)[0] == 32.f) ? 1 : 0;
                const float expected = (static_cast<float>(sample) + clamped) / static_cast<float>(GLOW_SAMPLES);
                u_off += (bits_of(row_at(run.samples, index + 1)[3]) != bits_of(expected)) ? 1 : 0;
              }
            }
            char line[300];
            std::snprintf(line, sizeof(line), "(vi) %s, %s scene, forced xi 1 - %.3g: record %s, %zu dropped, %zu u_i not (i + xi) / N", arms[arm].label,
                          (glow_scene == &cells_scene) ? "(ii)'s" : "(iv)'s", 1.0 - xi, holds ? "holds" : "BROKEN", dropped_samples, u_off);
            unit_line(true, holds && dropped_samples == 0 && u_off == 0, line);
          }
        }
      }
      // (ix) a light with a NaN position (d_r970_rrg4r_fix S3): (iv)'s pair with a third light at NaN, last; every arm's glow
      // equals the pair's bit for bit and is finite (no chord: q 0; REF's falloff 0), one frame, plain builds.
      if (run_case("ix")) {
        GlowScene nan_scene = pair_scene;
        const float not_a_number = std::numeric_limits<float>::quiet_NaN();
        nan_scene.lights.push_back({not_a_number, not_a_number, not_a_number, 8.f});
        nan_scene.colours.push_back({3.f, 2.f, 1.f, 0.f});
        for (size_t arm = 0; arm < arms.size(); ++arm) {
          const FogRun pair = fog_run(&plain_passes[arm], pair_scene, 1, {}, false);
          const FogRun with_nan = fog_run(&plain_passes[arm], nan_scene, 1, {}, false);
          CHECK(!pair.glow.empty() && !with_nan.glow.empty());
          size_t differ = 0;
          size_t not_finite = 0;
          for (size_t texel = 0; texel < fog_texels; ++texel) {
            differ += (std::memcmp(pair.glow.data() + texel * 8, with_nan.glow.data() + texel * 8, 8) != 0) ? 1 : 0;
            for (int channel = 0; channel < 3; ++channel) not_finite += std::isfinite(half_at(with_nan.glow, texel * 4 + channel)) ? 0 : 1;
          }
          unit_line(true, differ == 0 && not_finite == 0, std::string("(ix) a NaN light beside (iv)'s pair, ") + arms[arm].label + ": " + std::to_string(differ) +
                                                              " texels differ from the pair's, " + std::to_string(not_finite) + " channels not finite");
        }
      }
      const bool filtered = arms_filtered || !wanted_cases.empty();
      if (filtered) std::printf("FAIL 6: RENODX_TW_GLOW_ARMS or RENODX_TW_GLOW_CASES set (a mutant run), never a pass\n");
      const bool passed = units_valid && units_hold && smoke_frames == 0 && !filtered;
      std::printf("%s 6 the glow's shader unit (d_r970_glow 6.6 (c))%s\n", passed ? "PASS" : (units_valid ? "FAIL" : "INVALID"),
                  (smoke_frames > 0) ? ": SMOKE run, not judged" : "");
      if (!passed) ++failures;
    }
  }

  // Part 5: wave 3's fixes (fx3_ 11-26), the same in either mode: the fixed helper's values must hold and its control
  // (the old rule, by its test bit or CONTROL_* build) must fail them. ReuseTexel (-D REUSE -D REUSE_TESTS: its bits read)
  // over the 4K view's bounce texels on a floor (y 0, normal +y, 5 cm apart), their reservoirs written here; the
  // scene one far triangle (nothing blocks the final rays).
  // X06: a thin card (the plane x 0, 1 m up) whose samples the left half made (its normal toward them, -x); the right half
  // has none. Fixed: no right texel takes a card sample (0, saturate's Jacobian 0, cut). CONTROL abs (the
  // REUSE_TEST_JACOBIAN_SATURATE bit): the right texels lit by the card's back.
  // X02: every texel's sample 1.5 m straight up (normal -y), the light 1 in odd columns, 0 in even ones; bounce_range
  // 1.5005 m, so every neighbour's sample lies past this receiver's FirstRange. Fixed: the even texels 0. CONTROL
  // (CONTROL_TARGET_PAST_RANGE): lit by their neighbours'.
  // X11: rt_path.hlsli StoredHalf of k + 0.75 ULP through a typed R16_FLOAT store reads back as the nearest half (k + 1);
  // CONTROL f32tof16 (toward zero, as the 5090's typed store: pdi5_'s f16store) reads back k. The device's own typed store
  // of the float: reported only.
  // X12: rt_sun.hlsli SunRay at its 1e4 m limit, from a cloth sheet (one record, RECORD_THIN) under a roof of the same
  // record 1 m up and 64 bands of it, flat at 9,999.87 m up to 10,000.122 m (4 mm apart), the sun straight up.
  // Sheet path (Banners Without Self-Shadows + Light Through Leaves): the roof is the sheet's own within SHEET_SELF_REACH,
  // passed; a band met (sun_rays' blocker distance > 0, at most 1e4) passes THIN_TRANSMITTANCE, one layer, also where it
  // lies within 1 cm of TMax = 1e4 (met + 1 cm >= 1e4 in float: the ray stops there, the guard's own case, which must
  // occur; the old clamp TMin = TMax met the band again on WARP until THIN_HITS, 0); a band past 1e4 lit (1, no blocker).
  // The same scene without Banners Without Self-Shadows takes the Light Through Leaves path: the roof counts (blocker
  // ~1 m, 0.35), under a met band 0.35 x 0.35 (its stop in the same at-limit texels). Each path fails the other's values:
  // the sheet pick is shown to run. No case: LeafHit's guard (needs a LEAVES-mask instance, build_scene makes mask 1
  // only). No CONTROL of either loop's stop: the old clamp's repeat hit is outside the triangle rule TMin < t < TMax
  // (DXR functional spec, Ray extents), not a value a device must show (the GPU never met a band at 1e4).
  if (run_part('5')) {
    constexpr float STEP = 0.05f;
    constexpr uint32_t REUSE_FRAMES = 16;
    constexpr uint32_t REUSE_TEST_JACOBIAN_SATURATE = 4096u;  // rt_reuse_bits.h (X06: today's abs)
    struct Held {
      std::array<float, 3> hit = {};
      std::array<float, 3> normal = {};  // 0: none
      float light = 0.f;
      float count = 0.f;
    };
    // rt_scene.hlsli OctahedralEncode (never 0 for a normal: StoreReservoir's max(..., 1)).
    const auto octahedral = [](const std::array<float, 3>& n) {
      const float sum = std::abs(n[0]) + std::abs(n[1]) + std::abs(n[2]);
      float x = n[0] / sum;
      float y = n[1] / sum;
      if (n[2] / sum < 0.f) {
        const float folded_x = (1.f - std::abs(y)) * ((x >= 0.f) ? 1.f : -1.f);
        y = (1.f - std::abs(x)) * ((y >= 0.f) ? 1.f : -1.f);
        x = folded_x;
      }
      const int32_t qx = static_cast<int32_t>(std::lround(std::clamp(x, -1.f, 1.f) * 32767.f));
      const int32_t qy = static_cast<int32_t>(std::lround(std::clamp(y, -1.f, 1.f) * 32767.f));
      return std::max((static_cast<uint32_t>(qx) & 0xFFFFu) | (static_cast<uint32_t>(qy) << 16), 1u);
    };
    const auto half_bits = [](float value) { return static_cast<uint32_t>(DirectX::PackedVector::XMConvertFloatToHalf(value)); };
    std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
    std::vector<std::array<float, 4>> origins(positions.size());
    const std::vector<std::array<float, 4>> normals(positions.size(), {0.f, 1.f, 0.f, 0.f});
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const float world_x = (x - (WIDTH - 1) * 0.5f) * STEP;
        const float world_z = (y - (HEIGHT - 1) * 0.5f) * STEP;
        positions[size_t{y} * WIDTH + x] = {world_x, 0.f, world_z, 10.f};
        origins[size_t{y} * WIDTH + x] = {world_x, 0.001f, world_z, 10.f};
      }
    }
    std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
    sun[1] = {0.f, 10.f, 0.f, 1.f};
    ComPtr<ID3D12Resource> positions_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> origins_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> normals_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> samples_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> data_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
    // the helper's format
    ComPtr<ID3D12Resource> bounce_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    fill(positions_texture.Get(), positions.data(), 16);
    fill(origins_texture.Get(), origins.data(), 16);
    fill(normals_texture.Get(), normals.data(), 16);
    fill(sun_texture.Get(), sun.data(), 16);
    CHECK(execute());
    std::vector<std::array<float, 3>> far_away;
    quad(&far_away, {0.0, -100.0, 0.0}, {0.5, 0.0, 0.0}, {0.0, 0.0, 0.5});
    const Scene far_scene = build_scene(far_away);
    // `held` (a texel's reservoir: W 1) through ReuseTexel over the frames: the bounce's red at the texels `measured`
    // picks, their largest and mean.
    const auto reuse_run = [&](Pass* pass, const std::vector<Held>& held, float bounce_range, uint32_t reuse_tests, const auto& measured) {
      std::vector<std::array<float, 4>> samples(held.size());
      std::vector<std::array<uint32_t, 4>> data(held.size());
      for (size_t texel = 0; texel < held.size(); ++texel) {
        const Held& h = held[texel];
        samples[texel] = {h.hit[0], h.hit[1], h.hit[2], (h.count > 0.f) ? 1.f : 0.f};
        const bool has_normal = h.normal[0] != 0.f || h.normal[1] != 0.f || h.normal[2] != 0.f;
        data[texel] = {half_bits(h.light) | (half_bits(h.light) << 16), half_bits(h.light) | (static_cast<uint32_t>(h.count) << 16),
                       has_normal ? octahedral(h.normal) : 0u, octahedral({0.f, 1.f, 0.f})};
      }
      fill(samples_texture.Get(), samples.data(), 16);
      fill(data_texture.Get(), data.data(), 16);
      execute();
      bind_pass(pass, {{"scene", far_scene.tlas.Get()},
                       {"positions", positions_texture.Get()},
                       {"sun", sun_texture.Get()},
                       {"surface_origins", origins_texture.Get()},  // F-T1K's two sets (u86): both this one
                       {"surface_normal", normals_texture.Get()},
                       {"reuse_samples", samples_texture.Get()},
                       {"reuse_data", data_texture.Get()},
                       {"bounce", bounce_texture.Get()}});
      set_uint(pass, "Settings", "width", WIDTH);
      set_uint(pass, "Settings", "height", HEIGHT);
      set_uint(pass, "Paths", "bounce_width", WIDTH);
      set_uint(pass, "Paths", "bounce_height", HEIGHT);
      set_uint(pass, "Paths", "bounce_scale", 1);
      set_float(pass, "Paths", "bounce_range", bounce_range);
      set_float(pass, "Paths", "sky_range", bounce_range);
      set_uint(pass, "Paths", "reuse_tests", reuse_tests);
      Stats stats;
      double largest = 0.0;
      for (uint32_t frame = 1; frame <= REUSE_FRAMES; ++frame) {
        set_uint(pass, "Settings", "frame", frame);
        if (!dispatch(pass, WIDTH, HEIGHT)) return std::array<double, 2>{-1.0, -1.0};
        const std::vector<uint8_t> bounce = read(bounce_texture.Get(), 8);
        for (uint32_t y = 2; y + 2 < HEIGHT; ++y) {
          for (uint32_t x = 0; x < WIDTH; ++x) {
            if (!measured(x)) continue;
            const double red = half_at(bounce, (size_t{y} * WIDTH + x) * 4);
            stats.Add(red);
            largest = std::max(largest, red);
          }
        }
      }
      return std::array<double, 2>{largest, stats.Mean()};
    };
    Pass reuse;
    CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REUSE", L"REUSE_TESTS"}, &reuse));
    Pass reuse_past_range;
    CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REUSE", L"REUSE_TESTS", L"CONTROL_TARGET_PAST_RANGE"}, &reuse_past_range));
    // X06.
    {
      std::vector<Held> held(positions.size());
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH / 2; ++x) held[size_t{y} * WIDTH + x] = {{0.f, 1.f, positions[size_t{y} * WIDTH + x][2]}, {-1.f, 0.f, 0.f}, 1.f, 1.f};
      }
      const auto behind = [](uint32_t x) { return x >= WIDTH / 2 && x < WIDTH / 2 + 8; };
      const auto in_front = [](uint32_t x) { return x + 8 >= WIDTH / 2 && x < WIDTH / 2; };
      const auto fixed = reuse_run(&reuse, held, 10.f, 0u, behind);
      const auto control = reuse_run(&reuse, held, 10.f, REUSE_TEST_JACOBIAN_SATURATE, behind);
      const auto front = reuse_run(&reuse, held, 10.f, 0u, in_front);
      std::printf("X06 thin card: behind it largest %.5f mean %.5f (fixed: 0); CONTROL abs: largest %.5f mean %.5f (must be lit); in front "
                  "(fixed) mean %.5f (lit)\n", fixed[0], fixed[1], control[0], control[1], front[1]);
      const bool holds = fixed[0] == 0.0 && front[1] > 1e-3;
      const bool control_fails = control[1] > 1e-3;
      std::printf("%s 5 X06 ReuseJacobian saturate: fixed %s; CONTROL %s\n", (holds && control_fails) ? "PASS" : "FAIL", holds ? "holds" : "FAILS",
                  control_fails ? "fails the fixed values" : "holds them too (no case)");
      if (!holds || !control_fails) ++failures;
    }
    // X02.
    {
      std::vector<Held> held(positions.size());
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const std::array<float, 4>& o = origins[size_t{y} * WIDTH + x];
          held[size_t{y} * WIDTH + x] = {{o[0], o[1] + 1.5f, o[2]}, {0.f, -1.f, 0.f}, (x % 2 == 1) ? 1.f : 0.f, 1.f};
        }
      }
      const auto even = [](uint32_t x) { return x % 2 == 0 && x >= 2 && x + 2 < WIDTH; };
      const auto fixed = reuse_run(&reuse, held, 1.5005f, 0u, even);
      const auto control = reuse_run(&reuse_past_range, held, 1.5005f, 0u, even);
      std::printf("X02 past FirstRange: even texels largest %.5f mean %.5f (fixed: 0); CONTROL CONTROL_TARGET_PAST_RANGE: largest %.5f mean %.5f "
                  "(must be lit)\n", fixed[0], fixed[1], control[0], control[1]);
      const bool holds = fixed[0] == 0.0;
      const bool control_fails = control[1] > 1e-3;
      std::printf("%s 5 X02 ReuseTarget's range: fixed %s; CONTROL %s\n", (holds && control_fails) ? "PASS" : "FAIL", holds ? "holds" : "FAILS",
                  control_fails ? "fails the fixed values" : "holds them too (no case)");
      if (!holds || !control_fails) ++failures;
    }
    // X11.
    {
      constexpr uint32_t SIDE = 64;
      std::vector<float> values(size_t{SIDE} * SIDE);
      std::vector<uint16_t> lower(values.size());
      for (size_t index = 0; index < values.size(); ++index) {
        // Halves from 2^-14 up to below 32768 (exponents 1-29), every eighth mantissa step; the second half negative.
        const uint16_t magnitude = static_cast<uint16_t>(0x0400u + (index % (values.size() / 2)) * 7u);
        const uint16_t k = static_cast<uint16_t>(magnitude | ((index >= values.size() / 2) ? 0x8000u : 0u));
        const float at = DirectX::PackedVector::XMConvertHalfToFloat(k);
        const float next = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(k + 1u));
        values[index] = at + 0.75f * (next - at);
        lower[index] = k;
      }
      ComPtr<ID3D12Resource> values_texture = texture(SIDE, SIDE, DXGI_FORMAT_R32_FLOAT);
      ComPtr<ID3D12Resource> nearest_texture = texture(SIDE, SIDE, DXGI_FORMAT_R16_FLOAT);
      ComPtr<ID3D12Resource> truncated_texture = texture(SIDE, SIDE, DXGI_FORMAT_R16_FLOAT);
      ComPtr<ID3D12Resource> raw_texture = texture(SIDE, SIDE, DXGI_FORMAT_R16_FLOAT);
      fill(values_texture.Get(), values.data(), 4);
      CHECK(execute());
      Pass store;
      CHECK(make_pass(L"..\\..\\..\\..\\test\\tw_rt_open_sky\\f16_store.cs_6_5.hlsl", {}, &store));
      // No `scene`: f16_store only stores (no rays), so its reflection has no acceleration structure.
      bind_pass(&store, {{"f16_values", values_texture.Get()},
                         {"f16_nearest", nearest_texture.Get()},
                         {"f16_truncated", truncated_texture.Get()},
                         {"f16_raw", raw_texture.Get()}});
      CHECK(dispatch(&store, SIDE, SIDE));
      const std::vector<uint8_t> nearest = read(nearest_texture.Get(), 2);
      const std::vector<uint8_t> truncated = read(truncated_texture.Get(), 2);
      const std::vector<uint8_t> raw = read(raw_texture.Get(), 2);
      size_t nearest_ok = 0;
      size_t truncated_low = 0;
      size_t raw_nearest = 0;
      size_t raw_low = 0;
      for (size_t index = 0; index < values.size(); ++index) {
        uint16_t stored;
        std::memcpy(&stored, nearest.data() + index * 2, 2);
        nearest_ok += (stored == static_cast<uint16_t>(lower[index] + 1u)) ? 1 : 0;
        std::memcpy(&stored, truncated.data() + index * 2, 2);
        truncated_low += (stored == lower[index]) ? 1 : 0;
        std::memcpy(&stored, raw.data() + index * 2, 2);
        raw_nearest += (stored == static_cast<uint16_t>(lower[index] + 1u)) ? 1 : 0;
        raw_low += (stored == lower[index]) ? 1 : 0;
      }
      std::printf("X11 f16 stores of k + 0.75 ULP (%zu values): StoredHalf -> k + 1 at %zu; CONTROL f32tof16 -> k at %zu; the device's typed store of "
                  "the float (info): k + 1 at %zu, k at %zu\n", values.size(), nearest_ok, truncated_low, raw_nearest, raw_low);
      const bool holds = nearest_ok == values.size();
      const bool control_fails = truncated_low == values.size();
      std::printf("%s 5 X11 StoredHalf: fixed %s; CONTROL %s\n", (holds && control_fails) ? "PASS" : "FAIL", holds ? "holds" : "FAILS",
                  control_fails ? "fails the fixed values" : "does not truncate (no case)");
      if (!holds || !control_fails) ++failures;
    }
    // X12.
    {
      constexpr uint32_t SHEET_WIDTH = 256;
      constexpr uint32_t SHEET_HEIGHT = 32;
      constexpr uint32_t BANDS = 64;  // 4 columns each
      constexpr double LOWEST = 9999.87;
      constexpr double RISE = 0.004;
      constexpr float TRACE_MAX = 1.0e4f;  // SunRay's TMax
      constexpr double ROOF = 1.0;         // the sheet's own roof, inside SHEET_SELF_REACH (3 m)
      // rt_scene.hlsli / rt_trace.cs_6_5.hlsl
      constexpr uint32_t SUN_SHADOWS = 1u;
      constexpr uint32_t LEAF_LIGHT = 16u;
      constexpr uint32_t SHEETS_UNSELFED = 67108864u;
      constexpr uint32_t PART_SUN = 1u << 30;
      constexpr uint32_t RECORD_THIN = 2u;
      constexpr float THIN_TRANSMITTANCE = 0.35f;
      std::vector<std::array<float, 4>> sheet_positions(size_t{SHEET_WIDTH} * SHEET_HEIGHT);
      for (uint32_t y = 0; y < SHEET_HEIGHT; ++y) {
        for (uint32_t x = 0; x < SHEET_WIDTH; ++x) {
          sheet_positions[size_t{y} * SHEET_WIDTH + x] = {(x - (SHEET_WIDTH - 1) * 0.5f) * STEP, 0.f, (y - (SHEET_HEIGHT - 1) * 0.5f) * STEP, 10.f};
        }
      }
      std::vector<std::array<float, 4>> overhead_sun(16, {0.f, 0.f, 0.f, 0.f});
      overhead_sun[0] = {0.f, 1.f, 0.f, 1.f};
      overhead_sun[1] = {0.f, 10.f, 0.f, 1.f};
      std::vector<std::array<float, 3>> sheet_triangles;
      quad(&sheet_triangles, {0.0, 0.0, 0.0}, {SHEET_WIDTH * STEP, 0.0, 0.0}, {0.0, 0.0, SHEET_HEIGHT * STEP});
      quad(&sheet_triangles, {0.0, ROOF, 0.0}, {SHEET_WIDTH * STEP, 0.0, 0.0}, {0.0, 0.0, SHEET_HEIGHT * STEP});
      for (uint32_t band = 0; band < BANDS; ++band) {
        quad(&sheet_triangles, {(band * 4.0 + 1.5 - (SHEET_WIDTH - 1) * 0.5) * STEP, LOWEST + band * RISE, 0.0}, {2.0 * STEP, 0.0, 0.0},
             {0.0, 0.0, SHEET_HEIGHT * STEP});
      }
      const Scene sheet_scene = build_scene(sheet_triangles);
      const std::array<uint32_t, 4> sheet_record = {0u, 0u, RECORD_THIN << 16, 0u};
      ComPtr<ID3D12Resource> records_buffer = upload(sheet_record.data(), sizeof(sheet_record));
      ComPtr<ID3D12Resource> sheet_positions_texture = texture(SHEET_WIDTH, SHEET_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> overhead_sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> sun_rays_texture = texture(SHEET_WIDTH, SHEET_HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
      fill(sheet_positions_texture.Get(), sheet_positions.data(), 16);
      fill(overhead_sun_texture.Get(), overhead_sun.data(), 16);
      CHECK(execute());
      Pass trace;
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {}, &trace));
      bind_pass(&trace, {{"scene", sheet_scene.tlas.Get()},
                         {"positions", sheet_positions_texture.Get()},
                         {"sun", overhead_sun_texture.Get()},
                         {"records", records_buffer.Get()},
                         {"sun_rays", sun_rays_texture.Get()}});
      set_uint(&trace, "Settings", "frame", 1);
      set_uint(&trace, "Settings", "flags", SUN_SHADOWS | LEAF_LIGHT | SHEETS_UNSELFED | PART_SUN);
      set_uint(&trace, "Settings", "width", SHEET_WIDTH);
      set_uint(&trace, "Settings", "height", SHEET_HEIGHT);
      set_float(&trace, "Settings", "sun_cone", 1.0e-3f);  // > 0 and no RR: sun_rays (lit, blocker distance), straight up
      set_uint(&trace, "Settings", "shadow_rays", 1);
      CHECK(dispatch(&trace, SHEET_WIDTH, SHEET_HEIGHT));
      const std::vector<uint8_t> sheet_rays = read(sun_rays_texture.Get(), 8);
      set_uint(&trace, "Settings", "flags", SUN_SHADOWS | LEAF_LIGHT | PART_SUN);
      CHECK(dispatch(&trace, SHEET_WIDTH, SHEET_HEIGHT));
      const std::vector<uint8_t> leaf_rays = read(sun_rays_texture.Get(), 8);
      CHECK(execute());
      const auto lit_first = [](const std::vector<uint8_t>& rays, size_t texel) {
        std::array<float, 2> values = {};
        std::memcpy(values.data(), rays.data() + texel * 8, 8);
        return values;
      };
      size_t met = 0;
      size_t at_limit = 0;
      size_t open = 0;
      size_t wrong = 0;
      size_t leaf_wrong = 0;
      float farthest = 0.f;
      for (size_t texel = 0; texel < sheet_positions.size(); ++texel) {
        const auto [lit, first] = lit_first(sheet_rays, texel);
        const auto [leaf_lit, leaf_first] = lit_first(leaf_rays, texel);
        // Light Through Leaves: the roof first (ROOF less the ray's start offset, under 0.1 m), one more layer under a
        // met band.
        const float leaf_expected = ((first > 0.f) ? THIN_TRANSMITTANCE * THIN_TRANSMITTANCE : THIN_TRANSMITTANCE);
        leaf_wrong += (leaf_lit != leaf_expected || leaf_first <= ROOF - 0.1 || leaf_first > ROOF) ? 1 : 0;
        if (first > 0.f) {
          ++met;
          at_limit += (first + 0.01f >= TRACE_MAX) ? 1 : 0;
          farthest = std::max(farthest, first);
          wrong += (lit != THIN_TRANSMITTANCE || first > TRACE_MAX) ? 1 : 0;
        } else {
          ++open;
          wrong += (lit != 1.f) ? 1 : 0;
        }
      }
      std::printf("X12 sheet bands at 9,999.87-10,000.12 m: %zu texels met a band (farthest %.4f m; %zu within 1 cm of TMax, the guard's case), "
                  "%zu open; %zu not THIN_TRANSMITTANCE (met) or 1 (open); Light Through Leaves: %zu not the roof's (0.35, ~1 m) x a met band's\n",
                  met, farthest, at_limit, open, wrong, leaf_wrong);
      const bool holds = wrong == 0 && leaf_wrong == 0 && met > 0 && open > 0;
      std::printf("%s 5 X12 sun ray through cloth at the trace's limit: sheet and leaf path values %s; the stop within 1 cm of TMax %s\n",
                  (holds && at_limit > 0) ? "PASS" : "FAIL", holds ? "hold" : "FAIL", (at_limit > 0) ? "met" : "NOT met (no case)");
      if (!holds || at_limit == 0) ++failures;
    }
  }

  std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
  return (failures == 0) ? 0 : 1;
}
