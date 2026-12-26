/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Do rays read the leaf masks (opacity micromaps) of clusters made from templates? The helper builds every alpha-tested set's templates
// with them (dlaa_helper/rt_d3d12.hpp TemplateArguments), so all grass depends on it wherever Opacity Micromaps are on.
// One small scene, the helper's sets side by side: five templates (three with micromaps at their own place in one index list, the second
// of them told no pose, the third the largest cluster there is, with finer micromaps up to the helper's finest level; one whose rays ask
// at every triangle; one opaque), each instantiated twice, straight and bent (the grass's sway), and two clusters built from triangles,
// all in one cluster BLAS. Beside it the same triangles and micromaps in an ordinary BLAS, built by D3D12.
// 64 rays a triangle, spread over its micro-triangles. In the first two templates half of the triangles have a special index, half a
// level 1 micromap whose four micro-triangles have the four states. What each ray must answer is the spec's table (DirectX-Specs
// d3d/Raytracing.md "Opacity micromaps and TraceRayInline", RAY_FLAG_FORCE_OMM_2_STATE, its figure of the micro-triangles' order), and
// the clusters are held against the ordinary triangles ray by ray too: that needs no order of the micro-triangles.
//
// NVIDIA has no sample of cluster templates with micromaps. The calls follow the contract in nvapi.h (R620 51e5aae4), the two halves
// NVIDIA's samples:
// - nvapi.h:20991 ALLOW_OMM on every operation that builds or reads such an object, so not on the build of the two clusters from triangles,
//   which have none; :21205 the template's fields (array, 32-bit index list), :19931 the special indices;
// - clusters with micromaps, built from triangles: dx12_forest_ray_tracing forest_dx12_clusters.cpp:454-461, :480-495;
// - templates, without micromaps: RTXMG cluster_tessellator.cpp:401-570, dx12_forest_ray_tracing
//   terrain_tessellation_table_dx12.cpp:524-549;
// - the micro-triangles' order: the OMM SDK's (libraries/omm-lib/src/util/bird.h index2dbary), here as a walk through the levels.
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
//   loose    the asked cluster built from triangles is opaque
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
                   DROPPED,
                   LOOSE };
constexpr std::array<std::pair<std::string_view, Plant>, 6> PLANTS = {{{"mask", Plant::MASK},
                                                                            {"late", Plant::LATE},
                                                                            {"turned", Plant::TURNED},
                                                                            {"bare", Plant::BARE},
                                                                            {"dropped", Plant::DROPPED},
                                                                            {"loose", Plant::LOOSE}}};

// What a cluster is made of. masks: its first entry in the index list (MASKED alone).
struct Source {
  Kind kind = Kind::SOLID;
  uint32_t triangles = 64;
  uint32_t masks = 0;
  bool posed = true;  // its template is told the straight pose
};
constexpr uint32_t MOST_TRIANGLES = 128;  // dlaa_bridge.h RT_CLUSTER_TRIANGLES
constexpr uint32_t MOST_CORNERS = 128;    // dlaa_bridge.h RT_CLUSTER_VERTICES
constexpr uint32_t FINE_MASKS = 128;      // the index list's entries from here on: finer micromaps
constexpr uint32_t MASKS = FINE_MASKS + MOST_TRIANGLES;
constexpr std::array<Source, 5> TEMPLATES = {{{.kind = Kind::MASKED},
                                              {.kind = Kind::MASKED, .masks = 64, .posed = false},
                                              {.kind = Kind::ASKED},
                                              {.kind = Kind::SOLID},
                                              {.kind = Kind::MASKED, .triangles = MOST_TRIANGLES, .masks = FINE_MASKS}}};
// Built from triangles, without micromaps: the helper's captures and the draws whose set has no templates yet.
constexpr std::array<Source, 2> LOOSE = {{{.kind = Kind::ASKED}, {.kind = Kind::SOLID}}};
constexpr uint32_t POSES = 2;
constexpr uint32_t INSTANCES = static_cast<uint32_t>(TEMPLATES.size()) * POSES;
constexpr uint32_t CLUSTERS = INSTANCES + static_cast<uint32_t>(LOOSE.size());  // the instances, pose by pose, then the loose ones
constexpr uint32_t TRIANGLE_RAYS = 64;
// The micromaps' levels. 8: the helper's finest (rt_d3d12.hpp MICROMAP_LEVEL).
constexpr uint32_t FINEST = 8;
constexpr std::array<uint32_t, 8> LEVELS = {1, 1, 1, 1, 3, 3, FINEST, FINEST};
constexpr uint32_t FIRST_FINE = 4;
constexpr uint32_t FORCE_2_STATE = 0x400;
// D3D12_PIPELINE_STATE_FLAG_RAYQUERY_ALLOW_OPACITY_MICROMAPS_ON_PRE_SM69_SHADERS by its value: Windows' SDK (10.0.28000), whose d3d12.h
// this is built with, has no name for it yet (dx12_forest_ray_tracing dx12_pipelines.cpp:27 does the same).
const auto OLDER_SHADERS_READ_MICROMAPS = static_cast<D3D12_PIPELINE_STATE_FLAGS>(0x80);

