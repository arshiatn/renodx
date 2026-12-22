/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's light cache in the helper (R-2380): the shipped update and resolve (rt_sharc_update.hlsl, rt_sharc_resolve.hlsl)
// with NVIDIA's SHaRC headers, on the graphics card.
// 1. Known answers. The inside of a ball of 20,480 triangles, matt, the camera in its middle: a bounced ray lands evenly on
//    the wall, so every voxel holds the same later light a ((1 - s) E + s S) / (1 - a (1 - s)): a the walls' colour, E their
//    mean own light, s the share cut out, S the sky there. What a sample of the first frame (F) and of one bright frame (L)
//    carries are closed forms too (FirstFrame, BrightFrame). Judged with the resolved means kept as 32-bit floats (sharc_wide, a
//    copy of NVIDIA's headers): in NVIDIA's 16-bit ones a frame's change under half a
//    step is lost, which costs 3 % where every sample is alike (A, with 100 frames kept: 0.968 for good) and nothing where they
//    scatter (B: 0.9996). So the closed room's cells (A, L, C)
//    are judged on that copy and the others on the shipped headers too; part 2 judges the closed room on the shipped headers against
//    Remix's order on the same ones. Every reading is printed.
// 2. The same as RTX Remix's order: remix_order.hlsl, a second loop with its own rays and numbers, voxel by voxel: the ball
//    with a bright spot and a hole, a closed ball whose light comes from 1/256 of it, a box with a torch and a slab (there
//    the shipped shader with its own torch pick, no formula).
// 3. The key of a surface point met by two rays: the update's and the reader's.
// 4. The start pixels over 128 frames (rt_sharc_host.hpp).
// 5. The reader (rt_sharc_path.hlsli): known light in the ball with a voxel's answer drawn by a coin, the update's own voxels read
//    by the shipped gates, both gates ray by ray.
// 0. (alone) Two frames of both loops, the resolve and the reader in the box, under D3D12's debug layer with GPU-based validation: the first
//    run of a changed shader. No message.
// Each of `faults` must fail the cell named.
// tests.exe <repository> <folder of dxcompiler.dll> <RTXDI Include> <SHaRC include> <scratch folder> [part 3's triangles, nine
// floats each; -: made up over a battlefield's size] [parts, all: 12345]
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <numbers>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../tw_rt_neeat/gpu.hpp"

#include <DirectXPackedVector.h>

#include "../../src/games/twattila/dlaa_helper/rt_sharc_bits.h"
#include "../../src/games/twattila/dlaa_helper/rt_sharc_host.hpp"

using namespace twattila::dlaa_helper;
using gpu::ComPtr;

namespace {

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t ENTRIES = 1u << 22u;
constexpr float SCALE = 10.f;  // voxels of 0.4 m on the ball: thousands of samples each
constexpr float LENS_X = 1.f;  // the picture's half width at 1 m
constexpr float LENS_Y = 0.5625f;
constexpr float RADIUS = 5.f;
constexpr uint32_t PATH_LOCAL_LIGHTS = 8192;  // rt_path.hlsli's
constexpr uint32_t PATH_AMBIENT = 262144;

int failures = 0;
bool Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  std::fflush(stdout);
  return passed;
}

using Vector = std::array<float, 3>;
float Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Vector Cross(const Vector& a, const Vector& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
Vector Minus(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vector Sized(const Vector& a, float length) {
  const float scale = length / std::sqrt(Dot(a, a));
  return {a[0] * scale, a[1] * scale, a[2] * scale};
}
using Triangle = std::array<Vector, 3>;
double Area(const Triangle& triangle) {
  const Vector face = Cross(Minus(triangle[1], triangle[0]), Minus(triangle[2], triangle[0]));
  return 0.5 * std::sqrt(static_cast<double>(Dot(face, face)));
}
Vector Middle(const Triangle& triangle) {
  return {(triangle[0][0] + triangle[1][0] + triangle[2][0]) / 3.f, (triangle[0][1] + triangle[1][1] + triangle[2][1]) / 3.f, (triangle[0][2] + triangle[1][2] + triangle[2][2]) / 3.f};
}
// Each triangle in four, the new corners on the ball of `radius` (0: flat).
std::vector<Triangle> Split(const std::vector<Triangle>& from, float radius) {
  std::vector<Triangle> triangles;
  for (const auto& [a, b, c] : from) {
    const auto half = [&](const Vector& p, const Vector& q) {
      const Vector between = {(p[0] + q[0]) * 0.5f, (p[1] + q[1]) * 0.5f, (p[2] + q[2]) * 0.5f};
      return (radius > 0.f) ? Sized(between, radius) : between;
    };
    const Vector ab = half(a, b);
    const Vector bc = half(b, c);
    const Vector ca = half(c, a);
    triangles.insert(triangles.end(), {Triangle{a, ab, ca}, Triangle{ab, b, bc}, Triangle{ca, bc, c}, Triangle{ab, bc, ca}});
  }
  return triangles;
}

constexpr Vector SPOT_AXIS = {0.36f, 0.48f, 0.8f};
struct Ball {
  std::vector<Triangle> triangles;
  double hole = 0.0;  // the share of the wall cut out behind the camera
};
Ball MakeBall(double hole) {
  const float g = std::numbers::phi_v<float>;
  const std::array<Vector, 12> corners = {{{-1, g, 0}, {1, g, 0}, {-1, -g, 0}, {1, -g, 0}, {0, -1, g}, {0, 1, g}, {0, -1, -g}, {0, 1, -g}, {g, 0, -1}, {g, 0, 1}, {-g, 0, -1}, {-g, 0, 1}}};
  const std::array<std::array<int, 3>, 20> faces = {{{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}}};
  Ball ball;
  for (const auto& face : faces) ball.triangles.push_back({Sized(corners[face[0]], RADIUS), Sized(corners[face[1]], RADIUS), Sized(corners[face[2]], RADIUS)});
  for (int step = 0; step < 5; ++step) ball.triangles = Split(ball.triangles, RADIUS);
  std::ranges::sort(ball.triangles, {}, [](const Triangle& triangle) { return Middle(triangle)[2]; });
  double whole = 0.0;
  for (const Triangle& triangle : ball.triangles) whole += Area(triangle);
  size_t cut = 0;
  double gone = 0.0;
  for (; cut < ball.triangles.size() && gone < hole * whole; ++cut) gone += Area(ball.triangles[cut]);
  ball.triangles.erase(ball.triangles.begin(), ball.triangles.begin() + static_cast<ptrdiff_t>(cut));
  ball.hole = gone / whole;
  return ball;
}
// The share of a ball's wall within `cosine` of SPOT_AXIS; the triangles near the edge in 256.
double SpotShare(const Ball& ball, float cosine) {
  double spot = 0.0;
  double wall = 0.0;
  for (const Triangle& triangle : ball.triangles) {
    std::vector<Triangle> pieces = {triangle};
    if (std::abs(Dot(Sized(triangle[0], 1.f), SPOT_AXIS) - cosine) < 0.05f) {
      for (int step = 0; step < 4; ++step) pieces = Split(pieces, 0.f);
    }
    for (const Triangle& piece : pieces) {
      wall += Area(piece);
      if (Dot(Sized(Middle(piece), 1.f), SPOT_AXIS) > cosine) spot += Area(piece);
    }
  }
  return spot / wall;
}
float SpotCosine(const Ball& ball, double share) {
  float low = 0.5f;
  float high = 1.f;
  for (int step = 0; step < 16; ++step) {
    const float between = 0.5f * (low + high);
    ((SpotShare(ball, between) > share) ? low : high) = between;
  }
  return 0.5f * (low + high);
}

// A box of 6 x 3 x 6 m around the camera, a slab under its torch.
constexpr std::array<float, 4> TORCH = {1.f, 1.1f, 1.f, 8.f};
constexpr float TORCH_LIGHT = 20.f;
constexpr float TORCH_SIZE = 0.25f;
std::vector<Triangle> MakeBox() {
  std::vector<Triangle> triangles;
  const auto quad = [&](const Vector& a, const Vector& b, const Vector& c, const Vector& d) { triangles.insert(triangles.end(), {Triangle{a, b, c}, Triangle{a, c, d}}); };
  const float x = 3.f;
  const float y = 1.5f;
  const float z = 3.f;
  quad({-x, -y, -z}, {x, -y, -z}, {x, -y, z}, {-x, -y, z});
  quad({-x, y, -z}, {x, y, -z}, {x, y, z}, {-x, y, z});
  quad({-x, -y, -z}, {-x, y, -z}, {-x, y, z}, {-x, -y, z});
  quad({x, -y, -z}, {x, y, -z}, {x, y, z}, {x, -y, z});
  quad({-x, -y, -z}, {x, -y, -z}, {x, y, -z}, {-x, y, -z});
  quad({-x, -y, z}, {x, -y, z}, {x, y, z}, {-x, y, z});
  quad({0.6f, 0.013f, 0.6f}, {1.4f, 0.013f, 0.6f}, {1.4f, 0.013f, 1.4f}, {0.6f, 0.013f, 1.4f});
  return triangles;
}

struct Scene {
  ComPtr<ID3D12Resource> positions;
  ComPtr<ID3D12Resource> blas;
  ComPtr<ID3D12Resource> instances;
  ComPtr<ID3D12Resource> tlas;
  UINT words = 0;
};
Scene BuildScene(gpu::Device* gpu, const std::vector<Triangle>& triangles) {
  Scene scene;
  scene.words = static_cast<UINT>(triangles.size() * 9);
  scene.positions = gpu->Buffer(triangles.size() * sizeof(Triangle));
  gpu->Write(scene.positions.Get(), triangles.data(), triangles.size() * sizeof(Triangle));
  gpu->Finish();
  const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    gpu->device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = sizes.ResultDataMaxSizeInBytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    ComPtr<ID3D12Resource> built;
    if (FAILED(gpu->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&built)))) gpu::Fail("ray structure");
    const ComPtr<ID3D12Resource> scratch = gpu->Buffer(sizes.ScratchDataSizeInBytes);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC work = {.DestAccelerationStructureData = built->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    gpu->list->BuildRaytracingAccelerationStructure(&work, 0, nullptr);
    gpu->Finish();
    return built;
  };
  const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                                                   .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
                                                   .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = static_cast<UINT>(triangles.size() * 3), .VertexBuffer = {.StartAddress = scene.positions->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
  scene.blas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
  D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = 1, .AccelerationStructure = scene.blas->GetGPUVirtualAddress()};
  instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
  scene.instances = gpu->Upload(&instance, sizeof(instance));
  scene.tlas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = scene.instances->GetGPUVirtualAddress()});
  return scene;
}

