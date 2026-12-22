/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Keep Buildings and Trees Out of View (R-2508), the helper's half on the card: rt_kept_boxes.cs_6_5.hlsl and
// rt_place.cs_6_5.hlsl themselves over synthetic frames (recordings have one still camera), bound as rt_d3d12.hpp binds them.
// The test plays the game and the helper: which meshes a frame draws (their exact box against the view), the records' table,
// the jobs. No ray structure is built and nothing is traced.
// Bars (written before any run) and, with each, the planted fault that must fail it:
//   box  200 meshes with left-out triangles in them: the smallest and largest corner in the mesh's own space equal the processor's,
//        bit for bit where its first instance stands at the world's origin, within 2 mm where it is turned and stands up to 4 km
//        off; a dynamic capture writes none. Faults: the left-out triangles counted; the box round the turned instance.
//   view 20,000 random boxes in 100 views against an exact processor answer (the box's faces clipped by the view, in doubles):
//        none different, but those whose answer changes with the box 0.1 % larger or smaller. Fault: the view's five normals alone.
//   C1   a street of 200 meshes, each turned its own way and captured where it stands, ten turned houses of one more mesh and 100
//        equal stakes 1 m apart leaves the view as the camera turns; 5,000 frames away: the
//        instance list equals the whole street's (count and rows). Faults: 300 frames; the neighbours' "moved" rule; the boxes round the turned first instances.
//   C2   in view and not drawn for more than 8 frames, its mesh drawn elsewhere and its turn come: 0. Fault: the in-view rule off.
//   back a house 5,000 frames out of view comes back while its mesh rests its turn: one instance in every frame; of two of one mesh
//        the fallen one goes at the turn. Fault: the rest not told.
//   C3   an object moves while drawn: its old place gone in that frame. Fault: it rests its turn (PLACE_TURNS).
//   C11  two meshes at one origin, one of them alone in the picture: both stay. Fault: one_at_a_place sent.
//   C13  a long wall removed in view, its origin 20 m outside the picture: gone. Fault: the origin test.
//   C14  the same wall wholly outside the view: stays. Fault: the box test turned round.
//   A6   Unreal's view, which has no far plane: a tree drawn 600 frames behind a wall stays; out of view 1,200 frames it stays; taken
//        away in view it is gone in the next frame; another level of detail drawn in its place while its foot is outside the picture
//        and its crown inside: that level alone; at a camera cut (recent frames 0) what is unseen is gone. Faults: no far plane
//        known; the foot in place of the box; the cut not told.
//   C15  an engine that moves, then leaves the view: nothing on its way, gone after 300 frames. Fault: its mark not sent.
//   C17  a mesh drawn in one frame alone: gone after 300 frames. Fault: not told.
//   C18  a new battle (kept frames 1): nothing of the old one. Fault: the old number.
//   nobox a mesh without a box (every mesh of a recording): gone in view by its origin, kept behind the camera. Fault: never in view.
//   off  2,400 random frames without the row: the same list, byte for byte, as rt_place made before the row (shaders.py BASE).
//        Faults: the table's bit 64 or 128 heard without the row.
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
#include <format>
#include <limits>
#include <map>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "test/tw_device.hpp"

#include "kept_boxes.h"
#include "kept_boxes_all.h"
#include "kept_boxes_world.h"
#include "place.h"
#include "place_before.h"
#include "place_five_axes.h"
#include "place_no_box.h"
#include "place_no_far.h"
#include "place_once_without.h"
#include "place_rest_without.h"
#include "place_turned.h"
#include "place_world.h"

using Microsoft::WRL::ComPtr;

static constexpr uint32_t RECORDS = 16384;
static constexpr uint32_t CAPACITY = 32768;
static constexpr uint32_t ENTRIES = CAPACITY * 2;
static constexpr uint32_t VERTICES = 1u << 18;
static constexpr uint32_t CAPTURES = 1024;
static constexpr uint32_t JOBS = 1024;
static constexpr uint32_t FOREVER = 0xFFFFFF;
// rt_place's sway_flags and the table's bits.
static constexpr uint32_t ONE_AT_A_PLACE = 4;
static constexpr uint32_t OWN_MOTION = 8;
static constexpr uint32_t MOVING_NOW = 1;
static constexpr uint32_t DRAWN = 4;
static constexpr uint32_t WHOLE = 8;
static constexpr uint32_t MOVED = 16;
static constexpr uint32_t DRAWN_ONCE = 64;
static constexpr uint32_t RESTED = 128;

static void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("SETUP FAILED: %s (0x%08X)\n", what, static_cast<unsigned>(result));
  std::exit(2);
}

using Vector = std::array<double, 3>;
using Rows = std::array<float, 12>;  // 3 x 4
static double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
static Vector Along(const Vector& a, const Vector& b, double t) { return {a[0] + (b[0] * t), a[1] + (b[1] * t), a[2] + (b[2] * t)}; }

struct View {
  std::array<float, 16> rows = {};
  [[nodiscard]] std::array<double, 4> Clip(const Vector& p) const {
    std::array<double, 4> clip = {};
    for (size_t row = 0; row < 4; ++row) clip[row] = (rows[row * 4] * p[0]) + (rows[(row * 4) + 1] * p[1]) + (rows[(row * 4) + 2] * p[2]) + rows[(row * 4) + 3];
    return clip;
  }
};