using Corner = std::array<float, 3>;
using DrawnCorner = std::array<float, 4>;  // as the helper's vertex buffer: 16 bytes a corner
using Weights = std::array<uint32_t, 3>;   // a place in a triangle: its corners' shares, whole numbers
using Answer = std::array<uint32_t, 2>;    // the triangle met + 1, the candidates the shader was asked about
using Answers = std::vector<Answer>;

// Where a ray goes through: the middle of a level 8 micro-triangle (Middle), so off every edge of the coarser levels too.
struct RayPlace {
  uint32_t cluster = 0;
  uint32_t triangle = 0;
  Weights weights = {};
};

const Source& SourceOf(uint32_t cluster) { return (cluster < INSTANCES) ? TEMPLATES[cluster % TEMPLATES.size()] : LOOSE[cluster - INSTANCES]; }

// The micro-triangles' order: a triangle's four quarters lie at the first corner, in the middle, at the second and at the third; the
// second and the fourth quarter hand on their first two corners swapped.
constexpr std::array<uint32_t, 4> QUARTER_CORNERS = {0, 3, 1, 2};  // 3: the middle

// The middle of a micro-triangle, its shares of 3 * 2^level.
Weights Middle(uint32_t index, uint32_t level) {
  Weights weights = {1, 1, 1};
  uint32_t size = 3;
  for (uint32_t step = 0; step < level; ++step, size *= 2) {
    const uint32_t quarter = (index >> (2 * step)) & 3;
    if ((quarter & 1) != 0) std::swap(weights[0], weights[1]);
    if (quarter == 1) {
      for (uint32_t& weight : weights) weight = size - weight;
    } else {
      weights[QUARTER_CORNERS[quarter]] += size;
    }
  }
  return weights;
}

// The micro-triangle a level 8 one's middle lies in.
uint32_t MicroTriangle(Weights weights, uint32_t level) {
  uint32_t index = 0;
  uint32_t size = 3u << FINEST;
  for (uint32_t step = 0; step < level; ++step) {
    size /= 2;
    uint32_t quarter = 1;
    for (const uint32_t corner : {0u, 2u, 3u}) {
      if (weights[QUARTER_CORNERS[corner]] > size) quarter = corner;
    }
    if (quarter == 1) {
      for (uint32_t& weight : weights) weight = size - weight;
    } else {
      weights[QUARTER_CORNERS[quarter]] -= size;
    }
    if ((quarter & 1) != 0) std::swap(weights[0], weights[1]);
    index = (index * 4) + quarter;
  }
  return index;
}

// Every triangle's rays: one in each of its level 3 micro-triangles, each time in another of the finest inside.
const std::vector<RayPlace> RAYS = [] {
  std::vector<RayPlace> rays;
  for (uint32_t cluster = 0; cluster < CLUSTERS; ++cluster) {
    for (uint32_t triangle = 0; triangle < SourceOf(cluster).triangles; ++triangle) {
      for (uint32_t ray = 0; ray < TRIANGLE_RAYS; ++ray) {
        constexpr uint32_t INSIDE = 1u << (2 * (FINEST - 3));
        // 389 is odd: 1,024 rays in a row, 1,024 places; 57: the next 1,024 rays go through others. No place twice in a cluster.
        const uint32_t before = (triangle * TRIANGLE_RAYS) + ray;
        const uint32_t inside = ((before * 389) + ((before / INSIDE) * 57)) % INSIDE;
        rays.push_back({.cluster = cluster, .triangle = triangle, .weights = Middle((ray * INSIDE) + inside, FINEST)});
      }
    }
  }
  return rays;
}();

