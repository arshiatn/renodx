/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Real hair strands from a game's hair mesh (rt_hair_strands.h; R-2955, R-2953), on made-up meshes and textures, on the graphics card.
// T1 the painted strands' direction against the field they were painted along. T2 walks over a tube in four texture patches against the
// exact line. T3 the card's walk against a processor port of its rule. T4 the strips against NVIDIA's own library. T5 the round normal
// against hers, the place, the radius, the way on. T6 how much stays bare. T7 fewer strands are the first of more. T8 the number and
// the width. T9 odd meshes. T10 the outside of a hair drawn front and back. Every planted fault must be caught; D3D12's debug layer says nothing.
// The bars were written before the first run.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_hair_strands.hpp"
#include "../tw_rt_neeat/gpu.hpp"
#include "hair_faults.hpp"  // run.ps1's
#ifdef RTXCR_GEOMETRY
#include <CurveTessellation.h>
#endif

namespace {

using namespace twattila::dlaa_helper;
using gpu::ComPtr;
using Vector = std::array<double, 3>;
using Resource = ComPtr<ID3D12Resource>;
constexpr double PI = std::numbers::pi;

int failures = 0;
int skipped = 0;

void Report(bool right, const std::string& what) {
  std::printf("%s %s\n", right ? "ok  " : "FAIL", what.c_str());
  failures += right ? 0 : 1;
}

Vector operator+(const Vector& a, const Vector& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vector operator-(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vector operator*(const Vector& a, double b) { return {a[0] * b, a[1] * b, a[2] * b}; }
double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Vector Cross(const Vector& a, const Vector& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
double Length(const Vector& a) { return std::sqrt(Dot(a, a)); }
Vector Unit(const Vector& a) { return a * (1. / std::max(Length(a), 1e-300)); }
Vector Wide(const float* a) { return {a[0], a[1], a[2]}; }
std::array<float, 3> Narrow(const Vector& a) { return {static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])}; }

// The value that `share` of them are at most.
double Quantile(std::vector<double> values, double share) {
  if (values.empty()) return std::numeric_limits<double>::infinity();
  const auto at = values.begin() + static_cast<std::ptrdiff_t>(share * static_cast<double>(values.size() - 1));
  std::ranges::nth_element(values, at);
  return *at;
}

struct Image {  // R8G8B8A8, repeated
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<std::array<uint8_t, 4>> texels;
};

struct Field {  // what the direction shader writes: cosine and sine of the doubled angle x sureness, of 32,767
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<std::array<int16_t, 2>> texels;
};

Image White(uint32_t size) { return {size, size, std::vector<std::array<uint8_t, 4>>(size_t{size} * size, {255, 255, 255, 255})}; }

std::array<int16_t, 2> Stored(double angle) {
  return {static_cast<int16_t>(std::lround(std::cos(2. * angle) * 32767.)), static_cast<int16_t>(std::lround(std::sin(2. * angle) * 32767.))};
}

struct Walk {
  Resource places;
  std::vector<std::array<uint32_t, 2>> stored;
  std::vector<HairBlock> blocks;
};

struct Strips {
  Resource corners;
  Resource pieces;
  std::vector<std::array<float, 3>> read;  // HAIR_PIECE_CORNERS a piece
  std::vector<uint32_t> numbers;           // strand x 16 + piece
};

// The shaders of one folder: the helper's, or a copy with a planted fault.
class Maker {
 public:
  Maker(gpu::Device* gpu, const std::string& folder) : gpu_(gpu) {
    direction_ = gpu_->Compile(folder + "\\rt_hair_direction.cs_6_5.hlsl", "main", {});
    walk_ = gpu_->Compile(folder + "\\rt_hair_walk.cs_6_5.hlsl", "main", {});
    points_ = gpu_->Compile(folder + "\\rt_hair_points.cs_6_5.hlsl", "main", {});
    triangles_ = gpu_->Compile(folder + "\\rt_hair_triangles.cs_6_5.hlsl", "main", {});
  }

  // Around each pass's dispatches: for the times.
  std::function<void(const char* pass, bool before)> stamp = [](const char*, bool) {};

  Resource Texture(const auto& image, DXGI_FORMAT format) {
    const Resource texture = gpu_->Texture(image.width, image.height, format);
    gpu_->WriteTexture(texture.Get(), image.texels.data(), sizeof(image.texels[0]));
    gpu_->Finish();
    return texture;
  }

  template <typename Element>
  Resource Buffer(std::span<const Element> elements) {
    return gpu_->Upload(elements.data(), elements.size_bytes());
  }

  Field Direction(const Image& image, float cut_off = 0.5f) {
    const Resource painting = Texture(image, DXGI_FORMAT_R8G8B8A8_UNORM);
    const std::array<Resource, 3> made = {gpu_->Texture(image.width, image.height, DXGI_FORMAT_R32G32B32A32_FLOAT), gpu_->Texture(image.width, image.height, DXGI_FORMAT_R32G32B32A32_FLOAT), gpu_->Texture(image.width, image.height, DXGI_FORMAT_R16G16_SNORM)};
    gpu_->Bind(&direction_, {{"painting", {.resource = painting.Get(), .format = DXGI_FORMAT_R8G8B8A8_UNORM}},
                             {"picture", {.resource = made[0].Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                             {"answers", {.resource = made[1].Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                             {"field", {.resource = made[2].Get(), .format = DXGI_FORMAT_R16G16_SNORM}}});
    gpu_->Set(&direction_, "Dispatch", "cut_off", cut_off);
    stamp("direction", true);
    for (uint32_t number = 0; number < HAIR_DIRECTION_STEPS; ++number) {
      gpu_->Set(&direction_, "Dispatch", "number", number);
      gpu_->Dispatch(&direction_, (image.width + 7) / 8, (image.height + 7) / 8, 1);
    }
    stamp("direction", false);
    gpu_->Finish();
    return {image.width, image.height, gpu_->ReadTexture<std::array<int16_t, 2>>(made[2].Get())};
  }

  Walk Walks(const auto& mesh, std::span<const HairCorner> corners, const Image& image, const Field& field, float length, float cut_off = 0.5f) {
    const Resource painting = Texture(image, DXGI_FORMAT_R8G8B8A8_UNORM);
    const Resource directions = Texture(field, DXGI_FORMAT_R16G16_SNORM);
    const Resource triangles = Buffer(std::span<const HairTriangle>(mesh.triangles));
    const Resource own_corners = Buffer(corners);
    constexpr uint32_t PLACES = HAIR_STRANDS * HAIR_POINTS;
    constexpr uint32_t BLOCKS = HAIR_STRANDS / HAIR_BLOCK;
    Walk walk = {.places = gpu_->Buffer(uint64_t{PLACES} * 8)};
    const Resource blocks = gpu_->Buffer(BLOCKS * sizeof(HairBlock));
    gpu_->Bind(&walk_, {{"triangles", {.resource = triangles.Get(), .elements = static_cast<UINT>(mesh.triangles.size()), .stride = sizeof(HairTriangle)}},
                        {"corners", {.resource = own_corners.Get(), .elements = static_cast<UINT>(corners.size()), .stride = sizeof(HairCorner)}},
                        {"painting", {.resource = painting.Get(), .format = DXGI_FORMAT_R8G8B8A8_UNORM}},
                        {"field", {.resource = directions.Get(), .format = DXGI_FORMAT_R16G16_SNORM}},
                        {"walk", {.resource = walk.places.Get(), .elements = PLACES, .stride = 8}},
                        {"blocks", {.resource = blocks.Get(), .elements = BLOCKS, .stride = sizeof(HairBlock)}}});
    gpu_->Set(&walk_, "Dispatch", "strand_length", length);
    gpu_->Set(&walk_, "Dispatch", "cut_off", cut_off);
    stamp("walk", true);
    gpu_->Dispatch(&walk_, HAIR_STRANDS / 64, 1, 1);
    stamp("walk", false);
    gpu_->Finish();
    walk.stored = gpu_->Read<std::array<uint32_t, 2>>(walk.places.Get(), PLACES);
    walk.blocks = gpu_->Read<HairBlock>(blocks.Get(), BLOCKS);
    return walk;
  }

  // Into `points` from strand `first_strand` on.
  void Points(ID3D12Resource* walk, std::span<const HairCorner> corners, uint32_t strands, float width, float height, ID3D12Resource* points, uint32_t first_strand = 0, uint32_t first_corner = 0) {
    const Resource own_corners = Buffer(corners);
    const UINT places = std::max((first_strand + strands) * HAIR_POINTS, 1u);  // a view of nothing is none
    gpu_->Bind(&points_, {{"walk", {.resource = walk, .elements = places, .stride = 8}},
                          {"corners", {.resource = own_corners.Get(), .elements = static_cast<UINT>(corners.size()), .stride = sizeof(HairCorner)}},
                          {"points", {.resource = points, .elements = places, .stride = 16}}});
    gpu_->Set(&points_, "Dispatch", "strands", strands);
    gpu_->Set(&points_, "Dispatch", "first_strand", first_strand);
    gpu_->Set(&points_, "Dispatch", "first_corner", first_corner);
    gpu_->Set(&points_, "Dispatch", "width", width);
    gpu_->Set(&points_, "Dispatch", "height", height);
    stamp("points", true);
    gpu_->Dispatch(&points_, (strands + 63) / 64, 1, 1);
    stamp("points", false);
    gpu_->Finish();
  }

  Strips Triangles(ID3D12Resource* points, uint32_t strands, const std::vector<uint32_t>& left_out, bool read = true) {
    const UINT room = std::max(strands * HAIR_PIECES, 1u);
    Strips strips = {.corners = gpu_->Buffer(uint64_t{room} * HAIR_PIECE_CORNERS * 12), .pieces = gpu_->Buffer(uint64_t{room} * 4)};
    const Resource written = gpu_->Buffer(4);
    const Resource out = Buffer(std::span<const uint32_t>(left_out));
    gpu_->Bind(&triangles_, {{"points", {.resource = points, .elements = std::max(strands * HAIR_POINTS, 1u), .stride = 16}},
                             {"left_out", {.resource = out.Get(), .elements = static_cast<UINT>(left_out.size()), .stride = 4}},
                             {"strips", {.resource = strips.corners.Get(), .elements = room * HAIR_PIECE_CORNERS * 3}},
                             {"pieces", {.resource = strips.pieces.Get(), .elements = room, .stride = 4}},
                             {"written", {.resource = written.Get(), .elements = 1}}});
    gpu_->Set(&triangles_, "Dispatch", "strands", strands);
    stamp("triangles", true);
    gpu_->Dispatch(&triangles_, (strands + 63) / 64, 1, 1);
    stamp("triangles", false);
    gpu_->Finish();
    const uint32_t count = std::min(gpu_->Read<uint32_t>(written.Get(), 1)[0], room);
    if (count != 0) strips.numbers = gpu_->Read<uint32_t>(strips.pieces.Get(), count);
    if (count != 0 && read) strips.read = gpu_->Read<std::array<float, 3>>(strips.corners.Get(), size_t{count} * HAIR_PIECE_CORNERS);
    return strips;
  }

 private:
  gpu::Device* gpu_;
  gpu::Pass direction_;
  gpu::Pass walk_;
  gpu::Pass points_;
  gpu::Pass triangles_;
};

Resource StructureBuffer(gpu::Device* gpu, uint64_t size) {
  const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = size, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
  Resource buffer;
  if (FAILED(gpu->device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&buffer)))) gpu::Fail("ray structure");
  return buffer;
}

// The strips as a ray scene of one instance, as brief 2a builds it: opaque triangles, fast to trace, packed.
struct RayScene {
  Resource strands;
  Resource top;
  std::array<uint64_t, 3> bytes = {};  // scratch, the strands' structure before and after packing
  RayScene(gpu::Device* gpu, const Strips& strips, const std::function<void(const char*, bool)>& stamp) {
    const D3D12_RESOURCE_BARRIER done = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    const auto build = [&](D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs, Resource* scratch, ID3D12Resource* packed_size) {
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
      gpu->device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
      *scratch = gpu->Buffer(info.ScratchDataSizeInBytes);
      if (packed_size != nullptr) bytes = {info.ScratchDataSizeInBytes, info.ResultDataMaxSizeInBytes, 0};
      Resource made = StructureBuffer(gpu, info.ResultDataMaxSizeInBytes);
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {.DestAccelerationStructureData = made->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = (*scratch)->GetGPUVirtualAddress()};
      const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC size = {.DestBuffer = (packed_size != nullptr) ? packed_size->GetGPUVirtualAddress() : 0, .InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE};
      gpu->list->BuildRaytracingAccelerationStructure(&desc, (packed_size != nullptr) ? 1 : 0, (packed_size != nullptr) ? &size : nullptr);
      gpu->list->ResourceBarrier(1, &done);
      return made;
    };
    const auto corners = static_cast<UINT>(strips.numbers.size()) * HAIR_PIECE_CORNERS;
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE, .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = corners, .VertexBuffer = {strips.corners->GetGPUVirtualAddress(), 12}}};
    Resource scratch;
    const Resource packed_size = gpu->Buffer(8);
    // The size's buffer is written as an unordered access view.
    const D3D12_RESOURCE_BARRIER written = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {.pResource = packed_size.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = D3D12_RESOURCE_STATE_COMMON, .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
    gpu->list->ResourceBarrier(1, &written);
    stamp("build", true);
    const Resource loose = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE | D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry}, &scratch, packed_size.Get());
    stamp("build", false);
    gpu->Finish();
    bytes[2] = gpu->Read<uint64_t>(packed_size.Get(), 1)[0];
    strands = StructureBuffer(gpu, bytes[2]);
    stamp("packing", true);
    gpu->list->CopyRaytracingAccelerationStructure(strands->GetGPUVirtualAddress(), loose->GetGPUVirtualAddress(), D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT);
    gpu->list->ResourceBarrier(1, &done);
    stamp("packing", false);
    const D3D12_RAYTRACING_INSTANCE_DESC instance = {.Transform = {{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}, .InstanceMask = 0xFF, .AccelerationStructure = strands->GetGPUVirtualAddress()};
    const Resource instances = gpu->Upload(&instance, sizeof(instance));
    Resource top_scratch;
    top = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = instances->GetGPUVirtualAddress()}, &top_scratch, nullptr);
    gpu->Finish();
  }
};