// The numbers of one of NVIDIA's programs (rt_camera.hlsli), its update's depth, and the frames until its cache rests.
struct Numbers {
  uint32_t frames = 100;
  uint32_t flags = 0;
  float too_bright = 100.f;
  uint32_t depth = 2;
  int settle = 900;
};
constexpr Numbers REMIX;
constexpr Numbers RTXPT = {.frames = 10, .flags = SHARC_RANDOM_PIXEL | SHARC_LAST_RAY, .depth = 3, .settle = 300};

struct Room {
  float spot_cosine = 2.f;  // over 1: no spot
  float bright = 0.f;
  float base = 1.f;
  float sky = 0.f;
  float colour = 0.5f;
  float colour_2 = 0.f;
};

// What a sample of the first frame after a clear carries, own light 1: paths of `hits` hits after the start.
double FirstFrame(int depth, int hits, bool last_ray, double a, double s, double sky) {
  double light = 0.0;
  double samples = 0.0;
  for (int stored = 0; stored <= hits; ++stored) {
    const int left = hits - stored;
    double value = 0.0;
    for (int k = 1; k <= std::min(depth, left); ++k) value += std::pow(a, k) * std::pow(1 - s, k - 1) * ((1 - s) + (s * sky));
    if (last_ray && left + 1 <= depth) value += std::pow(a, left + 1) * std::pow(1 - s, left) * s * sky;
    light += std::pow(1 - s, stored) * value;
    samples += std::pow(1 - s, stored);
  }
  return light / samples;
}
// The same for one frame of own light `bright` in a closed room whose voxels rest at the light of 1: SHaRC answers a path
// from the cache at its second hit with odds 1/2 (depth 3 / 2: its third), after that always.
double BrightFrame(int depth, double a, double bright, double limit) {
  const std::array<double, 4> answers = (depth == 2 ? std::array{0.0, 0.5, 1.0, 1.0} : std::array{0.0, 0.0, 0.5, 1.0});
  const double own = std::min(bright, limit / a);
  std::array<double, 4> alive = {1.0};
  for (int b = 1; b <= depth; ++b) alive[b] = alive[b - 1] * (1 - answers[b]);
  double total = 0.0;
  double samples = 0.0;
  for (int b = 1; b <= depth; ++b) {
    for (int back = 1; back <= b; ++back) total += alive[b - 1] * std::pow(a, back) * (own + answers[b]);
    samples += alive[b - 1];
  }
  return total / samples;
}

struct Voxel {
  double light = 0.0;
  double samples = 0.0;
};
using Voxels = std::map<uint64_t, Voxel>;

class Cache {
 public:
  // `wide`: the resolved means as 32-bit floats (the test's copy of the headers).
  Cache(gpu::Device* gpu, const Scene* scene, bool torch_room, bool wide = false) : gpu_(gpu), scene_(scene), torch_room_(torch_room), strides_({8, 16, wide ? 24u : 16u}) {
    for (size_t index = 0; index < buffers_.size(); ++index) buffers_[index] = gpu->Buffer(uint64_t{ENTRIES} * strides_[index]);
    zero_ = gpu->Buffer(uint64_t{ENTRIES} * strides_[2]);
    const std::array<std::array<float, 4>, 16> sun = {};  // no sun, the camera in the middle
    sun_ = gpu->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    gpu->WriteTexture(sun_.Get(), sun.data(), 16);
    const std::array<std::array<float, 4>, 5> kept = {{{}, {0.f, 0.f, 0.f, 1.f}, {}, {0.5f, 0.5f, 0.5f, 1.f}, {}}};
    kept_ = gpu->Buffer(sizeof(kept));
    gpu->Write(kept_.Get(), kept.data(), sizeof(kept));
    const std::array<uint32_t, 4> record = {};
    records_ = gpu->Buffer(sizeof(record));
    gpu->Write(records_.Get(), record.data(), sizeof(record));
    gpu->Finish();
  }