// An entry of the masked templates' index list: a special index, or a micromap of the array. The second template's order differs from the
// first's, so one that reads the other's part is seen; the third has the finer micromaps, every one with its neighbours' states moved on.
int32_t MaskIndex(uint32_t entry) {
  if (entry >= FINE_MASKS) return static_cast<int32_t>(FIRST_FINE + (entry % (LEVELS.size() - FIRST_FINE)));
  const uint32_t pattern = (entry + (3 * (entry / 64))) % 8;
  return (pattern < 4) ? -1 - static_cast<int32_t>(pattern) : static_cast<int32_t>(pattern) - 4;
}

// 0 transparent, 1 opaque, 2 unknown (transparent), 3 unknown (opaque): D3D12's OC1_4_STATE values and its special indices' order. The
// finer micromaps' states are mixed so that no two micro-triangles' places can be taken for each other all over.
uint32_t MicroState(uint32_t micromap, uint32_t micro, Plant plant) {
  const uint32_t mixed = (micromap < FIRST_FINE) ? micro : ((micro * 2654435769u) >> 30);
  return (micromap + mixed + ((plant == Plant::MASK) ? 1 : 0)) % 4;
}

Answer Expected(const RayPlace& ray, bool two_states, Plant plant) {
  const Source& source = SourceOf(ray.cluster);
  const uint32_t met = (ray.cluster * MOST_TRIANGLES) + ray.triangle + 1;
  const Kind kind = (plant == Plant::BARE && source.kind == Kind::MASKED)  ? Kind::ASKED
                    : (plant == Plant::LOOSE && ray.cluster >= INSTANCES) ? Kind::SOLID
                                                                          : source.kind;
  if (kind != Kind::MASKED) return {met, (kind == Kind::ASKED) ? 1u : 0u};
  const int32_t index = MaskIndex(source.masks + ray.triangle + ((plant == Plant::LATE) ? 1 : 0));
  auto state = static_cast<uint32_t>(-1 - index);
  if (index >= 0) {
    // TURNED: the triangle a b c came as b c a.
    const auto& [a, b, c] = ray.weights;
    const auto micromap = static_cast<uint32_t>(index);
    state = MicroState(micromap, MicroTriangle((plant == Plant::TURNED) ? Weights{b, c, a} : ray.weights, LEVELS[micromap]), plant);
  }
  // Transparent: no hit, never asked; opaque: a hit, never asked; unknown: asked, and here always taken; with 2 states an unknown one is
  // what it leans to.
  const bool asked = state >= 2 && (!two_states || plant == Plant::DROPPED);
  return {(asked || state == 1 || state == 3) ? met : 0u, asked ? 1u : 0u};
}

// Rays by where they went through: all, and those of the template with the finer micromaps.
struct RayCount {
  uint32_t all = 0;
  uint32_t fine = 0;
};

template <typename Test>
RayCount CountRays(const Test& test) {
  RayCount count;
  for (size_t ray = 0; ray < RAYS.size(); ++ray) {
    if (!test(ray)) continue;
    ++count.all;
    const Source& source = SourceOf(RAYS[ray].cluster);
    count.fine += (source.kind == Kind::MASKED && source.masks == FINE_MASKS) ? 1 : 0;
  }
  return count;
}

RayCount Wrong(const Answers& answers, bool two_states, Plant plant) {
  return CountRays([&](size_t ray) { return answers[ray] != Expected(RAYS[ray], two_states, plant); });
}

RayCount ChangedBy(Plant plant, bool two_states) {
  return CountRays([&](size_t ray) { return Expected(RAYS[ray], two_states, plant) != Expected(RAYS[ray], two_states, Plant::NONE); });
}

// The corners of a triangle in its cluster: squares cut from their second corner to their third, the second half from its far corner. A
// cluster of 64 triangles: squares of four corners each, 0 1 / 2 3; the largest: 8 x 8 squares that share a grid of 9 x 9 corners.
constexpr uint32_t GRID = 9;
std::array<uint8_t, 3> TriangleCorners(uint32_t triangle, bool grid) {
  const uint32_t square = triangle / 2;
  const uint32_t first = grid ? (((square / (GRID - 1)) * GRID) + (square % (GRID - 1))) : (square * 4);
  const uint32_t below = first + (grid ? GRID : 2);
  std::array<uint32_t, 3> corners = {first, first + 1, below};
  if (triangle % 2 != 0) corners = {below + 1, below, first + 1};
  return {static_cast<uint8_t>(corners[0]), static_cast<uint8_t>(corners[1]), static_cast<uint8_t>(corners[2])};
}