struct Tools {
  gpu::Device* gpu;
  std::string helper;   // the shaders' folder
  std::string test;     // hair_tests.hlsl's
  std::string library;  // NVIDIA's
  std::string scratch;
  Maker* good;

  // A copy of the shaders with one text of `file` changed.
  std::string Fault(const std::string& name, const std::string& file, const std::vector<std::pair<std::string, std::string>>& changes) const {
    const std::string folder = scratch + "\\" + name;
    std::filesystem::create_directories(folder);
    for (const auto& entry : std::filesystem::directory_iterator(helper)) {
      const std::string own = entry.path().filename().string();
      if (!own.starts_with("rt_hair_") && own != "rt_crossed_strips.hlsli") continue;
      std::ifstream source(entry.path(), std::ios::binary);
      std::string text{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
      std::erase(text, '\r');
      if (own == file) {
        for (const auto& [from, to] : changes) {
          const size_t at = text.find(from);
          if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail(std::format("fault {}: its text is not there once: {}", name, from));
          text.replace(at, from.size(), to);
        }
      }
      std::ofstream(folder + "\\" + own, std::ios::binary) << text;
    }
    return folder;
  }
};

// T1.
double PaintedAngle(double x, double y, double size) { return (1.2 * std::sin(2.1 * x / size * 3.)) + (0.9 * std::cos(1.7 * y / size * 3.)) + 0.4; }

// Thousands of strokes along PaintedAngle, each of its own grey, a little out of focus.
Image PaintedHair(uint32_t size) {
  std::mt19937 random(3);
  const auto share = [&] { return static_cast<double>(random()) / 4294967296.; };
  std::vector<double> grey(size_t{size} * size, 0.25);
  for (uint32_t stroke = 0; stroke < size * 5; ++stroke) {
    double x = share() * size;
    double y = share() * size;
    const double tone = 0.35 + (0.65 * share());
    for (uint32_t step = 0; step < static_cast<uint32_t>(size * 0.12); ++step) {
      const double angle = PaintedAngle(x, y, size);
      x += std::cos(angle);
      y += std::sin(angle);
      if (x < 0. || y < 0. || x >= size || y >= size) break;
      grey[(static_cast<size_t>(y) * size) + static_cast<size_t>(x)] = tone;
    }
  }
  for (const size_t step : {size_t{1}, size_t{size}}) {
    const std::vector<double> sharp = grey;
    for (size_t at = 0; at < grey.size(); ++at) {
      const size_t place = (step == 1) ? at % size : at / size;
      double sum = 0.;
      double weights = 0.;
      for (int offset = -2; offset <= 2; ++offset) {
        const auto there = static_cast<size_t>(std::clamp<int64_t>(static_cast<int64_t>(place) + offset, 0, size - 1));
        const double weight = std::exp(-0.5 * offset * offset / 0.36);
        sum += weight * sharp[at + (there * step) - (place * step)];
        weights += weight;
      }
      grey[at] = sum / weights;
    }
  }
  Image image = White(size);
  for (size_t at = 0; at < grey.size(); ++at) {
    const auto tone = static_cast<uint8_t>(std::clamp(grey[at], 0., 1.) * 255.);
    image.texels[at] = {tone, tone, tone, 255};
  }
  return image;
}

void PartDirection(const Tools& tools) {
  // `reduced`: how many texels of the painting one of the field's holds, each way.
  const auto judge = [](const Field& field, uint32_t size, const std::string& name, bool fault) {
    const uint32_t reduced = size / field.width;
    std::vector<double> off;
    for (uint32_t y = 12 / reduced; y < field.height - (12 / reduced); ++y) {
      for (uint32_t x = 12 / reduced; x < field.width - (12 / reduced); ++x) {
        const auto& [cosine, sine] = field.texels[(size_t{y} * field.width) + x];
        const double apart = (0.5 * std::atan2(sine, cosine)) - PaintedAngle((x + 0.5) * reduced, (y + 0.5) * reduced, size);
        off.push_back(std::abs(std::remainder(apart, PI)) * 180. / PI);
      }
    }
    const double middle = Quantile(off, 0.5);
    const double most = Quantile(off, 0.9);
    const bool right = middle <= 5. && most <= 15.;
    Report(right != fault, std::format("T1 {}{}: {} texels, middle error {:.1f} degrees, 90 % under {:.1f}", fault ? "fault " : "", name, size, middle, most));
  };
  for (const uint32_t size : {256u, 512u}) judge(tools.good->Direction(PaintedHair(size)), size, "painted strands", false);
  const Image painted = PaintedHair(256);
  Maker across(tools.gpu, tools.Fault("not_turned", "rt_hair_direction.cs_6_5.hlsl", {{"value = float3(cos(turned), sin(turned), 1.f) * beat;", "value = float3(-cos(turned), -sin(turned), 1.f) * beat;"}}));
  judge(across.Direction(painted), 256, "not turned by 90 degrees", true);
  // On the smallest texture that serves: a larger one's level 2 still holds most of the strokes (512 texels: 3.2 and 8.6 degrees).
  Image reduced = White(64);
  for (uint32_t at = 0; at < reduced.texels.size(); ++at) {
    uint32_t sum = 0;
    for (uint32_t part = 0; part < 16; ++part) sum += painted.texels[(((at / 64 * 4) + (part / 4)) * size_t{256}) + (at % 64 * 4) + (part % 4)][0];
    reduced.texels[at] = {static_cast<uint8_t>(sum / 16), static_cast<uint8_t>(sum / 16), static_cast<uint8_t>(sum / 16), 255};
  }
  judge(tools.good->Direction(reduced), 256, "the texture's level 2", true);
}

Vector PlaceOf(const std::array<uint32_t, 2>& stored, std::span<const HairCorner> corners) {
  const HairCorner* const own = &corners[(stored[0] & 0xFFFF) * size_t{3}];
  const double b = (stored[0] >> 16) / 65535.;
  const double c = (stored[1] & 0xFFFF) / 65535.;
  return (Wide(own[0].place.data()) * (1. - b - c)) + (Wide(own[1].place.data()) * b) + (Wide(own[2].place.data()) * c);
}

double WalkedShare(const Walk& walk, size_t strand) { return (walk.stored[(strand * HAIR_POINTS) + 1][1] >> 16) / 65535.; }

// T2: a tube, 5 cm of radius and 30 cm high, whose texture lies in four patches.
struct Tube {
  std::vector<HairCorner> corners;
  Field field;
};
constexpr double TUBE_RADIUS = 0.05;
constexpr double TUBE_HEIGHT = 0.30;
constexpr uint32_t TUBE_TEXELS = 512;
enum class Patches { PLAIN, MIRRORED, TURNED };

Tube MakeTube(Patches patches, const std::function<double(double height)>& slope) {
  const auto texture_place = [&](uint32_t patch, double around, double up) -> std::array<double, 2> {
    const double u = 0.5 * (patch & 1);
    const double v = 0.5 * (patch >> 1);
    if (patches == Patches::TURNED && (patch & 1) != 0) return {0.02 + (0.30 * up) + 0.5, 0.02 + (0.20 * (1. - around)) + v};
    const bool mirrored = patches == Patches::MIRRORED && (patch & 1) == 0;
    return {0.02 + (0.46 * (mirrored ? 1. - around : around)) + u, 0.02 + (0.46 * up) + v};
  };
  Tube tube = {.field = {TUBE_TEXELS, TUBE_TEXELS, std::vector<std::array<int16_t, 2>>(size_t{TUBE_TEXELS} * TUBE_TEXELS)}};
  std::mt19937 random(3);
  constexpr uint32_t AROUND = 6;  // squares of a patch
  constexpr uint32_t UP = 20;
  for (uint32_t patch = 0; patch < 4; ++patch) {
    const auto corner_at = [&](uint32_t x, uint32_t y) {
      const double around = static_cast<double>(x) / AROUND;
      const double up = static_cast<double>(y) / UP;
      const double angle = std::fmod(patch + around, 4.) * PI / 2.;
      const std::array<double, 2> own = texture_place(patch, around, up);
      return HairCorner{.place = Narrow({TUBE_RADIUS * std::cos(angle), TUBE_HEIGHT * up, TUBE_RADIUS * std::sin(angle)}), .texture_place = {static_cast<float>(own[0]), static_cast<float>(own[1])}, .normal = Narrow({std::cos(angle), 0., std::sin(angle)})};
    };
    for (uint32_t square = 0; square < AROUND * UP; ++square) {
      const uint32_t x = square % AROUND;
      const uint32_t y = square / AROUND;
      for (std::array<HairCorner, 3> own : {std::array{corner_at(x, y), corner_at(x + 1, y), corner_at(x, y + 1)}, std::array{corner_at(x + 1, y), corner_at(x + 1, y + 1), corner_at(x, y + 1)}}) {
        std::ranges::rotate(own, own.begin() + (random() % 3));  // corner numbers mixed, as in a game's mesh
        std::ranges::copy(own, std::back_inserter(tube.corners));
      }
    }
    // The way in space (around, up) through the patch's map into the texture.
    const std::array<double, 2> origin = texture_place(patch, 0., 0.);
    const std::array<double, 2> to_around = texture_place(patch, 1., 0.);
    const std::array<double, 2> to_up = texture_place(patch, 0., 1.);
    const std::array<double, 4> map = {to_around[0] - origin[0], to_up[0] - origin[0], to_around[1] - origin[1], to_up[1] - origin[1]};
    const double determinant = (map[0] * map[3]) - (map[1] * map[2]);
    for (size_t at = 0; at < tube.field.texels.size(); ++at) {
      const double u = (((at % TUBE_TEXELS) + 0.5) / TUBE_TEXELS) - origin[0];
      const double v = (((at / TUBE_TEXELS) + 0.5) / TUBE_TEXELS) - origin[1];
      const double around = ((map[3] * u) - (map[1] * v)) / determinant;
      const double up = ((map[0] * v) - (map[2] * u)) / determinant;
      if (std::min(around, up) < -0.02 || std::max(around, up) > 1.02) continue;
      const double angle = slope(up * TUBE_HEIGHT);
      const double way_around = std::cos(angle) / (TUBE_RADIUS * PI / 2.);
      const double way_up = std::sin(angle) / TUBE_HEIGHT;
      tube.field.texels[at] = Stored(std::atan2((map[2] * way_around) + (map[3] * way_up), (map[0] * way_around) + (map[1] * way_up)));
    }
  }
  return tube;
}

void PartWalk(const Tools& tools) {
  const auto straight = [](double) { return 35. * PI / 180.; };
  const auto turning = [](double height) { return (70. + (40. * std::sin(height / TUBE_HEIGHT * 2. * PI))) * PI / 180.; };
  const auto run = [&](Maker* maker, const Tube& tube, const auto& mesh, const std::function<double(double)>& slope, const std::string& name, bool fault) {
    const Walk walk = maker->Walks(mesh, tube.corners, White(TUBE_TEXELS), tube.field, 0.10f);
    // How far round the tube the exact line has come at a height.
    constexpr size_t PARTS = 4000;
    std::vector<double> come(PARTS + 1);
    const auto rate = [&](size_t part) { return 1. / std::tan(slope(TUBE_HEIGHT * static_cast<double>(part) / PARTS)); };
    for (size_t part = 1; part <= PARTS; ++part) come[part] = come[part - 1] + (0.5 * (rate(part - 1) + rate(part)) * TUBE_HEIGHT / PARTS);
    std::vector<double> off;
    size_t crossed = 0;
    for (size_t strand = 0; strand < HAIR_STRANDS; ++strand) {
      if (WalkedShare(walk, strand) < 0.4) continue;
      std::array<double, HAIR_POINTS> angles = {};
      std::array<double, HAIR_POINTS> apart = {};
      std::array<double, HAIR_POINTS> slant = {};
      double length = 0.;
      double height = 0.;
      for (size_t place = 0; place < HAIR_POINTS; ++place) {
        const Vector now = PlaceOf(walk.stored[(strand * HAIR_POINTS) + place], tube.corners);
        angles[place] = std::atan2(now[2], now[0]);
        if (place != 0) {
          angles[place] = angles[place - 1] + std::remainder(angles[place] - angles[place - 1], 2. * PI);
          length += std::hypot((angles[place] - angles[place - 1]) * TUBE_RADIUS, now[1] - height);
        }
        height = now[1];
        const double part = std::clamp(height / TUBE_HEIGHT, 0., 1.) * PARTS;
        const size_t below = std::min(static_cast<size_t>(part), PARTS - 1);
        apart[place] = (angles[place] * TUBE_RADIUS) - std::lerp(come[below], come[below + 1], part - static_cast<double>(below));
        slant[place] = std::abs(std::sin(slope(height)));
      }
      double most = 0.;
      for (size_t place = 0; place < HAIR_POINTS; ++place) most = std::max(most, std::abs(apart[place] - apart[8]) * slant[place]);
      off.push_back(most / length);
      const auto patch_of = [](double angle) { return std::floor((angle / (PI / 2.)) + 1e-6); };
      const auto [low, high] = std::ranges::minmax(angles);
      crossed += (patch_of(low) != patch_of(high)) ? 1 : 0;
    }
    const double middle = Quantile(off, 0.5);
    const double most = Quantile(off, 0.95);
    const double seams = static_cast<double>(crossed) / static_cast<double>(std::max<size_t>(off.size(), 1));
    const bool right = off.size() > HAIR_STRANDS / 4 && middle <= 0.01 && most <= 0.01 && seams > 0.2;
    Report(right != fault, std::format("T2 {}{}: {} strands, off the exact line {:.4f} of the length, 95 % under {:.4f}, {:.0f} % over a seam", fault ? "fault " : "", name, off.size(), middle, most, 100. * seams));
  };
  const auto grows = [](const Tube& tube) { return std::vector<uint8_t>(tube.corners.size() / 3, 1); };
  const std::array<std::pair<Patches, const char*>, 3> kinds = {{{Patches::PLAIN, "plain"}, {Patches::MIRRORED, "every second patch mirrored"}, {Patches::TURNED, "every second patch turned, another scale"}}};
  for (const auto& [patches, name] : kinds) {
    for (const bool turns : {false, true}) {
      const std::function<double(double)> slope = turns ? std::function<double(double)>(turning) : straight;
      const Tube tube = MakeTube(patches, slope);
      run(tools.good, tube, MakeHairMesh(tube.corners, grows(tube)), slope, std::format("{}, {}", name, turns ? "turning" : "straight"), false);
    }
  }
  const Tube tube = MakeTube(Patches::MIRRORED, turning);
  Maker coarse(tools.gpu, tools.Fault("steps_of_a_piece", "rt_hair_strands.h", {{"HAIR_STEPS = 120u", "HAIR_STEPS = 16u"}}));
  run(&coarse, tube, MakeHairMesh(tube.corners, grows(tube)), turning, "steps as long as a piece", true);
  run(tools.good, tube, fault_by_corner_number::MakeHairMesh(tube.corners, grows(tube)), turning, "weights by corner number", true);
  run(tools.good, tube, fault_by_index::MakeHairMesh(tube.corners, grows(tube)), turning, "neighbours by index", true);
}

// A sheet of `columns` x `rows` squares, its texture once over it.
std::vector<HairCorner> Sheet(uint32_t columns, uint32_t rows, double width, double height, double bend) {
  std::vector<HairCorner> corners;
  const auto corner_at = [&](uint32_t x, uint32_t y) {
    const double u = static_cast<double>(x) / columns;
    const double v = static_cast<double>(y) / rows;
    const Vector normal = Unit({-bend * 6. / width * std::cos(6. * u), 0., 1.});
    return HairCorner{.place = Narrow({width * u, height * v, bend * std::sin(6. * u)}), .texture_place = {static_cast<float>(u), static_cast<float>(v)}, .normal = Narrow(normal)};
  };
  for (uint32_t square = 0; square < columns * rows; ++square) {
    const uint32_t x = square % columns;
    const uint32_t y = square / columns;
    for (const HairCorner& corner : {corner_at(x, y), corner_at(x + 1, y), corner_at(x, y + 1), corner_at(x + 1, y), corner_at(x + 1, y + 1), corner_at(x, y + 1)}) corners.push_back(corner);
  }
  return corners;
}

std::array<uint32_t, 3> Random(uint32_t strand, uint32_t draw) {  // pcg3d
  std::array<uint32_t, 3> v = {(strand * 1664525u) + 1013904223u, (draw * 1664525u) + 1013904223u, 1013904223u};
  const auto mix = [&] {
    v[0] += v[1] * v[2];
    v[1] += v[2] * v[0];
    v[2] += v[0] * v[1];
  };
  mix();
  for (uint32_t& value : v) value ^= value >> 16;
  mix();
  return v;
}

// T3's port: the rule as brief 1 writes it, by way of the texture (a way in space turned back into texture lengths by the triangle's two
// edge vectors), in double. The mesh's neighbours are the maker's (T2 judges them).
struct Port {
  const std::vector<HairCorner>& corners;
  const HairMesh& mesh;
  const Image& image;
  const Field& field;
  double length;