  // The passes' tables and the constants that stay.
  void Start(gpu::Pass* update, gpu::Pass* resolve, const Room& room, const Numbers& numbers) {
    update_ = update;
    resolve_ = resolve;
    const std::array<float, 16> view = {1.f / LENS_X, 0.f, 0.f, 0.f, 0.f, 1.f / LENS_Y, 0.f, 0.f, 0.f, 0.f, 0.f, 0.1f, 0.f, 0.f, 1.f, 0.f};
    tables_ = {{"sharc_keys", {.resource = buffers_[0].Get(), .elements = ENTRIES, .stride = 8}},
               {"sharc_accumulated", {.resource = buffers_[1].Get(), .elements = ENTRIES, .stride = 16}},
               {"sharc_resolved", {.resource = buffers_[2].Get(), .elements = ENTRIES, .stride = strides_[2]}},
               {"position_pool", {.resource = scene_->positions.Get(), .elements = scene_->words}},
               {"records", {.resource = records_.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT}},
               {"light_kept", {.resource = kept_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT, .elements = 5}},
               {"sun", {.resource = sun_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}}};
    for (gpu::Pass* pass : {update, resolve}) {
      gpu_->Bind(pass, tables_, scene_->tlas->GetGPUVirtualAddress());
      gpu_->Set(pass, "Settings", "width", WIDTH);
      gpu_->Set(pass, "Settings", "height", HEIGHT);
      gpu_->Set(pass, "Settings", "light_size", TORCH_SIZE);
      gpu_->Set(pass, "Paths", "view_projection", view);
      gpu_->Set(pass, "Paths", "path_flags", torch_room_ ? PATH_LOCAL_LIGHTS : 0u);
      gpu_->Set(pass, "Paths", "bounce_range", 1.f);  // the player's range must not reach these rays
      gpu_->Set(pass, "Paths", "sharc_scene_scale", SCALE);
      gpu_->Set(pass, "Paths", "sharc_frames", numbers.frames);
      gpu_->Set(pass, "Paths", "sharc_stale_frames", 64u);
      gpu_->Set(pass, "Paths", "sharc_downscale", 4u);
      gpu_->Set(pass, "Paths", "sharc_flags", numbers.flags);
      gpu_->Set(pass, "Paths", "sharc_too_bright", numbers.too_bright);
      gpu_->Set(pass, "Paths", "sharc_radiance_scale", 1000.f);
      gpu_->Set(pass, "Lights", "lights", TORCH);
      gpu_->Set(pass, "Lights", "light_count", torch_room_ ? 1u : 0u);
      gpu_->Set(pass, "Lights", "light_colours", std::array<float, 4>{TORCH_LIGHT, TORCH_LIGHT, TORCH_LIGHT, 0.f});
      gpu_->Set(pass, "Own", "own_lens", std::array<float, 4>{LENS_X, LENS_Y, WIDTH, HEIGHT});
      gpu_->Set(pass, "Own", "own_torch", TORCH);
      gpu_->Set(pass, "Own", "own_torch_room", torch_room_ ? 1u : 0u);
      gpu_->Set(pass, "Own", "own_torch_light", TORCH_LIGHT);
      gpu_->Set(pass, "Own", "own_torch_size", TORCH_SIZE);
    }
    Light(room);
  }
  // A pass with tables of its own beside the cache's.
  void BindMore(gpu::Pass* pass, gpu::Views more) {
    more.insert(tables_.begin(), tables_.end());
    gpu_->Bind(pass, more, scene_->tlas->GetGPUVirtualAddress());
  }
  void Light(const Room& room) {
    gpu_->Set(update_, "Room", "room_axis", SPOT_AXIS);
    gpu_->Set(update_, "Room", "room_cosine", room.spot_cosine);
    gpu_->Set(update_, "Room", "room_bright", room.bright);
    gpu_->Set(update_, "Room", "room_base", room.base);
    gpu_->Set(update_, "Room", "room_sky", room.sky);
    gpu_->Set(update_, "Room", "room_colour", room.colour);
    gpu_->Set(update_, "Room", "room_colour_2", room.colour_2);
  }
  void Clear() {
    for (size_t index = 0; index < buffers_.size(); ++index) gpu_->list->CopyBufferRegion(buffers_[index].Get(), 0, zero_.Get(), 0, uint64_t{ENTRIES} * strides_[index]);
    gpu_->Execute();
  }
  void Frame(uint32_t frame, bool resolve = true) {
    const SharcGrid grid = SharcGridOf(frame, {WIDTH, HEIGHT}, 4);
    for (gpu::Pass* pass : {update_, resolve_}) {
      gpu_->Set(pass, "Settings", "frame", frame);
      gpu_->Set(pass, "Paths", "sharc_jitter", grid.jitter);
      gpu_->Set(pass, "Own", "own_grid", std::array<float, 4>{grid.jitter[0], grid.jitter[1], 4.f, SCALE});
      gpu_->Set(pass, "Own", "own_seed", frame);
    }
    gpu_->Dispatch(update_, (grid.blocks[0] + 7) / 8, (grid.blocks[1] + 7) / 8, 1);
    if (resolve) gpu_->Dispatch(resolve_, ENTRIES / 256, 1, 1);
    gpu_->Execute();
  }
  // Every voxel's resolved light and samples.
  Voxels Read() {
    const std::vector<uint64_t> keys = gpu_->Read<uint64_t>(buffers_[0].Get(), ENTRIES);
    Voxels voxels;
    const auto add = [&](size_t index, double light, double samples) {
      if (keys[index] != 0 && samples > 0.0) voxels[keys[index]] = {.light = light, .samples = samples};
    };
    if (strides_[2] == 24) {
      const std::vector<std::array<float, 6>> lights = gpu_->Read<std::array<float, 6>>(buffers_[2].Get(), ENTRIES);
      for (size_t index = 0; index < keys.size(); ++index) add(index, lights[index][0], lights[index][3]);
    } else {
      const std::vector<std::array<uint16_t, 8>> lights = gpu_->Read<std::array<uint16_t, 8>>(buffers_[2].Get(), ENTRIES);
      for (size_t index = 0; index < keys.size(); ++index) add(index, DirectX::PackedVector::XMConvertHalfToFloat(lights[index][0]), DirectX::PackedVector::XMConvertHalfToFloat(lights[index][3]));
    }
    return voxels;
  }
  // What a sample of the frame just updated (not resolved) carries.
  double Handed() {
    const std::vector<std::array<uint32_t, 4>> sums = gpu_->Read<std::array<uint32_t, 4>>(buffers_[1].Get(), ENTRIES);
    double light = 0.0;
    double samples = 0.0;
    for (const auto& sum : sums) {
      light += sum[0];
      samples += sum[3];
    }
    return light / 1000.0 / std::max(samples, 1.0);
  }

 private:
  gpu::Device* gpu_;
  const Scene* scene_;
  bool torch_room_;
  std::array<uint32_t, 3> strides_;
  std::array<ComPtr<ID3D12Resource>, 3> buffers_;
  ComPtr<ID3D12Resource> zero_;
  ComPtr<ID3D12Resource> sun_;
  ComPtr<ID3D12Resource> kept_;
  ComPtr<ID3D12Resource> records_;
  gpu::Views tables_;
  gpu::Pass* update_ = nullptr;
  gpu::Pass* resolve_ = nullptr;
};

double Mean(const Voxels& voxels) {
  double light = 0.0;
  double samples = 0.0;
  for (const auto& [key, voxel] : voxels) {
    light += voxel.light * voxel.samples;
    samples += voxel.samples;
  }
  return light / std::max(samples, 1.0);
}

struct Fault {
  const char* name;
  std::vector<std::pair<std::string, std::string>> changes;  // in rt_sharc_update.hlsli
  char cell;                                                 // the one that must fail
  double known;                                              // its reading there over the right answer, worked out before
  Numbers numbers = REMIX;
};

