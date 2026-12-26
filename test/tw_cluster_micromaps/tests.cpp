/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Do rays read the leaf masks (opacity micromaps) of clusters made from templates? The helper builds every alpha-tested set's templates
// with them (dlaa_helper/rt_d3d12.hpp TemplateArguments), so all grass depends on it wherever Opacity Micromaps are on.
// One small scene: four templates of 64 triangles (two with micromaps at their own place in one index list, one whose rays ask at
// every triangle, one opaque: the helper's sets side by side), each instantiated twice, at the pose the template was told of and
// bent (the grass's sway), all in one cluster BLAS. Beside it the same triangles and micromaps in an ordinary BLAS, built by D3D12.
// Four rays a triangle, one through each micro-triangle of a level 1 micromap: half of the triangles have a special index, half an entry
// whose four micro-triangles have the four states. What each ray must answer is the spec's table (DirectX-Specs d3d/Raytracing.md
// "Opacity micromaps and TraceRayInline", RAY_FLAG_FORCE_OMM_2_STATE, its figure of the micro-triangles' order).
//
// NVIDIA has no sample of cluster templates with micromaps. The calls follow the contract in nvapi.h (R620 51e5aae4), the two halves
// NVIDIA's samples:
// - nvapi.h:20991 ALLOW_OMM on every operation that builds or reads such an object, :21205 the template's fields (array, 32-bit index
//   list), :19931 the special indices;
// - clusters with micromaps, built from triangles: dx12_forest_ray_tracing forest_dx12_clusters.cpp:454-461, :480-495;
// - templates, without micromaps: RTXMG cluster_tessellator.cpp:401-570, dx12_forest_ray_tracing
//   terrain_tessellation_table_dx12.cpp:524-549.
//
//   tests.exe tables                                           each planted fault changes answers (no graphics card)
//   tests.exe <folder of dxcompiler.dll> <folder of the .cso files> <1 | 2> [planted fault]
// 1: NVAPI's pipeline option for clusters alone (the helper's), 2: with micromaps too; a process each, shader bytes of its own.
// Planted faults, in the clusters alone, none of them undefined for the card:
//   mask     a wrong mask: each micro-triangle has the next state
//   late     each triangle takes the next triangle's mask (the index list begins one entry late)
//   turned   the triangles' corners begin at the second one, the masks don't
//   bare     the templates get no micromaps
//   dropped  RAY_FLAG_FORCE_OMM_2_STATE is not sent
// A planted run is right (exit 0) when every row the fault changes is red, answers as that fault's own table says, and all else is green.
#include "../tw_rt_pt/gpu.hpp"

#include <nvapi.h>

#include <array>
#include <fstream>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>