  struct Place {
    uint32_t number = 0;
    Vector weights = {};
  };
  struct Painted {
    Vector way;
    double sure;
  };

  std::array<double, 2> Texture(const Place& place) const {
    std::array<double, 2> at = {};
    for (size_t corner = 0; corner < 3; ++corner) {
      for (size_t axis = 0; axis < 2; ++axis) at[axis] += corners[(place.number * size_t{3}) + corner].texture_place[axis] * place.weights[corner];
    }
    return {at[0] - std::floor(at[0]), at[1] - std::floor(at[1])};
  }
  // The ways over the texture's width and height, and the inverse of the texture's two edges.
  std::array<Vector, 2> Ways(uint32_t number, std::array<double, 4>* back) const {
    const HairCorner* const own = &corners[number * size_t{3}];
    const Vector x = Wide(own[1].place.data()) - Wide(own[0].place.data());
    const Vector y = Wide(own[2].place.data()) - Wide(own[0].place.data());
    const double a0 = double{own[1].texture_place[0]} - own[0].texture_place[0];
    const double a1 = double{own[1].texture_place[1]} - own[0].texture_place[1];
    const double b0 = double{own[2].texture_place[0]} - own[0].texture_place[0];
    const double b1 = double{own[2].texture_place[1]} - own[0].texture_place[1];
    const double area = (a0 * b1) - (a1 * b0);
    *back = {b1 / area, -b0 / area, -a1 / area, a0 / area};
    return {((x * b1) - (y * a1)) * (1. / area), ((y * a0) - (x * b0)) * (1. / area)};
  }
  bool Hair(const Place& place) const {
    const std::array<double, 2> at = Texture(place);
    return image.texels[(std::min<size_t>(static_cast<size_t>(at[1] * image.height), image.height - 1) * image.width) + std::min<size_t>(static_cast<size_t>(at[0] * image.width), image.width - 1)][3] >= 128;
  }
  Painted Direction(const Place& place) const {
    const std::array<double, 2> at = Texture(place);
    const double x = (at[0] * field.width) - 0.5;
    const double y = (at[1] * field.height) - 0.5;
    double cosine = 0.;
    double sine = 0.;
    double sure = 0.;
    for (int part = 0; part < 4; ++part) {
      const double share_x = x - std::floor(x);
      const double share_y = y - std::floor(y);
      const auto column = static_cast<size_t>(static_cast<int64_t>(std::floor(x)) + (part & 1) + field.width) % field.width;
      const auto row = static_cast<size_t>(static_cast<int64_t>(std::floor(y)) + (part >> 1) + field.height) % field.height;
      const double weight = ((part & 1) != 0 ? share_x : 1. - share_x) * ((part >> 1) != 0 ? share_y : 1. - share_y);
      const auto& [c, s] = field.texels[(row * field.width) + column];
      cosine += weight * std::max(c / 32767., -1.);
      sine += weight * std::max(s / 32767., -1.);
      sure += weight * std::hypot(std::max(c / 32767., -1.), std::max(s / 32767., -1.));
    }
    const double angle = 0.5 * std::atan2(sine, cosine);
    std::array<double, 4> back;
    const std::array<Vector, 2> ways = Ways(place.number, &back);
    return {Unit((ways[0] * (std::cos(angle) / field.width)) + (ways[1] * (std::sin(angle) / field.height))), sure};
  }
  static Vector Kept(const Vector& way, const Vector& before) { return Unit((way * (Dot(way, before) < 0. ? -0.5 : 0.5)) + (before * 0.5)); }

