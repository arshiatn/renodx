/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// rt_place.cs_6_5.hlsl and rt_kept_boxes.cs_6_5.hlsl on the card, bound as rt_d3d12.hpp binds them: meshes with their build rows and
// boxes, frames of draws, the instance list after each (card.cpp, tw_unreal_meshes). Nothing is traced here; scratch.hpp alone builds ray structures and traces them.
#pragma once

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_helper/rt_place_scratch.hpp"
#include "test/tw_device.hpp"
#include "test/tw_end_if_asked.hpp"

namespace place_card {

using Microsoft::WRL::ComPtr;

constexpr uint32_t RECORDS = 16384;
constexpr uint32_t CAPACITY = 32768;
constexpr uint32_t ENTRIES = CAPACITY * 2;
constexpr uint32_t VERTICES = 1u << 18;
constexpr uint32_t CAPTURES = 1024;
constexpr uint32_t JOBS = 16384;
constexpr uint32_t FOREVER = 0xFFFFFF;
// Behind the scratch's parts (rt_place ScratchCards): the cards placed and the largest one's radius.
constexpr uint64_t CARDS_AT = (uint64_t{ENTRIES} * 13) + 32;
// rt_place's sway_flags and the table's bits.
constexpr uint32_t ONE_AT_A_PLACE = 4;
constexpr uint32_t OWN_MOTION = 8;
constexpr uint32_t MOVING_NOW = 1;
constexpr uint32_t DRAWN = 4;
constexpr uint32_t WHOLE = 8;
constexpr uint32_t MOVED = 16;
constexpr uint32_t DRAWN_ONCE = 64;
constexpr uint32_t RESTED = 128;

inline void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("SETUP FAILED: %s (0x%08X)\n", what, static_cast<unsigned>(result));
  std::exit(2);
}

using Vector = std::array<double, 3>;
using Rows = std::array<float, 12>;  // 3 x 4
inline double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
inline Vector Along(const Vector& a, const Vector& b, double t) { return {a[0] + (b[0] * t), a[1] + (b[1] * t), a[2] + (b[2] * t)}; }

struct View {
  std::array<float, 16> rows = {};
  [[nodiscard]] std::array<double, 4> Clip(const Vector& p) const {
    std::array<double, 4> clip = {};
    for (size_t row = 0; row < 4; ++row) clip[row] = (rows[row * 4] * p[0]) + (rows[(row * 4) + 1] * p[1]) + (rows[(row * 4) + 2] * p[2]) + rows[(row * 4) + 3];
    return clip;
  }
};

// Left-handed, y up; `far_first`: depth 1 at the near plane.
inline View MakeView(const Vector& at, double yaw, double pitch, double tan_half_up, double aspect, double near_plane, double far_plane, bool far_first = false) {
  const Vector forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const Vector right = {std::cos(yaw), 0.0, -std::sin(yaw)};
  const Vector up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]), (forward[0] * right[1]) - (forward[1] * right[0])};
  const double slope = (far_first ? -near_plane : far_plane) / (far_plane - near_plane);
  const double start = (far_first ? far_plane : -near_plane) * (far_first ? near_plane : far_plane) / (far_plane - near_plane);
  View view;
  const auto row = [&](size_t index, const Vector& axis, double scale, double offset) {
    for (size_t column = 0; column < 3; ++column) view.rows[(index * 4) + column] = static_cast<float>(axis[column] * scale);
    view.rows[(index * 4) + 3] = static_cast<float>((-Dot(axis, at) * scale) + offset);
  };
  row(0, right, 1.0 / (tan_half_up * aspect), 0.0);
  row(1, up, 1.0 / tan_half_up, 0.0);
  row(2, forward, slope, start);
  row(3, forward, 1.0, 0.0);
  return view;
}

struct Box {
  std::array<float, 3> low = {};
  std::array<float, 3> high = {};
};

