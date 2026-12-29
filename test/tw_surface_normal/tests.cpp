/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's surface normal (dlaa_helper/rt_surface_normal.hlsli: the ray starts, the traced ambient's hemisphere, the cache's
// faces) against NVIDIA's own text on the depth buffer (../nvidia_viewnormal.hlsli, judge.hlsl), on the card at 3840 x 2160. The picture
// is made: a ground, walls, turned boxes and poles down to a pixel wide before the sky, as a 24-bit depth through a turned, jittered
// camera; the places are the game's own pass's (rt_positions_eye.cs_5_0.hlsl).
// Bars, written before any data, for this frame's normals and for last frame's (the camera 0.7 m on):
// 1. off: at most 1 pixel in 1,000,000 is over 0.25 degrees from hers, none over 1 degree. Where her two sides miss by the same up to the
//    places' rounding, either side is hers.
// 2. reach: over 100 pixels each without a side of two pixels and without any neighbour on an axis.
// Planted faults, each of which must fail bar 1: 1 / distance for 1 / view depth, and the side that misses more.
// surface_normal.exe <folder of run.ps1's .dxil files>; exit 0 when all of it holds.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr double NEAR_PLANE = 1.0;
constexpr double FAR_PLANE = 12987.0;
constexpr uint32_t SRVS = 32;  // a dispatch's t0 to t31, then its u0 to u2
constexpr uint32_t VIEWS = SRVS + 3;

#define CHECK(condition)                                         \
  do {                                                           \
    if (!(condition)) {                                          \
      std::printf("FAIL: %s (line %d)\n", #condition, __LINE__); \
      return 1;                                                  \
    }                                                            \
  } while (false)

using Vector = std::array<double, 3>;

double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

struct Box {
  Vector middle;
  Vector half;
  double turn;  // about y
};

struct Camera {
  Vector place;
  Vector right;
  Vector up;
  Vector forward;
  std::array<double, 2> scale;   // the projection's
  std::array<double, 2> jitter;  // clip units

  // The world's direction through a point of the picture, 1 along the view.
  Vector Ray(double x, double y) const {
    const double across = (((x / WIDTH) * 2.0) - 1.0 - jitter[0]) / scale[0];
    const double along = (1.0 - ((y / HEIGHT) * 2.0) - jitter[1]) / scale[1];
    Vector ray;
    for (size_t axis = 0; axis < 3; ++axis) ray[axis] = forward[axis] + (right[axis] * across) + (up[axis] * along);
    return ray;
  }

  // clip = (dot(place, rows[0]), ...), for places from `eye`.
  std::array<float, 16> Rows(const Vector& eye) const {
    const Vector from = {eye[0] - place[0], eye[1] - place[1], eye[2] - place[2]};
    std::array<Vector, 4> rows;
    constexpr double DEPTH_SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    for (size_t axis = 0; axis < 3; ++axis) {
      rows[0][axis] = (right[axis] * scale[0]) + (forward[axis] * jitter[0]);
      rows[1][axis] = (up[axis] * scale[1]) + (forward[axis] * jitter[1]);
      rows[2][axis] = forward[axis] * DEPTH_SCALE;
      rows[3][axis] = forward[axis];
    }
    std::array<float, 16> result;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t axis = 0; axis < 3; ++axis) result[(row * 4) + axis] = static_cast<float>(rows[row][axis]);
      result[(row * 4) + 3] = static_cast<float>(Dot(rows[row], from) - (row == 2 ? DEPTH_SCALE * NEAR_PLANE : 0.0));
    }
    return result;
  }
};

// The view depth of the nearest surface along a ray (1 along the view), 0: the sky.
double Seen(const std::vector<Box>& boxes, const Vector& place, const Vector& ray) {
  double nearest = (ray[1] < 0.0) ? -place[1] / ray[1] : 1e30;
  if (nearest > 3000.0) nearest = 1e30;
  for (const Box& box : boxes) {
    const double c = std::cos(box.turn);
    const double s = std::sin(box.turn);
    const Vector from = {place[0] - box.middle[0], place[1] - box.middle[1], place[2] - box.middle[2]};
    const Vector start = {(from[0] * c) - (from[2] * s), from[1], (from[0] * s) + (from[2] * c)};
    const Vector along = {(ray[0] * c) - (ray[2] * s), ray[1], (ray[0] * s) + (ray[2] * c)};
    double enter = 0.0;
    double leave = 1e30;
    for (size_t axis = 0; axis < 3; ++axis) {
      const double a = (-box.half[axis] - start[axis]) / along[axis];
      const double b = (box.half[axis] - start[axis]) / along[axis];
      enter = std::max(enter, std::min(a, b));
      leave = std::min(leave, std::max(a, b));
    }
    if (enter > NEAR_PLANE && enter <= leave && enter < nearest) nearest = enter;
  }
  return (nearest < 1e29) ? nearest : 0.0;
}