bool IsGrid(const Source& source) { return source.triangles == MOST_TRIANGLES; }
uint32_t CornerCount(const Source& source) { return IsGrid(source) ? GRID * GRID : source.triangles * 2; }

Corner CornerPlace(uint32_t cluster, uint32_t corner) {
  const bool grid = IsGrid(SourceOf(cluster));
  const auto x = static_cast<float>(grid ? corner % GRID : corner % 2);
  const auto y = static_cast<float>(grid ? corner / GRID : (corner / 2) % 2);
  const float square = grid ? 0.f : static_cast<float>(corner / 4) * 2.f;
  const bool bent = cluster >= TEMPLATES.size() && cluster < INSTANCES;
  return {square + x + (bent ? 0.3f * y : 0.f), (static_cast<float>(cluster) * 10.f) + y, bent ? 0.4f * x : 0.f};
}

uint64_t Aligned(uint64_t bytes, uint64_t to) { return (bytes + to - 1) / to * to; }

using ClusterInputs = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INPUTS;
using TemplateArguments = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_TEMPLATE_ARGS;
using InstanceArguments = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_INSTANTIATE_TEMPLATE_ARGS;
using ClusterArguments = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_CLUSTER_ARGS;
using BlasArguments = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_CLUSTER_ARGS;

class Scene {
 public:
  explicit Scene(tw_rt_pt::Gpu* gpu) : gpu_(gpu) {}

  bool Create(Plant plant) {
    std::vector<Corner> places;
    std::vector<DrawnCorner> drawn;
    for (uint32_t cluster = 0; cluster < CLUSTERS; ++cluster) {
      for (uint32_t corner = 0; corner < MOST_CORNERS; ++corner) {
        const auto& [x, y, z] = places.emplace_back(CornerPlace(cluster, corner));
        drawn.push_back({x, y, z, -1000.f});  // the fourth: nobody's, a wrong stride reads it
      }
    }
    places_ = gpu_->Upload(places.data(), places.size() * sizeof(Corner));
    drawn_ = gpu_->Upload(drawn.data(), drawn.size() * sizeof(DrawnCorner));
    std::vector<Corner> origins;
    for (const auto& [cluster, triangle, weights] : RAYS) {
      const std::array<uint8_t, 3> corners = TriangleCorners(triangle, IsGrid(SourceOf(cluster)));
      std::array<double, 2> place = {};
      for (size_t axis = 0; axis < place.size(); ++axis) {
        for (size_t index = 0; index < corners.size(); ++index) place[axis] += weights[index] * static_cast<double>(CornerPlace(cluster, corners[index])[axis]);
      }
      constexpr double WHOLE = 3u << FINEST;
      origins.push_back({static_cast<float>(place[0] / WHOLE), static_cast<float>(place[1] / WHOLE), -5.f});
    }
    origins_ = gpu_->Upload(origins.data(), origins.size() * sizeof(Corner));
    std::vector<int32_t> masks;
    // One entry more than there are triangles: `late` reads it.
    for (uint32_t entry = 0; entry <= MASKS; ++entry) masks.push_back(MaskIndex(entry));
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
    const ComPtr<ID3D12Resource> written = gpu_->Writable(RAYS.size() * sizeof(Answer));
    ID3D12GraphicsCommandList4* const list = gpu_->List();
    const std::array<uint32_t, 3> constants = {static_cast<uint32_t>(RAYS.size()), ray_flags, MOST_TRIANGLES};
    list->SetComputeRootSignature(root_.Get());
    list->SetPipelineState(pipeline);
    list->SetComputeRootShaderResourceView(0, (clusters ? cluster_top_ : ordinary_top_)->GetGPUVirtualAddress());
    list->SetComputeRootShaderResourceView(1, origins_->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(2, written->GetGPUVirtualAddress());
    list->SetComputeRoot32BitConstants(3, static_cast<UINT>(constants.size()), constants.data(), 0);
    list->Dispatch(static_cast<UINT>((RAYS.size() + 63) / 64), 1, 1);
    const std::vector<uint8_t> bytes = gpu_->ReadBuffer(written.Get(), RAYS.size() * sizeof(Answer));  // its barrier, then runs and waits
    if (bytes.size() != RAYS.size() * sizeof(Answer)) return std::nullopt;
    Answers answers(RAYS.size());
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

  // One array for all of them, as a set's in the helper: levels mixed.
  bool Micromaps(Plant plant, ComPtr<ID3D12Resource>* array) const {
    std::vector<uint32_t> data;  // 16 micro-triangles a word: a level 1 micromap has a word of its own
    std::array<D3D12_RAYTRACING_OPACITY_MICROMAP_DESC, LEVELS.size()> descs = {};
    std::vector<D3D12_RAYTRACING_OPACITY_MICROMAP_HISTOGRAM_ENTRY> histogram;
    for (uint32_t micromap = 0; micromap < descs.size(); ++micromap) {
      const uint32_t level = LEVELS[micromap];
      const auto first = static_cast<uint32_t>(data.size());
      const uint32_t micros = 1u << (2 * level);
      data.resize(first + ((micros + 15) / 16));
      for (uint32_t micro = 0; micro < micros; ++micro) data[first + (micro / 16)] |= MicroState(micromap, micro, plant) << (2 * (micro % 16));
      descs[micromap] = {.ByteOffset = first * 4, .SubdivisionLevel = static_cast<UINT16>(level), .Format = D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_4_STATE};
      if (micromap == 0 || level != LEVELS[micromap - 1]) histogram.push_back({.SubdivisionLevel = level, .Format = D3D12_RAYTRACING_OPACITY_MICROMAP_FORMAT_OC1_4_STATE});
      ++histogram.back().Count;
    }
    const ComPtr<ID3D12Resource> data_buffer = gpu_->Upload(data.data(), data.size() * 4);
    const ComPtr<ID3D12Resource> desc_buffer = gpu_->Upload(descs.data(), sizeof(descs));
    const D3D12_RAYTRACING_OPACITY_MICROMAP_ARRAY_DESC desc = {.NumOmmHistogramEntries = static_cast<UINT>(histogram.size()),
                                                               .pOmmHistogram = histogram.data(),
                                                               .InputBuffer = data_buffer->GetGPUVirtualAddress(),
                                                               .PerOmmDescs = {.StartAddress = desc_buffer->GetGPUVirtualAddress(), .StrideInBytes = sizeof(descs[0])}};
    return Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_OPACITY_MICROMAP_ARRAY, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pOpacityMicromapArrayDesc = &desc}, array);
  }