// Whether the box (in the instance's own space, `size` times as large) meets the view: its faces clipped by the view's six
// planes, or the view wholly inside it.
inline bool Meets(const Box& box, const Rows& place, const View& view, double size) {
  std::array<Vector, 8> corners;
  for (size_t corner = 0; corner < 8; ++corner) {
    Vector own = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      const double middle = (double{box.low[axis]} + box.high[axis]) * 0.5;
      const double half = (double{box.high[axis]} - box.low[axis]) * 0.5 * size;
      own[axis] = middle + ((((corner >> axis) & 1) != 0) ? half : -half);
    }
    for (size_t row = 0; row < 3; ++row) corners[corner][row] = (place[row * 4] * own[0]) + (place[(row * 4) + 1] * own[1]) + (place[(row * 4) + 2] * own[2]) + place[(row * 4) + 3];
  }
  const auto inside = [&](const Vector& p, size_t plane) {
    const auto clip = view.Clip(p);
    switch (plane) {
      case 0:  return clip[3] + clip[0];
      case 1:  return clip[3] - clip[0];
      case 2:  return clip[3] + clip[1];
      case 3:  return clip[3] - clip[1];
      case 4:  return clip[2];
      default: return clip[3] - clip[2];
    }
  };
  constexpr std::array<std::array<size_t, 4>, 6> FACES = {{{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}}};
  for (const auto& face : FACES) {
    std::vector<Vector> polygon;
    for (const size_t corner : face) polygon.push_back(corners[corner]);
    for (size_t plane = 0; plane < 6 && !polygon.empty(); ++plane) {
      std::vector<Vector> clipped;
      for (size_t index = 0; index < polygon.size(); ++index) {
        const Vector& from = polygon[index];
        const Vector& to = polygon[(index + 1) % polygon.size()];
        const double from_inside = inside(from, plane);
        const double to_inside = inside(to, plane);
        if (from_inside >= 0.0) clipped.push_back(from);
        if ((from_inside >= 0.0) != (to_inside >= 0.0)) {
          const double t = from_inside / (from_inside - to_inside);
          clipped.push_back(Along(from, {to[0] - from[0], to[1] - from[1], to[2] - from[2]}, t));
        }
      }
      polygon = std::move(clipped);
    }
    if (!polygon.empty()) return true;
  }
  // No face reaches into the view: the view is wholly inside the box or wholly outside. A point of the view: the middle of
  // the box's own directions decides, so the camera's near plane's middle is asked against the box's six faces.
  const Vector forward = {view.rows[12], view.rows[13], view.rows[14]};
  const double slope = Dot({view.rows[8], view.rows[9], view.rows[10]}, forward);
  // The camera's place by its three equations (Cramer's rule), then half way between the planes along its axis.
  const Vector a = {view.rows[0], view.rows[1], view.rows[2]};
  const Vector b = {view.rows[4], view.rows[5], view.rows[6]};
  const auto cross = [](const Vector& p, const Vector& q) { return Vector{(p[1] * q[2]) - (p[2] * q[1]), (p[2] * q[0]) - (p[0] * q[2]), (p[0] * q[1]) - (p[1] * q[0])}; };
  const Vector bc = cross(b, forward);
  const Vector ca = cross(forward, a);
  const Vector ab = cross(a, b);
  const double determinant = Dot(a, bc);
  Vector camera = {};
  for (size_t axis = 0; axis < 3; ++axis) camera[axis] = -((bc[axis] * view.rows[3]) + (ca[axis] * view.rows[7]) + (ab[axis] * view.rows[15])) / determinant;
  const double start = Dot({view.rows[8], view.rows[9], view.rows[10]}, camera) + view.rows[11];
  const double first = -start / slope;
  const double second = start / (1.0 - slope);
  const Vector point = Along(camera, forward, (first + second) * 0.5);
  // In the box's own directions.
  Vector offset = {};
  const Vector& origin = corners[0];
  for (size_t axis = 0; axis < 3; ++axis) offset[axis] = point[axis] - origin[axis];
  for (size_t axis = 0; axis < 3; ++axis) {
    const Vector& end = corners[size_t{1} << axis];
    const Vector edge = {end[0] - origin[0], end[1] - origin[1], end[2] - origin[2]};
    const double share = Dot(offset, edge) / Dot(edge, edge);  // the instances turn and scale, they do not shear
    if (!(share >= 0.0 && share <= 1.0)) return false;
  }
  return true;
}

struct Desc {
  Rows rows = {};
  uint32_t id_and_mask = 0;
  uint32_t frame_and_flags = 0;
  uint64_t blas = 0;
  [[nodiscard]] uint32_t Record() const { return id_and_mask & 0xFFFFFF; }
};
static_assert(sizeof(Desc) == 64);