  // One strand's sixteen places; adds to `block`.
  std::array<Vector, HAIR_POINTS> Strand(uint32_t strand, HairBlock* block, double* covered) const {
    Place seed;
    bool hair = false;
    for (uint32_t draw = 0; draw < 9 && !hair; ++draw) {
      const std::array<uint32_t, 3> random = Random(strand, draw);
      const auto found = std::ranges::upper_bound(mesh.triangles, std::min(random[0], 0xFFFFFFFEu), {}, &HairTriangle::area_end);
      const double first = (random[1] >> 8) / 16777216.;
      const double second = (random[2] >> 8) / 16777216.;
      seed = {static_cast<uint32_t>(found - mesh.triangles.begin()), {std::min(first, second), std::abs(first - second), 1. - std::max(first, second)}};
      ++block->throws;
      hair = Hair(seed);
    }
    block->hits += hair ? 1 : 0;
    const double step = length * (0.55 + (0.9 * ((Random(strand, 9)[0] >> 8) / 16777216.))) / 120.;
    std::vector<Place> one_way;
    std::vector<Place> other_way;
    const Vector painted_seed = Direction(seed).way;
    for (const bool forward : {true, false}) {
      std::vector<Place>& walked = forward ? one_way : other_way;
      Place here = seed;
      Vector kept = painted_seed * (forward ? 1. : -1.);
      while (hair && walked.size() < 60) {
        const Vector own_kept = Kept(Direction(here).way, kept);
        Place now = here;
        Vector way = own_kept;
        double left = step;
        bool gone = false;
        for (int crossed = 0; crossed < 6 && !gone; ++crossed) {
          std::array<double, 4> back;
          const auto [u, v] = Ways(now.number, &back);
          const double uu = Dot(u, u);
          const double vv = Dot(v, v);
          const double uv = Dot(u, v);
          const double determinant = (uu * vv) - (uv * uv);
          const double move_u = ((vv * Dot(u, way)) - (uv * Dot(v, way))) / determinant;
          const double move_v = ((uu * Dot(v, way)) - (uv * Dot(u, way))) / determinant;
          const double metre = left / std::max(Length((u * move_u) + (v * move_v)), 1e-9);
          const double b = ((back[0] * move_u) + (back[1] * move_v)) * metre;
          const double c = ((back[2] * move_u) + (back[3] * move_v)) * metre;
          const Vector growth = {-b - c, b, c};
          double share = 1.;
          uint32_t edge = 3;
          for (uint32_t corner = 0; corner < 3; ++corner) {
            if (growth[corner] >= 0.) continue;
            const double reached = std::max(-now.weights[corner] / growth[corner], 0.);
            if (reached < share) {
              share = reached;
              edge = corner;
            }
          }
          now.weights = now.weights + (growth * share);
          if (edge == 3) break;
          left *= 1. - share;
          const uint32_t next = mesh.triangles[now.number].next[edge];
          gone = next == HAIR_NO_NEIGHBOUR;
          if (gone) break;
          // By joined place: whose corner lies where this one does.
          Vector weights = {};
          for (uint32_t corner = 0; corner < 3; ++corner) {
            for (uint32_t there = 0; there < 3 && corner != edge; ++there) {
              const Vector apart = Wide(corners[(now.number * size_t{3}) + corner].place.data()) - Wide(corners[((next & 0xFFFF) * size_t{3}) + there].place.data());
              if (Length(apart) <= 1e-5) weights[there] += now.weights[corner];
            }
          }
          now = {next & 0xFFFF, weights * (1. / (weights[0] + weights[1] + weights[2]))};
          way = Kept(Direction(now).way, own_kept);
        }
        for (double& weight : now.weights) weight = std::clamp(weight, 0., 1.);
        now.weights = now.weights * (1. / (now.weights[0] + now.weights[1] + now.weights[2]));
        if (gone || !Hair(now) || Direction(now).sure < 0.05) break;
        here = now;
        kept = own_kept;
        walked.push_back(here);
      }
    }
    std::ranges::reverse(other_way);
    other_way.push_back(seed);
    std::ranges::copy(one_way, std::back_inserter(other_way));
    std::array<Vector, HAIR_POINTS> places;
    for (size_t place = 0; place < HAIR_POINTS; ++place) {
      const Place& at = other_way[static_cast<size_t>(std::lround(static_cast<double>(other_way.size() - 1) * static_cast<double>(place) / 15.))];
      places[place] = {};
      for (size_t corner = 0; corner < 3; ++corner) places[place] = places[place] + (Wide(corners[(at.number * size_t{3}) + corner].place.data()) * at.weights[corner]);
      const auto thin = [](double end) { return 0.3 + (0.7 * std::min(1., std::min(end, 15. - end) / 2.25)); };
      if (place != 0) *covered += Length(places[place] - places[place - 1]) * (thin(static_cast<double>(place)) + thin(static_cast<double>(place) - 1.)) / 2.;
    }
    return places;
  }
};

void PartPort(const Tools& tools) {
  const std::vector<HairCorner> corners = Sheet(24, 24, 0.16, 0.16, 0.01);
  const HairMesh mesh = MakeHairMesh(corners, std::vector<uint8_t>(corners.size() / 3, 1));
  Image image = PaintedHair(512);
  std::mt19937 random(9);
  for (uint32_t hole = 0; hole < 60; ++hole) {
    const std::array<int, 3> circle = {static_cast<int>(random() % 512), static_cast<int>(random() % 512), 6 + static_cast<int>(random() % 24)};
    for (int at = 0; at < 512 * 512; ++at) {
      if (((at % 512) - circle[0]) * ((at % 512) - circle[0]) + ((at / 512) - circle[1]) * ((at / 512) - circle[1]) < circle[2] * circle[2]) image.texels[static_cast<size_t>(at)][3] = 0;
    }
  }
  const Field field = tools.good->Direction(image);
  constexpr uint32_t STRANDS = 16 * HAIR_BLOCK;
  const Port port = {corners, mesh, image, field, 0.06};
  std::vector<std::array<Vector, HAIR_POINTS>> places(STRANDS);
  std::vector<HairBlock> blocks(STRANDS / HAIR_BLOCK);
  std::vector<double> covered(blocks.size());
  tw_test::InParallel(blocks.size(), [&](size_t block) {
    for (uint32_t strand = 0; strand < HAIR_BLOCK; ++strand) {
      const uint32_t number = (static_cast<uint32_t>(block) * HAIR_BLOCK) + strand;
      places[number] = port.Strand(number, &blocks[block], &covered[block]);
    }
  });
  const auto judge = [&](Maker* maker, const std::string& name, bool fault) {
    const Walk walk = maker->Walks(mesh, corners, image, field, 0.06f);
    size_t close = 0;
    for (size_t place = 0; place < places.size() * HAIR_POINTS; ++place) close += Length(PlaceOf(walk.stored[place], corners) - places[place / HAIR_POINTS][place % HAIR_POINTS]) <= 0.05e-3 ? 1 : 0;
    const double share = static_cast<double>(close) / static_cast<double>(places.size() * HAIR_POINTS);
    size_t counts_off = 0;
    double length_off = 0.;
    for (size_t block = 0; block < blocks.size(); ++block) {
      counts_off += (walk.blocks[block].throws != blocks[block].throws || walk.blocks[block].hits != blocks[block].hits) ? 1 : 0;
      length_off = std::max(length_off, std::abs((walk.blocks[block].micrometres * 1e-6 / covered[block]) - 1.));
    }
    const bool right = share >= 0.99 && counts_off <= 1 && length_off <= 0.01;
    Report(right != fault, std::format("T3 {}{}: {:.2f} % of the card's places within 0.05 mm of the processor's, {} of {} blocks with other throws or hits, covered length {:.3f} % off at most", fault ? "fault " : "", name, 100. * share, counts_off, blocks.size(), 100. * length_off));
  };
  judge(tools.good, "a sheet with holes", false);
  Maker in_holes(tools.gpu, tools.Fault("seeds_in_holes", "rt_hair_walk.cs_6_5.hlsl", {{"on_hair = IsHair(seed);", "on_hair = true;"}}));
  judge(&in_holes, "seeds in holes kept", true);
}

// Strands of random pieces, `piece` long, with a bare radius between 0.04 and 0.2 mm; their first places in a cube of `spread`.
std::vector<std::array<float, 4>> RandomPoints(uint32_t strands, double spread, double piece, bool axes) {
  std::mt19937 random(11);
  std::normal_distribution<double> bell;
  std::uniform_real_distribution<double> share;
  std::vector<std::array<float, 4>> points;
  for (uint32_t strand = 0; strand < strands; ++strand) {
    Vector at = {(share(random) - 0.5) * spread, (share(random) - 0.5) * spread, (share(random) - 0.5) * spread};
    const double radius = 0.04e-3 + (0.16e-3 * share(random));
    for (uint32_t place = 0; place < HAIR_POINTS; ++place) {
      points.push_back({static_cast<float>(at[0]), static_cast<float>(at[1]), static_cast<float>(at[2]), static_cast<float>(radius * ((place % 2 == 0) ? 1. : 0.85))});
      Vector way = Unit({bell(random), bell(random), bell(random)});
      if (axes && strand % 50 == 0) way = {place % 3 == 0 ? 1. : 0., place % 3 == 1 ? 1. : 0., place % 3 == 2 ? -1. : 0.};  // two components as small as each other
      at = at + (way * piece);
    }
  }
  return points;
}

void PartStrips([[maybe_unused]] const Tools& tools) {
#ifdef RTXCR_GEOMETRY
  constexpr uint32_t STRANDS = 6700;
  const std::vector<std::array<float, 4>> points = RandomPoints(STRANDS, 0.01, 2e-3, true);
  const Resource buffer = tools.gpu->Upload(points.data(), points.size() * 16);
  std::vector<rtxcr::geometry::LineSegment> lines(size_t{STRANDS} * HAIR_PIECES);
  for (size_t line = 0; line < lines.size(); ++line) {
    for (size_t end = 0; end < 2; ++end) {
      const std::array<float, 4>& point = points[(line / HAIR_PIECES * HAIR_POINTS) + (line % HAIR_PIECES) + end];
      std::copy_n(point.begin(), 3, lines[line].vertices[end].position);
      lines[line].vertices[end].radius = point[3];
    }
  }
  std::vector<float> places(lines.size() * HAIR_PIECE_CORNERS * 3);
  std::vector<float> radii(lines.size() * HAIR_PIECE_CORNERS);
  rtxcr::geometry::convertToDisjointOrthogonalTriangleStrips(lines, static_cast<uint32_t>(lines.size()), nullptr, places.data(), nullptr, nullptr, nullptr, radii.data());
  const auto judge = [&](Maker* maker, const std::string& name, bool fault) {
    const Strips strips = maker->Triangles(buffer.Get(), STRANDS, std::vector<uint32_t>(STRANDS));
    double most = 0.;
    double radius_off = 0.;
    for (size_t written = 0; written < strips.numbers.size(); ++written) {
      const size_t line = (size_t{strips.numbers[written] / 16} * HAIR_PIECES) + (strips.numbers[written] % 16);
      double size = 0.;
      for (const auto& vertex : lines[line].vertices) {
        for (const float axis : vertex.position) size = std::max(size, std::abs(double{axis}));
      }
      for (size_t corner = 0; corner < HAIR_PIECE_CORNERS; ++corner) {
        for (size_t axis = 0; axis < 3; ++axis) most = std::max(most, std::abs(double{strips.read[(written * HAIR_PIECE_CORNERS) + corner][axis]} - places[(((line * HAIR_PIECE_CORNERS) + corner) * 3) + axis]) / size);
        const bool at_end = corner % 6 == 1 || corner % 6 == 2 || corner % 6 == 5;
        const double own = double{lines[line].vertices[at_end ? 1 : 0].radius} * HAIR_STORED_RADIUS;
        radius_off = std::max(radius_off, std::abs((own / radii[(line * HAIR_PIECE_CORNERS) + corner]) - 1.));
      }
    }
    const bool right = strips.numbers.size() == lines.size() && most <= 1e-6 && radius_off <= 1e-6;
    Report(right != fault, std::format("T4 {}{}: {} pieces, corners {:.2e} of the size off NVIDIA's at most, stored radii {:.1e}", fault ? "fault " : "", name, strips.numbers.size(), most, radius_off));
  };
  judge(tools.good, "strips", false);
  Maker bare(tools.gpu, tools.Fault("bare_corners", "rt_hair_strands.h", {{"HAIR_STORED_RADIUS = 1.11072073f", "HAIR_STORED_RADIUS = 1.f"}}));
  judge(&bare, "no 1.1107 at the corners", true);
#else
  std::printf("SKIPPED T4: no RTXCR-Geometry-Library\n");
  ++skipped;
#endif
}

struct Ray {
  std::array<float, 3> start;
  std::array<float, 3> direction;
};
struct Met {
  uint32_t strip_triangle;
  uint32_t mesh;
  float share;
  float radius;
  std::array<float, 3> place;
  std::array<float, 3> normal;
  std::array<float, 3> hers;
  std::array<std::array<float, 2>, 2> texture_places;
};
static_assert(sizeof(Met) == 68);

// `piece_length`: short pieces are no cone where one end's sphere holds the other's: of those only the normals are judged.
void PartHits(const Tools& tools, double piece_length) {
  constexpr uint32_t STRANDS = 6700;
  constexpr uint32_t RAYS = 102400;
  const std::vector<std::array<float, 4>> points = RandomPoints(STRANDS, 0.6, piece_length, false);
  const bool is_short = piece_length < 1e-3;
  const Resource point_buffer = tools.gpu->Upload(points.data(), points.size() * 16);
  const Strips strips = tools.good->Triangles(point_buffer.Get(), STRANDS, std::vector<uint32_t>(STRANDS));
  const RayScene scene(tools.gpu, strips, [](const char*, bool) {});
  std::mt19937 random(5);
  std::normal_distribution<double> bell;
  std::uniform_real_distribution<double> share;
  const auto any_way = [&] { return Unit({bell(random), bell(random), bell(random)}); };
  // Two meshes of 40 triangles: the second begins at strand 4000 and corner 120.
  const std::array<HairMeshStart, 2> meshes = {{{0, 0}, {4000, 120}}};
  std::vector<HairCorner> corners(240);
  for (HairCorner& corner : corners) corner.texture_place = {static_cast<float>(share(random)), static_cast<float>(share(random))};
  std::vector<std::array<uint32_t, 2>> walk(points.size());
  for (std::array<uint32_t, 2>& place : walk) place = {(random() % 40) | ((random() % 32768) << 16), (random() % 32768) | ((random() % 65536) << 16)};
  const std::array<Resource, 3> tables = {tools.gpu->Upload(meshes.data(), sizeof(meshes)), tools.gpu->Upload(corners.data(), corners.size() * sizeof(HairCorner)), tools.gpu->Upload(walk.data(), walk.size() * 8)};
  const auto strip_corner = [&](size_t piece, size_t strip, size_t corner) { return Wide(strips.read[(piece * HAIR_PIECE_CORNERS) + (strip * 6) + corner].data()); };

  const auto run = [&](const std::string& folder, double away, double normal_bar, double normal_share, const std::string& name, bool fault) {
    std::vector<Ray> rays(RAYS);
    for (Ray& ray : rays) {
      // Anywhere on a strip, from a side that it is seen from: more often the more it faces that side.
      const size_t piece = random() % strips.numbers.size();
      const size_t strip = random() % 2;
      const double along = share(random);
      const double across = share(random);
      const Vector plus = (strip_corner(piece, strip, 0) * (1. - along)) + (strip_corner(piece, strip, 2) * along);
      const Vector minus = (strip_corner(piece, strip, 4) * (1. - along)) + (strip_corner(piece, strip, 1) * along);
      const Vector face = Unit(Cross(strip_corner(piece, strip, 0) - strip_corner(piece, strip, 4), strip_corner(piece, strip, 2) - strip_corner(piece, strip, 0)));
      Vector way = any_way();
      while (std::abs(Dot(way, face)) < share(random)) way = any_way();
      ray.direction = Narrow(way);
      ray.start = Narrow((plus * across) + (minus * (1. - across)) - (way * away));
    }
    std::vector<std::string> flags = {"-I", folder};
#ifdef RTXCR_GEOMETRY
    flags.insert(flags.end(), {"-D", "RTXCR_GEOMETRY", "-I", tools.library + "\\shaders\\include"});
#endif
    gpu::Pass pass = tools.gpu->Compile(tools.test + "\\hair_tests.hlsl", "Hits", flags);
    const Resource ray_buffer = tools.gpu->Upload(rays.data(), rays.size() * sizeof(Ray));
    const Resource met_buffer = tools.gpu->Buffer(RAYS * sizeof(Met));
    tools.gpu->Bind(&pass, {{"hair_pieces", {.resource = strips.pieces.Get(), .elements = static_cast<UINT>(strips.numbers.size()), .stride = 4}},
                            {"hair_points", {.resource = point_buffer.Get(), .elements = static_cast<UINT>(points.size()), .stride = 16}},
                            {"hair_walk", {.resource = tables[2].Get(), .elements = static_cast<UINT>(walk.size()), .stride = 8}},
                            {"hair_corners", {.resource = tables[1].Get(), .elements = static_cast<UINT>(corners.size()), .stride = sizeof(HairCorner)}},
                            {"hair_meshes", {.resource = tables[0].Get(), .elements = 2, .stride = sizeof(HairMeshStart)}},
                            {"rays", {.resource = ray_buffer.Get(), .elements = RAYS, .stride = sizeof(Ray)}},
                            {"met", {.resource = met_buffer.Get(), .elements = RAYS, .stride = sizeof(Met)}}},
                    scene.top->GetGPUVirtualAddress());
    tools.gpu->Set(&pass, "Constants", "ray_count", RAYS);
    tools.gpu->Set(&pass, "Constants", "reach", static_cast<float>(2. * away));
    tools.gpu->Dispatch(&pass, RAYS / 64, 1, 1);
    tools.gpu->Finish();
    const std::vector<Met> met = tools.gpu->Read<Met>(met_buffer.Get(), RAYS);

    size_t hits = 0;
    size_t missed_cone = 0;
    size_t normals_right = 0;
    size_t places_right = 0;
    std::array<size_t, 2> left = {};
    std::array<size_t, 2> own_met = {};
    double radius_off = 0.;
    size_t tables_off = 0;
    size_t not_one_long = 0;
    for (uint32_t number = 0; number < RAYS; ++number) {
      const Met& hit = met[number];
      if (hit.strip_triangle == UINT32_MAX) continue;
      ++hits;
      const size_t piece = hit.strip_triangle / 4;
      const uint32_t strand = strips.numbers[piece] / 16;
      const size_t point = (size_t{strand} * HAIR_POINTS) + (strips.numbers[piece] % 16);
      const Vector start = Wide(points[point].data());
      const Vector end = Wide(points[point + 1].data());
      const Vector axis = Unit(end - start);
      const Vector direction = Wide(rays[number].direction.data());
      const Vector normal = Wide(hit.normal.data());
      const Vector place = Wide(hit.place.data());
      const double radius = std::lerp(double{points[point][3]}, double{points[point + 1][3]}, double{hit.share}) * 1.1107207345;
      radius_off = std::max(radius_off, std::abs((hit.radius / radius) - 1.));
      not_one_long += std::abs(Length(normal) - 1.) <= 1e-4 ? 0 : 1;  // no number too
      const Vector lifted = place - (start + ((end - start) * hit.share));
      missed_cone += Dot(lifted, direction) > 0. ? 1 : 0;
      normals_right += Length(normal - Wide(hit.hers.data())) <= normal_bar ? 1 : 0;
      places_right += std::abs((Length(Cross(place - start, axis)) / radius) - 1.) <= 0.005 ? 1 : 0;
      // A ray that leaves to any side: 4 steps of the place's fineness off it, behind the strand 2 x the radius handed over more.
      const Vector out = any_way();
      const size_t through = Dot(out, normal) <= 0. ? 1 : 0;
      const float scale = std::max({std::abs(hit.place[0]), std::abs(hit.place[1]), std::abs(hit.place[2]), 1.f / 1024.f});
      std::array<float, 3> from = {};
      for (size_t part = 0; part < 3; ++part) from[part] = hit.place[part] + ((through != 0 ? -hit.normal[part] : hit.normal[part]) * ((scale * (4.f / 8388608.f)) + (through != 0 ? 2.f * hit.radius : 0.f)));
      bool meets = false;
      for (size_t strip = 0; strip < 2; ++strip) {
        const Vector side = strip_corner(piece, strip, 0) - strip_corner(piece, strip, 4);
        const Vector other = strip_corner(piece, strip, 2) - strip_corner(piece, strip, 1);
        const Vector face = Cross(axis, Unit(side));
        const double way = -Dot(Wide(from.data()) - start, face) / Dot(out, face);
        const Vector at = Wide(from.data()) + (out * way) - start;
        const double up = Dot(at, axis) / Length(end - start);
        meets = meets || (way > 0. && up >= 0. && up <= 1. && std::abs(Dot(at, Unit(side))) <= std::lerp(Length(side), Length(other), up) / 2.);
      }
      ++left[through];
      own_met[through] += meets ? 1 : 0;
      const uint32_t mesh = strand >= 4000 ? 1 : 0;
      bool right_table = hit.mesh == mesh;
      for (size_t side = 0; side < 2; ++side) {
        const std::array<uint32_t, 2>& stored = walk[point + side];
        const HairCorner* const own = &corners[(mesh * size_t{120}) + ((stored[0] & 0xFFFF) * size_t{3})];
        const double b = (stored[0] >> 16) / 65535.;
        const double c = (stored[1] & 0xFFFF) / 65535.;
        for (size_t part = 0; part < 2; ++part) right_table = right_table && std::abs((own[0].texture_place[part] * (1. - b - c)) + (own[1].texture_place[part] * b) + (own[2].texture_place[part] * c) - hit.texture_places[side][part]) <= 1e-5;
      }
      tables_off += right_table ? 0 : 1;
    }
    const auto share_of = [](size_t part, size_t whole) { return static_cast<double>(part) / static_cast<double>(std::max<size_t>(whole, 1)); };
#ifdef RTXCR_GEOMETRY
    const double normal_right = share_of(normals_right, hits);
#else
    const double normal_right = 1.;
#endif
    const bool right = hits >= RAYS * 97ull / 100 && normal_right >= normal_share && not_one_long == 0 && radius_off <= 1e-5 && tables_off == 0
                       && (is_short || (share_of(missed_cone, hits) < 0.001 && share_of(places_right, hits) >= 0.99 && share_of(own_met[0], left[0]) < 0.001 && share_of(own_met[1], left[1]) < 0.001));
    Report(right != fault, std::format("T5 {}{} from {} m: {} hits; normals within {} of NVIDIA's {:.2f} %, round strand missed {:.3f} %, places on it {:.2f} %, radius {:.1e} off, own strips met: near side {:.3f} %, through {:.3f} %; {} texture places wrong, {} normals not one long",
                                       fault ? "fault " : "", name, away, hits, normal_bar, 100. * normal_right, 100. * share_of(missed_cone, hits), 100. * share_of(places_right, hits), radius_off, 100. * share_of(own_met[0], left[0]), 100. * share_of(own_met[1], left[1]), tables_off, not_one_long));
  };
#ifndef RTXCR_GEOMETRY
  std::printf("SKIPPED T5's normals: no RTXCR-Geometry-Library\n");
  ++skipped;
#endif
  const std::string file = "rt_hair_hit.hlsli";
  if (is_short) {
    run(tools.helper, 0.5, 1e-2, 0.98, "short pieces", false);
    run(tools.Fault("no_cone", file, {{"abs(narrowing) < 1.f && ", ""}, {"normalize(((across + (across_way * way)) * cosine) + (hit.direction * (narrowing * (skin + (skin_way * way)))))", "(normalize(across + (across_way * way)) * cosine) + (hit.direction * narrowing)"}}), 0.5, 1e-2, 0.98, "a cone where there is none", true);
    return;
  }
  run(tools.helper, 0.5, 1e-3, 0.99, "hits", false);
  run(tools.helper, 10., 1e-2, 0.98, "hits", false);
  run(tools.Fault("bare_cone", file, {{"const float start_radius = start.w * HAIR_STORED_RADIUS;", "const float start_radius = start.w;"}, {"(start_radius - (end.w * HAIR_STORED_RADIUS))", "(start_radius - end.w)"}}), 0.5, 1e-3, 0.99, "the bare radius for the cone", true);
  const std::string lifted = "(normal * hit.radius);";
  run(tools.Fault("bare_place", file, {{lifted, "(normal * (hit.radius / HAIR_STORED_RADIUS));"}}), 0.5, 1e-3, 0.99, "the bare radius for the place", true);
  run(tools.Fault("bare_start", file, {{lifted, lifted + "\n  hit.radius /= HAIR_STORED_RADIUS;"}}), 0.5, 1e-3, 0.99, "the bare radius handed over for the start", true);
}

void PartCover(const Tools& tools) {
  const std::vector<HairCorner> corners = Sheet(20, 40, 0.1, 0.2, 0.);
  const HairMesh mesh = MakeHairMesh(corners, std::vector<uint8_t>(corners.size() / 3, 1));
  const double slope = 80. * PI / 180.;
  const Field field = {256, 256, std::vector<std::array<int16_t, 2>>(size_t{256} * 256, Stored(slope))};
  const Walk walk = tools.good->Walks(mesh, corners, White(256), field, 0.06f);
  const HairNumber number = HairCount(walk.blocks, mesh.area, 0.f, 5000, 1e-3f);
  gpu::Pass pass = tools.gpu->Compile(tools.test + "\\hair_tests.hlsl", "Cover", {"-I", tools.helper});
  // The texture is square, the sheet twice as high: the strands' way in space.
  const Vector axis = Unit({0.1 * std::cos(slope), 0.2 * std::sin(slope), 0.});
  const auto run = [&](Maker* maker, const std::string& name, bool fault) {
    double sum = 0.;
    bool each = true;
    std::string all;
    for (int turn = 0; turn < 6; ++turn) {
      const double angle = turn * PI / 12.;
      const auto turned = [&](const Vector& a) { return (a * std::cos(angle)) + (Cross(axis, a) * std::sin(angle)) + (axis * (Dot(axis, a) * (1. - std::cos(angle)))); };
      std::vector<HairCorner> now = corners;
      for (HairCorner& corner : now) {
        corner.place = Narrow(turned(Wide(corner.place.data())));
        corner.normal = Narrow(turned(Wide(corner.normal.data())));
      }
      const Resource points = tools.gpu->Buffer(uint64_t{number.strands} * HAIR_POINTS * 16);
      maker->Points(walk.places.Get(), now, number.strands, number.width, 0.004f, points.Get());
      const Strips strips = maker->Triangles(points.Get(), number.strands, std::vector<uint32_t>(number.strands), false);
      const RayScene scene(tools.gpu, strips, [](const char*, bool) {});
      constexpr uint32_t SIDE = 1600;
      const Resource bare = tools.gpu->Buffer(4);
      tools.gpu->Bind(&pass, {{"bare", {.resource = bare.Get(), .elements = 1}}}, scene.top->GetGPUVirtualAddress());
      tools.gpu->Set(&pass, "Constants", "side", SIDE);
      tools.gpu->Set(&pass, "Constants", "reach", 0.2f);
      tools.gpu->Set(&pass, "Constants", "corner", Narrow(turned({0.05 - 0.035, 0.1 - 0.035, 0.1})));
      tools.gpu->Set(&pass, "Constants", "across", Narrow(turned({0.07, 0., 0.})));
      tools.gpu->Set(&pass, "Constants", "down", Narrow(turned({0., 0.07, 0.})));
      tools.gpu->Set(&pass, "Constants", "forward", Narrow(turned({0., 0., -1.})));
      tools.gpu->Dispatch(&pass, SIDE / 8, SIDE / 8, 1);
      tools.gpu->Finish();
      const double share = 100. * tools.gpu->Read<uint32_t>(bare.Get(), 1)[0] / (double{SIDE} * SIDE);
      sum += share / 6.;
      each = each && share >= 2. && share <= 9.;
      all += std::format(" {:.2f}", share);
    }
    const bool right = number.strands == 5000 && sum >= 3. && sum <= 7. && each;
    Report(right != fault, std::format("T6 {}{}: {} strands {:.3f} mm wide leave{} % bare, {:.2f} % in the mean", fault ? "fault " : "", name, number.strands, 1000. * number.width, all, sum));
  };
  run(tools.good, "a sheet at 0 to 75 degrees", false);
  Maker wide(tools.gpu, tools.Fault("width_as_radius", "rt_hair_points.cs_6_5.hlsl", {{"0.5f * width * HairThinness(place)", "width * HairThinness(place)"}}));
  run(&wide, "the width as the radius", true);

  // T7.
  std::array<std::vector<std::array<uint32_t, 4>>, 2> read;
  for (size_t kind = 0; kind < 2; ++kind) {
    const uint32_t strands = kind == 0 ? 45000 : 10000;
    const Resource points = tools.gpu->Buffer(uint64_t{strands} * HAIR_POINTS * 16);
    tools.good->Points(walk.places.Get(), corners, strands, kind == 0 ? 1e-4f : 3e-4f, 0.004f, points.Get());
    read[kind] = tools.gpu->Read<std::array<uint32_t, 4>>(points.Get(), size_t{strands} * HAIR_POINTS);
  }
  size_t other = 0;
  size_t same_radius = 0;
  for (size_t place = 0; place < read[1].size(); ++place) {
    other += std::equal(read[1][place].begin(), read[1][place].begin() + 3, read[0][place].begin()) ? 0 : 1;
    same_radius += read[1][place][3] == read[0][place][3] ? 1 : 0;
  }
  // A second mesh behind the first: its strands from 4,000 on, its corners behind 300 strange ones.
  std::vector<HairCorner> behind(300, HairCorner{.place = {9.f, 9.f, 9.f}, .texture_place = {0.f, 0.f}, .normal = {1.f, 0.f, 0.f}});
  std::ranges::copy(corners, std::back_inserter(behind));
  const Resource moved_walk = tools.gpu->Buffer(uint64_t{14000} * HAIR_POINTS * 8);
  tools.gpu->list->CopyBufferRegion(moved_walk.Get(), uint64_t{4000} * HAIR_POINTS * 8, walk.places.Get(), 0, uint64_t{10000} * HAIR_POINTS * 8);
  tools.gpu->Finish();
  const Resource moved = tools.gpu->Buffer(uint64_t{14000} * HAIR_POINTS * 16);
  tools.good->Points(moved_walk.Get(), behind, 10000, 3e-4f, 0.004f, moved.Get(), 4000, 300);
  const std::vector<std::array<uint32_t, 4>> second = tools.gpu->Read<std::array<uint32_t, 4>>(moved.Get(), size_t{14000} * HAIR_POINTS);
  Report(std::equal(read[1].begin(), read[1].end(), second.begin() + (4000 * HAIR_POINTS)) && std::ranges::all_of(std::span(second).first(4000 * HAIR_POINTS), [](const std::array<uint32_t, 4>& point) { return point == std::array<uint32_t, 4>{}; }),
         "T7 a second mesh behind the first: the same points");
  Report(other == 0 && same_radius == 0, std::format("T7 the first 10,000 of 45,000 strands: {} places other than the 10,000 run's, {} radii the same", other, same_radius));
}

void PartNumber() {
  // 50 mm a strand; a sixth of the throws in holes.
  const std::vector<HairBlock> sums(HAIR_STRANDS / HAIR_BLOCK, HairBlock{.throws = 1200, .hits = 1000, .micrometres = 1024 * 50000});
  struct Case {
    const char* name;
    double hair;  // m2
    float pixel;
    uint32_t room;
    float factor;
    double strands;
    double width;  // 0: the game's hair stays
  };
  const std::array<Case, 11> cases = {{{"200 cm2 close", 0.02, 0.f, HAIR_STRANDS, 1.f, 10000., 0.12e-3},
                                       {"half a pixel wide", 0.02, 0.5e-3f, HAIR_STRANDS, 1.f, 4800., 0.25e-3},
                                       {"far: at most a pixel", 0.02, 1e-3f, HAIR_STRANDS, 5.f, 1200., 1e-3},
                                       {"a common factor", 0.02, 0.f, HAIR_STRANDS, 2.f, 5000., 0.24e-3},
                                       {"a factor past the widest", 0.02, 0.f, HAIR_STRANDS, 10.f, 3000., 0.4e-3},
                                       {"little room", 0.02, 0.f, 4000, 1.f, 4000., 0.3e-3},
                                       {"too little room", 0.02, 0.f, 2900, 1.f, 0., 0.},
                                       {"the most strands", 0.5, 0.f, HAIR_STRANDS, 1.f, HAIR_STRANDS, 3. * 0.5 / (HAIR_STRANDS * 0.05)},
                                       {"a mesh past the widest", 1., 0.f, HAIR_STRANDS, 1.f, 0., 0.},
                                       {"five strands", 0.98e-5, 0.f, HAIR_STRANDS, 1.f, 5., 3. * 0.98e-5 / 0.25},
                                       {"no hair", 0., 0.f, HAIR_STRANDS, 1.f, 0., 0.}}};
  for (const Case& own : cases) {
    const HairNumber number = HairCount(sums, static_cast<float>(own.hair * 1.2), own.pixel, own.room, own.factor);
    Report(std::abs(number.strands - own.strands) <= 1. && std::abs(number.width - own.width) <= own.width * 1e-3, std::format("T8 {}: {} strands {:.4f} mm wide, asked {} and {:.4f}", own.name, number.strands, 1000. * number.width, own.strands, 1000. * own.width));
  }
  std::vector<HairBlock> uneven = sums;
  uneven[0].micrometres = 0;  // dead strands cover nothing
  uneven[1].micrometres *= 2;
  const HairNumber number = HairCount(uneven, 0.02f * 1.2f, 0.f, HAIR_STRANDS, 1.f);
  const HairNumber thin = HairCount(sums, 1e-9f, 0.f, HAIR_STRANDS, 1.f);
  const HairNumber dead = HairCount(std::vector<HairBlock>(4, HairBlock{.throws = 9216}), 0.02f, 0.f, HAIR_STRANDS, 1.f);
  Report(std::abs(static_cast<int>(number.strands) - 10000) <= 1 && std::abs(number.width - 0.12e-3) <= 1e-7 && thin.strands == 1 && thin.width == HAIR_LEAST_WIDTH && dead.strands == 0 && dead.width == 0.f,
         std::format("T8 blocks unlike each other {} strands {:.4f} mm; a speck {} of {:.3f} mm; every throw in a hole {}", number.strands, 1000. * number.width, thin.strands, 1000. * thin.width, dead.strands));
}

void PartOdd(const Tools& tools) {
  constexpr uint32_t STRANDS = 4096;
  std::vector<HairCorner> good = Sheet(4, 4, 0.1, 0.1, 0.01);
  std::vector<HairCorner> odd = good;
  odd[4] = odd[3];                                // a triangle without area
  odd[10].texture_place = odd[9].texture_place;   // two of its corners at one place of the texture
  odd[20].place[1] = std::numeric_limits<float>::quiet_NaN();
  const std::vector<HairCorner> single(good.begin(), good.begin() + 3);
  Image holes = White(256);
  for (std::array<uint8_t, 4>& texel : holes.texels) texel[3] = 0;
  Image specks = holes;  // three texels wide, 64 apart: every step leads out of them
  for (size_t at = 0; at < specks.texels.size(); ++at) specks.texels[at][3] = (at % 64 < 3 && at / 256 % 64 < 3) ? 255 : 0;
  const Image coarse = White(128);
  struct Case {
    const char* name;
    const std::vector<HairCorner>* corners;
    const Image* image;
    float length;
    uint32_t strands;
    bool any;  // pieces expected
  };
  const Image white = White(256);
  const std::array<Case, 6> cases = {{{"broken triangles", &odd, &white, 0.06f, STRANDS, true},
                                      {"one triangle", &single, &white, 0.06f, STRANDS, true},
                                      {"all holes", &good, &holes, 0.06f, STRANDS, false},
                                      {"strands that end at their seeds", &good, &specks, 0.5f, STRANDS, false},
                                      {"a texture under 256 texels", &good, &coarse, 0.06f, STRANDS, false},
                                      {"no strands", &good, &white, 0.06f, 0, false}}};
  for (const Case& own : cases) {
    const HairMesh mesh = MakeHairMesh(*own.corners, std::vector<uint8_t>(own.corners->size() / 3, 1));
    const Field field = {own.image->width, own.image->height, std::vector<std::array<int16_t, 2>>(own.image->texels.size(), Stored(0.7))};
    const std::vector<HairCorner>& corners = *own.corners;
    const Walk walk = tools.good->Walks(mesh, corners, *own.image, field, own.length);
    const Resource points = tools.gpu->Buffer(uint64_t{STRANDS} * HAIR_POINTS * 16);
    tools.good->Points(walk.places.Get(), corners, own.strands, 1e-4f, 0.004f, points.Get());
    std::vector<uint32_t> third(STRANDS);
    for (uint32_t piece = 0; piece < STRANDS * HAIR_PIECES; piece += 3) third[piece / HAIR_PIECES] |= 1u << (piece % HAIR_PIECES);
    const Strips whole = tools.good->Triangles(points.Get(), own.strands, std::vector<uint32_t>(STRANDS));
    const Strips left_out = tools.good->Triangles(points.Get(), own.strands, third);
    const std::vector<std::array<float, 4>> read = tools.gpu->Read<std::array<float, 4>>(points.Get(), size_t{STRANDS} * HAIR_POINTS);
    size_t wrong = 0;
    size_t with_length = 0;
    for (size_t place = 0; place < read.size(); ++place) {
      wrong += std::ranges::all_of(read[place], [](float part) { return std::isfinite(part); }) ? 0 : 1;
      if (place < size_t{own.strands} * HAIR_POINTS && place % HAIR_POINTS != HAIR_PIECES && Length(Wide(read[place + 1].data()) - Wide(read[place].data())) > 1e-6) ++with_length;
    }
    for (const std::array<float, 3>& corner : whole.read) wrong += std::ranges::all_of(corner, [](float part) { return std::isfinite(part); }) ? 0 : 1;
    std::map<uint32_t, size_t> kept;
    for (size_t piece = 0; piece < left_out.numbers.size(); ++piece) kept[left_out.numbers[piece]] = piece;
    size_t others = kept.size() == left_out.numbers.size() ? 0 : 1;
    size_t asked = 0;
    for (size_t piece = 0; piece < whole.numbers.size(); ++piece) {
      const uint32_t number = whole.numbers[piece];
      if (((third[number / 16] >> (number % 16)) & 1) != 0) continue;
      ++asked;
      const auto found = kept.find(number);
      others += found != kept.end() && std::memcmp(&whole.read[piece * HAIR_PIECE_CORNERS], &left_out.read[found->second * HAIR_PIECE_CORNERS], size_t{HAIR_PIECE_CORNERS} * 12) == 0 ? 0 : 1;
    }
    const HairNumber number = HairCount(walk.blocks, mesh.area, 0.f, HAIR_STRANDS, 1.f);
    const bool right = wrong == 0 && whole.numbers.size() == with_length && (with_length != 0) == own.any && others == 0 && asked == left_out.numbers.size() && (number.strands != 0) == own.any;
    // "No strands" is about the passes: the mesh itself would give some.
    Report(right || (own.strands == 0 && wrong == 0 && whole.numbers.empty() && left_out.numbers.empty()), std::format("T9 {}: {} numbers not finite, {} pieces of {} with a length, every third left out: {} of {}, {} other than before; {} strands asked for", own.name, wrong, whole.numbers.size(), with_length, left_out.numbers.size(), asked, others, number.strands));
  }
  std::vector<HairCorner> many;
  for (uint32_t number = 0; number < HAIR_MOST_TRIANGLES + 1; ++number) many.insert(many.end(), single.begin(), single.end());
  // The front, its back and the front again: one.
  std::vector<HairCorner> doubled = single;
  for (const size_t corner : {0, 2, 1, 0, 1, 2}) doubled.push_back(single[corner]);
  const HairMesh once = MakeHairMesh(doubled, std::vector<uint8_t>(3, 1));
  const HairMesh second = MakeHairMesh(doubled, std::vector<uint8_t>{0, 1, 1});
  const float area = MakeHairMesh(single, std::vector<uint8_t>(1, 1)).area;
  Report(MakeHairMesh(many, std::vector<uint8_t>(many.size() / 3, 1)).triangles.empty() && MakeHairMesh({}, {}).triangles.empty() && MakeHairMesh(single, std::vector<uint8_t>(1, 0)).triangles.empty()
             && once.area == area && once.triangles[0].area_end == UINT32_MAX && second.area == area && second.triangles[0].area_end == 0 && second.triangles[1].area_end == UINT32_MAX,
         "T9 too many triangles, none, none that may grow: no mesh; front and back: the first that may grow");
}

// T10. A head's hair (a cap, and a lock down the neck that curls away from it) and beard, each drawn front and back as Attila's are: the
// strands stand on the outside. A beard's middle is not the head's, and the lock's own middle lies on its outside.
void PartHead(const Tools& tools) {
  const auto patch = [](std::array<double, 2> around, const std::function<std::array<double, 2>(double)>& down, std::vector<HairCorner>* corners) {
    constexpr uint32_t SQUARES = 24;
    const Vector radii = {0.078, 0.115, 0.098};  // the head: to the ear, the crown, the face
    const auto corner_at = [&](uint32_t x, uint32_t y) {
      const double u = static_cast<double>(x) / SQUARES;
      const double v = static_cast<double>(y) / SQUARES;
      const double turn = std::lerp(around[0], around[1], u) * PI / 180.;  // 0: the face
      const double fall = std::lerp(down(turn)[0], down(turn)[1], v) * PI / 180.;  // 0: the crown
      const Vector way = {std::sin(fall) * std::sin(turn), std::cos(fall), std::sin(fall) * std::cos(turn)};
      return HairCorner{.place = Narrow({way[0] * radii[0], way[1] * radii[1], way[2] * radii[2]}), .texture_place = {static_cast<float>(u), static_cast<float>(v)}, .normal = Narrow(Unit({way[0] / radii[0], way[1] / radii[1], way[2] / radii[2]}))};
    };
    for (uint32_t square = 0; square < SQUARES * SQUARES; ++square) {
      const uint32_t x = square % SQUARES;
      const uint32_t y = square / SQUARES;
      for (const HairCorner& corner : {corner_at(x, y), corner_at(x, y + 1), corner_at(x + 1, y), corner_at(x + 1, y), corner_at(x, y + 1), corner_at(x + 1, y + 1)}) corners->push_back(corner);
    }
  };
  std::vector<HairCorner> hair;
  patch({-180., 180.}, [](double turn) { return std::array{6., 85. - (30. * std::cos(turn))}; }, &hair);
  std::vector<HairCorner> lock = Sheet(8, 16, 0.08, 0.15, 0.);
  for (HairCorner& corner : lock) {
    const double down = corner.place[1];
    corner.place = Narrow({corner.place[0] - 0.04, -down, -0.11 - (1.3 * down * down)});
    corner.normal = Narrow(Unit({0., 2.6 * down, -1.}));
  }
  std::ranges::copy(lock, std::back_inserter(hair));
  std::vector<HairCorner> beard;
  patch({-100., 100.}, [](double) { return std::array{100., 150.}; }, &beard);

  constexpr uint32_t STRANDS = 8192;
  const Image image = White(256);
  const Field field = {256, 256, std::vector<std::array<int16_t, 2>>(image.texels.size(), Stored(PI / 2.))};
  for (const auto& [name, outside] : {std::pair{"hair", &hair}, std::pair{"beard", &beard}}) {
    for (const bool inside_first : {true, false}) {
      std::vector<HairCorner> both;
      for (size_t first = 0; first < outside->size(); first += 3) {
        for (const bool inside : {inside_first, !inside_first}) {
          for (const size_t corner : inside ? std::array<size_t, 3>{0, 2, 1} : std::array<size_t, 3>{0, 1, 2}) {
            both.push_back((*outside)[first + corner]);
            for (float& axis : both.back().normal) axis = inside ? -axis : axis;
          }
        }
      }
      const auto run = [&](const auto& mesh, const char* fault) {
        size_t right = 0;
        for (size_t number = 0; number < mesh.triangles.size(); ++number) {
          const bool stands = mesh.triangles[number].area_end != (number == 0 ? 0u : mesh.triangles[number - 1].area_end);
          right += stands == ((number % 2 == 1) == inside_first) ? 1 : 0;
        }
        const Walk walk = tools.good->Walks(mesh, both, image, field, 0.06f);
        const Resource points = tools.gpu->Buffer(uint64_t{STRANDS} * HAIR_POINTS * 16);
        tools.good->Points(walk.places.Get(), both, STRANDS, 1e-4f, 0.004f, points.Get());
        const std::vector<std::array<float, 4>> read = tools.gpu->Read<std::array<float, 4>>(points.Get(), size_t{STRANDS} * HAIR_POINTS);
        // The middle of each strand against the sheet there, on the outside's own normal. By the formula 6 to 8 % dip under it: the
        // lowest ones, by their waves and by the rounding off.
        size_t judged = 0;
        size_t under = 0;
        for (size_t strand = 0; strand < STRANDS; ++strand) {
          if (WalkedShare(walk, strand) < 0.5) continue;
          const size_t middle = (strand * HAIR_POINTS) + (HAIR_POINTS / 2);
          const HairCorner& on = (*outside)[((walk.stored[middle][0] & 0xFFFF) / 2) * size_t{3}];
          ++judged;
          under += Dot(Wide(read[middle].data()) - PlaceOf(walk.stored[middle], both), Wide(on.normal.data())) < 0. ? 1 : 0;
        }
        const double share = static_cast<double>(under) / static_cast<double>(std::max<size_t>(judged, 1));
        Report((right == mesh.triangles.size() && judged > STRANDS / 2 && share <= 0.10) == (fault == nullptr), std::format("T10 {}{}{}, {} first: {} of {} triangles as they should stand, {:.1f} % of {} strands under the sheet", fault != nullptr ? "fault " : "", fault != nullptr ? fault : "", name, inside_first ? "the inside" : "the outside", right, mesh.triangles.size(), 100. * share, judged));
      };
      const std::vector<uint8_t> grows(both.size() / 3, 1);
      run(MakeHairMesh(both, grows), nullptr);
      if (inside_first) run(fault_first_side::MakeHairMesh(both, grows), "the first side stands: ");
      if (inside_first && outside == &hair) run(fault_own_middle::MakeHairMesh(both, grows), "each piece's own centre: ");
    }
  }
}

// Without the debug layer: what each step takes for a mesh's 131,072 strands and for 2,000,000 pieces. Other jobs may run beside it.
void PartTimes(gpu::Device* gpu, Maker* maker) {
  const D3D12_QUERY_HEAP_DESC desc = {.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP, .Count = 2};
  ComPtr<ID3D12QueryHeap> stamps;
  ComPtr<ID3D12CommandQueue> queue;  // of the same kind as gpu.hpp's: the same clock
  const D3D12_COMMAND_QUEUE_DESC direct = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  uint64_t frequency = 1;
  if (FAILED(gpu->device->CreateQueryHeap(&desc, IID_PPV_ARGS(&stamps))) || FAILED(gpu->device->CreateCommandQueue(&direct, IID_PPV_ARGS(&queue))) || FAILED(queue->GetTimestampFrequency(&frequency))) gpu::Fail("time stamps");
  const Resource ticks = gpu->Buffer(16, D3D12_HEAP_TYPE_READBACK);
  std::vector<std::string> open;
  const auto read = [&] {
    if (open.empty()) return;
    void* mapped = nullptr;
    ticks->Map(0, nullptr, &mapped);
    const auto* const both = static_cast<const uint64_t*>(mapped);
    std::printf("told %-9s %8.2f ms\n", open[0].c_str(), 1000. * static_cast<double>(both[1] - both[0]) / static_cast<double>(frequency));
    ticks->Unmap(0, nullptr);
    open.clear();
  };
  maker->stamp = [&](const char* pass, bool before) {
    if (before) {
      read();
    } else {
      const D3D12_RESOURCE_BARRIER done = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
      gpu->list->ResourceBarrier(1, &done);
    }
    gpu->list->EndQuery(stamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, before ? 0 : 1);
    if (before) return;
    gpu->list->ResolveQueryData(stamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, ticks.Get(), 0);
    open = {pass};
  };
  const Image image = PaintedHair(1024);
  const std::vector<HairCorner> corners = Sheet(40, 40, 0.3, 0.3, 0.02);
  const HairMesh mesh = MakeHairMesh(corners, std::vector<uint8_t>(corners.size() / 3, 1));
  const Field field = maker->Direction(image);
  const Walk walk = maker->Walks(mesh, corners, image, field, 0.06f);
  // 2,000,000 pieces: one mesh whole, a second one's first strands after it.
  constexpr uint32_t ALL = (2000000 + HAIR_PIECES - 1) / HAIR_PIECES;
  const Resource kept = gpu->Buffer(uint64_t{ALL} * HAIR_POINTS * 8);
  gpu->list->CopyBufferRegion(kept.Get(), 0, walk.places.Get(), 0, uint64_t{HAIR_STRANDS} * HAIR_POINTS * 8);
  gpu->list->CopyBufferRegion(kept.Get(), uint64_t{HAIR_STRANDS} * HAIR_POINTS * 8, walk.places.Get(), 0, uint64_t{ALL - HAIR_STRANDS} * HAIR_POINTS * 8);
  gpu->Finish();
  const Resource points = gpu->Buffer(uint64_t{ALL} * HAIR_POINTS * 16);
  maker->Points(kept.Get(), corners, HAIR_STRANDS, 1e-4f, 0.004f, points.Get());
  std::vector<HairCorner> beside = corners;
  for (HairCorner& corner : beside) corner.place[2] += 0.1f;
  maker->Points(kept.Get(), beside, ALL - HAIR_STRANDS, 1e-4f, 0.004f, points.Get(), HAIR_STRANDS);
  const Strips strips = maker->Triangles(points.Get(), ALL, std::vector<uint32_t>(ALL), false);
  const RayScene scene(gpu, strips, maker->stamp);
  read();
  const auto megabytes = [](uint64_t bytes) { return static_cast<double>(bytes) / 1e6; };
  std::printf("told %zu pieces: points %.0f MB, corners %.0f MB (room for all), scratch %.0f MB, structure %.0f MB, packed %.0f MB\n", strips.numbers.size(), megabytes(uint64_t{ALL} * HAIR_POINTS * 16),
              megabytes(uint64_t{ALL} * HAIR_PIECES * HAIR_PIECE_CORNERS * 12), megabytes(scene.bytes[0]), megabytes(scene.bytes[1]), megabytes(scene.bytes[2]));
}

template <typename Element>
std::vector<Element> FileOf(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) gpu::Fail("no " + path);
  const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  std::vector<Element> elements(bytes.size() / sizeof(Element));
  std::memcpy(elements.data(), bytes.data(), elements.size() * sizeof(Element));
  return elements;
}