  // The same triangles, a geometry a cluster, by D3D12 alone: what the clusters' answers are held against beside the table.
  bool Ordinary(ComPtr<ID3D12Resource>* bottom) const {
    const std::vector<uint8_t> bytes = CornerLists(false);
    const std::vector<uint32_t> corners(bytes.begin(), bytes.end());
    const ComPtr<ID3D12Resource> corner_buffer = gpu_->Upload(corners.data(), corners.size() * sizeof(uint32_t));
    std::array<D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC, CLUSTERS> meshes = {};
    std::array<D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC, CLUSTERS> linkages = {};
    std::array<D3D12_RAYTRACING_GEOMETRY_DESC, CLUSTERS> geometries = {};
    for (uint32_t cluster = 0; cluster < CLUSTERS; ++cluster) {
      const Source& source = SourceOf(cluster);
      meshes[cluster] = {.IndexFormat = DXGI_FORMAT_R32_UINT,
                         .VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                         .IndexCount = source.triangles * 3,
                         .VertexCount = CornerCount(source),
                         .IndexBuffer = corner_buffer->GetGPUVirtualAddress() + (CornerListPlace(source) * 4),
                         .VertexBuffer = {.StartAddress = CornerAddress(cluster), .StrideInBytes = sizeof(Corner)}};
      if (source.kind == Kind::MASKED) {
        linkages[cluster] = {.OpacityMicromapIndexBuffer = {.StartAddress = masks_->GetGPUVirtualAddress() + (uint64_t{source.masks} * 4), .StrideInBytes = 4},
                             .OpacityMicromapIndexFormat = DXGI_FORMAT_R32_UINT,
                             .OpacityMicromapArray = micromaps_->GetGPUVirtualAddress()};
        geometries[cluster] = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_OMM_TRIANGLES,
                               .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,
                               .OmmTriangles = {.pTriangles = &meshes[cluster], .pOmmLinkage = &linkages[cluster]}};
      } else {
        geometries[cluster] = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                               .Flags = (source.kind == Kind::SOLID) ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,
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

  D3D12_GPU_VIRTUAL_ADDRESS CornerAddress(uint32_t cluster) const { return places_->GetGPUVirtualAddress() + (uint64_t{cluster} * MOST_CORNERS * sizeof(Corner)); }
  D3D12_GPU_VIRTUAL_ADDRESS DrawnAddress(uint32_t cluster) const { return drawn_->GetGPUVirtualAddress() + (uint64_t{cluster} * MOST_CORNERS * sizeof(DrawnCorner)); }

  // The corner numbers of both kinds of clusters, one behind the other; turned: from each triangle's second corner on.
  static std::vector<uint8_t> CornerLists(bool turned) {
    std::vector<uint8_t> lists;
    for (const bool grid : {false, true}) {
      for (uint32_t triangle = 0; triangle < (grid ? MOST_TRIANGLES : 64); ++triangle) {
        std::array<uint8_t, 3> corners = TriangleCorners(triangle, grid);
        if (turned) std::ranges::rotate(corners, corners.begin() + 1);
        lists.insert(lists.end(), corners.begin(), corners.end());
      }
    }
    return lists;
  }
  static uint64_t CornerListPlace(const Source& source) { return IsGrid(source) ? 64 * 3 : 0; }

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

  static NvU32 GeometryFlag(const Source& source) {
    return static_cast<NvU32>((source.kind == Kind::SOLID) ? NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_GEOMETRY_FLAG_OPAQUE
                                                           : NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION);
  }

  // Templates, their instances, the clusters built from triangles and the BLAS with the helper's inputs and arguments (rt_d3d12.hpp:
  // template_inputs_, instantiate_inputs_, clas_inputs_, cluster_blas_inputs_, allow_micromaps, WithoutMicromaps, TemplateArguments; rt_compact
  // WriteCluster).
  bool Clusters(Plant plant, ComPtr<ID3D12Resource>* blas) {
    const std::vector<uint8_t> template_corners = CornerLists(plant == Plant::TURNED);
    const std::vector<uint8_t> loose_corners = CornerLists(false);
    const std::array<uint32_t, MOST_TRIANGLES> geometry_numbers = {};
    const ComPtr<ID3D12Resource> corner_buffer = gpu_->Upload(template_corners.data(), template_corners.size());
    const ComPtr<ID3D12Resource> loose_corner_buffer = gpu_->Upload(loose_corners.data(), loose_corners.size());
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
        .maxTriangleCountPerArg = MOST_TRIANGLES,
        .maxVertexCountPerArg = MOST_CORNERS,
        .maxTotalTriangleCount = CLUSTERS * MOST_TRIANGLES,
        .maxTotalVertexCount = CLUSTERS * MOST_CORNERS,
        .minPositionTruncateBitCount = 0,
    };
    ClusterInputs instance_inputs = template_inputs;
    instance_inputs.flags = flags(NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_BUILD);
    instance_inputs.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_INSTANTIATE_CLUSTER_TEMPLATES;
    ClusterInputs loose_inputs = template_inputs;
    loose_inputs.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLAS_FROM_TRIANGLES;
    loose_inputs.flags = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_TRACE;
    ClusterInputs blas_inputs = {
        .flags = instance_inputs.flags,
        .type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_BLAS_FROM_CLAS,
        .mode = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_EXPLICIT_DESTINATIONS,
    };
    blas_inputs.clasDesc = {.maxTotalClasCount = CLUSTERS, .maxClasCountPerArg = CLUSTERS};

    std::array<TemplateArguments, TEMPLATES.size()> templates = {};
    for (uint32_t index = 0; index < templates.size(); ++index) {
      const Source& source = TEMPLATES[index];
      templates[index] = {
          .triangleCount = source.triangles,
          .vertexCount = CornerCount(source),
          .indexFormat = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INDEX_FORMAT_8BIT,
          .baseGeometryIndexAndFlags = GeometryFlag(source),
          .indexBufferStride = 1,
          .vertexBufferStride = static_cast<NvU16>(source.posed ? sizeof(Corner) : 0),
          .geometryIndexAndFlagsBufferStride = 4,
          .indexBuffer = corner_buffer->GetGPUVirtualAddress() + CornerListPlace(source),
          .vertexBuffer = source.posed ? CornerAddress(index) : 0,
          .geometryIndexAndFlagsBuffer = geometry_buffer->GetGPUVirtualAddress(),
      };
      if (source.kind == Kind::MASKED && plant != Plant::BARE) {
        templates[index].opacityMicromapIndexFormat = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INDEX_FORMAT_32BIT;
        templates[index].opacityMicromapIndexBufferStride = 4;
        templates[index].opacityMicromapArray = cluster_micromaps_->GetGPUVirtualAddress();
        templates[index].opacityMicromapIndexBuffer = masks_->GetGPUVirtualAddress() + ((uint64_t{source.masks} + ((plant == Plant::LATE) ? 1 : 0)) * 4);
      }
    }
    std::vector<uint64_t> template_addresses;
    if (!Operate("templates", template_inputs, static_cast<uint32_t>(templates.size()), NVAPI_D3D12_RAYTRACING_CLUSTER_TEMPLATE_BYTE_ALIGNMENT, templates.data(), sizeof(templates),
                 &templates_, &template_addresses)) {
      return false;
    }
    std::array<InstanceArguments, INSTANCES> instances = {};
    for (uint32_t cluster = 0; cluster < INSTANCES; ++cluster) {
      instances[cluster] = {.clusterIdOffset = cluster,
                            .geometryIndexOffset = cluster,
                            .clusterTemplate = template_addresses[cluster % TEMPLATES.size()],
                            .vertexBuffer = {.StartAddress = DrawnAddress(cluster), .StrideInBytes = sizeof(DrawnCorner)}};
    }
    std::vector<uint64_t> cluster_addresses;
    if (!Operate("instances", instance_inputs, INSTANCES, NVAPI_D3D12_RAYTRACING_CLAS_BYTE_ALIGNMENT, instances.data(), sizeof(instances), &instances_, &cluster_addresses)) return false;
    std::array<ClusterArguments, LOOSE.size()> loose = {};
    for (uint32_t index = 0; index < loose.size(); ++index) {
      const uint32_t cluster = INSTANCES + index;
      Source source = LOOSE[index];
      if (plant == Plant::LOOSE) source.kind = Kind::SOLID;
      loose[index] = {
          .clusterId = cluster,
          .triangleCount = source.triangles,
          .vertexCount = CornerCount(source),
          .indexFormat = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INDEX_FORMAT_8BIT,
          .baseGeometryIndexAndFlags = cluster | GeometryFlag(source),
          .indexBufferStride = 1,
          .vertexBufferStride = sizeof(DrawnCorner),
          .indexBuffer = loose_corner_buffer->GetGPUVirtualAddress() + CornerListPlace(source),
          .vertexBuffer = DrawnAddress(cluster),
      };
    }
    std::vector<uint64_t> loose_addresses;
    // With the flag, as they were built before: for their bytes alone, no structure takes these.
    ClusterInputs flagged_inputs = loose_inputs;
    flagged_inputs.flags = template_inputs.flags;
    ComPtr<ID3D12Resource> flagged;
    if (!Operate("clusters from triangles with the micromaps' flag", flagged_inputs, static_cast<uint32_t>(loose.size()), NVAPI_D3D12_RAYTRACING_CLAS_BYTE_ALIGNMENT, loose.data(), sizeof(loose),
                 &flagged, &loose_addresses)) {
      return false;
    }
    if (!Operate("clusters from triangles", loose_inputs, static_cast<uint32_t>(loose.size()), NVAPI_D3D12_RAYTRACING_CLAS_BYTE_ALIGNMENT, loose.data(), sizeof(loose), &loose_, &loose_addresses)) return false;
    cluster_addresses.insert(cluster_addresses.end(), loose_addresses.begin(), loose_addresses.end());
    const ComPtr<ID3D12Resource> cluster_list = gpu_->Upload(cluster_addresses.data(), cluster_addresses.size() * 8);
    const BlasArguments whole = {.clusterCount = CLUSTERS, .clusterVAs = cluster_list->GetGPUVirtualAddress()};
    std::vector<uint64_t> blas_addresses;
    return Operate("cluster BLAS", blas_inputs, 1, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT, &whole, sizeof(whole), blas, &blas_addresses);
  }

  tw_rt_pt::Gpu* gpu_;
  ComPtr<ID3D12Resource> places_;  // 12 bytes a corner: the templates' pose and the ordinary structure
  ComPtr<ID3D12Resource> drawn_;   // the same, 16 bytes: the instances and the clusters from triangles
  ComPtr<ID3D12Resource> origins_;
  ComPtr<ID3D12Resource> masks_;
  // Read by the rays too: kept.
  ComPtr<ID3D12Resource> micromaps_;
  ComPtr<ID3D12Resource> cluster_micromaps_;
  ComPtr<ID3D12Resource> templates_;
  ComPtr<ID3D12Resource> instances_;
  ComPtr<ID3D12Resource> loose_;
  std::array<ComPtr<ID3D12Resource>, 2> kept_;
  ComPtr<ID3D12Resource> cluster_top_;
  ComPtr<ID3D12Resource> ordinary_top_;
  ComPtr<ID3D12RootSignature> root_;
};

std::vector<char> Read(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// The micro-triangles' order is the OMM SDK's, and every planted fault changes answers, in the finer micromaps too (`loose`: beside them
// alone): or its run on the card could not turn red.
int Tables() {
  int bad = 0;
  // Every micro-triangle's number times its middle's place, summed: the same sum over bird.h's index2dbary.
  constexpr std::array<std::pair<uint32_t, uint32_t>, 3> SUMS = {{{1, 21015}, {3, 17743180}, {FINEST, 2670365056}}};
  for (const auto& [level, sum] : SUMS) {
    uint32_t ours = 0;
    uint32_t lost = 0;
    for (uint32_t micro = 0; micro < (1u << (2 * level)); ++micro) {
      const auto& [first, second, third] = Middle(micro, level);
      ours += (micro + 1) * (first + (1000 * second));
      // The middle one's middle, and so on, is the same place at the finest level.
      const uint32_t scale = 1u << (FINEST - level);
      lost += (MicroTriangle({first * scale, second * scale, third * scale}, level) != micro) ? 1 : 0;
    }
    const bool good = ours == sum && lost == 0;
    std::printf("%s the micro-triangles' order at level %u: sum %u, the OMM SDK's %u; %u not found again\n", good ? "ok  " : "FAIL", level, ours, sum, lost);
    bad += good ? 0 : 1;
  }
  for (const auto& [name, plant] : PLANTS) {
    const RayCount four = ChangedBy(plant, false);
    const RayCount two = ChangedBy(plant, true);
    const bool in_four = plant != Plant::DROPPED;
    const bool in_masks = plant != Plant::LOOSE;
    const bool good = (two.fine != 0) == in_masks && two.all > two.fine && (four.fine != 0) == (in_four && in_masks) && (four.all > four.fine) == in_four;
    std::printf("%s planted '%s' changes %u of %zu rays with 4 states, %u with 2 (in the finer micromaps %u and %u)\n", good ? "ok  " : "FAIL", name.data(), four.all,
                RAYS.size(), two.all, four.fine, two.fine);
    bad += good ? 0 : 1;
  }
  std::printf(bad == 0 ? "TABLES PASS\n" : "TABLES FAIL (%d)\n", bad);
  return bad == 0 ? 0 : 1;
}

}  // namespace

int main(int count, char** words) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a program that ends badly has said all it had to say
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
  if (!scene.Create(plant)) {
    gpu.PrintMessages();  // why it was refused
    return std::printf("FAIL the scene\n"), 1;
  }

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
      std::optional<Answers> ordinary;
      for (const bool clusters : {false, true}) {
        const std::optional<Answers> answers = scene.Trace(pipeline.Get(), clusters, (two && !(clusters && plant == Plant::DROPPED)) ? FORCE_2_STATE : 0u);
        const RayCount wrong = answers ? Wrong(*answers, two, Plant::NONE) : CountRays([](size_t) { return true; });
        std::printf("%s %s, %s, %u states, %s: %u of %zu rays wrong (%u in the finer micromaps)\n", (wrong.all == 0) ? "ok  " : "FAIL", option_name, kernel.name,
                    two ? 2u : 4u, clusters ? "clusters" : "ordinary triangles", wrong.all, RAYS.size(), wrong.fine);
        if (!clusters) ordinary = answers;
        if (!clusters || !answers) {
          bad += (wrong.all == 0) ? 0 : 1;
          continue;
        }
        if (ordinary && wrong.all != 0) {
          // Not 0 beside green ordinary triangles: the clusters are wrong. 0 with both red: this file's table is.
          const RayCount unlike_ordinary = CountRays([&](size_t ray) { return (*answers)[ray] != (*ordinary)[ray]; });
          std::printf("     the clusters answer otherwise than the ordinary triangles at %u rays (%u in the finer micromaps)\n", unlike_ordinary.all, unlike_ordinary.fine);
        }
        bad_masks += (wrong.all == 0) ? 0 : 1;
        if (plant == Plant::NONE) continue;
        const uint32_t changed = ChangedBy(plant, two).all;
        due += (changed != 0) ? 1 : 0;
        const uint32_t otherwise = Wrong(*answers, two, plant).all;
        std::printf("     planted '%s': %u rays wrong expected, %u rays answer otherwise than that fault makes them\n", planted->first.data(), changed, otherwise);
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