namespace {

using Microsoft::WRL::ComPtr;

enum class Kind { MASKED,
                  ASKED,
                  SOLID };
enum class Plant { NONE,
                   MASK,
                   LATE,
                   TURNED,
                   BARE,
                   DROPPED };
constexpr std::array<std::pair<std::string_view, Plant>, 5> PLANTS = {
    {{"mask", Plant::MASK}, {"late", Plant::LATE}, {"turned", Plant::TURNED}, {"bare", Plant::BARE}, {"dropped", Plant::DROPPED}}};

constexpr std::array<Kind, 4> TEMPLATES = {Kind::MASKED, Kind::MASKED, Kind::ASKED, Kind::SOLID};
constexpr uint32_t MASKED_TEMPLATES = 2;  // the first ones
constexpr uint32_t POSES = 2;
constexpr uint32_t CLUSTERS = static_cast<uint32_t>(TEMPLATES.size()) * POSES;
constexpr uint32_t TRIANGLES = 64;   // a cluster's: 32 squares
constexpr uint32_t CORNERS = 128;    // dlaa_bridge.h RT_CLUSTER_VERTICES
constexpr uint32_t MICRO = 4;        // a level 1 micromap's
constexpr uint32_t RAYS = CLUSTERS * TRIANGLES * MICRO;
constexpr uint32_t FORCE_2_STATE = 0x400;
// D3D12_PIPELINE_STATE_FLAG_RAYQUERY_ALLOW_OPACITY_MICROMAPS_ON_PRE_SM69_SHADERS by its value: Windows' SDK (10.0.28000), whose d3d12.h
// this is built with, has no name for it yet (dx12_forest_ray_tracing dx12_pipelines.cpp:27 does the same).
const auto OLDER_SHADERS_READ_MICROMAPS = static_cast<D3D12_PIPELINE_STATE_FLAGS>(0x80);

using Corner = std::array<float, 3>;
using Answer = std::array<uint32_t, 2>;  // the triangle met + 1, the candidates the shader was asked about
using Answers = std::vector<Answer>;

// A triangle's entry in the masked templates' index list: a special index, or a micromap of the array. The second template's order
// differs from the first's, so one that reads the other's part is seen.
int32_t MaskIndex(uint32_t triangle) {
  const uint32_t pattern = (triangle + (3 * (triangle / TRIANGLES))) % 8;
  return (pattern < 4) ? -1 - static_cast<int32_t>(pattern) : static_cast<int32_t>(pattern) - 4;
}

// 0 transparent, 1 opaque, 2 unknown (transparent), 3 unknown (opaque): D3D12's OC1_4_STATE values and its special indices' order.
uint32_t MicroState(uint32_t micromap, uint32_t micro, Plant plant) {
  return (micromap + micro + ((plant == Plant::MASK) ? 1 : 0)) % 4;
}

Answer Expected(uint32_t ray, bool two_states, Plant plant) {
  // Where the ray through a micro-triangle of the triangle a b c comes through it as b c a: 0 lies at the first corner, 1 in the middle,
  // 2 at the second, 3 at the third.
  constexpr std::array<uint32_t, MICRO> TURNED = {3, 1, 0, 2};
  const uint32_t micro = (plant == Plant::TURNED) ? TURNED[ray % MICRO] : ray % MICRO;
  const uint32_t triangle = ray / MICRO;  // counted through all clusters
  const auto place = static_cast<uint32_t>((triangle / TRIANGLES) % TEMPLATES.size());
  const Kind kind = (plant == Plant::BARE && TEMPLATES[place] == Kind::MASKED) ? Kind::ASKED : TEMPLATES[place];
  if (kind != Kind::MASKED) return {triangle + 1, (kind == Kind::ASKED) ? 1u : 0u};
  const int32_t index = MaskIndex((place * TRIANGLES) + (triangle % TRIANGLES) + ((plant == Plant::LATE) ? 1 : 0));
  const uint32_t state = (index < 0) ? static_cast<uint32_t>(-1 - index) : MicroState(static_cast<uint32_t>(index), micro, plant);
  // Transparent: no hit, never asked; opaque: a hit, never asked; unknown: asked, and here always taken; with 2 states an unknown one is
  // what it leans to.
  const bool asked = state >= 2 && (!two_states || plant == Plant::DROPPED);
  return {(asked || state == 1 || state == 3) ? triangle + 1 : 0u, asked ? 1u : 0u};
}

uint32_t Wrong(const Answers& answers, bool two_states, Plant plant) {
  uint32_t wrong = 0;
  for (uint32_t ray = 0; ray < RAYS; ++ray) wrong += (answers[ray] != Expected(ray, two_states, plant)) ? 1 : 0;
  return wrong;
}

uint32_t ChangedBy(Plant plant, bool two_states) {
  uint32_t changed = 0;
  for (uint32_t ray = 0; ray < RAYS; ++ray) changed += (Expected(ray, two_states, plant) != Expected(ray, two_states, Plant::NONE)) ? 1 : 0;
  return changed;
}

// The corners of a triangle in its cluster: squares of corners 0 1 / 2 3, cut from 1 to 2, the second half from its far corner.
std::array<uint8_t, 3> TriangleCorners(uint32_t triangle) {
  const auto first = static_cast<uint8_t>((triangle / 2) * 4);
  constexpr std::array<std::array<uint8_t, 3>, 2> HALVES = {{{0, 1, 2}, {3, 2, 1}}};
  std::array<uint8_t, 3> corners = HALVES[triangle % 2];
  for (uint8_t& corner : corners) corner = static_cast<uint8_t>(corner + first);
  return corners;
}

Corner CornerPlace(uint32_t cluster, uint32_t corner) {
  const auto x = static_cast<float>(corner % 2);
  const auto y = static_cast<float>((corner / 2) % 2);
  const bool bent = cluster >= TEMPLATES.size();
  return {(static_cast<float>(corner / 4) * 2.f) + x + (bent ? 0.3f * y : 0.f), (static_cast<float>(cluster) * 2.f) + y, bent ? 0.4f * x : 0.f};
}

uint64_t Aligned(uint64_t bytes, uint64_t to) { return (bytes + to - 1) / to * to; }

using ClusterInputs = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INPUTS;
using TemplateArguments = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_TEMPLATE_ARGS;
using InstanceArguments = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_INSTANTIATE_TEMPLATE_ARGS;
using BlasArguments = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_CLUSTER_ARGS;

class Scene {
 public:
  explicit Scene(tw_rt_pt::Gpu* gpu) : gpu_(gpu) {}