// dlaa_helper/rt_camera.hlsli's b3, as far as this test fills it.
struct Paths {
  std::array<float, 16> view_projection;
  std::array<float, 16> previous_view_projection;
  std::array<uint32_t, 32> words;  // no setting; previous_positions_slice 0
  std::array<float, 4> eye;
  std::array<float, 4> history_step;
  std::array<float, 20> steps_and_jitters;
};
static_assert(offsetof(Paths, eye) == 256);

struct Judge {
  std::array<std::array<float, 4>, 3> view_axes;
  std::array<float, 16> inverse_projection;
  std::array<float, 4> lens;
  std::array<uint32_t, 4> size;
};

struct Positions {
  std::array<float, 16> inverse_view_projection;
  std::array<float, 4> camera;
  std::array<uint32_t, 4> size;
};

struct Build {
  const char* name;
  bool faulty;
};

}  // namespace

int main(int argc, char** argv) {
  CHECK(argc == 2);

  constexpr double DEGREE = std::numbers::pi / 180.0;
  constexpr double YAW = 31.0 * DEGREE;
  constexpr double PITCH = -7.0 * DEGREE;
  const Vector forward = {std::sin(YAW) * std::cos(PITCH), std::sin(PITCH), std::cos(YAW) * std::cos(PITCH)};
  const Vector right = {std::cos(YAW), 0.0, -std::sin(YAW)};
  const Vector up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]), (forward[0] * right[1]) - (forward[1] * right[0])};
  const double scale_y = 1.0 / std::tan(27.0 * DEGREE);
  const Camera camera = {.place = {412.3, 6.1, -238.7}, .right = right, .up = up, .forward = forward, .scale = {scale_y * HEIGHT / WIDTH, scale_y}, .jitter = {0.31 * 2.0 / WIDTH, -0.18 * 2.0 / HEIGHT}};

  std::mt19937_64 generator(2826);
  const auto between = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(generator); };
  std::vector<Box> boxes;
  const auto stand = [&](double distance, double aside, double half_x, double height, double half_z) {
    const Vector ray = camera.Ray((aside + 0.5) * WIDTH, HEIGHT * 0.5);
    boxes.push_back({.middle = {camera.place[0] + (ray[0] * distance), height * 0.5, camera.place[2] + (ray[2] * distance)},
                     .half = {half_x, height * 0.5, half_z}, .turn = between(0.0, std::numbers::pi)});
  };
  for (int index = 0; index < 40; ++index) stand(between(6.0, 160.0), between(-0.55, 0.55), between(0.3, 4.0), between(0.6, 7.0), between(0.3, 4.0));
  // Poles before the sky, 0.4 to 3 pixels wide.
  for (int index = 0; index < 24; ++index) {
    const double distance = between(20.0, 90.0);
    stand(distance, between(-0.5, 0.5), distance * between(0.4, 3.0) / (scale_y * HEIGHT), between(14.0, 30.0), distance * 0.0002);
  }
  // Wires before the sky: one pixel high.
  for (int index = 0; index < 6; ++index) {
    stand(between(30.0, 60.0), between(-0.3, 0.3), 6.0, 0.02, 0.01);
    boxes.back().middle[1] = between(12.0, 22.0);
  }

  std::vector<float> depth(size_t{WIDTH} * HEIGHT);
  std::vector<std::thread> threads;
  constexpr uint32_t THREADS = 8;
  for (uint32_t thread = 0; thread < THREADS; ++thread) {
    threads.emplace_back([&, thread] {
      for (uint32_t y = thread; y < HEIGHT; y += THREADS) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const double view_depth = Seen(boxes, camera.place, camera.Ray(x + 0.5, y + 0.5));
          const double value = (view_depth > 0.0) ? (FAR_PLANE / (FAR_PLANE - NEAR_PLANE)) * (1.0 - (NEAR_PLANE / view_depth)) : 1.0;
          depth[(size_t{y} * WIDTH) + x] = static_cast<float>(std::round(value * 16777215.0) / 16777215.0);
        }
      }
    });
  }
  for (std::thread& thread : threads) thread.join();

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));

  const std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = SRVS},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = VIEWS - SRVS, .OffsetInDescriptorsFromTableStart = SRVS},
  }};
  const std::array<D3D12_ROOT_PARAMETER, 3> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 2, .pDescriptorRanges = ranges.data()}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 0}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 3}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> serialized;
  ComPtr<ID3D12RootSignature> root;
  CHECK(SUCCEEDED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr)));
  CHECK(SUCCEEDED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root))));

  const auto buffer = [&](size_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    const D3D12_HEAP_PROPERTIES heap_properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = size, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES heap_properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .Format = format, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&heap_properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  constexpr size_t COUNTS_SIZE = 7 * sizeof(uint32_t);
  constexpr size_t DEPTH_PITCH = WIDTH * sizeof(float);
  static_assert(DEPTH_PITCH % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0);
  constexpr size_t CONSTANTS_ROOM = 512;
  const ComPtr<ID3D12Resource> depth_upload = buffer(depth.size() * sizeof(float), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
  const ComPtr<ID3D12Resource> constants = buffer(4 * CONSTANTS_ROOM, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
  const ComPtr<ID3D12Resource> zeros = buffer(COUNTS_SIZE, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);  // a new buffer holds 0
  const ComPtr<ID3D12Resource> counts = buffer(COUNTS_SIZE, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> readback = buffer(COUNTS_SIZE, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
  const ComPtr<ID3D12Resource> depth_picture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_STATE_COPY_DEST);
  const ComPtr<ID3D12Resource> places = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> sun = texture(2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> normals = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  CHECK(depth_upload && constants && zeros && counts && readback && depth_picture && places && sun && normals);

  constexpr double DEPTH_SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  constexpr double INVERSE_STEP = -1.0 / (NEAR_PLANE * DEPTH_SCALE);  // 1 / view depth's, a unit of depth
  Positions positions = {.camera = {static_cast<float>(camera.place[0]), static_cast<float>(camera.place[1]), static_cast<float>(camera.place[2]), 1.f}, .size = {WIDTH, HEIGHT, 0, 0}};
  for (size_t axis = 0; axis < 3; ++axis) {
    positions.inverse_view_projection[axis * 4] = static_cast<float>(right[axis] / camera.scale[0]);
    positions.inverse_view_projection[(axis * 4) + 1] = static_cast<float>(up[axis] / camera.scale[1]);
    positions.inverse_view_projection[(axis * 4) + 3] =
        static_cast<float>(forward[axis] - (right[axis] * camera.jitter[0] / camera.scale[0]) - (up[axis] * camera.jitter[1] / camera.scale[1]));
  }
  positions.inverse_view_projection[14] = static_cast<float>(INVERSE_STEP);
  positions.inverse_view_projection[15] = static_cast<float>(1.0 / FAR_PLANE);
  // Last frame's picture is this one, from an eye 0.7 m away: its places from its own eye.
  constexpr Vector EYES_STEP = {0.42, -0.11, 0.55};
  Paths paths = {.view_projection = camera.Rows(camera.place),
                 .previous_view_projection = camera.Rows({camera.place[0] - EYES_STEP[0], camera.place[1] - EYES_STEP[1], camera.place[2] - EYES_STEP[2]}),
                 .words = {}, .eye = positions.camera, .history_step = {static_cast<float>(EYES_STEP[0]), static_cast<float>(EYES_STEP[1]), static_cast<float>(EYES_STEP[2]), 1.f}};
  std::array<uint32_t, 12> settings = {};
  settings[4] = WIDTH;
  settings[5] = HEIGHT;
  Judge judge = {.lens = {static_cast<float>(1.0 / camera.scale[0]), static_cast<float>(1.0 / camera.scale[1]), static_cast<float>(camera.jitter[0]), static_cast<float>(camera.jitter[1])},
                 .size = {WIDTH, HEIGHT, 0, 0}};
  for (size_t axis = 0; axis < 3; ++axis) {
    judge.view_axes[0][axis] = static_cast<float>(right[axis]);
    judge.view_axes[1][axis] = static_cast<float>(up[axis]);
    judge.view_axes[2][axis] = static_cast<float>(forward[axis]);
  }
  judge.inverse_projection[11] = static_cast<float>(INVERSE_STEP);
  judge.inverse_projection[15] = static_cast<float>((1.0 / FAR_PLANE) - INVERSE_STEP);

  void* mapped = nullptr;
  CHECK(SUCCEEDED(depth_upload->Map(0, nullptr, &mapped)));
  std::memcpy(mapped, depth.data(), depth.size() * sizeof(float));
  depth_upload->Unmap(0, nullptr);
  CHECK(SUCCEEDED(constants->Map(0, nullptr, &mapped)));
  static_assert(sizeof(Paths) <= CONSTANTS_ROOM);
  std::memcpy(mapped, &positions, sizeof(positions));
  std::memcpy(static_cast<uint8_t*>(mapped) + CONSTANTS_ROOM, settings.data(), sizeof(settings));
  std::memcpy(static_cast<uint8_t*>(mapped) + (2 * CONSTANTS_ROOM), &paths, sizeof(paths));
  std::memcpy(static_cast<uint8_t*>(mapped) + (3 * CONSTANTS_ROOM), &judge, sizeof(judge));
  constants->Unmap(0, nullptr);

  // Three dispatches' views, one table each.
  ComPtr<ID3D12DescriptorHeap> heap;
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 3 * VIEWS, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  CHECK(SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap))));
  const UINT stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  const auto view_at = [&](uint32_t dispatch, uint32_t view) {
    return D3D12_CPU_DESCRIPTOR_HANDLE{heap->GetCPUDescriptorHandleForHeapStart().ptr + (size_t{(dispatch * VIEWS) + view} * stride)};
  };
  for (uint32_t dispatch = 0; dispatch < 3; ++dispatch) {
    const D3D12_SHADER_RESOURCE_VIEW_DESC none = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    for (uint32_t view = 0; view < SRVS; ++view) device->CreateShaderResourceView(nullptr, &none, view_at(dispatch, view));
  }
  // No draw left its view depth or its triangle's normal (0): the places come from the depth, the normals from the places.
  const D3D12_SHADER_RESOURCE_VIEW_DESC no_word = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                   .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
  device->CreateShaderResourceView(nullptr, &no_word, view_at(0, 2));   // rt_positions.cs_5_0.hlsl's drawn_face
  device->CreateShaderResourceView(nullptr, &no_word, view_at(1, 30));  // rt_scene.hlsli's geo_normals
  const D3D12_UNORDERED_ACCESS_VIEW_DESC not_kept = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
  device->CreateUnorderedAccessView(nullptr, nullptr, &not_kept, view_at(0, SRVS + 2));  // its `faces`
  device->CreateShaderResourceView(depth_picture.Get(), nullptr, view_at(0, 0));
  device->CreateUnorderedAccessView(places.Get(), nullptr, nullptr, view_at(0, SRVS));
  device->CreateUnorderedAccessView(sun.Get(), nullptr, nullptr, view_at(0, SRVS + 1));
  device->CreateShaderResourceView(places.Get(), nullptr, view_at(1, 1));
  device->CreateShaderResourceView(sun.Get(), nullptr, view_at(1, 2));
  const D3D12_SHADER_RESOURCE_VIEW_DESC slices = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2DArray = {.MipLevels = 1, .ArraySize = 1}};
  device->CreateShaderResourceView(places.Get(), &slices, view_at(1, 11));
  device->CreateUnorderedAccessView(normals.Get(), nullptr, nullptr, view_at(1, SRVS));
  device->CreateShaderResourceView(depth_picture.Get(), nullptr, view_at(2, 0));
  device->CreateShaderResourceView(normals.Get(), nullptr, view_at(2, 1));
  const D3D12_UNORDERED_ACCESS_VIEW_DESC raw = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                .Buffer = {.NumElements = COUNTS_SIZE / 4, .Flags = D3D12_BUFFER_UAV_FLAG_RAW}};
  device->CreateUnorderedAccessView(counts.Get(), nullptr, &raw, view_at(2, SRVS));

  const auto pipeline_of = [&](const std::string& name) {
    std::ifstream file(std::string(argv[1]) + "\\" + name + ".dxil", std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = root.Get(), .CS = {.pShaderBytecode = code.data(), .BytecodeLength = code.size()}};
    ComPtr<ID3D12PipelineState> pipeline;
    if (code.empty() || FAILED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)))) std::printf("no pipeline: %s\n", name.c_str());
    return pipeline;
  };
  const ComPtr<ID3D12PipelineState> places_pipeline = pipeline_of("places");
  const ComPtr<ID3D12PipelineState> judge_pipeline = pipeline_of("judge");
  CHECK(places_pipeline != nullptr && judge_pipeline != nullptr);

  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  CHECK(SUCCEEDED(list->Close()));
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));

  static constexpr std::array<Build, 4> BUILDS = {{{"shipped", false}, {"last_frame", false}, {"fault_distance", true}, {"fault_side", true}}};
  int failures = 0;
  uint64_t submitted = 0;
  for (const Build& build : BUILDS) {
    const ComPtr<ID3D12PipelineState> pipeline = pipeline_of(build.name);
    CHECK(pipeline != nullptr);
    CHECK(SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr)));
    const auto transition = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                              .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}};
      list->ResourceBarrier(1, &barrier);
    };
    list->SetDescriptorHeaps(1, heap.GetAddressOf());
    list->SetComputeRootSignature(root.Get());
    const auto dispatch = [&](ID3D12PipelineState* state, uint32_t index, size_t first_constants) {
      list->SetPipelineState(state);
      list->SetComputeRootDescriptorTable(0, {heap->GetGPUDescriptorHandleForHeapStart().ptr + (uint64_t{index * VIEWS} * stride)});
      list->SetComputeRootConstantBufferView(1, constants->GetGPUVirtualAddress() + (first_constants * CONSTANTS_ROOM));
      list->SetComputeRootConstantBufferView(2, constants->GetGPUVirtualAddress() + (2 * CONSTANTS_ROOM));
      list->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
    };
    constexpr D3D12_RESOURCE_STATES WRITTEN = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    constexpr D3D12_RESOURCE_STATES READ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    if (submitted == 0) {
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = depth_upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                .PlacedFootprint = {.Footprint = {.Format = DXGI_FORMAT_R32_FLOAT, .Width = WIDTH, .Height = HEIGHT, .Depth = 1, .RowPitch = DEPTH_PITCH}}};
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = depth_picture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
      list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      transition(depth_picture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, READ);
      dispatch(places_pipeline.Get(), 0, 0);
      transition(places.Get(), WRITTEN, READ);
      transition(sun.Get(), WRITTEN, READ);
    }
    list->CopyBufferRegion(counts.Get(), 0, zeros.Get(), 0, COUNTS_SIZE);
    transition(counts.Get(), D3D12_RESOURCE_STATE_COPY_DEST, WRITTEN);
    dispatch(pipeline.Get(), 1, 1);
    transition(normals.Get(), WRITTEN, READ);
    dispatch(judge_pipeline.Get(), 2, 3);
    transition(normals.Get(), READ, WRITTEN);
    transition(counts.Get(), WRITTEN, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyResource(readback.Get(), counts.Get());
    transition(counts.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    CHECK(SUCCEEDED(list->Close()));
    ID3D12CommandList* const lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    ++submitted;
    CHECK(SUCCEEDED(queue->Signal(fence.Get(), submitted)) && SUCCEEDED(fence->SetEventOnCompletion(submitted, nullptr)));
    CHECK(SUCCEEDED(device->GetDeviceRemovedReason()));
    std::array<uint32_t, 7> found = {};
    const D3D12_RANGE read_range = {.Begin = 0, .End = COUNTS_SIZE};
    CHECK(SUCCEEDED(readback->Map(0, &read_range, &mapped)));
    std::memcpy(found.data(), mapped, COUNTS_SIZE);
    const D3D12_RANGE written = {};
    readback->Unmap(0, &written);
    const auto& [surface, no_side, no_neighbour, alike, off_quarter, off_one, worst] = found;
    std::printf("%s: %u surface pixels (%u without a side of two, %u without a neighbour, %u with two sides alike); over 0.25 degrees %u, over 1 degree %u, the most %.4f\n",
                build.name, surface, no_side, no_neighbour, alike, off_quarter, off_one, worst / 10000.0);
    const bool reached = surface > 4000000 && no_side > 100 && no_neighbour > 100;
    const bool near_hers = uint64_t{off_quarter} * 1000000 <= surface && off_one == 0;
    const bool holds = reached && near_hers != build.faulty;
    std::printf("%s %s\n", holds ? "PASS" : "FAIL", build.faulty ? (std::string(build.name) + " (planted: bar 1 must fail)").c_str() : build.name);
    if (!holds) ++failures;
  }
  std::printf(failures == 0 ? "RESULT PASS\n" : "RESULT FAIL (%d)\n", failures);
  return (failures == 0) ? 0 : 1;
}