// A mesh of the scene and what the helper knows of it.
struct Mesh {
  uint32_t record = 0;
  Box box;
  Rows build = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  bool card = false;  // a far tree's cards: the top bit of its BLAS address
};
struct Draw {
  const Mesh* mesh = nullptr;
  std::vector<Rows> places;  // empty: drawn, its turn rested
  std::vector<float> gone;   // a place each, or none: 1 - how much of it the game shows (its rows' 4th texel's w)
  uint32_t bits = DRAWN | WHOLE;
  uint32_t job_flags = 0;  // rt_place's PLACE_*
};

class Card {
 public:
  Card() {
    const auto adapter = tw_test::Adapter();
    if (!adapter) std::exit(2);
#if defined(KEPT_DEBUG_LAYER)
    ComPtr<ID3D12Debug> debug;
    Need(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "the debug layer");
    debug->EnableDebugLayer();
#endif
    Need(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_)), "device");
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE};
    Need(device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue_)), "queue");
    Need(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COMPUTE, IID_PPV_ARGS(&allocator_)), "allocator");
    Need(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COMPUTE, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_)), "list");
    list_->Close();
    Need(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "fence");
    MakeRoots();
    descs_ = {Buffer(uint64_t{CAPACITY} * 64), Buffer(uint64_t{CAPACITY} * 64)};
    state_ = Buffer(16 + (uint64_t{ENTRIES} * 4));
    scratch_ = Buffer(twattila::dlaa_helper::PlaceScratchBytes(CAPACITY));
    build_rows_ = Buffer(uint64_t{RECORDS} * 48);
    boxes_ = Buffer(uint64_t{RECORDS} * 32);
    vertices_ = Upload(uint64_t{VERTICES} * 16, &vertex_data_);
    jobs_ = Upload((uint64_t{RECORDS} * 8) + (uint64_t{JOBS} * 32), &job_data_);
    captures_ = Upload(uint64_t{CAPTURES} * 48, &capture_data_);
    rows_upload_ = Upload(uint64_t{RECORDS} * 48, &row_data_);
    readback_ = Resource(D3D12_HEAP_TYPE_READBACK, uint64_t{CAPACITY} * 64 + 65536, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 1 + PIECES, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    Need(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap_)), "heap");
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_SRV_DIMENSION_BUFFER,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                  .Buffer = {.NumElements = VERTICES * 4, .Flags = D3D12_BUFFER_SRV_FLAG_RAW}};
    // The rows, then rt_scene_pieces.hlsli's array: the corners lie in one piece of the game's, the others are null.
    D3D12_CPU_DESCRIPTOR_HANDLE place = heap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < 1 + PIECES; ++index, place.ptr += device_->GetDescriptorHandleIncrementSize(heap_desc.Type)) {
      device_->CreateShaderResourceView((index == 0 || index == 1 + PIECE) ? vertices_.Get() : nullptr, &view, place);
    }
  }

  [[nodiscard]] ComPtr<ID3D12PipelineState> Pipeline(std::span<const BYTE> code) const {
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = roots_.Get(), .CS = {.pShaderBytecode = code.data(), .BytecodeLength = code.size()}};
    ComPtr<ID3D12PipelineState> pipeline;
    Need(device_->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)), "pipeline");
    return pipeline;
  }

  // An empty scene: no instances, no boxes.
  void Clear() {
    Begin();
    ComPtr<ID3D12Resource> zeros = Resource(D3D12_HEAP_TYPE_UPLOAD, uint64_t{RECORDS} * 32, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    void* mapped = nullptr;
    Need(zeros->Map(0, nullptr, &mapped), "map");
    std::memset(mapped, 0, size_t{RECORDS} * 32);
    list_->CopyBufferRegion(boxes_.Get(), 0, zeros.Get(), 0, uint64_t{RECORDS} * 32);
    list_->CopyBufferRegion(state_.Get(), 0, zeros.Get(), 0, 16);
    End();
    for (uint32_t record = 0; record < RECORDS; ++record) table_[record] = 0;
  }

  // The meshes' build rows, and their boxes by `kernel` from their corners (`corners`: those of each mesh as captured, its build
  // rows applied; the rows follow them as Capture leaves them), with the captures' `flags`.
  void Build(std::span<const Mesh> meshes, const std::vector<std::vector<std::array<float, 4>>>& corners, ID3D12PipelineState* kernel, uint32_t flags = 8) {
    for (size_t first = 0; first < meshes.size(); first += CAPTURES) {
      const size_t count = std::min<size_t>(meshes.size() - first, CAPTURES);
      uint32_t next = 0;
      for (size_t index = 0; index < count; ++index) {
        const Mesh& mesh = meshes[first + index];
        const auto& own = corners[first + index];
        const auto corner_count = static_cast<uint32_t>(own.size());
        const std::array<uint32_t, 12> capture = {(PIECE << 26) + next, corner_count, 0, 0, mesh.record, 0, 0, flags, 0, 0, next + corner_count};
        std::memcpy(capture_data_ + (index * 48), capture.data(), 48);
        std::memcpy(vertex_data_ + (size_t{next} * 16), own.data(), own.size() * 16);
        std::memcpy(row_data_ + (index * 48), mesh.build.data(), 48);
        next += static_cast<uint32_t>(own.size());
        std::memcpy(vertex_data_ + (size_t{next} * 16), mesh.build.data(), 48);
        next += 4;
        if (next > VERTICES) Need(E_FAIL, "vertices");
        table_[mesh.record] = ((blas_ != 0) ? blas_ : (uint64_t{mesh.record + 1} << 16)) | (mesh.card ? uint64_t{1} << 63 : 0);
      }
      Begin();
      for (size_t index = 0; index < count; ++index) {
        list_->CopyBufferRegion(build_rows_.Get(), uint64_t{meshes[first + index].record} * 48, rows_upload_.Get(), index * 48, 48);
      }
      list_->SetPipelineState(kernel);
      list_->SetComputeRootShaderResourceView(2, captures_->GetGPUVirtualAddress());
      list_->SetComputeRootUnorderedAccessView(5, boxes_->GetGPUVirtualAddress());
      list_->SetComputeRoot32BitConstant(8, RECORDS, 0);
      list_->Dispatch(static_cast<UINT>(count), 1, 1);
      End();
    }
  }

  // A frame: its draws, its camera. What the scene holds after it: Scene(). `behind`: recorded behind the placing, in its list.
  void Frame(ID3D12PipelineState* kernel, uint32_t frame, std::span<const Draw> draws, const View* view, uint32_t recent_frames, uint32_t flags,
             const std::map<uint32_t, uint32_t>& bits = {}, float sway_range = 0.f, const std::function<void()>& behind = {}) {
    std::vector<uint64_t> table = table_;
    for (const auto& [record, more] : bits) table[record] |= more;
    uint32_t instances = 0;
    uint32_t jobs = 0;
    for (const Draw& draw : draws) {
      table[draw.mesh->record] |= draw.bits;
      if (draw.places.empty()) continue;
      const std::array<uint32_t, 8> job = {instances, static_cast<uint32_t>(draw.places.size()), instances * 4, draw.job_flags, draw.mesh->record};
      std::memcpy(job_data_ + (size_t{RECORDS} * 8) + (size_t{jobs} * 32), job.data(), 32);
      for (size_t index = 0; index < draw.places.size(); ++index) {
        std::memcpy(vertex_data_ + (size_t{instances} * 64), draw.places[index].data(), 48);
        if (!draw.gone.empty()) std::memcpy(vertex_data_ + (size_t{instances} * 64) + 60, &draw.gone[index], 4);
        ++instances;
      }
      ++jobs;
    }
    if (jobs > JOBS || instances * 4 > VERTICES) Need(E_FAIL, "too many draws");
    std::memcpy(job_data_, table.data(), size_t{RECORDS} * 8);
    Begin();
    list_->SetPipelineState(kernel);
    list_->SetComputeRootShaderResourceView(0, descs_[last_]->GetGPUVirtualAddress());
    list_->SetComputeRootShaderResourceView(2, jobs_->GetGPUVirtualAddress());
    list_->SetComputeRootUnorderedAccessView(3, descs_[1 - last_]->GetGPUVirtualAddress());
    list_->SetComputeRootUnorderedAccessView(4, build_rows_->GetGPUVirtualAddress());
    list_->SetComputeRootUnorderedAccessView(5, state_->GetGPUVirtualAddress());
    list_->SetComputeRootUnorderedAccessView(6, scratch_->GetGPUVirtualAddress());
    list_->SetComputeRootShaderResourceView(7, boxes_->GetGPUVirtualAddress());
    constexpr View NONE;
    list_->SetComputeRoot32BitConstants(9, 16, (view != nullptr ? *view : NONE).rows.data(), 0);
    const std::array<uint32_t, 4> sway = {flags, std::bit_cast<uint32_t>(sway_range), ENTRIES, 0};
    list_->SetComputeRoot32BitConstants(9, 4, sway.data(), 16);
    for (const auto& [mode, threads] : {std::pair{0u, CAPACITY}, std::pair{1u, instances + CAPACITY}, std::pair{2u, instances + CAPACITY}, std::pair{3u, instances + CAPACITY}}) {
      const std::array<uint32_t, 8> constants = {mode | 16u, std::max(jobs, 1u), instances, 0, frame, CAPACITY, recent_frames, RECORDS};
      list_->SetComputeRoot32BitConstants(8, 8, constants.data(), 0);
      list_->Dispatch((std::min(threads, ENTRIES) + 63) / 64, 1, 1);
      const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
      list_->ResourceBarrier(1, &barrier);
    }
    if (behind) behind();
    End();
    last_ = 1 - last_;
  }

  [[nodiscard]] std::vector<Desc> Scene() {
    std::vector<uint8_t> count_bytes = Read(state_.Get(), 16);
    uint32_t count = 0;
    std::memcpy(&count, count_bytes.data(), 4);
    count = std::min(count, CAPACITY);  // the counter also has those that found no room
    std::vector<Desc> scene(count);
    if (count != 0) {
      const std::vector<uint8_t> bytes = Read(descs_[last_].Get(), uint64_t{count} * 64);
      std::memcpy(scene.data(), bytes.data(), bytes.size());
    }
    return scene;
  }

  // The counters and the table; the table's second halves, a word each; what rt_place says of the cards.
  [[nodiscard]] std::vector<uint32_t> State() {
    std::vector<uint32_t> words(4 + size_t{ENTRIES});
    std::memcpy(words.data(), Read(state_.Get(), words.size() * 4).data(), words.size() * 4);
    return words;
  }
  [[nodiscard]] std::vector<uint32_t> Checks() {
    std::vector<uint32_t> words(size_t{ENTRIES} * 3);
    std::memcpy(words.data(), Read(scratch_.Get(), words.size() * 4).data(), words.size() * 4);
    return {words.begin() + (size_t{ENTRIES} * 2), words.end()};
  }
  [[nodiscard]] std::array<uint32_t, 2> Cards() {
    std::array<uint32_t, 2> cards = {};
    std::memcpy(cards.data(), Read(scratch_.Get(), CARDS_AT + sizeof(cards)).data() + CARDS_AT, sizeof(cards));
    return cards;
  }

  [[nodiscard]] std::vector<uint8_t> Boxes(uint32_t records) { return Read(boxes_.Get(), uint64_t{records} * 32); }

 protected:
  [[nodiscard]] ComPtr<ID3D12Resource> Resource(D3D12_HEAP_TYPE type, uint64_t bytes, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) const {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    Need(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource)), "buffer");
    return resource;
  }
  [[nodiscard]] ComPtr<ID3D12Resource> Buffer(uint64_t bytes) const {
    return Resource(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
  }
  [[nodiscard]] ComPtr<ID3D12Resource> Upload(uint64_t bytes, uint8_t** data) const {
    ComPtr<ID3D12Resource> buffer = Resource(D3D12_HEAP_TYPE_UPLOAD, bytes, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    void* mapped = nullptr;
    Need(buffer->Map(0, nullptr, &mapped), "map");
    std::memset(mapped, 0, bytes);
    *data = static_cast<uint8_t*>(mapped);
    return buffer;
  }
  static constexpr UINT PIECES = 34;  // rt_corner_places.h CORNER_PIECES
  static constexpr UINT PIECE = 5;    // the one that holds the corners
  void MakeRoots() {
    const std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 7},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = PIECES, .BaseShaderRegister = 53, .OffsetInDescriptorsFromTableStart = 1},
    }};
    std::array<D3D12_ROOT_PARAMETER, 10> parameters = {};
    const auto view = [&](size_t index, D3D12_ROOT_PARAMETER_TYPE type, UINT shader_register, UINT space = 0) {
      parameters[index] = {.ParameterType = type, .Descriptor = {.ShaderRegister = shader_register, .RegisterSpace = space}};
    };
    view(0, D3D12_ROOT_PARAMETER_TYPE_SRV, 0);
    parameters[1] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 2, .pDescriptorRanges = ranges.data()}};
    view(2, D3D12_ROOT_PARAMETER_TYPE_SRV, 8);
    view(3, D3D12_ROOT_PARAMETER_TYPE_UAV, 6);
    view(4, D3D12_ROOT_PARAMETER_TYPE_UAV, 7);
    view(5, D3D12_ROOT_PARAMETER_TYPE_UAV, 8);
    view(6, D3D12_ROOT_PARAMETER_TYPE_UAV, 0, 1);
    view(7, D3D12_ROOT_PARAMETER_TYPE_SRV, 18);
    parameters[8] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 1, .Num32BitValues = 8}};
    parameters[9] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 2, .Num32BitValues = 20}};
    const D3D12_ROOT_SIGNATURE_DESC desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> error;
    Need(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error), "root signature");
    Need(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&roots_)), "root signature");
  }
  void Begin() {
    Need(allocator_->Reset(), "allocator reset");
    Need(list_->Reset(allocator_.Get(), nullptr), "list reset");
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list_->SetDescriptorHeaps(1, heaps);
    list_->SetComputeRootSignature(roots_.Get());
    list_->SetComputeRootDescriptorTable(1, heap_->GetGPUDescriptorHandleForHeapStart());
  }
  void End() {
    Need(list_->Close(), "list");
    ID3D12CommandList* lists[] = {list_.Get()};
    tw_test::EndIfAsked();
    queue_->ExecuteCommandLists(1, lists);
    Need(queue_->Signal(fence_.Get(), ++value_), "signal");
    Need(fence_->SetEventOnCompletion(value_, nullptr), "wait");
    Need(device_->GetDeviceRemovedReason(), "the card");
  }
  [[nodiscard]] std::vector<uint8_t> Read(ID3D12Resource* source, uint64_t bytes) {
    Begin();
    list_->CopyBufferRegion(readback_.Get(), 0, source, 0, bytes);
    End();
    std::vector<uint8_t> data(bytes);
    void* mapped = nullptr;
    const D3D12_RANGE range = {.Begin = 0, .End = bytes};
    Need(readback_->Map(0, &range, &mapped), "map");
    std::memcpy(data.data(), mapped, bytes);
    readback_->Unmap(0, nullptr);
    return data;
  }

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  uint64_t value_ = 0;
  ComPtr<ID3D12RootSignature> roots_;
  ComPtr<ID3D12DescriptorHeap> heap_;
  std::array<ComPtr<ID3D12Resource>, 2> descs_;
  ComPtr<ID3D12Resource> state_;
  ComPtr<ID3D12Resource> scratch_;
  ComPtr<ID3D12Resource> build_rows_;
  ComPtr<ID3D12Resource> boxes_;
  ComPtr<ID3D12Resource> vertices_;
  ComPtr<ID3D12Resource> jobs_;
  ComPtr<ID3D12Resource> captures_;
  ComPtr<ID3D12Resource> rows_upload_;
  ComPtr<ID3D12Resource> readback_;
  uint8_t* vertex_data_ = nullptr;
  uint8_t* job_data_ = nullptr;
  uint8_t* capture_data_ = nullptr;
  uint8_t* row_data_ = nullptr;
  std::vector<uint64_t> table_ = std::vector<uint64_t>(RECORDS);
  uint64_t blas_ = 0;  // every mesh's (0: a number, for a scene nothing is built from)
  size_t last_ = 0;
};