// Left-handed, y up; `far_first`: depth 1 at the near plane.
static View MakeView(const Vector& at, double yaw, double pitch, double tan_half_up, double aspect, double near_plane, double far_plane, bool far_first = false) {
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
static bool Meets(const Box& box, const Rows& place, const View& view, double size) {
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
};
struct Draw {
  const Mesh* mesh = nullptr;
  std::vector<Rows> places;  // empty: drawn, its turn rested
  uint32_t bits = DRAWN | WHOLE;
};

class Card {
 public:
  Card() {
    const auto adapter = tw_test::Adapter();
    if (!adapter) std::exit(2);
#if defined(KEPT_DEBUG_LAYER)
    if (ComPtr<ID3D12Debug> debug; SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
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
    scratch_ = Buffer((uint64_t{ENTRIES} * 9) + 4096);
    build_rows_ = Buffer(uint64_t{RECORDS} * 48);
    boxes_ = Buffer(uint64_t{RECORDS} * 32);
    vertices_ = Upload(uint64_t{VERTICES} * 16, &vertex_data_);
    jobs_ = Upload((uint64_t{RECORDS} * 8) + (uint64_t{JOBS} * 32), &job_data_);
    captures_ = Upload(uint64_t{CAPTURES} * 32, &capture_data_);
    rows_upload_ = Upload(uint64_t{RECORDS} * 48, &row_data_);
    readback_ = Resource(D3D12_HEAP_TYPE_READBACK, uint64_t{CAPACITY} * 64 + 65536, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 1, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    Need(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap_)), "heap");
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_BUFFER,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Buffer = {.NumElements = VERTICES}};
    device_->CreateShaderResourceView(vertices_.Get(), &view, heap_->GetCPUDescriptorHandleForHeapStart());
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
        const std::array<uint32_t, 8> capture = {next, static_cast<uint32_t>(own.size()), 0, 0, mesh.record, 0, 0, flags};
        std::memcpy(capture_data_ + (index * 32), capture.data(), 32);
        std::memcpy(vertex_data_ + (size_t{next} * 16), own.data(), own.size() * 16);
        std::memcpy(row_data_ + (index * 48), mesh.build.data(), 48);
        next += static_cast<uint32_t>(own.size());
        std::memcpy(vertex_data_ + (size_t{next} * 16), mesh.build.data(), 48);
        next += 4;
        if (next > VERTICES) Need(E_FAIL, "vertices");
        table_[mesh.record] = uint64_t{mesh.record + 1} << 16;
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

  // A frame: its draws, its camera. What the scene holds after it: Scene().
  void Frame(ID3D12PipelineState* kernel, uint32_t frame, std::span<const Draw> draws, const View* view, uint32_t recent_frames, uint32_t flags,
             const std::map<uint32_t, uint32_t>& bits = {}) {
    std::vector<uint64_t> table = table_;
    for (const auto& [record, more] : bits) table[record] |= more;
    uint32_t instances = 0;
    uint32_t jobs = 0;
    for (const Draw& draw : draws) {
      table[draw.mesh->record] |= draw.bits;
      if (draw.places.empty()) continue;
      const std::array<uint32_t, 8> job = {instances, static_cast<uint32_t>(draw.places.size()), instances * 4, 0, draw.mesh->record};
      std::memcpy(job_data_ + (size_t{RECORDS} * 8) + (size_t{jobs} * 32), job.data(), 32);
      for (const Rows& place : draw.places) {
        std::memcpy(vertex_data_ + (size_t{instances} * 64), place.data(), 48);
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
    const std::array<uint32_t, 4> sway = {flags, 0, ENTRIES, 0};
    list_->SetComputeRoot32BitConstants(9, 4, sway.data(), 16);
    for (const auto& [mode, threads] : {std::pair{0u, CAPACITY}, std::pair{1u, instances + CAPACITY}, std::pair{2u, instances + CAPACITY}, std::pair{3u, instances + CAPACITY}}) {
      const std::array<uint32_t, 8> constants = {mode | 16u, std::max(jobs, 1u), instances, 0, frame, CAPACITY, recent_frames, RECORDS};
      list_->SetComputeRoot32BitConstants(8, 8, constants.data(), 0);
      list_->Dispatch((std::min(threads, ENTRIES) + 63) / 64, 1, 1);
      const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
      list_->ResourceBarrier(1, &barrier);
    }
    End();
    last_ = 1 - last_;
  }

  [[nodiscard]] std::vector<Desc> Scene() {
    std::vector<uint8_t> count_bytes = Read(state_.Get(), 16);
    uint32_t count = 0;
    std::memcpy(&count, count_bytes.data(), 4);
    std::vector<Desc> scene(count);
    if (count != 0) {
      const std::vector<uint8_t> bytes = Read(descs_[last_].Get(), uint64_t{count} * 64);
      std::memcpy(scene.data(), bytes.data(), bytes.size());
    }
    return scene;
  }

  [[nodiscard]] std::vector<uint8_t> Boxes(uint32_t records) { return Read(boxes_.Get(), uint64_t{records} * 32); }

 private:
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
  void MakeRoots() {
    const D3D12_DESCRIPTOR_RANGE range = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 7};
    std::array<D3D12_ROOT_PARAMETER, 10> parameters = {};
    const auto view = [&](size_t index, D3D12_ROOT_PARAMETER_TYPE type, UINT shader_register, UINT space = 0) {
      parameters[index] = {.ParameterType = type, .Descriptor = {.ShaderRegister = shader_register, .RegisterSpace = space}};
    };
    view(0, D3D12_ROOT_PARAMETER_TYPE_SRV, 0);
    parameters[1] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &range}};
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
  size_t last_ = 0;
};

static Rows Place(double x, double y, double z, double yaw = 0.0, double scale = 1.0) {
  const auto c = static_cast<float>(std::cos(yaw) * scale);
  const auto s = static_cast<float>(std::sin(yaw) * scale);
  return {c, 0.f, s, static_cast<float>(x), 0.f, static_cast<float>(scale), 0.f, static_cast<float>(y), -s, 0.f, c, static_cast<float>(z)};
}

// The box's eight corners (and four again: triangles), in the mesh's space.
static std::vector<std::array<float, 4>> Corners(const Box& box) {
  std::vector<std::array<float, 4>> corners;
  for (size_t corner = 0; corner < 12; ++corner) {
    corners.push_back({(corner & 1) != 0 ? box.high[0] : box.low[0], (corner & 2) != 0 ? box.high[1] : box.low[1], (corner & 4) != 0 ? box.high[2] : box.low[2], 0.f});
  }
  return corners;
}

// `corners` as captured with the first instance at `build`.
static std::vector<std::array<float, 4>> Captured(std::vector<std::array<float, 4>> corners, const Rows& build) {
  for (auto& corner : corners) {
    const std::array<float, 4> own = corner;
    for (size_t row = 0; row < 3; ++row) corner[row] = (build[row * 4] * own[0]) + (build[(row * 4) + 1] * own[1]) + (build[(row * 4) + 2] * own[2]) + build[(row * 4) + 3];
  }
  return corners;
}

static int failures = 0;
static void Bar(const char* name, bool pass, bool fault_fails, const std::string& note) {
  std::printf("%-4s %s; fault %s. %s\n", name, pass ? "PASS" : "FAIL", fault_fails ? "caught" : "NOT CAUGHT", note.c_str());
  failures += (pass && fault_fails) ? 0 : 1;
}

int main() {
  Card card;
  const auto boxes_kernel = card.Pipeline(KEPT_BOXES);
  const auto boxes_all = card.Pipeline(KEPT_BOXES_ALL);
  const auto boxes_world = card.Pipeline(KEPT_BOXES_WORLD);
  const auto place = card.Pipeline(PLACE);
  const auto turned = card.Pipeline(PLACE_TURNED);
  const auto place_world = card.Pipeline(PLACE_WORLD);
  const auto five_axes = card.Pipeline(PLACE_FIVE_AXES);
  const auto no_far = card.Pipeline(PLACE_NO_FAR);
  std::mt19937 random(2508);
  const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };

  // box.
  {
    std::vector<Mesh> meshes(200);
    std::vector<std::vector<std::array<float, 4>>> corners(meshes.size());
    std::vector<std::array<float, 8>> expected(meshes.size());
    for (uint32_t index = 0; index < meshes.size(); ++index) {
      meshes[index].record = index;
      const bool stands_off = index % 2 != 0;
      if (stands_off) meshes[index].build = Place(uniform(-4000.0, 4000.0), uniform(0.0, 200.0), uniform(-4000.0, 4000.0), uniform(-3.1, 3.1), uniform(0.5, 2.0));
      const Vector middle = {uniform(-30.0, 30.0), uniform(-5.0, 30.0), uniform(-30.0, 30.0)};
      const size_t triangles = 1 + (random() % (index % 10 == 0 ? 3000 : 90));
      std::array<float, 3> low = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
      std::array<float, 3> high = {-low[0], -low[1], -low[2]};
      bool any = false;
      for (size_t triangle = 0; triangle < triangles; ++triangle) {
        const bool left_out = random() % 5 == 0;
        for (size_t corner = 0; corner < 3; ++corner) {
          std::array<float, 4> position = {};
          for (size_t axis = 0; axis < 3; ++axis) {
            position[axis] = left_out ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(middle[axis] + uniform(-20.0, 20.0));
            if (!left_out) {
              low[axis] = std::min(low[axis], position[axis]);
              high[axis] = std::max(high[axis], position[axis]);
            }
          }
          any = any || !left_out;
          corners[index].push_back(position);
        }
      }
      corners[index] = Captured(std::move(corners[index]), meshes[index].build);
      if (any) expected[index] = {low[0], low[1], low[2], 1.f, high[0], high[1], high[2], 0.f};
    }
    const auto wrong = [&](ID3D12PipelineState* kernel) {
      card.Clear();
      card.Build(meshes, corners, kernel);
      const std::vector<uint8_t> made = card.Boxes(static_cast<uint32_t>(meshes.size()));
      size_t count = 0;
      for (size_t index = 0; index < meshes.size(); ++index) {
        std::array<float, 8> box = {};
        std::memcpy(box.data(), made.data() + (index * 32), 32);
        const bool same = (index % 2 == 0) ? std::memcmp(box.data(), expected[index].data(), 32) == 0
                                           : std::ranges::equal(box, expected[index], [](float a, float b) { return std::abs(a - b) <= 0.002f; });
        count += same ? 0 : 1;
      }
      return count;
    };
    const size_t own = wrong(boxes_kernel.Get());
    const size_t all = wrong(boxes_all.Get());
    const size_t world = wrong(boxes_world.Get());
    card.Clear();
    card.Build(meshes, corners, boxes_kernel.Get(), 8 | 2);
    const std::vector<uint8_t> dynamic = card.Boxes(200);
    const bool none = std::ranges::all_of(dynamic, [](uint8_t byte) { return byte == 0; });
    Bar("box", own == 0 && none, all != 0 && world != 0, std::format("{} of 200 wrong, {} with the left-out triangles, {} round the turned instance; dynamic captures: {}", own, all, world, none ? "none" : "WRITTEN"));
  }

  // view.
  {
    std::vector<Mesh> meshes(200);
    std::vector<std::vector<std::array<float, 4>>> corners;
    for (uint32_t index = 0; index < meshes.size(); ++index) {
      meshes[index].record = index;
      for (size_t axis = 0; axis < 3; ++axis) {
        // A third of the meshes flat or long: walls, planks.
        const double half = std::exp(uniform(std::log(0.02), std::log(40.0)));
        const double middle = uniform(-30.0, 30.0);
        meshes[index].box.low[axis] = static_cast<float>(middle - half);
        meshes[index].box.high[axis] = static_cast<float>(middle + half);
      }
      corners.push_back(Corners(meshes[index].box));
    }
    card.Clear();
    card.Build(meshes, corners, boxes_kernel.Get());
    size_t asked = 0;
    size_t in_view = 0;
    size_t edge = 0;
    std::array<size_t, 2> wrong = {};
    uint32_t frame = 100;
    for (size_t round = 0; round < 100; ++round) {
      const Vector at = {uniform(-4000.0, 4000.0), uniform(2.0, 200.0), uniform(-4000.0, 4000.0)};
      const double yaw = uniform(-3.1, 3.1);
      const double pitch = uniform(-1.2, 0.6);
      const double tan_half_up = uniform(0.2, 0.6);
      const double near_plane = (round % 2 == 0 ? 1.0 : 0.3);
      const View view = MakeView(at, yaw, pitch, tan_half_up, 16.0 / 9.0, near_plane, round % 3 == 0 ? 600.0 : 8000.0, round % 4 == 3);
      const Vector forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
      const Vector right = {std::cos(yaw), 0.0, -std::sin(yaw)};
      const Vector up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]), (forward[0] * right[1]) - (forward[1] * right[0])};
      std::vector<Draw> draws(meshes.size());
      for (size_t index = 0; index < meshes.size(); ++index) {
        draws[index].mesh = &meshes[index];
        for (size_t instance = 0; instance < 1; ++instance) {
          const double depth = (random() % 4 == 0 ? uniform(-60.0, 30.0) : uniform(1.0, 900.0));
          const double wide = (std::abs(depth) * tan_half_up * 16.0 / 9.0 * uniform(-1.5, 1.5)) + uniform(-40.0, 40.0);
          const double high = (std::abs(depth) * tan_half_up * uniform(-1.5, 1.5)) + uniform(-40.0, 40.0);
          const Vector p = Along(Along(Along(at, forward, depth), right, wide), up, high);
          draws[index].places.push_back(Place(p[0], p[1], p[2], uniform(-3.1, 3.1), uniform(0.5, 2.0)));
        }
      }
      for (size_t arm = 0; arm < 2; ++arm) {
        card.Frame(place.Get(), frame, draws, nullptr, 1, OWN_MOTION);  // these alone: whatever was before is too old
        const std::vector<Desc> before = card.Scene();
        card.Frame(arm == 0 ? place.Get() : five_axes.Get(), frame + 5, {}, &view, FOREVER, OWN_MOTION);
        std::map<std::pair<uint32_t, std::array<uint32_t, 12>>, size_t> stayed;
        for (const Desc& desc : card.Scene()) ++stayed[{desc.Record(), std::bit_cast<std::array<uint32_t, 12>>(desc.rows)}];
        for (const Desc& desc : before) {
          const Box& box = meshes[desc.Record()].box;
          const bool meets = Meets(box, desc.rows, view, 1.0);
          if (meets != Meets(box, desc.rows, view, 1.001) || meets != Meets(box, desc.rows, view, 0.999)) {
            edge += (arm == 0 ? 1 : 0);
            continue;
          }
          const bool gone = !stayed.contains({desc.Record(), std::bit_cast<std::array<uint32_t, 12>>(desc.rows)});
          asked += (arm == 0 ? 1 : 0);
          in_view += (arm == 0 && meets) ? 1 : 0;
          wrong[arm] += (gone != meets) ? 1 : 0;
        }
        frame += 10;
      }
    }
    Bar("view", wrong[0] == 0 && asked > 19000 && in_view > 2000 && asked - in_view > 2000, wrong[1] != 0,
        std::format("{} of {} wrong ({} in view, {} on the edge), {} with five axes", wrong[0], asked, in_view, edge, wrong[1]));
  }

  // The street: C1, C2, C18.
  const Box house = {.low = {-4.f, 0.f, -4.f}, .high = {4.f, 7.f, 4.f}};
  const Box stake = {.low = {-0.1f, 0.f, -0.1f}, .high = {0.1f, 2.f, 0.1f}};
  std::vector<Mesh> street(202);
  std::vector<std::vector<Rows>> street_places(street.size());
  std::vector<std::vector<std::array<float, 4>>> street_corners;
  for (uint32_t index = 0; index < street.size(); ++index) {
    street[index].record = index + 1;
    street[index].box = (index == 200 ? stake : house);
    if (index < 200) street_places[index].push_back(Place((index % 2 == 0) ? -12.0 : 12.0, 0.0, 10.0 + (index * 5.0), index * 0.1));
  }
  for (int number = 0; number < 10; ++number) street_places[201].push_back(Place((number % 2 == 0) ? -26.0 : 26.0, 0.0, 60.0 + (number * 20.0), 0.4 + (number * 0.7)));
  for (int number = 0; number < 100; ++number) street_places[200].push_back(Place(-5.0, 0.0, 5.0 + number));
  // Captured where the first instance of each stands.
  for (size_t index = 0; index < street.size(); ++index) {
    street[index].build = street_places[index][0];
    street_corners.push_back(Captured(Corners(street[index].box), street[index].build));
  }
  const auto camera = [](double degrees) { return MakeView({0.0, 2.0, -15.0}, degrees * 3.14159265358979 / 180.0, 0.0, 0.4, 16.0 / 9.0, 1.0, 5000.0); };
  // What the game draws: a hundredth more than what the view meets (its culling volumes are larger than the boxes).
  const auto drawn_in = [&](const View& view) {
    std::vector<Draw> draws;
    for (size_t index = 0; index < street.size(); ++index) {
      Draw draw = {.mesh = &street[index]};
      for (const Rows& at : street_places[index]) {
        if (Meets(street[index].box, at, view, 1.01)) draw.places.push_back(at);
      }
      if (!draw.places.empty()) draws.push_back(std::move(draw));
    }
    return draws;
  };
  using Listed = std::vector<std::pair<uint32_t, std::array<uint32_t, 12>>>;
  const auto listed = [](const std::vector<Desc>& scene) {
    Listed list;
    for (const Desc& desc : scene) list.emplace_back(desc.Record(), std::bit_cast<std::array<uint32_t, 12>>(desc.rows));
    std::ranges::sort(list);
    return list;
  };
  const auto away = [&](uint32_t recent_frames, uint32_t flags, Listed* whole, bool world_boxes = false) {
    ID3D12PipelineState* kernel = (world_boxes ? place_world.Get() : place.Get());
    card.Clear();
    card.Build(street, street_corners, world_boxes ? boxes_world.Get() : boxes_kernel.Get());
    uint32_t frame = 1000;
    View view = camera(0.0);
    card.Frame(kernel, frame, drawn_in(view), &view, recent_frames, flags);
    *whole = listed(card.Scene());
    for (double degrees = 0.0; degrees <= 180.0; degrees += 0.5) {
      view = camera(degrees);
      card.Frame(kernel, ++frame, drawn_in(view), &view, recent_frames, flags);
    }
    for (int step = 0; step < 100; ++step) {
      frame += 50;
      card.Frame(kernel, frame, {}, &view, recent_frames, flags);
    }
    return listed(card.Scene());
  };
  Listed whole;
  const Listed kept_street = away(FOREVER, OWN_MOTION, &whole);
  const size_t all_count = whole.size();
  const Listed short_street = away(300, OWN_MOTION, &whole);
  const Listed neighbour_street = away(FOREVER, 0, &whole);
  const Listed world_street = away(FOREVER, OWN_MOTION, &whole, true);
  Bar("C1", all_count == 310 && kept_street == whole, short_street != whole && neighbour_street != whole && world_street != whole,
      std::format("{} of {} after 5000 frames away; {} with 300 frames, {} with the neighbours' rule, {} with boxes round the turned houses", kept_street.size(), all_count,
                  short_street.size(), neighbour_street.size(), world_street.size()));

  const auto in_view_undrawn = [&](bool rule) {
    card.Clear();
    card.Build(street, street_corners, boxes_kernel.Get());
    const View view = camera(0.0);
    std::vector<Draw> draws = drawn_in(view);
    uint32_t frame = 1000;
    card.Frame(place.Get(), frame, draws, &view, FOREVER, OWN_MOTION);
    // Drawn, but placed in turns: they stay until their mesh's turn.
    for (Draw& draw : draws) {
      draw.places.clear();
      draw.bits = DRAWN | RESTED;
    }
    card.Frame(place.Get(), frame + 3, draws, &view, FOREVER, OWN_MOTION);
    const size_t resting = card.Scene().size();
    // The turn: each mesh stands behind the camera alone.
    for (Draw& draw : draws) {
      draw.places.push_back(Place(0.0, 0.0, -200.0));
      draw.bits = DRAWN;
    }
    card.Frame(place.Get(), frame + 9, draws, rule ? &view : nullptr, FOREVER, OWN_MOTION);
    return std::pair{resting, card.Scene().size() - draws.size()};
  };
  const auto [resting, undrawn] = in_view_undrawn(true);
  const size_t undrawn_fault = in_view_undrawn(false).second;
  Bar("C2", resting == 310 && undrawn == 0, undrawn_fault != 0, std::format("{} while their turn rests, {} after 9 frames; {} without the rule", resting, undrawn, undrawn_fault));

  const auto new_battle = [&](uint32_t frames) {
    card.Clear();
    card.Build(street, street_corners, boxes_kernel.Get());
    View view = camera(0.0);
    card.Frame(place.Get(), 1000, drawn_in(view), &view, FOREVER, OWN_MOTION);
    view = camera(180.0);
    const Mesh other = {.record = 900, .box = house};
    card.Build(std::span(&other, 1), {Corners(house)}, boxes_kernel.Get());
    const std::vector<Draw> draws = {{.mesh = &other, .places = {Place(0.0, 0.0, -60.0)}}};
    card.Frame(place.Get(), 1200, draws, &view, frames, OWN_MOTION);
    return card.Scene().size();
  };
  const size_t fresh = new_battle(1);
  const size_t stale = new_battle(FOREVER);
  Bar("C18", fresh == 1, stale != 1, std::format("{} instance in the new battle (its own), {} without the reset", fresh, stale));

  // One or two meshes: C3, C11, C13, C14, C15, C17.
  const auto count_of = [&](uint32_t record) {
    const std::vector<Desc> scene = card.Scene();
    return static_cast<size_t>(std::ranges::count(scene, record, &Desc::Record));
  };
  const Mesh engine = {.record = 5, .box = {.low = {-1.f, 0.f, -2.f}, .high = {1.f, 3.f, 2.f}}};
  const View ahead = camera(0.0);
  const auto start = [&](std::vector<Mesh> meshes) {
    card.Clear();
    std::vector<std::vector<std::array<float, 4>>> corners;
    for (const Mesh& mesh : meshes) corners.push_back(Corners(mesh.box));
    card.Build(meshes, corners, boxes_kernel.Get());
  };

  const auto comes_back = [&](bool told) {
    std::array<std::vector<size_t>, 2> counts;
    for (const size_t houses : {size_t{1}, size_t{2}}) {
      start({engine});
      const std::array<Rows, 2> places = {Place(0.0, 0.0, 30.0), Place(6.0, 0.0, 30.0)};
      const std::vector<Draw> first = {{.mesh = &engine, .places = {places.begin(), places.begin() + houses}}};
      card.Frame(place.Get(), 1000, first, &ahead, FOREVER, OWN_MOTION);
      const View behind = camera(180.0);
      card.Frame(place.Get(), 1001, {}, &behind, FOREVER, OWN_MOTION);
      card.Frame(place.Get(), 5999, {}, &behind, FOREVER, OWN_MOTION);
      // Back in view: three frames at rest, then its turn; the second house fell meanwhile.
      for (uint32_t frame = 6000; frame < 6004; ++frame) {
        std::vector<Draw> draws = {{.mesh = &engine, .bits = DRAWN | (told ? RESTED : 0u)}};
        if (frame == 6003) draws = {{.mesh = &engine, .places = {places[0]}}};
        card.Frame(place.Get(), frame, draws, &ahead, FOREVER, OWN_MOTION);
        counts[houses - 1].push_back(count_of(5));
      }
    }
    return counts;
  };
  const auto back = comes_back(true);
  const auto back_untold = comes_back(false);
  const std::array<std::vector<size_t>, 2> back_right = {{{1, 1, 1, 1}, {2, 2, 2, 1}}};
  Bar("back", back == back_right, back_untold != back_right,
      std::format("one house {} {} {} {}, two with one fallen {} {} {} {}; untold {} {} {} {}", back[0][0], back[0][1], back[0][2], back[0][3], back[1][0], back[1][1], back[1][2],
                  back[1][3], back_untold[0][0], back_untold[0][1], back_untold[0][2], back_untold[0][3]));

  const auto moves = [&](bool rests) {
    start({engine});
    const std::vector<Draw> first = {{.mesh = &engine, .places = {Place(0.0, 0.0, 30.0)}, .bits = DRAWN}};
    card.Frame(place.Get(), 1000, first, &ahead, FOREVER, OWN_MOTION);
    std::vector<Draw> second = {{.mesh = &engine, .places = {Place(3.0, 0.0, 30.0)}, .bits = DRAWN | MOVED | MOVING_NOW}};
    if (rests) second = {{.mesh = &engine, .bits = DRAWN}};
    card.Frame(place.Get(), 1001, second, &ahead, FOREVER, OWN_MOTION);
    const std::vector<Desc> scene = card.Scene();
    return scene.size() == 1 && scene[0].rows[3] == 3.f;
  };
  Bar("C3", moves(false), !moves(true), "one copy, at its new place");

  const auto shared_origin = [&](uint32_t flags) {
    // The wing outside the picture, the hall beside it inside, one origin between them (outside).
    const Mesh wing = {.record = 5, .box = {.low = {-30.f, 0.f, -4.f}, .high = {-4.f, 8.f, 4.f}}};
    const Mesh hall = {.record = 6, .box = {.low = {4.f, 0.f, -4.f}, .high = {40.f, 8.f, 4.f}}};
    start({wing, hall});
    const Rows at = Place(-30.0, 0.0, 15.0);
    const std::vector<Draw> both = {{.mesh = &wing, .places = {at}}, {.mesh = &hall, .places = {at}}};
    card.Frame(place.Get(), 1000, both, nullptr, FOREVER, flags);
    const std::vector<Draw> one = {{.mesh = &hall, .places = {at}}};
    for (uint32_t frame = 1001; frame < 1400; frame += 7) card.Frame(place.Get(), frame, one, &ahead, FOREVER, flags);
    const bool scene_right = !Meets(wing.box, at, ahead, 1.0) && Meets(hall.box, at, ahead, 1.0);
    return scene_right ? count_of(5) + count_of(6) : size_t{99};
  };
  const size_t both = shared_origin(OWN_MOTION);
  const size_t one = shared_origin(OWN_MOTION | ONE_AT_A_PLACE);
  Bar("C11", both == 2, one != 2 && one != 99, std::format("{} of 2, {} with one at a place", both, one));

  // The wall's shape as captured: its first instance's, turned and moved away from the mesh's own origin.
  Mesh wall = {.record = 5, .box = {.low = {-0.5f, 0.f, 0.f}, .high = {0.5f, 6.f, 60.f}}};
  const auto wall_left = [&](ID3D12PipelineState* kernel, uint32_t flags, bool outside) {
    // At 30 m the picture ends 21 m to the side (0.4 x 16 / 9 x 30): the origin at 41 m, the wall along x toward the middle.
    const Rows at = Place(outside ? -41.0 : 41.0, 0.0, 15.0, -3.14159265358979 / 2.0);
    wall.build = Place(300.0, 5.0, -200.0, 0.7);
    card.Clear();
    card.Build(std::span(&wall, 1), {Captured(Corners(wall.box), wall.build)}, boxes_kernel.Get());
    const std::vector<Draw> drawn = {{.mesh = &wall, .places = {at}}};
    card.Frame(place.Get(), 1000, drawn, nullptr, FOREVER, flags);
    const std::vector<Desc> scene = card.Scene();
    if (scene.size() != 1 || Meets(wall.box, at, ahead, 1.0) == outside) return size_t{99};
    for (uint32_t frame = 1001; frame < 1020; ++frame) card.Frame(kernel, frame, {}, &ahead, FOREVER, flags);
    return count_of(5);
  };
  const size_t fallen = wall_left(place.Get(), OWN_MOTION, false);
  const size_t fallen_origin = wall_left(place.Get(), 0, false);
  Bar("C13", fallen == 0, fallen_origin == 1, std::format("{} left of the fallen wall, {} by its origin", fallen, fallen_origin));
  const size_t outside = wall_left(place.Get(), OWN_MOTION, true);
  const size_t outside_turned = wall_left(turned.Get(), OWN_MOTION, true);
  Bar("C14", outside == 1, outside_turned == 0, std::format("{} of 1 outside the view, {} with the test turned", outside, outside_turned));

  // Its clip depth is the near plane's distance everywhere: 0 at no distance.
  const auto endless = [&](double yaw) {
    View view = camera(yaw);
    view.rows[8] = view.rows[9] = view.rows[10] = 0.f;
    view.rows[11] = 0.1f;
    return view;
  };
  const View endless_ahead = endless(0.0);
  const View endless_behind = endless(180.0);
  const Mesh fine = {.record = 5, .box = {.low = {-7.f, 0.f, -7.f}, .high = {7.f, 14.f, 7.f}}};
  const Mesh coarse = {.record = 6, .box = fine.box};
  const Rows in_picture = Place(0.0, 0.0, 30.0);
  const auto tree_left = [&](ID3D12PipelineState* kernel, const Rows& at, bool drawn, uint32_t frames, const View& view, uint32_t recent_frames) {
    start({fine, coarse});
    const std::vector<Draw> tree = {{.mesh = &fine, .places = {at}}};
    card.Frame(kernel, 1000, tree, &endless_ahead, FOREVER, OWN_MOTION);
    for (uint32_t frame = 1; frame <= frames; ++frame) {
      card.Frame(kernel, 1000 + frame, drawn ? std::span<const Draw>(tree) : std::span<const Draw>(), &view, recent_frames, OWN_MOTION);
    }
    return count_of(5);
  };
  // 30 m deep the picture ends 21 m to the side: the foot at 24 m is outside, the crown reaches in to 17 m.
  const Rows at_edge = Place(-24.0, 0.0, 15.0);
  const auto levels = [&](uint32_t flags) {
    start({fine, coarse});
    const std::vector<Draw> first = {{.mesh = &fine, .places = {at_edge}}};
    const std::vector<Draw> second = {{.mesh = &coarse, .places = {at_edge}}};
    card.Frame(place.Get(), 1000, first, &endless_ahead, FOREVER, flags);
    card.Frame(place.Get(), 1001, second, &endless_ahead, FOREVER, flags);
    return std::array<size_t, 2>{count_of(5), count_of(6)};
  };
  const auto foot = ahead.Clip({at_edge[3], at_edge[7], at_edge[11]});
  const bool foot_outside = std::abs(foot[0]) > foot[3] && Meets(fine.box, at_edge, ahead, 1.0);
  const size_t walled = tree_left(place.Get(), in_picture, true, 600, endless_ahead, FOREVER);
  const size_t unseen = tree_left(place.Get(), in_picture, false, 1200, endless_behind, FOREVER);
  const size_t taken = tree_left(place.Get(), in_picture, false, 1, endless_ahead, FOREVER);
  const size_t taken_no_far = tree_left(no_far.Get(), in_picture, false, 1, endless_ahead, FOREVER);
  const std::array<size_t, 2> level = levels(OWN_MOTION);
  const std::array<size_t, 2> level_by_foot = levels(0);
  const size_t cut = tree_left(place.Get(), in_picture, false, 1, endless_behind, 0);
  Bar("A6", foot_outside && walled == 1 && unseen == 1 && taken == 0 && level == std::array<size_t, 2>{0, 1} && cut == 0,
      taken_no_far == 1 && level_by_foot != std::array<size_t, 2>{0, 1} && unseen != cut,
      std::format("behind a wall {} of 1, unseen {} of 1, taken away {} ({} without the far plane's text), levels {} + {} ({} + {} by the foot), after a cut {}{}", walled, unseen,
                  taken, taken_no_far, level[0], level[1], level_by_foot[0], level_by_foot[1], cut, foot_outside ? "" : "; the foot is not outside"));

  const auto engine_leaves = [&](bool told) {
    start({engine});
    const uint32_t moving_bits = DRAWN | WHOLE | (told ? (MOVED | MOVING_NOW) : 0u);
    const std::map<uint32_t, uint32_t> later = {{5u, told ? MOVED : 0u}};
    uint32_t frame = 1000;
    size_t most = 0;
    double x = 0.0;
    for (; Meets(engine.box, Place(x, 0.0, 30.0), ahead, 1.01); x += 1.0) {
      const std::vector<Draw> draws = {{.mesh = &engine, .places = {Place(x, 0.0, 30.0)}, .bits = moving_bits}};
      card.Frame(place.Get(), ++frame, draws, &ahead, FOREVER, OWN_MOTION);
      most = std::max(most, count_of(5));
    }
    // It drives on, unseen; the camera turns after it a little later and sees the empty road.
    const View away_view = camera(180.0);
    card.Frame(place.Get(), frame + 100, {}, &away_view, FOREVER, OWN_MOTION, later);
    most = std::max(most, count_of(5));
    card.Frame(place.Get(), frame + 301, {}, &away_view, FOREVER, OWN_MOTION, later);
    return std::pair{most, count_of(5)};
  };
  const auto [most, after] = engine_leaves(true);
  const auto [most_untold, after_untold] = engine_leaves(false);
  Bar("C15", most == 1 && after == 0, after_untold != 0 || most_untold > 1, std::format("{} copy at most, {} after 300 frames; untold {} and {}", most, after, most_untold, after_untold));

  const auto once = [&](bool told) {
    start({engine});
    const std::vector<Draw> draws = {{.mesh = &engine, .places = {Place(0.0, 0.0, 30.0)}, .bits = DRAWN | WHOLE | DRAWN_ONCE}};
    card.Frame(place.Get(), 1000, draws, &ahead, FOREVER, OWN_MOTION);
    const View behind = camera(180.0);
    const std::map<uint32_t, uint32_t> later = {{5u, told ? DRAWN_ONCE : 0u}};
    card.Frame(place.Get(), 1300, {}, &behind, FOREVER, OWN_MOTION, later);
    const size_t until = count_of(5);
    card.Frame(place.Get(), 1301, {}, &behind, FOREVER, OWN_MOTION, later);
    return std::pair{until, count_of(5)};
  };
  const auto [until, gone] = once(true);
  const size_t untold = once(false).second;
  Bar("C17", until == 1 && gone == 0, untold == 1, std::format("{} until 300 frames, {} after; {} untold", until, gone, untold));

  // nobox: a dynamic capture's flags leave the box out.
  Mesh boxless = {.record = 5, .box = engine.box, .build = Place(300.0, 5.0, -200.0, 0.7)};
  const auto without_box = [&](ID3D12PipelineState* kernel, double z) {
    card.Clear();
    card.Build(std::span(&boxless, 1), {Captured(Corners(boxless.box), boxless.build)}, boxes_kernel.Get(), 8 | 2);
    const std::vector<Draw> drawn = {{.mesh = &boxless, .places = {Place(0.0, 0.0, z, 1.0)}}};
    card.Frame(kernel, 1000, drawn, &ahead, FOREVER, OWN_MOTION);
    if (count_of(5) != 1) return size_t{99};
    card.Frame(kernel, 1001, {}, &ahead, FOREVER, OWN_MOTION);
    card.Frame(kernel, 6001, {}, &ahead, FOREVER, OWN_MOTION);
    return count_of(5);
  };
  const size_t boxless_seen = without_box(place.Get(), 30.0);
  const size_t boxless_behind = without_box(place.Get(), -60.0);
  const size_t boxless_fault = without_box(card.Pipeline(PLACE_NO_BOX).Get(), 30.0);
  Bar("nobox", boxless_seen == 0 && boxless_behind == 1, boxless_fault == 1, std::format("{} left in view, {} of 1 behind the camera; {} in view when never in view", boxless_seen, boxless_behind, boxless_fault));

  // off: the same random scenes and frames for each shader.
  const auto lists_of = [&](ID3D12PipelineState* kernel, unsigned scenes) {
    std::vector<std::vector<Desc>> lists;
    for (unsigned seed = 1; seed <= scenes; ++seed) {
      std::mt19937 numbers(seed);
      const auto between = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(numbers); };
      const auto one_in = [&](uint32_t count) { return numbers() % count == 0; };
      std::vector<Mesh> meshes(40);
      std::vector<std::vector<Rows>> places(meshes.size());
      std::vector<std::vector<std::array<float, 4>>> corners;
      std::vector<uint32_t> kinds(meshes.size());
      for (uint32_t index = 0; index < meshes.size(); ++index) {
        meshes[index].record = index + 1;
        meshes[index].box = house;
        for (size_t count = 1 + (numbers() % 6); count > 0; --count) places[index].push_back(Place(between(-60.0, 60.0), 0.0, between(-60.0, 60.0), between(-3.0, 3.0)));
        meshes[index].build = places[index][0];
        corners.push_back(Captured(Corners(house), meshes[index].build));
        kinds[index] = one_in(5) ? 2u : 0u;  // grass
        kinds[index] |= one_in(6) ? 32u : 0u;  // a solid cut-out
      }
      card.Clear();
      card.Build(meshes, corners, boxes_kernel.Get());
      const uint32_t recent_frames = std::array<uint32_t, 3>{300, FOREVER, 5000}[seed % 3];
      uint32_t frame = 1000;
      for (int step = 0; step < 40; ++step) {
        frame += 1 + (one_in(4) ? (numbers() % 400) : (numbers() % 3));
        const View view = MakeView({between(-20.0, 20.0), 2.0, between(-20.0, 20.0)}, between(-3.1, 3.1), 0.0, 0.4, 16.0 / 9.0, 1.0, 5000.0);
        std::vector<Draw> draws;
        std::map<uint32_t, uint32_t> bits;
        for (size_t index = 0; index < meshes.size(); ++index) {
          // The helper sends the bits 64 and 128 with the row off too.
          bits[meshes[index].record] = kinds[index] | (one_in(3) ? DRAWN_ONCE : 0u) | (one_in(9) ? MOVED : 0u);
          if (one_in(3)) continue;
          Draw draw = {.mesh = &meshes[index], .bits = DRAWN};
          if (one_in(2)) {
            for (Rows at : places[index]) {
              if (one_in(10)) at[3] += static_cast<float>(between(-1.5, 1.5));
              if (!one_in(3)) draw.places.push_back(at);
            }
            draw.bits |= one_in(2) ? WHOLE : 0u;
            draw.bits |= one_in(12) ? (MOVED | MOVING_NOW) : 0u;
          }
          draw.bits |= draw.places.empty() ? RESTED : 0u;
          draws.push_back(std::move(draw));
        }
        card.Frame(kernel, frame, draws, one_in(12) ? nullptr : &view, recent_frames, seed % 2 == 0 ? ONE_AT_A_PLACE : 0u, bits);
        lists.push_back(card.Scene());
      }
    }
    return lists;
  };
  const auto before_row = lists_of(card.Pipeline(PLACE_BEFORE).Get(), 60);
  const auto differ = [&](ID3D12PipelineState* kernel, unsigned scenes) {
    const auto lists = lists_of(kernel, scenes);
    size_t count = 0;
    for (size_t index = 0; index < lists.size(); ++index) {
      const std::vector<Desc>& a = lists[index];
      const std::vector<Desc>& b = before_row[index];
      count += (a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(Desc)) == 0)) ? 0 : 1;
    }
    return count;
  };
  size_t instances = 0;
  for (const auto& list : before_row) instances += list.size();
  const size_t off_now = differ(place.Get(), 60);
  const size_t off_once = differ(card.Pipeline(PLACE_ONCE_WITHOUT).Get(), 10);
  const size_t off_rest = differ(card.Pipeline(PLACE_REST_WITHOUT).Get(), 10);
  Bar("off", off_now == 0 && instances > 10000, off_once != 0 && off_rest != 0,
      std::format("{} of {} frames differ ({} instances); of 400: {} with bit 64 heard, {} with bit 128", off_now, before_row.size(), instances, off_once, off_rest));

  std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILED");
  return failures == 0 ? 0 : 1;
}