  bool Create(Plant plant) {
    std::vector<Corner> places;
    std::vector<Corner> origins;
    for (uint32_t cluster = 0; cluster < CLUSTERS; ++cluster) {
      for (uint32_t corner = 0; corner < CORNERS; ++corner) places.push_back(CornerPlace(cluster, corner));
      for (uint32_t triangle = 0; triangle < TRIANGLES; ++triangle) {
        std::array<Corner, 3> corners;
        for (size_t index = 0; index < corners.size(); ++index) corners[index] = CornerPlace(cluster, TriangleCorners(triangle)[index]);
        // The middle of each of a level 1 micromap's micro-triangles, in their order.
        constexpr std::array<std::array<float, 3>, MICRO> MIDDLES = {
            {{4.f / 6.f, 1.f / 6.f, 1.f / 6.f}, {1.f / 3.f, 1.f / 3.f, 1.f / 3.f}, {1.f / 6.f, 4.f / 6.f, 1.f / 6.f}, {1.f / 6.f, 1.f / 6.f, 4.f / 6.f}}};
        for (const std::array<float, 3>& share : MIDDLES) {
          Corner origin = {0.f, 0.f, -5.f};
          for (size_t axis = 0; axis < 2; ++axis) {
            for (size_t index = 0; index < corners.size(); ++index) origin[axis] += share[index] * corners[index][axis];
          }
          origins.push_back(origin);
        }
      }
    }
    places_ = gpu_->Upload(places.data(), places.size() * sizeof(Corner));
    origins_ = gpu_->Upload(origins.data(), origins.size() * sizeof(Corner));
    std::vector<int32_t> masks;
    // One entry more than there are triangles: `late` reads it.
    for (uint32_t triangle = 0; triangle <= MASKED_TEMPLATES * TRIANGLES; ++triangle) masks.push_back(MaskIndex(triangle));
    masks_ = gpu_->Upload(masks.data(), masks.size() * sizeof(int32_t));
    if (!Micromaps(Plant::NONE, &micromaps_) || !Micromaps(plant, &cluster_micromaps_)) return false;
    ComPtr<ID3D12Resource> cluster_blas;
    ComPtr<ID3D12Resource> ordinary_blas;
    if (!Clusters(plant, &cluster_blas) || !Ordinary(&ordinary_blas)) return false;
    if (!Top(cluster_blas.Get(), &cluster_top_) || !Top(ordinary_blas.Get(), &ordinary_top_)) return false;
    kept_ = {cluster_blas, ordinary_blas};
    std::array<D3D12_ROOT_PARAMETER, 4> parameters = {};
    parameters[0] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV};
    parameters[1] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 1}};
    parameters[2] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV};
    parameters[3] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.Num32BitValues = 3}};
    const D3D12_ROOT_SIGNATURE_DESC desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> serialized;
    return SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr))
           && SUCCEEDED(gpu_->Device()->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root_)));
  }

  HRESULT Pipeline(const std::vector<char>& code, D3D12_PIPELINE_STATE_FLAGS flags, ComPtr<ID3D12PipelineState>* pipeline) const {
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = root_.Get(), .CS = {.pShaderBytecode = code.data(), .BytecodeLength = code.size()}, .Flags = flags};
    return gpu_->Device()->CreateComputePipelineState(&desc, IID_PPV_ARGS(pipeline->GetAddressOf()));
  }

  std::optional<Answers> Trace(ID3D12PipelineState* pipeline, bool clusters, uint32_t ray_flags) const {
    // Its own buffer, zeros at first: a pass that did nothing can't leave the last one's answers.
    const ComPtr<ID3D12Resource> written = gpu_->Writable(RAYS * sizeof(Answer));
    ID3D12GraphicsCommandList4* const list = gpu_->List();
    const std::array<uint32_t, 3> constants = {RAYS, ray_flags, TRIANGLES};
    list->SetComputeRootSignature(root_.Get());
    list->SetPipelineState(pipeline);
    list->SetComputeRootShaderResourceView(0, (clusters ? cluster_top_ : ordinary_top_)->GetGPUVirtualAddress());
    list->SetComputeRootShaderResourceView(1, origins_->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(2, written->GetGPUVirtualAddress());
    list->SetComputeRoot32BitConstants(3, static_cast<UINT>(constants.size()), constants.data(), 0);
    list->Dispatch(RAYS / 64, 1, 1);
    const std::vector<uint8_t> bytes = gpu_->ReadBuffer(written.Get(), RAYS * sizeof(Answer));  // its barrier, then runs and waits
    if (bytes.size() != RAYS * sizeof(Answer)) return std::nullopt;
    Answers answers(RAYS);
    std::memcpy(answers.data(), bytes.data(), bytes.size());
    return answers;
  }

 private:
  ComPtr<ID3D12Resource> Structure(uint64_t bytes) const {
    return gpu_->Buffer(bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  }

  bool Build(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs, ComPtr<ID3D12Resource>* target) const {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    gpu_->Device()->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
    if (info.ResultDataMaxSizeInBytes == 0) return false;
    const ComPtr<ID3D12Resource> scratch = gpu_->Writable(info.ScratchDataSizeInBytes);
    *target = Structure(info.ResultDataMaxSizeInBytes);
    if (scratch == nullptr || *target == nullptr) return false;
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {.DestAccelerationStructureData = (*target)->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    gpu_->List()->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    return gpu_->Execute();  // waits: the next build and the rays read a finished one
  }

  // Four level 1 micromaps, each with all four states.
  bool Micromaps(Plant plant, ComPtr<ID3D12Resource>* array) const {
    std::array<uint32_t, 4> data = {};
    std::array<D3D12_RAYTRACING_OPACITY_MICROMAP_DESC, 4> descs = {};
    for (uint32_t micromap = 0; micromap < data.size(); ++micromap) {
      for (uint32_t micro = 0; micro < MICRO; ++micro) data[micromap] |= MicroState(micromap, micro, plant) << (2 * micro);
      descs[micromap] = {.ByteOffset = micromap * 4, .SubdivisionLevel = 1, .Format = D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_4_STATE};
    }
    const ComPtr<ID3D12Resource> data_buffer = gpu_->Upload(data.data(), sizeof(data));
    const ComPtr<ID3D12Resource> desc_buffer = gpu_->Upload(descs.data(), sizeof(descs));
    const D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY histogram = {.Count = static_cast<UINT>(data.size()), .SubdivisionLevel = 1, .Format = D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_4_STATE};
    const D3D12_RAYTRACING_OPACITY_MICROMAP_ARRAY_DESC desc = {.NumOmmHistogramEntries = 1,
                                                               .pOmmHistogram = &histogram,
                                                               .InputBuffer = data_buffer->GetGPUVirtualAddress(),
                                                               .PerOmmDescs = {.StartAddress = desc_buffer->GetGPUVirtualAddress(), .StrideInBytes = sizeof(descs[0])}};
    return Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_OPACITY_MICROMAP_ARRAY, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pOpacityMicromapArrayDesc = &desc}, array);
  }

  // The same triangles, a geometry a cluster, by D3D12 alone: what the clusters' answers are held against beside the table.
  bool Ordinary(ComPtr<ID3D12Resource>* bottom) const {
    std::vector<uint32_t> corners;
    for (uint32_t triangle = 0; triangle < TRIANGLES; ++triangle) {
      for (const uint8_t corner : TriangleCorners(triangle)) corners.push_back(corner);
    }
    const ComPtr<ID3D12Resource> corner_buffer = gpu_->Upload(corners.data(), corners.size() * sizeof(uint32_t));
    std::array<D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC, CLUSTERS> meshes = {};
    std::array<D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC, CLUSTERS> linkages = {};
    std::array<D3D12_RAYTRACING_GEOMETRY_DESC, CLUSTERS> geometries = {};
    for (uint32_t cluster = 0; cluster < CLUSTERS; ++cluster) {
      const auto place = static_cast<uint32_t>(cluster % TEMPLATES.size());
      meshes[cluster] = {.IndexFormat = DXGI_FORMAT_R32_UINT,
                         .VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                         .IndexCount = static_cast<UINT>(corners.size()),
                         .VertexCount = CORNERS,
                         .IndexBuffer = corner_buffer->GetGPUVirtualAddress(),
                         .VertexBuffer = {.StartAddress = CornerAddress(cluster), .StrideInBytes = sizeof(Corner)}};
      if (TEMPLATES[place] == Kind::MASKED) {
        linkages[cluster] = {.OpacityMicromapIndexBuffer = {.StartAddress = masks_->GetGPUVirtualAddress() + (uint64_t{place} * TRIANGLES * 4), .StrideInBytes = 4},
                             .OpacityMicromapIndexFormat = DXGI_FORMAT_R32_UINT,
                             .OpacityMicromapArray = micromaps_->GetGPUVirtualAddress()};
        geometries[cluster] = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_OMM_TRIANGLES,
                               .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,
                               .OmmTriangles = {.pTriangles = &meshes[cluster], .pOmmLinkage = &linkages[cluster]}};
      } else {
        geometries[cluster] = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                               .Flags = (TEMPLATES[place] == Kind::SOLID) ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,
                               .Triangles = meshes[cluster]};
      }
    }
    return Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = CLUSTERS, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = geometries.data()}, bottom);
  }

  bool Top(ID3D12Resource* bottom, ComPtr<ID3D12Resource>* top) const {
    D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = 0xFF, .AccelerationStructure = bottom->GetGPUVirtualAddress()};
    for (size_t axis = 0; axis < 3; ++axis) instance.Transform[axis][axis] = 1.f;
    const ComPtr<ID3D12Resource> instances = gpu_->Upload(&instance, sizeof(instance));
    return Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = instances->GetGPUVirtualAddress()}, top);
  }

  D3D12_GPU_VIRTUAL_ADDRESS CornerAddress(uint32_t cluster) const { return places_->GetGPUVirtualAddress() + (uint64_t{cluster} * CORNERS * sizeof(Corner)); }

  bool Needs(const ClusterInputs& inputs, NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO* info) const {
    const NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS params = {
        .version = NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS_VER, .pInput = &inputs, .pInfo = info};
    return NvAPI_D3D12_GetRaytracingMultiIndirectClusterOperationRequirementsInfo(gpu_->Device(), &params) == NVAPI_OK
           && info->resultDataMaxSizeInBytes != 0;
  }

  // One cluster operation: `count` results, each at the driver's most behind the other in a new buffer, built, waited for, and none larger
  // than its place. The places' addresses in `addresses`.
  bool Operate(const char* name, ClusterInputs inputs, uint32_t count, uint64_t alignment, const void* arguments, size_t argument_bytes,
               ComPtr<ID3D12Resource>* results, std::vector<uint64_t>* addresses) const {
    // The most bytes of one result: asked for one, as the helper does.
    NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO one = {};
    NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO all = {};
    inputs.maxArgCount = 1;
    if (!Needs(inputs, &one)) return Said(name, "no size from the driver");
    inputs.maxArgCount = count;
    if (!Needs(inputs, &all)) return Said(name, "no size from the driver");
    // The scratch at least what the driver wants to place them itself, as the helper (InstancesRequirements).
    NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO placed_by_driver = {};
    ClusterInputs implicit = inputs;
    implicit.mode = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_IMPLICIT_DESTINATIONS;
    if (!Needs(implicit, &placed_by_driver)) return Said(name, "no size from the driver");
    const uint64_t stride = Aligned(one.resultDataMaxSizeInBytes, alignment);
    *results = Structure(stride * count);
    const ComPtr<ID3D12Resource> scratch = gpu_->Writable(std::max({one.scratchDataSizeInBytes, all.scratchDataSizeInBytes, placed_by_driver.scratchDataSizeInBytes}));
    const ComPtr<ID3D12Resource> destinations = gpu_->Writable(uint64_t{count} * 8);
    const ComPtr<ID3D12Resource> sizes = gpu_->Writable(uint64_t{count} * 4);
    if (*results == nullptr || scratch == nullptr || destinations == nullptr || sizes == nullptr) return Said(name, "no memory");
    addresses->clear();
    for (uint32_t index = 0; index < count; ++index) addresses->push_back((*results)->GetGPUVirtualAddress() + (stride * index));
    const ComPtr<ID3D12Resource> told = gpu_->Upload(addresses->data(), addresses->size() * 8);
    const ComPtr<ID3D12Resource> argument_buffer = gpu_->Upload(arguments, argument_bytes);
    ID3D12GraphicsCommandList4* const list = gpu_->List();
    D3D12_RESOURCE_BARRIER to_places = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                        .Transition = {.pResource = destinations.Get(), .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, .StateAfter = D3D12_RESOURCE_STATE_COPY_DEST}};
    list->ResourceBarrier(1, &to_places);
    list->CopyBufferRegion(destinations.Get(), 0, told.Get(), 0, uint64_t{count} * 8);
    std::swap(to_places.Transition.StateBefore, to_places.Transition.StateAfter);
    list->ResourceBarrier(1, &to_places);
    const NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_DESC desc = {
        .inputs = inputs,
        .addressResolutionFlags = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_ADDRESS_RESOLUTION_FLAG_NONE,
        .batchResultData = 0,
        .batchScratchData = scratch->GetGPUVirtualAddress(),
        .destinationAddressArray = {.StartAddress = destinations->GetGPUVirtualAddress(), .StrideInBytes = 8},
        .resultSizeArray = {.StartAddress = sizes->GetGPUVirtualAddress(), .StrideInBytes = 4},
        .indirectArgArray = {.StartAddress = argument_buffer->GetGPUVirtualAddress(), .StrideInBytes = argument_bytes / count},
        .indirectArgCount = 0,  // maxArgCount
    };
    const NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS params = {.version = NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS_VER, .pDesc = &desc};
    if (const NvAPI_Status status = NvAPI_D3D12_RaytracingExecuteMultiIndirectClusterOperation(list, &params); status != NVAPI_OK) {
      return Said(name, std::format("refused, NvAPI {}", static_cast<int>(status)));
    }
    const D3D12_RESOURCE_BARRIER built = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &built);
    const std::vector<uint8_t> bytes = gpu_->ReadBuffer(sizes.Get(), uint64_t{count} * 4);  // runs and waits: the next operation reads finished ones
    if (bytes.size() != uint64_t{count} * 4) return Said(name, "the card did not answer");
    std::vector<uint32_t> written(count);
    std::memcpy(written.data(), bytes.data(), bytes.size());
    std::string text;
    for (const uint32_t size : written) text += std::format(" {}", size);
    std::printf("     %s: %u, bytes%s; room for %llu each\n", name, count, text.c_str(), stride);
    return std::ranges::all_of(written, [&](uint32_t size) { return size != 0 && size <= stride; }) || Said(name, "a result has no bytes or more than its room");
  }

  static bool Said(const char* name, const std::string& why) {
    std::printf("FAIL %s: %s\n", name, why.c_str());
    return false;
  }

  // Templates, their instances and the BLAS with the helper's inputs and arguments (rt_d3d12.hpp: template_inputs_, instantiate_inputs_,
  // cluster_blas_inputs_, allow_micromaps, TemplateArguments).
  bool Clusters(Plant plant, ComPtr<ID3D12Resource>* blas) {
    std::vector<uint8_t> corners;
    for (uint32_t triangle = 0; triangle < TRIANGLES; ++triangle) {
      std::array<uint8_t, 3> triangle_corners = TriangleCorners(triangle);
      if (plant == Plant::TURNED) std::ranges::rotate(triangle_corners, triangle_corners.begin() + 1);
      corners.insert(corners.end(), triangle_corners.begin(), triangle_corners.end());
    }
    const std::array<uint32_t, TRIANGLES> geometry_numbers = {};
    const ComPtr<ID3D12Resource> corner_buffer = gpu_->Upload(corners.data(), corners.size());
    const ComPtr<ID3D12Resource> geometry_buffer = gpu_->Upload(geometry_numbers.data(), sizeof(geometry_numbers));

    const auto flags = [](NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAGS fast) {
      return static_cast<NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAGS>(NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_ALLOW_OMM | fast);
    };
    ClusterInputs template_inputs = {
        .flags = flags(NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_TRACE),
        .type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLUSTER_TEMPLATES_FROM_TRIANGLES,
        .mode = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_EXPLICIT_DESTINATIONS,
    };
    template_inputs.trianglesDesc = {
        .vertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
        .maxGeometryIndexValue = CLUSTERS - 1,
        .maxUniqueGeometryCountPerArg = 1,
        .maxTriangleCountPerArg = TRIANGLES,
        .maxVertexCountPerArg = CORNERS,
        .maxTotalTriangleCount = CLUSTERS * TRIANGLES,
        .maxTotalVertexCount = CLUSTERS * CORNERS,
        .minPositionTruncateBitCount = 0,
    };
    ClusterInputs instance_inputs = template_inputs;
    instance_inputs.flags = flags(NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_BUILD);
    instance_inputs.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_INSTANTIATE_CLUSTER_TEMPLATES;
    ClusterInputs blas_inputs = {
        .flags = instance_inputs.flags,
        .type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_BLAS_FROM_CLAS,
        .mode = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_EXPLICIT_DESTINATIONS,
    };
    blas_inputs.clasDesc = {.maxTotalClasCount = CLUSTERS, .maxClasCountPerArg = CLUSTERS};

    std::array<TemplateArguments, TEMPLATES.size()> templates = {};
    for (uint32_t index = 0; index < templates.size(); ++index) {
      templates[index] = {
          .triangleCount = TRIANGLES,
          .vertexCount = CORNERS,
          .indexFormat = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INDEX_FORMAT_8BIT,
          .baseGeometryIndexAndFlags = static_cast<NvU32>((TEMPLATES[index] == Kind::SOLID) ? NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_GEOMETRY_FLAG_OPAQUE
                                                                                            : NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION),
          .indexBufferStride = 1,
          .vertexBufferStride = sizeof(Corner),
          .geometryIndexAndFlagsBufferStride = 4,
          .indexBuffer = corner_buffer->GetGPUVirtualAddress(),
          .vertexBuffer = CornerAddress(index),
          .geometryIndexAndFlagsBuffer = geometry_buffer->GetGPUVirtualAddress(),
      };
      if (TEMPLATES[index] == Kind::MASKED && plant != Plant::BARE) {
        templates[index].opacityMicromapIndexFormat = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INDEX_FORMAT_32BIT;
        templates[index].opacityMicromapIndexBufferStride = 4;
        templates[index].opacityMicromapArray = cluster_micromaps_->GetGPUVirtualAddress();
        templates[index].opacityMicromapIndexBuffer = masks_->GetGPUVirtualAddress() + (((uint64_t{index} * TRIANGLES) + ((plant == Plant::LATE) ? 1 : 0)) * 4);
      }
    }
    std::vector<uint64_t> template_addresses;
    if (!Operate("templates", template_inputs, static_cast<uint32_t>(templates.size()), NVAPI_D3D12_RAYTRACING_CLUSTER_TEMPLATE_BYTE_ALIGNMENT, templates.data(), sizeof(templates),
                 &templates_, &template_addresses)) {
      return false;
    }
    std::array<InstanceArguments, CLUSTERS> instances = {};
    for (uint32_t cluster = 0; cluster < CLUSTERS; ++cluster) {
      instances[cluster] = {.clusterIdOffset = cluster,
                            .geometryIndexOffset = cluster,
                            .clusterTemplate = template_addresses[cluster % TEMPLATES.size()],
                            .vertexBuffer = {.StartAddress = CornerAddress(cluster), .StrideInBytes = sizeof(Corner)}};
    }
    std::vector<uint64_t> instance_addresses;
    if (!Operate("instances", instance_inputs, CLUSTERS, NVAPI_D3D12_RAYTRACING_CLAS_BYTE_ALIGNMENT, instances.data(), sizeof(instances), &instances_, &instance_addresses)) return false;
    const ComPtr<ID3D12Resource> cluster_list = gpu_->Upload(instance_addresses.data(), instance_addresses.size() * 8);
    const BlasArguments whole = {.clusterCount = CLUSTERS, .clusterVAs = cluster_list->GetGPUVirtualAddress()};
    std::vector<uint64_t> blas_addresses;
    return Operate("cluster BLAS", blas_inputs, 1, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT, &whole, sizeof(whole), blas, &blas_addresses);
  }

  tw_rt_pt::Gpu* gpu_;
  ComPtr<ID3D12Resource> places_;
  ComPtr<ID3D12Resource> origins_;
  ComPtr<ID3D12Resource> masks_;
  // Read by the rays too: kept.
  ComPtr<ID3D12Resource> micromaps_;
  ComPtr<ID3D12Resource> cluster_micromaps_;
  ComPtr<ID3D12Resource> templates_;
  ComPtr<ID3D12Resource> instances_;
  std::array<ComPtr<ID3D12Resource>, 2> kept_;
  ComPtr<ID3D12Resource> cluster_top_;
  ComPtr<ID3D12Resource> ordinary_top_;
  ComPtr<ID3D12RootSignature> root_;
};