// A mesh from files (HairCorner a corner; R8G8B8A8 texels, `side` a row) as strands into a file: 16 places + radii a strand, then the
// texture place of each and the sheet's normal there. For a picture: nothing is judged.
void MakeFrom(gpu::Device* gpu, Maker* maker, std::span<char* const> arguments) {
  const std::vector<HairCorner> corners = FileOf<HairCorner>(arguments[0]);
  Image image = {.width = static_cast<uint32_t>(std::stoul(arguments[2])), .texels = FileOf<std::array<uint8_t, 4>>(arguments[1])};
  image.height = static_cast<uint32_t>(image.texels.size() / image.width);
  const HairMesh mesh = MakeHairMesh(corners, std::vector<uint8_t>(corners.size() / 3, 1));
  if (mesh.triangles.empty()) gpu::Fail("no mesh");
  const Walk walk = maker->Walks(mesh, corners, image, maker->Direction(image), std::stof(arguments[3]));
  const HairNumber number = HairCount(walk.blocks, mesh.area, std::stof(arguments[5]), HAIR_STRANDS, 1.f);
  std::printf("told %u strands %.3f mm wide\n", number.strands, 1000. * number.width);
  if (number.strands == 0) return;
  const Resource points = gpu->Buffer(uint64_t{number.strands} * HAIR_POINTS * 16);
  maker->Points(walk.places.Get(), corners, number.strands, number.width, std::stof(arguments[4]), points.Get());
  const std::vector<std::array<float, 4>> read = gpu->Read<std::array<float, 4>>(points.Get(), size_t{number.strands} * HAIR_POINTS);
  std::vector<std::array<float, 2>> texture_places(read.size());
  std::vector<std::array<float, 3>> normals(read.size());
  for (size_t place = 0; place < read.size(); ++place) {
    const HairCorner* const own = &corners[(walk.stored[place][0] & 0xFFFF) * size_t{3}];
    const float b = static_cast<float>(walk.stored[place][0] >> 16) / 65535.f;
    const float c = static_cast<float>(walk.stored[place][1] & 0xFFFF) / 65535.f;
    for (size_t axis = 0; axis < 2; ++axis) texture_places[place][axis] = (own[0].texture_place[axis] * (1.f - b - c)) + (own[1].texture_place[axis] * b) + (own[2].texture_place[axis] * c);
    normals[place] = Narrow(Unit((Wide(own[0].normal.data()) * (1. - b - c)) + (Wide(own[1].normal.data()) * b) + (Wide(own[2].normal.data()) * c)));
  }
  std::ofstream file(arguments[6], std::ios::binary);
  file.write(reinterpret_cast<const char*>(read.data()), static_cast<std::streamsize>(read.size() * 16));
  file.write(reinterpret_cast<const char*>(texture_places.data()), static_cast<std::streamsize>(texture_places.size() * 8));
  file.write(reinterpret_cast<const char*>(normals.data()), static_cast<std::streamsize>(normals.size() * 12));
}

}  // namespace