struct Reading {
  double value = 0.0;
  double known = 0.0;
  size_t judged = 0;      // cell B: voxels of 1,000 samples,
  double outside = 0.0;   // the share of them past 5 x 3.5 / sqrt(samples)
  double colour_2 = 0.0;  // cell K: the second colour's, off by
  double Off() const { return (value / known) - 1.0; }
};
bool Within(char cell, const Reading& reading) {
  switch (cell) {
    case 'F': return std::abs(reading.value - reading.known) <= 0.005;
    case 'L': return std::abs(reading.Off()) <= 0.02;
    case 'K': return std::abs(reading.Off()) <= 0.02 && std::abs(reading.colour_2) <= 0.02;
    case 'B': return std::abs(reading.Off()) <= 0.01 && reading.judged > 500 && reading.outside == 0.0;
    default:  return std::abs(reading.Off()) <= 0.01;
  }
}
std::string Text(char cell, const Reading& reading) {
  std::string text = std::format("cell {}: {:.4f}, known {:.4f} ({:+.2f} %)", cell, reading.value, reading.known, 100 * reading.Off());
  if (cell == 'B') text += std::format(", {} voxels of 1,000 samples, {:.2f} % of them past 5 x 3.5 / sqrt(samples)", reading.judged, 100 * reading.outside);
  if (cell == 'K') text += std::format(", the second colour {:+.2f} %", 100 * reading.colour_2);
  return text;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 6) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include> <SHaRC include> <scratch folder> [triangles or -] [parts]\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string rtxdi = argv[3];
  const std::string sharc = argv[4];
  const std::string scratch = argv[5];
  const std::string triangles_file = (argc > 6) ? argv[6] : "-";
  const std::string parts = (argc > 7) ? argv[7] : "12345";
  const std::string helper = repository + "\\src\\games\\twattila\\dlaa_helper";
  const std::string own = repository + "\\test\\tw_sharc_update";
  const bool validated = parts == "0";
  if (validated) {
    ComPtr<ID3D12Debug1> debug;
    if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) gpu::Fail("no debug layer");
    debug->EnableDebugLayer();
    debug->SetEnableGPUBasedValidation(TRUE);
  }
  gpu::Device gpu(argv[2]);
  const auto begun = std::chrono::steady_clock::now();
  const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count(); };

  // The shipped update, `changes` made in its text (each once), its rooms by formula or its own light.
  std::ifstream file(helper + "\\rt_sharc_update.hlsli", std::ios::binary);
  std::string path_text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  std::erase(path_text, '\r');
  int variants = 0;
  // A copy of NVIDIA's headers that keeps the resolved means as 32-bit floats, not 16-bit: what that rounding does.
  const std::string sharc_wide = scratch + "\\sharc_wide";
  std::filesystem::create_directories(sharc_wide);
  for (const auto& header : std::filesystem::directory_iterator(sharc)) {
    std::ifstream source(header.path(), std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(source)), std::istreambuf_iterator<char>());
    for (const auto& [from, to] : {std::pair<std::string, std::string>{"float16_t4 radianceData;", "float4 radianceData;"}, {"= float16_t4(", "= float4("}}) {
      for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + 1)) text.replace(at, from.size(), to);
    }
    std::ofstream(std::filesystem::path(sharc_wide) / header.path().filename(), std::ios::binary) << text;
  }
  const auto update_of = [&](const std::vector<std::pair<std::string, std::string>>& changes, uint32_t depth, bool by_formula, bool wide = false) {
    std::string text = path_text;
    for (const auto& [from, to] : changes) {
      const size_t at = text.find(from);
      if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail("not once in rt_sharc_update.hlsli: " + from);
      text.replace(at, from.size(), to);
    }
    const std::string folder = std::format("{}\\variant_{}", scratch, variants++);
    CreateDirectoryA(folder.c_str(), nullptr);
    std::ofstream(folder + "\\rt_sharc_update.hlsli", std::ios::binary) << text;
    CopyFileA((helper + "\\rt_sharc_update.hlsl").c_str(), (folder + "\\rt_sharc_update.hlsl").c_str(), FALSE);
    std::vector<std::string> flags = {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", wide ? sharc_wide : sharc, "-D", "SHARC", "-D", "SHARC_UPDATE=1", "-D", std::format("SHARC_PROPAGATION_DEPTH={}", depth)};
    if (depth == 3) flags.insert(flags.end(), {"-D", "SHARC_ENABLE_CACHE_RESAMPLING=1", "-D", "SHARC_RESAMPLING_DEPTH_MIN=2"});
    if (by_formula) flags.insert(flags.end(), {"-D", "SHARC_ROOM=\"" + own + "\\room.hlsli\""});
    return gpu.Compile(folder + "\\rt_sharc_update.hlsl", "main", flags);
  };
  gpu::Pass resolve = gpu.Compile(helper + "\\rt_sharc_resolve.hlsl", "main", {"-T", "cs_6_6", "-I", rtxdi, "-I", sharc, "-D", "SHARC"});
  gpu::Pass shipped = update_of({}, REMIX.depth, true);

  if (validated) {
    const Scene box = BuildScene(&gpu, MakeBox());
    Cache cache(&gpu, &box, true);
    gpu::Pass own_light = update_of({}, REMIX.depth, false);
    gpu::Pass deep = update_of({}, RTXPT.depth, false);
    gpu::Pass remix = gpu.Compile(own + "\\remix_order.hlsl", "main", {"-T", "cs_6_6", "-I", sharc});
    for (gpu::Pass* update : {&shipped, &own_light, &deep, &remix}) {
      cache.Start(update, &resolve, {}, (update == &deep) ? RTXPT : REMIX);
      cache.Clear();
      for (uint32_t step = 0; step < 2; ++step) cache.Frame(step);
      std::printf("the box after 2 frames: %zu voxels, light %.3f\n", cache.Read().size(), Mean(cache.Read()));
    }
    gpu::Pass reader = gpu.Compile(own + "\\reader.hlsl", "main", {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", sharc, "-D", "SHARC", "-D", "SHARC_QUERY=1"});
    const ComPtr<ID3D12Resource> read = gpu.Buffer(256 * 256 * 16);
    cache.Start(&reader, &resolve, {}, REMIX);
    cache.BindMore(&reader, {{"reader_sums", {.resource = read.Get(), .elements = 256 * 256, .stride = 16}}, {"reader_rays", {.resource = read.Get(), .elements = 256 * 256, .stride = 16}}});
    gpu.Set(&reader, "Paths", "bounce_width", 256u);
    gpu.Set(&reader, "Paths", "bounce_height", 256u);
    gpu.Set(&reader, "Paths", "path_bounces", 2u);
    gpu.Set(&reader, "Reader", "reader_colour", 0.5f);
    gpu.Dispatch(&reader, 32, 32, 1);
    gpu.Finish();
    ComPtr<ID3D12InfoQueue> queue;
    if (FAILED(gpu.device.As(&queue))) gpu::Fail("no message queue");
    const UINT64 count = queue->GetNumStoredMessages();
    std::map<std::string, int> messages;
    for (UINT64 index = 0; index < count; ++index) {
      SIZE_T size = 0;
      queue->GetMessage(index, nullptr, &size);
      std::vector<char> bytes(size);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      if (SUCCEEDED(queue->GetMessage(index, message, &size)) && message->Severity != D3D12_MESSAGE_SEVERITY_INFO
          && !std::string(message->pDescription).starts_with("Device Debug Layer Startup Options")) {
        ++messages[message->pDescription];
      }
    }
    for (const auto& [text, times] : messages) std::printf("%d x %s\n", times, text.c_str());
    Report(messages.empty(), std::format("{} different messages from the debug layer but its own start note ({} stored, information too)", messages.size(), count));
    return (failures == 0) ? 0 : 1;
  }

  const Ball closed = MakeBall(0.0);
  const Ball open = MakeBall(0.3);
  const Room room_a;
  const Room room_b = {.spot_cosine = SpotCosine(open, 1.0 / 64), .bright = 64.f, .base = 0.f, .sky = 2.f};
  const Room room_f = {.sky = 2.f};
  const double s = open.hole;
  std::printf("the ball: %zu triangles, its hole %.4f of the wall, its spot %.5f\n", closed.triangles.size(), s, SpotShare(open, room_b.spot_cosine));
  const Scene closed_scene = BuildScene(&gpu, closed.triangles);
  const Scene open_scene = BuildScene(&gpu, open.triangles);
  Cache closed_cache(&gpu, &closed_scene, false);
  Cache open_cache(&gpu, &open_scene, false);
  // What read_cell runs on.
  Cache* closed_used = &closed_cache;
  Cache* open_used = &open_cache;
  gpu::Pass* resolve_used = &resolve;

  uint32_t frame = 0;
  const auto settle = [&](Cache* cache, int frames) {
    cache->Clear();
    for (int step = 0; step < frames; ++step) cache->Frame(frame++);
  };
  const auto averaged = [&](Cache* cache) {
    double sum = 0.0;
    for (int piece = 0; piece < 5; ++piece) {
      for (int step = 0; step < 20; ++step) cache->Frame(frame++);
      sum += Mean(cache->Read());
    }
    return sum / 5;
  };
  const auto read_cell = [&](char cell, gpu::Pass* update, const Numbers& numbers) {
    Reading reading;
    switch (cell) {
      case 'A':
      case 'C':
        closed_used->Start(update, resolve_used, room_a, numbers);
        settle(closed_used, numbers.settle);
        reading.value = averaged(closed_used);
        reading.known = (cell == 'A' ? 1.0 : 2.0);
        break;
      case 'B': {
        reading.known = 0.5 * ((1 - s) + (s * 2.0)) / (1 - (0.5 * (1 - s)));
        open_used->Start(update, resolve_used, room_b, numbers);
        settle(open_used, numbers.settle);
        reading.value = averaged(open_used);
        const Voxels voxels = open_used->Read();
        size_t outside = 0;
        for (const auto& [key, voxel] : voxels) {
          if (voxel.samples < 1000.0) continue;
          ++reading.judged;
          if (std::abs((voxel.light / reading.known) - 1.0) > 5 * 3.5 / std::sqrt(voxel.samples)) ++outside;
        }
        reading.outside = static_cast<double>(outside) / static_cast<double>(std::max<size_t>(reading.judged, 1));
        break;
      }
      case 'F':
        open_used->Start(update, resolve_used, room_f, numbers);
        for (int clear = 0; clear < 10; ++clear) {
          open_used->Clear();
          open_used->Frame(frame += 37, false);
          reading.value += open_used->Handed() / 10;
        }
        reading.known = FirstFrame(static_cast<int>(numbers.depth), 4, (numbers.flags & SHARC_LAST_RAY) != 0, 0.5, s, 2.0);
        break;
      case 'L':
        closed_used->Start(update, resolve_used, room_a, numbers);
        settle(closed_used, numbers.settle);
        closed_used->Light({.base = 1000.f});
        closed_used->Frame(frame++, false);
        reading.value = closed_used->Handed();
        reading.known = BrightFrame(static_cast<int>(numbers.depth), 0.5, 1000.0, 100.0);
        break;
      case 'K': {
        // Walls of 0.8 and 0.1: a voxel's light with its factor taken out is the light that arrives, 1 / (1 - 0.45), the same for both.
        Numbers demodulated = numbers;
        demodulated.flags |= SHARC_DEMODULATED;
        demodulated.too_bright = 0.f;
        closed_used->Start(update, resolve_used, {.colour = 0.8f, .colour_2 = 0.1f}, demodulated);
        settle(closed_used, numbers.settle);
        const double voxel = averaged(closed_used);
        const double arriving = 1.0 / (1.0 - 0.45);
        reading.value = voxel * (0.8 + (0.02 / 21));
        reading.known = 0.8 * arriving;
        reading.colour_2 = (voxel * (0.1 + (0.02 / 21)) / (0.1 * arriving)) - 1.0;
        break;
      }
      default:
        gpu::Fail("no such cell");
    }
    return reading;
  };

  if (parts.find('1') != std::string::npos) {
    gpu::Pass wide_resolve = gpu.Compile(helper + "\\rt_sharc_resolve.hlsl", "main", {"-T", "cs_6_6", "-I", rtxdi, "-I", sharc_wide, "-D", "SHARC"});
    gpu::Pass wide_2 = update_of({}, REMIX.depth, true, true);
    gpu::Pass wide_3 = update_of({}, RTXPT.depth, true, true);
    Cache wide_closed(&gpu, &closed_scene, false, true);
    Cache wide_open(&gpu, &open_scene, false, true);
    closed_used = &wide_closed;
    open_used = &wide_open;
    resolve_used = &wide_resolve;
    bool right = true;
    for (const char cell : std::string("AF")) {
      const Reading reading = read_cell(cell, &wide_2, REMIX);
      right = Report(Within(cell, reading), "RTX Remix's numbers, " + Text(cell, reading)) && right;
    }
    if (!right) {
      std::printf("the first cells failed: stopped\n");
      return 1;
    }
    for (const char cell : std::string("BBBBLKC")) {
      Numbers numbers = REMIX;
      if (cell == 'C') {
        numbers.flags = SHARC_WHOLE_LIGHT;
        numbers.too_bright = 0.f;
      }
      const Reading reading = read_cell(cell, &wide_2, numbers);
      Report(Within(cell, reading), "RTX Remix's numbers, " + Text(cell, reading));
    }
    for (const char cell : std::string("AFBL")) {
      const Reading reading = read_cell(cell, &wide_3, RTXPT);
      Report(Within(cell, reading), "RTXPT's numbers, " + Text(cell, reading));
    }
    std::printf("[%.1f s]\n", seconds());

    const std::string hit = "MakeSharcHit(position, normal, whole ? 0.f : handed, SharcDemodulation(colour))";
    const std::string update_hit = "SharcUpdateHit(sharc, state, hit, whole ? handed : 0.f,";
    const std::string store = "    if (writes) {\n      const float3 handed";
    const std::string through = "      SharcSetThroughput(state, colour);\n";
    const std::string onward = "    throughput *= colour;\n";
    const std::string last = "    if (vertex > SHARC_BOUNCES) break;\n";
    const auto with = [](Numbers numbers, const std::function<void(Numbers*)>& change) {
      change(&numbers);
      return numbers;
    };
    const std::vector<Fault> faults = {
        {"own light stored in the voxel too", {{update_hit, "SharcUpdateHit(sharc, state, hit, handed,"}}, 'B', 2.53},
        {"own light lost", {{hit, "MakeSharcHit(position, normal, 0.f, 1.f)"}}, 'B', 0.46},
        {"throughput not set back at each hit", {{through, "      SharcSetThroughput(state, throughput * colour);\n"}}, 'B', 0.76},
        {"the reader's answer inside the update",
         {{store, R"(    float3 read;
    if (vertex != 0u && SharcGetCachedRadiance(sharc, MakeSharcHit(position, normal, 0.f, 1.f), read, false)) {
      SharcUpdateMiss(sharc, state, own + read);
      HashGridKey own_key;
      HashGridIndex own_index;
      if (HashGridInsertEntry(sharc.hashGridData, position, normal, sharc.hashGridParameters, own_key, own_index)) {
        SharcAddVoxelData(sharc, own_index, own + read, 1.f, float3(0.f, 0.f, 1.f), 0.f, 1u);
      }
      break;
    }
)" + store}},
         'B', 2.07},
        {"roulette in the update", {{onward, onward + "    const float share = saturate(0.85f - sqrt(colour.x));\n    if (Random(uint4(seed, 4095u - vertex)) < share * share + 0.15f) break;\n"}}, 'B', 0.76},
        {"the start not stored", {{store, "    if (writes && vertex != 0u) {\n      const float3 handed"}}, 'F', 0.715 / 0.773},
        {"depth 1", {}, 'F', 0.594 / 0.773, with(REMIX, [](Numbers* numbers) { numbers->depth = 1; })},
        {"depth 3 / 2 in Remix's place", {}, 'F', 0.822 / 0.773, with(REMIX, [](Numbers* numbers) { numbers->depth = 3; })},
        {"a last ray added", {}, 'F', 0.812 / 0.773, with(REMIX, [](Numbers* numbers) { numbers->flags |= SHARC_LAST_RAY; })},
        {"one hit too few", {{"SHARC_BOUNCES = 4u;", "SHARC_BOUNCES = 3u;"}}, 'F', 0.715 / 0.773},
        {"one hit too many", {{"SHARC_BOUNCES = 4u;", "SHARC_BOUNCES = 5u;"}}, 'F', 0.809 / 0.773},
        {"the limit at 10 means", {}, 'L', 12.1 / 117.1, with(REMIX, [](Numbers* numbers) { numbers->too_bright = 10.f; })},
        {"the limit without the path's weight", {{"SharcLuma(light * state.sampleWeights[0])", "SharcLuma(light)"}}, 'L', 58.8 / 117.1},
        {"no limit", {}, 'L', 584.0 / 117.1, with(REMIX, [](Numbers* numbers) { numbers->too_bright = 0.f; })},
        {"the player's range on its rays", {{"ray.TMax = SHARC_RAY_LENGTH;", "ray.TMax = (vertex == 0u) ? SHARC_RAY_LENGTH : bounce_range;"}}, 'A', 0.0},
        {"RTXPT's last ray missing", {}, 'F', 0.822 / 0.868, with(RTXPT, [](Numbers* numbers) { numbers->flags &= ~uint32_t{SHARC_LAST_RAY}; })},
        {"RTXPT's numbers at depth 2", {}, 'F', 0.812 / 0.868, with(RTXPT, [](Numbers* numbers) { numbers->depth = 2; })},
        {"RTXPT's last hit lit and handed back", {{last, "    if (vertex > SHARC_BOUNCES) {\n      SharcUpdateMiss(sharc, state, 1.f);\n      break;\n    }\n"}}, 'F', 0.921 / 0.868, RTXPT},
    };
    for (const Fault& fault : faults) {
      gpu::Pass update = update_of(fault.changes, fault.numbers.depth, true, true);
      Reading reading = read_cell(fault.cell, &update, fault.numbers);
      const bool as_rtxpt = fault.numbers.frames == RTXPT.frames;
      if (fault.cell == 'F') reading.known = FirstFrame(as_rtxpt ? 3 : 2, 4, as_rtxpt, 0.5, s, 2.0);
      Report(!Within(fault.cell, reading), std::format("fault \"{}\" caught, {}; worked out before {:+.1f} %", fault.name, Text(fault.cell, reading), 100 * (fault.known - 1.0)));
    }
    const Reading demodulated = read_cell('K', &wide_2, REMIX);
    const double forgotten = (demodulated.value / (0.8 + (0.02 / 21)) / demodulated.known) - 1.0;
    Report(std::abs(forgotten) > 0.02, std::format("fault \"the reader leaves the factor out\" caught, cell K: {:+.1f} %; worked out before +24 %", 100 * forgotten));
    closed_used = &closed_cache;
    open_used = &open_cache;
    resolve_used = &resolve;
    gpu::Pass shipped_3 = update_of({}, RTXPT.depth, true);
    // The closed room's cells are part 2's to judge here (A) or the 32-bit copy's.
    const auto shipped_line = [](char cell, const Reading& reading, const std::string& program) {
      const std::string text = "NVIDIA's own headers, " + program + Text(cell, reading);
      if (cell == 'A' || cell == 'L' || cell == 'C') {
        std::printf("not judged: %s\n", text.c_str());
      } else {
        Report(Within(cell, reading), text);
      }
    };
    for (const char cell : std::string("AFBLKC")) {
      Numbers numbers = REMIX;
      if (cell == 'C') {
        numbers.flags = SHARC_WHOLE_LIGHT;
        numbers.too_bright = 0.f;
      }
      shipped_line(cell, read_cell(cell, &shipped, numbers), "RTX Remix's numbers, ");
    }
    for (const char cell : std::string("AFBL")) shipped_line(cell, read_cell(cell, &shipped_3, RTXPT), "RTXPT's numbers, ");
    std::printf("[%.1f s]\n", seconds());
  }

  if (parts.find('2') != std::string::npos) {
    gpu::Pass own_light = update_of({}, REMIX.depth, false);
    gpu::Pass remix = gpu.Compile(own + "\\remix_order.hlsl", "main", {"-T", "cs_6_6", "-I", sharc});
    const Scene box_scene = BuildScene(&gpu, MakeBox());
    Cache box_cache(&gpu, &box_scene, true);
    struct Case {
      const char* name;
      Cache* cache;
      gpu::Pass* update;
      Room room;
      std::vector<int> at;
      double least_samples;
      double mean_bar;
      int seeds;
      bool point_torch = false;  // the fault: the torch a point, not a sphere
    };
    const std::vector<Case> cases = {
        {"the ball with a spot of 1/64 and a hole", &open_cache, &shipped, room_b, {300}, 1000.0, 0.005, 8},
        {"the box with a torch and a slab", &box_cache, &own_light, {.base = 0.f}, {300}, 1000.0, 0.005, 8},
        {"the box, its torch a point", &box_cache, &own_light, {.base = 0.f}, {300}, 1000.0, 0.005, 8, true},
        {"the closed ball, every wall alike", &closed_cache, &shipped, room_a, {900}, 1000.0, 0.005, 8},
        {"the closed ball lit from 1/256, 0.1 elsewhere", &closed_cache, &shipped, {.spot_cosine = SpotCosine(closed, 1.0 / 256), .bright = 256.f, .base = 0.1f}, {100, 300, 900}, 10000.0, 0.05, 24},
    };
    struct Sum {
      double light = 0.0;
      double squared = 0.0;
      double samples = 0.0;
      int seeds = 0;
      // The squared standard error of the seeds' mean.
      double Error() const { return std::max(0.0, (squared / seeds) - ((light / seeds) * (light / seeds))) / (seeds - 1); }
    };
    for (const Case& each : cases) {
      // [the shipped loop, the second, the second with other numbers][time][voxel]. Each from the same place of the jitter's 128.
      std::array<std::vector<std::map<uint64_t, Sum>>, 3> sums;
      std::array<std::vector<double>, 3> means;
      for (size_t loop = 0; loop < sums.size(); ++loop) {
        frame = static_cast<uint32_t>(128 * 1000 * (loop + 1));
        sums[loop].resize(each.at.size());
        means[loop].resize(each.at.size());
        each.cache->Start((loop == 0) ? each.update : &remix, &resolve, each.room, REMIX);
        if (each.point_torch && loop == 0) gpu.Set(each.update, "Settings", "light_size", 0.f);
        for (int seed = 0; seed < each.seeds; ++seed) {
          each.cache->Clear();
          int step = 0;
          for (size_t time = 0; time < each.at.size(); ++time) {
            for (; step < each.at[time]; ++step) each.cache->Frame(frame++);
            const Voxels voxels = each.cache->Read();
            means[loop][time] += Mean(voxels) / each.seeds;
            for (const auto& [key, voxel] : voxels) {
              Sum& sum = sums[loop][time][key];
              sum.light += voxel.light;
              sum.squared += voxel.light * voxel.light;
              sum.samples += voxel.samples;
              ++sum.seeds;
            }
          }
        }
      }
      for (size_t time = 0; time < each.at.size(); ++time) {
        for (const size_t loop : {size_t{0}, size_t{2}}) {
          size_t judged = 0;
          size_t equal = 0;
          for (const auto& [key, ours] : sums[loop][time]) {
            const auto found = sums[1][time].find(key);
            if (found == sums[1][time].end() || ours.seeds != each.seeds || found->second.seeds != each.seeds) continue;
            const Sum& theirs = found->second;
            if (std::min(ours.samples, theirs.samples) / each.seeds < each.least_samples) continue;
            ++judged;
            if (std::abs(ours.light - theirs.light) / each.seeds <= 3.0 * std::sqrt(ours.Error() + theirs.Error())) ++equal;
          }
          const double share = static_cast<double>(equal) / static_cast<double>(std::max<size_t>(judged, 1));
          const double off = (means[loop][time] / means[1][time]) - 1.0;
          const std::string text = std::format("{}, frame {}: {:.2f} % of {} voxels equal the second loop's within 3 standard errors, the mean {:.4f} against {:.4f} ({:+.2f} %)", each.name, each.at[time],
                                               100 * share, judged, means[loop][time], means[1][time], 100 * off);
          if (loop == 0) {
            const bool equal_loops = judged > 100 && share >= 0.98 && std::abs(off) <= each.mean_bar;
            Report(equal_loops != each.point_torch, (each.point_torch ? "fault caught: " : "") + text);
          } else if (!each.point_torch) {
            std::printf("     (the second loop with other numbers: %s)\n", text.c_str());
          }
        }
      }
    }
    std::printf("[%.1f s]\n", seconds());
  }

  if (parts.find('3') != std::string::npos) {
    std::vector<Triangle> triangles;
    if (triangles_file != "-") {
      std::ifstream source(triangles_file, std::ios::binary | std::ios::ate);
      triangles.resize(static_cast<size_t>(std::max<std::streamoff>(source.tellg(), 0)) / sizeof(Triangle));
      source.seekg(0);
      source.read(reinterpret_cast<char*>(triangles.data()), static_cast<std::streamsize>(triangles.size() * sizeof(Triangle)));
    } else {
      std::mt19937 random(7);
      std::uniform_real_distribution<float> wide(-120.f, 120.f);
      std::uniform_real_distribution<float> near_by(-1.f, 1.f);
      for (int index = 0; index < 10000; ++index) {
        const Vector at = {wide(random), 0.1f * wide(random), wide(random)};
        const auto corner = [&] { return Vector{at[0] + near_by(random), at[1] + near_by(random), at[2] + near_by(random)}; };
        triangles.push_back({corner(), corner(), corner()});
      }
    }
    if (triangles.size() < 1000) gpu::Fail("no triangles in " + triangles_file);
    const auto count = static_cast<uint32_t>(std::min<size_t>(triangles.size(), 10000));
    std::array<float, 4> camera = {};  // their middle
    for (uint32_t index = 0; index < count; ++index) {
      for (size_t axis = 0; axis < 3; ++axis) camera[axis] += triangles[index][0][axis] / static_cast<float>(count);
    }
    const ComPtr<ID3D12Resource> pool = gpu.Buffer(count * sizeof(Triangle));
    gpu.Write(pool.Get(), triangles.data(), count * sizeof(Triangle));
    const ComPtr<ID3D12Resource> records = gpu.Buffer(16);
    const std::array<uint32_t, 4> record = {};
    gpu.Write(records.Get(), record.data(), sizeof(record));
    std::array<std::array<float, 4>, 16> sun = {};
    sun[1] = camera;
    const ComPtr<ID3D12Resource> sun_texture = gpu.Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    gpu.WriteTexture(sun_texture.Get(), sun.data(), 16);
    gpu.Finish();
    for (const bool wrong : {false, true}) {
      std::vector<std::string> flags = {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", sharc, "-D", "SHARC", "-D", "SHARC_UPDATE=1", "-D", "SHARC_PROPAGATION_DEPTH=2"};
      if (wrong) flags.insert(flags.end(), {"-D", "WRONG_NORMAL"});
      gpu::Pass keys = gpu.Compile(own + "\\keys.hlsl", "main", flags);
      const ComPtr<ID3D12Resource> counts = gpu.Buffer(8);
      const std::array<uint32_t, 2> none = {};
      gpu.Write(counts.Get(), none.data(), sizeof(none));
      gpu.Finish();
      gpu.Bind(&keys, {{"position_pool", {.resource = pool.Get(), .elements = count * 9}},
                       {"records", {.resource = records.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT}},
                       {"sun", {.resource = sun_texture.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                       {"key_counts", {.resource = counts.Get(), .elements = 2, .stride = 4}}});
      gpu.Set(&keys, "Settings", "width", count);
      gpu.Set(&keys, "Paths", "sharc_scene_scale", 50.f);
      gpu.Dispatch(&keys, (count + 63) / 64, 1, 1);
      gpu.Finish();
      const std::vector<uint32_t> pairs = gpu.Read<uint32_t>(counts.Get(), 2);
      const double equal = static_cast<double>(pairs[1]) / std::max(pairs[0], 1u);
      const std::string text = std::format("the update's key equals the reader's at {:.3f} % of {} points ({})", 100 * equal, pairs[0], (triangles_file == "-") ? "made up" : "a battle's triangles");
      if (wrong) {
        Report(equal < 0.999, "fault \"a G-buffer's normal in one of them\" caught: " + text);
      } else {
        Report(equal >= 0.999 && pairs[0] > 5000, text);
      }
    }
  }

  if (parts.find('5') != std::string::npos) {
    // The shipped reader, `changes` made in its text (each once).
    std::ifstream path_file(helper + "\\rt_sharc_path.hlsli", std::ios::binary);
    std::string reader_text((std::istreambuf_iterator<char>(path_file)), std::istreambuf_iterator<char>());
    std::erase(reader_text, '\r');
    using Changes = std::vector<std::pair<std::string, std::string>>;
    const auto reader_of = [&](const Changes& changes, bool wide) {
      std::string text = reader_text;
      for (const auto& [from, to] : changes) {
        const size_t at = text.find(from);
        if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail("not once in rt_sharc_path.hlsli: " + from);
        text.replace(at, from.size(), to);
      }
      const std::string folder = std::format("{}\\reader_{}", scratch, variants++);
      CreateDirectoryA(folder.c_str(), nullptr);
      std::ofstream(folder + "\\rt_sharc_path.hlsli", std::ios::binary) << text;
      CopyFileA((helper + "\\rt_path.hlsli").c_str(), (folder + "\\rt_path.hlsli").c_str(), FALSE);
      CopyFileA((own + "\\reader.hlsl").c_str(), (folder + "\\reader.hlsl").c_str(), FALSE);
      return gpu.Compile(folder + "\\reader.hlsl", "main", {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", wide ? sharc_wide : sharc, "-I", own, "-D", "SHARC", "-D", "SHARC_QUERY=1"});
    };
    const Scene far_scene = BuildScene(&gpu, [&] {
      std::vector<Triangle> triangles = closed.triangles;
      for (Triangle& triangle : triangles) {
        for (Vector& corner : triangle) corner = {corner[0] * 12.f, corner[1] * 12.f, corner[2] * 12.f};
      }
      return triangles;
    }());
    Cache far_cache(&gpu, &far_scene, false);
    constexpr uint32_t READ_WIDTH = 1920;
    constexpr uint32_t READ_HEIGHT = 1080;
    constexpr uint32_t PIXELS = READ_WIDTH * READ_HEIGHT;
    const ComPtr<ID3D12Resource> sums = gpu.Buffer(uint64_t{PIXELS} * 16);
    const ComPtr<ID3D12Resource> rays = gpu.Buffer(uint64_t{PIXELS} * 16);
    const ComPtr<ID3D12Resource> nothing = gpu.Buffer(uint64_t{PIXELS} * 16);
    struct Read {
      uint32_t bounces = 0;
      float first_colour = 1.f;
      float sky = 2.f;
      bool ambient = true;  // the first ray's sky is the path's
      Numbers numbers = REMIX;
      float cone = 0.f;
      bool lobes = false;
      int frames = 32;
      Room room = {};
    };
    // The mean light the reader brings to the wall over `read.frames`, `cache`'s voxels as they are.
    const auto read_light = [&](Cache* cache, gpu::Pass* reader, const Read& read) {
      cache->Start(reader, reader, read.room, read.numbers);
      const std::array<std::array<float, 4>, 5> kept = {{{read.sky, read.sky, read.sky, 1.f}, {0.f, 0.f, 0.f, 1.f}, {}, {0.5f, 0.5f, 0.5f, 1.f}, {}}};
      const ComPtr<ID3D12Resource> kept_light = gpu.Buffer(sizeof(kept));
      gpu.Write(kept_light.Get(), kept.data(), sizeof(kept));
      cache->BindMore(reader, {{"light_kept", {.resource = kept_light.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT, .elements = 5}},
                               {"reader_sums", {.resource = sums.Get(), .elements = PIXELS, .stride = 16}},
                               {"reader_rays", {.resource = rays.Get(), .elements = PIXELS, .stride = 16}}});
      gpu.Set(reader, "Paths", "bounce_width", READ_WIDTH);
      gpu.Set(reader, "Paths", "bounce_height", READ_HEIGHT);
      gpu.Set(reader, "Paths", "path_bounces", read.bounces);
      gpu.Set(reader, "Paths", "path_flags", read.ambient ? PATH_AMBIENT : 0u);
      gpu.Set(reader, "Paths", "bounce_range", 50.f);
      gpu.Set(reader, "Paths", "sharc_cone_voxels", read.cone);
      gpu.Set(reader, "Reader", "reader_colour", read.first_colour);
      gpu.Set(reader, "Reader", "reader_lobes", read.lobes ? 1u : 0u);
      gpu.list->CopyBufferRegion(sums.Get(), 0, nothing.Get(), 0, uint64_t{PIXELS} * 16);
      gpu.Execute();
      for (int step = 0; step < read.frames; ++step) {
        gpu.Set(reader, "Settings", "frame", frame++);
        gpu.Dispatch(reader, READ_WIDTH / 8, READ_HEIGHT / 8, 1);
        gpu.Execute();
      }
      double light = 0.0;
      double paths = 0.0;
      for (const std::array<float, 4>& pixel : gpu.Read<std::array<float, 4>>(sums.Get(), PIXELS)) {
        light += pixel[0];
        paths += pixel[3];
      }
      return light / std::max(paths, 1.0);
    };
    // Light 1 at every hit, a voxel's later light 1 at a share g of them, walls of 0.5, the ball's hole with a sky of 2.
    constexpr double G = 0.6;
    const auto known_light = [&](uint32_t bounces, bool ambient) {
      double light = 0.0;
      double alive = 1.0;
      for (uint32_t vertex = 0; vertex <= bounces + 1; ++vertex) {
        const double met = (vertex <= bounces) ? 1.0 + G : 2.0 * G;
        light += alive * (((vertex == 0 && !ambient) ? 0.0 : s * 2.0) + ((1.0 - s) * met));
        alive *= (1.0 - s) * (1.0 - G) * 0.5;
      }
      return light;
    };
    const std::string own_call = "UnseenLight(LeavingOrigin(position, normal, surface_point.error_scale), LeavingOrigin(position, -normal, surface_point.error_scale), normal, colour,\n                              transmittance, uint4(seed, frame, DIM_PATH_LIGHTS + path * 32u + vertex * 2u))";
    const std::string cache_call = "CacheRead(position, normal, ray_length, cone, SharcDemodulation(colour), light_there)";
    const std::string lookup = "  return SharcGetCachedRadiance(Sharc(), MakeSharcHit(position, normal, 0.f, demodulation), light_there, false);\n";
    const std::string take = "    if (known) radiance += throughput * light_there;\n";
    const std::string sky_call = "if (EscapedSky(throughput, vertex, origin, direction, range, sky_calibration, leaving_normal, KeptShade(), sky)) radiance += sky;";
    const std::string whole = "    if (known && (sharc_flags & SHARC_WHOLE_LIGHT) != 0u) break;\n";
    const std::string later_rays = "ray.TMax = (vertex == 0u) ? range : SHARC_RAY_LENGTH;";
    const Changes coin = {{own_call, "1.f"}, {cache_call, std::format("(light_there = 1.f, Random(uint4(seed, frame, 4050u + vertex)) < {}f)", G)}};
    const auto also = [](Changes changes, const Changes& more) {
      changes.insert(changes.end(), more.begin(), more.end());
      return changes;
    };
    gpu::Pass coin_reader = reader_of(coin, false);
    const auto judge = [&](Cache* cache, gpu::Pass* reader, const Read& read, double known, double bar, const std::string& fault, const std::string& what) {
      const double value = read_light(cache, reader, read);
      // `known` 0: nothing may arrive.
      const double off = (known == 0.0) ? value : (value / known) - 1.0;
      const std::string text = std::format("{}: {:.4f}, known {:.4f} ({:+.2f} %)", what, value, known, 100 * off);
      Report((std::abs(off) <= bar) == fault.empty(), fault.empty() ? "the reader, " + text : "fault \"" + fault + "\" caught: " + text);
    };
    for (uint32_t bounces = 0; bounces < 3; ++bounces) {
      for (const float first_colour : {1.f, 0.35f, 0.1f}) {
        judge(&open_cache, &coin_reader, {.bounces = bounces, .first_colour = first_colour}, known_light(bounces, true), 0.005, "", std::format("{} bounces, first colour {}", bounces, first_colour));
      }
    }
    judge(&open_cache, &coin_reader, {.ambient = false}, known_light(0, false), 0.005, "", "the first ray's sky the game's");
    const auto coin_fault = [&](const std::string& name, const Changes& changes, const Read& read) {
      gpu::Pass reader = reader_of(also(coin, changes), false);
      judge(&open_cache, &reader, read, known_light(read.bounces, read.ambient), 0.005, name, std::format("{} bounces, first colour {}", read.bounces, read.first_colour));
    };
    coin_fault("the extra hit not lit", {{"if (vertex > PATH_BOUNCES && !known) break;", "if (vertex > PATH_BOUNCES) break;"}}, {});
    for (uint32_t bounces = 0; bounces < 3; ++bounces) coin_fault("a cached hit not lit fresh", {{whole, "    if (known) break;\n"}}, {.bounces = bounces});
    const std::string boost = "(roulette_ended ? 1.f : roulette_boost)";
    coin_fault("the boost on the cached light", {{take, "    if (known) radiance += throughput * " + boost + " * light_there;\n"}}, {.first_colour = 0.1f});
    coin_fault("the boost on the sky", {{"radiance += sky;", "radiance += sky * " + boost + ";"}}, {.first_colour = 0.1f});
    coin_fault("the first ray's sky counted beside the game's", {{sky_call, "radiance += throughput * KeptShade();"}}, {.ambient = false});
    {
      const Changes dark = {{own_call, "0.f"}, {cache_call, "false"}};
      gpu::Pass far_reader = reader_of(dark, false);
      judge(&far_cache, &far_reader, {.bounces = 1, .frames = 4}, 0.0, 0.0, "", "a closed ball of 60 m, no light in it, a sky of 2 around it");
      gpu::Pass short_rays = reader_of(also(dark, {{later_rays, "ray.TMax = (vertex == 0u) ? range : bounce_range;"}}), false);
      judge(&far_cache, &short_rays, {.bounces = 1, .frames = 4}, 0.0, 0.0, "the later rays end at 50 m", "that ball");
    }

    // The update's own cache read by the shipped gate and lookup: own light 1, walls of 0.5: 1 + the voxels' later light arrives.
    gpu::Pass wide_resolve = gpu.Compile(helper + "\\rt_sharc_resolve.hlsl", "main", {"-T", "cs_6_6", "-I", rtxdi, "-I", sharc_wide, "-D", "SHARC"});
    gpu::Pass wide_update = update_of({}, REMIX.depth, true, true);
    Cache wide_closed(&gpu, &closed_scene, false, true);
    wide_closed.Start(&wide_update, &wide_resolve, room_a, REMIX);
    settle(&wide_closed, REMIX.settle);
    const double later = Mean(wide_closed.Read());
    const Changes lit = {{own_call, "1.f"}};
    gpu::Pass real_reader = reader_of(lit, true);
    for (const float cone : {3.5f, 0.f}) {
      judge(&wide_closed, &real_reader, {.bounces = 2, .sky = 0.f, .cone = cone, .frames = 8}, 1.0 + later, 0.005, "", std::format("the update's own voxels ({:.4f}), gate {}", later, (cone > 0.f) ? "RTXPT's" : "Remix's"));
    }
    const auto real_fault = [&](const std::string& name, const std::string& changed) {
      gpu::Pass reader = reader_of(also(lit, {{lookup, changed}}), true);
      judge(&wide_closed, &reader, {.bounces = 2, .sky = 0.f, .cone = 3.5f, .frames = 8}, 1.0 + later, 0.005, name, "those voxels");
    };
    real_fault("a glow of 1 in the reader's hit", "  return SharcGetCachedRadiance(Sharc(), MakeSharcHit(position, normal, 1.f, demodulation), light_there, false);\n");
    real_fault("the reader's normal the other way", "  return SharcGetCachedRadiance(Sharc(), MakeSharcHit(position, -normal, 0.f, demodulation), light_there, false);\n");
    // Two colours in every voxel, their factor out of it and put back: 1 / (1 - 0.45) arrives.
    Numbers demodulated = REMIX;
    demodulated.flags |= SHARC_DEMODULATED;
    demodulated.too_bright = 0.f;
    const Room two = {.colour = 0.8f, .colour_2 = 0.1f};
    wide_closed.Start(&wide_update, &wide_resolve, two, demodulated);
    settle(&wide_closed, REMIX.settle);
    const Changes coloured = also(lit, {{"struct PathCone {", "#include \"room.hlsli\"\nstruct PathCone {"}, {"HitColour(position, normal)", "RoomColour(position)"}});
    for (const bool without : {false, true}) {
      gpu::Pass reader = reader_of(without ? also(coloured, {{"SharcDemodulation(colour), light_there)", "1.f, light_there)"}}) : coloured, true);
      judge(&wide_closed, &reader, {.bounces = 2, .sky = 0.f, .numbers = demodulated, .cone = 3.5f, .frames = 8, .room = two}, 1.0 / 0.55, 0.02, without ? "the reader's colour factor left out" : "", "two colours in each voxel");
    }

    // Both gates, ray by ray: light 1 is an answer at the first hit. The expected answers in double.
    const auto expected = [](double length, double density, double roughness, double depth, bool by_cone, double voxel) {
      const double pixel = std::atan(2.0 * LENS_Y / HEIGHT);
      const double angle = std::min(pixel + (0.6 * std::acos(std::max(-1.0, 1.0 - (1.0 / (2.0 * std::numbers::pi * density))))), 2.0 * std::numbers::pi);
      const double alpha = std::pow(std::min(roughness, 0.99), 2);
      const double reach = by_cone ? ((depth * pixel) + (angle * length)) / 3.5 : length * std::sqrt(0.5 * alpha * alpha / (1.0 - (alpha * alpha)));
      return std::min(length / std::numbers::sqrt3, reach) / voxel;  // over 1: it may read
    };
    const Changes answers = {{own_call, "0.f"}, {lookup, "  light_there = 1.f;\n  return true;\n"}};
    const std::string before = "  return ScatteredCone(cone, density, roughness);\n";
    for (const bool late : {false, true}) {
      gpu::Pass reader = reader_of(late ? also(answers, {{before, "  return cone;\n"}}) : answers, false);
      for (const bool by_cone : {true, false}) {
        for (const bool lobes : {false, true}) {
          read_light(&closed_cache, &reader, {.sky = 0.f, .cone = by_cone ? 3.5f : 0.f, .lobes = lobes, .frames = 1});
          size_t checked = 0;
          size_t passed = 0;
          size_t wrong = 0;
          for (const std::array<float, 4>& ray : gpu.Read<std::array<float, 4>>(rays.Get(), PIXELS)) {
            if (ray[1] <= 0.f || ray[1] > 100.f) continue;
            const double margin = expected(ray[1], ray[2], ray[3], RADIUS, by_cone, 4.0 / SCALE);
            if (std::abs(margin - 1.0) < 0.002) continue;
            ++checked;
            passed += (margin > 1.0) ? 1 : 0;
            wrong += ((ray[0] == 1.f) != (margin > 1.0)) ? 1 : 0;
          }
          const std::string text = std::format("{} gate, {} starts: {} of {} rays answered other than expected, {:.1f} % may read", by_cone ? "RTXPT's" : "Remix's", lobes ? "lobes'" : "matte", wrong, checked,
                                               100.0 * static_cast<double>(passed) / static_cast<double>(std::max<size_t>(checked, 1)));
          Report((wrong == 0 && checked > 1000 && passed > 0 && passed < checked) != late, late ? "fault \"the scatter's angle not there before the ray\" caught: " + text : text);
        }
      }
    }
    // The share of matte rays the cone gate lets through, by the ray's length in voxels.
    for (const auto& [length, share] : {std::pair{1.8, 0.0}, {3.0, 0.13}, {4.0, 0.32}, {5.0, 0.68}, {6.0, 1.0}}) {
      int passed = 0;
      for (int draw = 0; draw < 10000; ++draw) passed += (expected(length, std::sqrt((draw + 0.5) / 10000) / std::numbers::pi, 1.0, 0.0, true, 1.0) > 1.0) ? 1 : 0;
      Report(std::abs((passed / 10000.0) - share) <= 0.015, std::format("matte rays of {} voxels: {:.1f} % read, known {:.0f} %", length, passed / 100.0, 100 * share));
    }
    std::printf("[%.1f s]\n", seconds());
  }

  if (parts.find('4') != std::string::npos) {
    for (const bool still : {false, true}) {
      std::array<int, 16> starts = {};
      bool inside = true;
      for (uint32_t each = 0; each < 128; ++each) {
        const SharcGrid grid = SharcGridOf(each, {WIDTH, HEIGHT}, 4);
        const std::array<float, 2> place = {(still ? 0.f : grid.jitter[0]) * 4.f, (still ? 0.f : grid.jitter[1]) * 4.f};
        inside = inside && place[0] < 4.f && place[1] < 4.f && grid.blocks[0] == 960 && grid.blocks[1] == 540;
        ++starts[(static_cast<size_t>(place[1]) * 4) + static_cast<size_t>(place[0])];
      }
      const auto [least, most] = std::ranges::minmax(starts);
      const std::string text = std::format("each of a block's 16 pixels starts a path {} to {} times in 128 frames", least, most);
      if (still) {
        Report(least < 3 || most > 15, "fault \"no jitter\" caught: " + text);
      } else {
        Report(inside && least >= 3 && most <= 15, text);
      }
    }
  }
  std::printf("%d failure(s), %.1f s\n", failures, seconds());
  return (failures == 0) ? 0 : 1;
}