std::vector<char> Read(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// Every planted fault must change answers, or its run on the card could not turn red.
int Tables() {
  int bad = 0;
  for (const auto& [name, plant] : PLANTS) {
    const uint32_t four = ChangedBy(plant, false);
    const uint32_t two = ChangedBy(plant, true);
    const bool good = two != 0 && (four != 0) == (plant != Plant::DROPPED);
    std::printf("%s planted '%s' changes %u of %u rays with 4 states, %u with 2\n", good ? "ok  " : "FAIL", name.data(), four, RAYS, two);
    bad += good ? 0 : 1;
  }
  std::printf(bad == 0 ? "TABLES PASS\n" : "TABLES FAIL (%d)\n", bad);
  return bad == 0 ? 0 : 1;
}

}  // namespace

int main(int count, char** words) {
  if (count == 2 && std::string_view(words[1]) == "tables") return Tables();
  if (count < 4 || count > 5) return 2;
  const std::string option = words[3];
  if (option != "1" && option != "2") return 2;
  const auto planted = std::ranges::find(PLANTS, std::string_view((count == 5) ? words[4] : ""), &std::pair<std::string_view, Plant>::first);
  if (count == 5 && planted == PLANTS.end()) return 2;
  const Plant plant = (count == 5) ? planted->second : Plant::NONE;

  tw_rt_pt::Gpu gpu;
  if (!gpu.Create(words[1])) return std::printf("FAIL no device\n"), 1;
  if (!gpu.HasMicromaps()) return std::printf("FAIL not tested: no DXR 1.2 here (D3D12\\D3D12Core.dll beside the program?)\n"), 1;
  NvU32 caps = 0;
  if (NvAPI_Initialize() != NVAPI_OK || NvAPI_D3D12_GetRaytracingCaps(gpu.Device(), NVAPI_D3D12_RAYTRACING_CAPS_TYPE_CLUSTER_OPERATIONS, &caps, sizeof(caps)) != NVAPI_OK
      || (caps & NVAPI_D3D12_RAYTRACING_CLUSTER_OPERATIONS_CAP_STANDARD) == 0) {
    return std::printf("FAIL not tested: the driver has no cluster operations\n"), 1;
  }
  // Before any pipeline that traces clusters, as the helper.
  const NVAPI_D3D12_SET_CREATE_PIPELINE_STATE_OPTIONS_PARAMS options = {
      .version = NVAPI_D3D12_SET_CREATE_PIPELINE_STATE_OPTIONS_PARAMS_VER,
      .flags = static_cast<NvU32>(NVAPI_D3D12_PIPELINE_CREATION_STATE_FLAGS_ENABLE_CLUSTER_SUPPORT)
               | ((option == "2") ? static_cast<NvU32>(NVAPI_D3D12_PIPELINE_CREATION_STATE_FLAGS_ENABLE_OMM_SUPPORT) : 0u)};
  if (NvAPI_D3D12_SetCreatePipelineStateOptions(gpu.Device(), &options) != NVAPI_OK) return std::printf("FAIL NVAPI's pipeline options: refused\n"), 1;
  const char* const option_name = (option == "2") ? "NVAPI: clusters + micromaps" : "NVAPI: clusters alone";
  Scene scene(&gpu);
  if (!scene.Create(plant)) return std::printf("FAIL the scene\n"), 1;

  struct Kernel {
    const char* name;
    const char* file;
    D3D12_PIPELINE_STATE_FLAGS flags;
  };
  constexpr uint32_t STATES = 2;
  const std::array<Kernel, 3> kernels = {{{"cs_6_9 + template flag (the helper's)", "rays_69_", D3D12_PIPELINE_STATE_FLAG_NONE},
                                          {"cs_6_5 + pipeline flag", "rays_65_", OLDER_SHADERS_READ_MICROMAPS},
                                          {"cs_6_6 + pipeline flag", "rays_66_", OLDER_SHADERS_READ_MICROMAPS}}};
  int bad = 0;        // rows that must be green in every run
  int bad_masks = 0;  // the clusters' rows
  int due = 0;        // the clusters' rows the planted fault changes
  int unlike = 0;     // planted: clusters' rows that aren't what the fault makes of them
  for (const Kernel& kernel : kernels) {
    ComPtr<ID3D12PipelineState> pipeline;
    if (const HRESULT made = scene.Pipeline(Read(std::string(words[2]) + "\\" + kernel.file + option + ".cso"), kernel.flags, &pipeline); FAILED(made)) {
      std::printf("FAIL %s, %s: no pipeline, 0x%08X\n", option_name, kernel.name, static_cast<uint32_t>(made));
      ++bad;
      continue;
    }
    for (uint32_t two_states = 0; two_states < STATES; ++two_states) {
      const bool two = two_states != 0;
      for (const bool clusters : {false, true}) {
        const std::optional<Answers> answers = scene.Trace(pipeline.Get(), clusters, (two && !(clusters && plant == Plant::DROPPED)) ? FORCE_2_STATE : 0u);
        const uint32_t wrong = answers ? Wrong(*answers, two, Plant::NONE) : RAYS;
        std::printf("%s %s, %s, %u states, %s: %u of %u rays wrong\n", (wrong == 0) ? "ok  " : "FAIL", option_name, kernel.name, two ? 2u : 4u,
                    clusters ? "clusters from templates" : "ordinary triangles", wrong, RAYS);
        if (!clusters || !answers) {
          bad += (wrong == 0) ? 0 : 1;
          continue;
        }
        bad_masks += (wrong == 0) ? 0 : 1;
        if (plant == Plant::NONE) continue;
        due += (ChangedBy(plant, two) != 0) ? 1 : 0;
        const uint32_t otherwise = Wrong(*answers, two, plant);
        std::printf("     planted '%s': %u rays wrong expected, %u rays answer otherwise than that fault makes them\n", planted->first.data(), ChangedBy(plant, two), otherwise);
        unlike += (otherwise == 0) ? 0 : 1;
      }
    }
  }
  gpu.PrintMessages();
  if (plant != Plant::NONE) {
    const bool caught = bad == 0 && unlike == 0 && due != 0 && bad_masks == due;
    std::printf("%s: %s (%d of %d rows red, %d unlike it, %d other rows red)\n", caught ? "CAUGHT" : "NOT CAUGHT", planted->first.data(), bad_masks, due, unlike, bad);
    return caught ? 0 : 1;
  }
  bad += bad_masks;
  std::printf(bad == 0 ? "VERDICT PASS\n" : "VERDICT FAIL (%d)\n", bad);
  return bad == 0 ? 0 : 1;
}