int main(int argc, char** argv) {
  const std::string kind = argc > 5 ? argv[5] : "";
  if ((kind != "check" || argc != 6) && (kind != "report" || argc != 6) && (kind != "make" || argc != 13)) {
    std::printf("usage: hair_strands.exe <repository> <dxc folder> <RTXCR-Geometry-Library> <scratch folder> check | report\n"
                "  | make <corners> <texels> <texels a row> <strand length> <height> <pixel> <out> (metres)\n");
    return 2;
  }
  if (kind == "check") {
    ComPtr<ID3D12Debug> layer;
    if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)))) gpu::Fail("no debug layer");
    layer->EnableDebugLayer();
  }
  gpu::Device gpu(argv[2]);
  const std::string helper = std::string(argv[1]) + "\\src\\games\\twattila\\dlaa_helper";
  Maker good(&gpu, helper);
  if (kind == "report") {
    PartTimes(&gpu, &good);
    return 0;
  }
  if (kind == "make") {
    MakeFrom(&gpu, &good, std::span(argv, static_cast<size_t>(argc)).subspan(6));
    return 0;
  }
  ComPtr<ID3D12InfoQueue> messages;
  if (FAILED(gpu.device.As(&messages))) gpu::Fail("no debug layer's messages");
  const Tools tools = {.gpu = &gpu, .helper = helper, .test = std::string(argv[1]) + "\\test\\tw_hair_strands", .library = argv[3], .scratch = argv[4], .good = &good};
  PartDirection(tools);
  PartWalk(tools);
  PartPort(tools);
  PartStrips(tools);
  PartHits(tools, 3e-3);
  PartHits(tools, 2e-5);
  PartCover(tools);
  PartNumber();
  PartOdd(tools);
  PartHead(tools);

  size_t errors = 0;
  for (uint64_t index = 0; index < messages->GetNumStoredMessages(); ++index) {
    SIZE_T size = 0;
    messages->GetMessage(index, nullptr, &size);
    std::vector<uint8_t> bytes(size);
    auto* const message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
    messages->GetMessage(index, message, &size);
    if (message->Severity > D3D12_MESSAGE_SEVERITY_ERROR) continue;
    if (++errors <= 5) std::printf("  %s\n", message->pDescription);
  }
  Report(errors == 0, std::format("T9 the debug layer: {} errors", errors));
  std::printf("%s\n", (failures == 0 && skipped == 0) ? "ALL OK" : std::format("FAILED: {}, SKIPPED: {}", failures, skipped).c_str());
  return (failures == 0 && skipped == 0) ? 0 : 1;
}