inline Rows Place(double x, double y, double z, double yaw = 0.0, double scale = 1.0) {
  const auto c = static_cast<float>(std::cos(yaw) * scale);
  const auto s = static_cast<float>(std::sin(yaw) * scale);
  return {c, 0.f, s, static_cast<float>(x), 0.f, static_cast<float>(scale), 0.f, static_cast<float>(y), -s, 0.f, c, static_cast<float>(z)};
}

// The box's eight corners (and four again: triangles), in the mesh's space.
inline std::vector<std::array<float, 4>> Corners(const Box& box) {
  std::vector<std::array<float, 4>> corners;
  for (size_t corner = 0; corner < 12; ++corner) {
    corners.push_back({(corner & 1) != 0 ? box.high[0] : box.low[0], (corner & 2) != 0 ? box.high[1] : box.low[1], (corner & 4) != 0 ? box.high[2] : box.low[2], 0.f});
  }
  return corners;
}

// `corners` as captured with the first instance at `build`.
inline std::vector<std::array<float, 4>> Captured(std::vector<std::array<float, 4>> corners, const Rows& build) {
  for (auto& corner : corners) {
    const std::array<float, 4> own = corner;
    for (size_t row = 0; row < 3; ++row) corner[row] = (build[row * 4] * own[0]) + (build[(row * 4) + 1] * own[1]) + (build[(row * 4) + 2] * own[2]) + build[(row * 4) + 3];
  }
  return corners;
}

}  // namespace place_card
