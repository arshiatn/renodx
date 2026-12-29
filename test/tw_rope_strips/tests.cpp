/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ropes in the rays (rt_rope_strips.hlsl, rt_scene.hlsli RopeAhead and HitSurfacePoint): made-up ropes as the game draws them, a ribbon turned
// to its camera, through the helper's own shaders and ray loops, against NVIDIA's library and a round rope worked out here in double.
//   corners   2,000 pieces against RTXCR's convertToDisjointOrthogonalTriangleStrips, near the map's middle (1e-6 m) and 1 km out (2e-4 m).
//   places    twelve corners a piece and a point at each joint, nothing past them; what the game cut off is left out, its neighbours stay.
//   width     what rays see of a rope from 10,000 sides, 1 km out: .98 to 1.02 of its width in the mean, each .78 to 1.12; none past its end.
//   headings  one steep stay for 12 places of the camera: the same strips, its shadow's width changes by 2 % at most.
//   start     the sun's rays from the drawn ribbon at 5, 30 and 100 m (PixelSunStart, 24 bits of depth, 1 km out), each rope with another one
//             10 cm beside it: dark at most 1 point more often than on round ropes, and at most 1 point less often.
//   between   ropes 5 cm before sails darken them as round ones do (1 point, over 256 ropes and suns); a wall darkens the rope.
//   surface   the hit's place stands on the round body (2e-4 m), its light under random suns is the round one's (2 % in the mean of the differences).
//   picture   what a path reads at the hit (rt_hit_decoded.hlsl), of ropes on a ship turned by 40 degrees whose corners hold the game's words: a frame in
//             the ship's own space, its normal away from the camera (3926A823). The round normal (its light within 2 %) and the picture's place (.01).
// The bars of width, headings and start stood before the code did. Every planted fault must fail its own cell; so must the game's ribbon in the
// rays (width, headings). tests.exe <repository> <folder of dxcompiler.dll> <scratch folder>; with RTXCR_GEOMETRY the corners' cell runs.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <limits>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/hit_textures.h"
#include "../../src/games/twattila/rt_material_forms.h"
#include "../../src/games/twattila/rt_material_inputs.hpp"
#include "../tw_ray_scene.hpp"
#include "../tw_rt_neeat/gpu.hpp"
#include "rt_corner_places.h"
#include "rt_hair_strands.h"

#ifdef RTXCR_GEOMETRY
#include <CurveTessellation.h>
#endif

namespace {

using namespace twattila::dlaa_helper;
using gpu::ComPtr;
using Resource = ComPtr<ID3D12Resource>;
using Real = std::array<double, 3>;
using Corner = std::array<float, 4>;

constexpr double RADIUS = 0.031;  // the game's ropes, metres
constexpr double STORED = RADIUS * HAIR_STORED_RADIUS;
constexpr uint32_t PIECES = 8;  // of one rope here
constexpr uint32_t WIDTH_RAYS = 1024;
constexpr Real FAR_EYE = {700., 40., -714.};

int failures = 0;
bool Report(bool right, bool fault, const std::string& what) {
  std::printf("%s %s%s\n", (right != fault) ? "ok  " : "FAIL", fault ? "fault " : "", what.c_str());
  failures += (right != fault) ? 0 : 1;
  return right;
}

Real operator+(const Real& a, const Real& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Real operator-(const Real& a, const Real& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Real operator*(const Real& a, double b) { return {a[0] * b, a[1] * b, a[2] * b}; }
double Dot(const Real& a, const Real& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Real Cross(const Real& a, const Real& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
double Length(const Real& a) { return std::sqrt(Dot(a, a)); }
Real Unit(const Real& a) { return a * (1. / Length(a)); }
std::array<float, 3> Single(const Real& a) { return {static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])}; }
Real Wide(const float* a) { return {a[0], a[1], a[2]}; }
template <typename Random>
Real AnyWay(Random* random) {
  std::normal_distribution<double> part;
  return Unit({part(*random), part(*random), part(*random)});
}

// A rope's joints. The middle hangs `sag` metres below the straight line.
using Line = std::vector<Real>;
Line Rope(const Real& from, const Real& to, double sag, uint32_t pieces = PIECES) {
  Line line;
  for (uint32_t joint = 0; joint <= pieces; ++joint) {
    const double share = static_cast<double>(joint) / pieces;
    line.push_back(from + ((to - from) * share) - Real{0., 4. * sag * share * (1. - share), 0.});
  }
  return line;
}
// Its ribbon as the game's vertex shaders turn it (3926A823): at each joint a pair across the rope, square to the way to the camera.
Real RibbonAcross(const Line& line, size_t joint, const Real& camera) {
  const Real along = Unit(line[std::min(joint + 1, line.size() - 1)] - line[(joint == 0) ? 0 : joint - 1]);
  return Unit(Cross(along, camera - line[joint]));
}
void AddRibbon(std::vector<Corner>* corners, const Line& line, const Real& camera) {
  std::vector<Corner> strip;
  for (size_t joint = 0; joint < line.size(); ++joint) {
    const Real across = RibbonAcross(line, joint, camera) * RADIUS;
    for (const Real& place : {line[joint] - across, line[joint] + across}) {
      const auto single = Single(place);
      strip.push_back({single[0], single[1], single[2], 0.f});
    }
  }
  for (size_t triangle = 0; triangle + 2 < strip.size(); ++triangle) corners->insert(corners->end(), {strip[triangle], strip[triangle + 1], strip[triangle + 2]});
}

struct Way {
  std::array<float, 3> origin;
  float depth;
  std::array<float, 3> direction;
  float reach;
  std::array<float, 3> across;
  float range;
};
struct Answer {
  std::array<float, 3> origin;
  uint32_t occluded;
  std::array<float, 3> position;
  uint32_t record;
  std::array<float, 3> normal;
  float ray_t;
};

struct Kernels {
  std::string name;
  gpu::Pass strips;
  gpu::Pass widths;
  gpu::Pass rays;
};

enum class Form { STRIPS, RIBBON, STRIPS_AS_SOLIDS };
struct RopeScene {
  Resource source;  // the ribbons, as the add-on's piece
  Resource own;     // the helper's: strips, points, what is solid
  uint32_t pieces = 0;
  uint32_t ropes = 0;
  uint32_t own_corners = 0;
  Resource records;
  std::vector<Resource> kept;
  Resource top;
  uint32_t Points() const { return pieces * HAIR_PIECE_CORNERS; }
};

class Lab {
 public:
  Lab(gpu::Device* device, std::string test, std::string helper, std::string scratch)
      : gpu(device), test_(std::move(test)), helper_(helper), variants_(std::move(helper), std::move(scratch)), position_pool_(device->Buffer(uint64_t{CORNER_PLACES_OFFSET} + 256)) {}

  Kernels Make(const std::string& name, tw_ray_scene::Files changes, const std::string& define = "") {
    // Together, for each finds the others beside itself.
    for (const char* file : {"rt_rope_strips.hlsl", "rt_scene_data.hlsli", "rt_scene.hlsli", "rt_crossed_strips.hlsli", "rt_hair_strands.h"}) changes.try_emplace(file);
    const std::string folder = variants_.Copy(changes);
    std::vector<std::string> flags = {"-I", folder, "-I", helper_, "-D", "RT_SCENE=\"rt_scene.hlsli\"", "-D", "RT_CAMERA=\"rt_camera.hlsli\""};
    if (!define.empty()) flags.insert(flags.end(), {"-D", define});
    const std::string rays = test_ + "\\rope_tests.hlsl";
    return {.name = name, .strips = gpu->Compile(folder + "\\rt_rope_strips.hlsl", "main", flags), .widths = gpu->Compile(rays, "Widths", flags), .rays = gpu->Compile(rays, "Rays", flags)};
  }

  // The paths' own reading of a hit, recorder builds' kernel.
  gpu::Pass Reader(tw_ray_scene::Files changes) {
    for (const char* file : {"rt_hit_decoded.hlsl", "rt_path.hlsli", "rt_material_hits.hlsli"}) changes.try_emplace(file);
    const std::string folder = variants_.Copy(changes);
    return gpu->Compile(folder + "\\rt_hit_decoded.hlsl", "main",
                        {"-T", "cs_6_6", "-I", folder, "-I", helper_, "-I", helper_ + "\\..\\..\\..\\..\\build\\downloads\\rtxdi\\extracted\\RTXDI-Library-b67f61cd\\Include", "-D", "PATH_REGIR", "-D", "RT_HIT_MATERIALS"});
  }

  // The ribbons, one behind the other, `thing_pieces` a rope, through the pass, then its structure, `eye` in its middle, with solid triangles beside it.
  RopeScene Build(Kernels* kernels, const std::vector<Corner>& ribbons, uint32_t thing_pieces, const Real& eye, Form form = Form::STRIPS, const std::vector<std::array<Real, 3>>& solids = {}) {
    RopeScene scene;
    scene.pieces = static_cast<uint32_t>(ribbons.size() / 6);
    scene.ropes = scene.pieces / thing_pieces;
    const uint32_t solid_corners = scene.Points() + scene.pieces + scene.ropes;
    constexpr uint32_t SPARE = 64;
    scene.own_corners = solid_corners + (static_cast<uint32_t>(solids.size()) * 3) + SPARE;
    std::vector<Corner> own(scene.own_corners, {-1.f, -2.f, -3.f, -4.f});
    for (size_t corner = 0; corner < solids.size() * 3; ++corner) {
      const auto place = Single(solids[corner / 3][corner % 3]);
      own[solid_corners + corner] = {place[0], place[1], place[2], 0.f};
    }
    const Resource first = gpu->Upload(own.data(), own.size() * sizeof(Corner));
    const Resource ribbon_upload = gpu->Upload(ribbons.data(), ribbons.size() * sizeof(Corner));
    scene.own = gpu->Buffer(own.size() * sizeof(Corner));
    scene.source = gpu->Buffer(ribbons.size() * sizeof(Corner));
    gpu->list->CopyBufferRegion(scene.own.Get(), 0, first.Get(), 0, own.size() * sizeof(Corner));
    gpu->list->CopyBufferRegion(scene.source.Get(), 0, ribbon_upload.Get(), 0, ribbons.size() * sizeof(Corner));
    // Where each record's corners start, and that they lie in order.
    const uint32_t ribbon_place = CORNER_STREAMED_PIECE << CORNER_PIECE_SHIFT;
    const std::array<uint32_t, 4> places = {(form == Form::RIBBON) ? ribbon_place : 0u, CORNERS_IN_ORDER, solid_corners, CORNERS_IN_ORDER};
    const Resource places_upload = gpu->Upload(places.data(), sizeof(places));
    gpu->list->CopyBufferRegion(position_pool_.Get(), CORNER_PLACES_OFFSET, places_upload.Get(), 0, sizeof(places));
    constexpr uint32_t RECORD_STRIPS = 512;
    constexpr uint32_t RECORD_ENTRY = 4096;
    const std::array<uint32_t, 8> records = {0u, CORNER_STATIC_TRIANGLES, (form == Form::RIBBON) ? 0u : (RECORD_STRIPS | RECORD_ENTRY) << 16, 0u, 0u, CORNER_STATIC_TRIANGLES, 0u, 0u};
    scene.records = gpu->Upload(records.data(), sizeof(records));
    gpu->Finish();

    gpu->Bind(&kernels->strips, {{std::format("scene_pieces[{}]", CORNER_STREAMED_PIECE), {.resource = scene.source.Get(), .elements = static_cast<UINT>(ribbons.size() * 4)}},
                                 {"vertices_written", {.resource = scene.own.Get(), .elements = scene.own_corners * 4}}});
    gpu->Set(&kernels->strips, "Dispatch", "source", ribbon_place);
    gpu->Set(&kernels->strips, "Dispatch", "pieces", scene.pieces);
    gpu->Set(&kernels->strips, "Dispatch", "thing_pieces", thing_pieces);
    gpu->Set(&kernels->strips, "Dispatch", "strips", 0u);
    gpu->Set(&kernels->strips, "Dispatch", "points", scene.Points());
    gpu->Dispatch(&kernels->strips, (scene.pieces + 63) / 64, 1, 1);
    gpu->Finish();

    // rt_d3d12.hpp GeometryFlags and its instances' masks: the ropes ask and stand with the cut-outs; what is solid does not.
    const bool asks = form == Form::STRIPS;
    const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
      gpu->device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = sizes.ResultDataMaxSizeInBytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
      Resource built;
      if (FAILED(gpu->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&built)))) gpu::Fail("ray structure");
      const Resource working = gpu->Buffer(sizes.ScratchDataSizeInBytes);
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC work = {.DestAccelerationStructureData = built->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = working->GetGPUVirtualAddress()};
      gpu->list->BuildRaytracingAccelerationStructure(&work, 0, nullptr);
      gpu->Finish();
      scene.kept.push_back(built);
      return built->GetGPUVirtualAddress();
    };
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instances;
    const auto add = [&](D3D12_GPU_VIRTUAL_ADDRESS corners, uint32_t count, bool asked, UINT record, UINT mask) {
      const D3D12_RAYTRACING_GEOMETRY_DESC mesh = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                                                   .Flags = asked ? D3D12_RAYTRACING_GEOMETRY_FLAG_NONE : D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
                                                   .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = count, .VertexBuffer = {.StartAddress = corners, .StrideInBytes = sizeof(Corner)}}};
      const D3D12_GPU_VIRTUAL_ADDRESS bottom = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &mesh});
      const auto from_eye = Single(eye * -1.);
      instances.push_back({.Transform = {{1.f, 0.f, 0.f, from_eye[0]}, {0.f, 1.f, 0.f, from_eye[1]}, {0.f, 0.f, 1.f, from_eye[2]}}, .InstanceID = record, .InstanceMask = mask, .AccelerationStructure = bottom});
    };
    constexpr UINT SOLID_INSTANCE = 0x01;
    constexpr UINT CUT_OUT_INSTANCE = 0x40;
    if (form == Form::RIBBON) {
      add(scene.source->GetGPUVirtualAddress(), static_cast<uint32_t>(ribbons.size()), false, 0, SOLID_INSTANCE);
    } else {
      add(scene.own->GetGPUVirtualAddress(), scene.Points(), asks, 0, asks ? CUT_OUT_INSTANCE : SOLID_INSTANCE);
    }
    if (!solids.empty()) add(scene.own->GetGPUVirtualAddress() + (uint64_t{solid_corners} * sizeof(Corner)), static_cast<uint32_t>(solids.size() * 3), false, 1, SOLID_INSTANCE);
    const Resource list = gpu->Upload(instances.data(), instances.size() * sizeof(instances[0]));
    build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = static_cast<UINT>(instances.size()), .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = list->GetGPUVirtualAddress()});
    scene.top = scene.kept.back();
    return scene;
  }

  std::vector<Corner> Own(const RopeScene& scene) { return gpu->Read<Corner>(scene.own.Get(), scene.own_corners); }

  // rt_hit_decoded.hlsl's.
  struct Asked {
    std::array<float, 3> origin;
    float reach;
    std::array<float, 3> direction;
    uint32_t last_scene;
  };
  struct Decoded {
    std::array<float, 4> colour;
    std::array<std::array<float, 4>, 6> between;
    std::array<float, 3> shading;
    uint32_t form;
    std::array<uint32_t, 8> last;
  };
  struct HitCorner {
    std::array<uint32_t, 8> words;
  };
  // `corners`: the ribbons' words, a corner each. The colour map holds its own places: red across, green along.
  std::vector<Decoded> Pictures(gpu::Pass* reader, const RopeScene& scene, const std::vector<HitCorner>& corners, std::vector<Asked> rays) {
    struct HitSurface {
      uint32_t material, blend, flags, layout, rock_blends, first_vertex, first_value, instance_corners;
      std::array<uint32_t, 24> constants;
    };
    struct HitEntry {
      std::array<uint32_t, 16> instance;
      std::array<uint32_t, 4> surface;
      std::array<float, 12> rows;
    };
    struct HitMaterialRecord {
      uint32_t form;
      std::array<uint32_t, MATERIAL_MAPS> textures;
      uint32_t padding;
    };
    constexpr uint32_t TEXELS = 256;
    const std::array<HitSurface, 2> surfaces = {HitSurface{}, HitSurface{.layout = static_cast<uint32_t>(twattila::rt_material::Layout::ROPE), .instance_corners = scene.pieces / scene.ropes * 6}};
    const std::vector<HitEntry> entries(scene.ropes, HitEntry{.surface = {1}});
    HitMaterialRecord material = {.form = MATERIAL_KIND_ROPE};
    material.textures[MATERIAL_MAP_DIFFUSE] = 1;
    material.textures[MATERIAL_MAP_NORMAL] = 2;  // on its way: straight up
    const std::array<::HitTextureEntry, 3> textures = {::HitTextureEntry{}, {.descriptor = 0, .mips = 1, .size = TEXELS | (TEXELS << 16)}, {}};
    const std::array<uint32_t, 2> words = {1, 0};
    std::vector<std::array<float, 4>> texels;
    for (uint32_t texel = 0; texel < TEXELS * TEXELS; ++texel) texels.push_back({((texel % TEXELS) + 0.5f) / TEXELS, ((texel / TEXELS) + 0.5f) / TEXELS, 0.5f, 1.f});
    const Resource map = gpu->Texture(TEXELS, TEXELS, DXGI_FORMAT_R32G32B32A32_FLOAT);
    gpu->WriteTexture(map.Get(), texels.data(), 16);
    gpu->Finish();
    const size_t count = rays.size();
    std::vector<Resource> kept;
    const auto table = [&](const void* data, size_t rows, size_t stride) {
      kept.push_back(gpu->Upload(data, rows * stride));
      return gpu::View{.resource = kept.back().Get(), .elements = static_cast<UINT>(rows), .stride = static_cast<UINT>(stride)};
    };
    const std::array<uint32_t, 16> frame = {0xFFFFFFFFu};
    const Resource answers = gpu->Buffer(count * sizeof(Decoded));
    Ask(reader, scene, nullptr, 0, {{"rays", table(rays.data(), count * 8, 4)},
                                    {"answers", {.resource = answers.Get(), .elements = static_cast<UINT>(count), .stride = sizeof(Decoded)}},
                                    {"hit_surfaces", table(surfaces.data(), 2, sizeof(HitSurface))},
                                    {"hit_entries", table(entries.data(), entries.size(), sizeof(HitEntry))},
                                    {"hit_materials", table(&material, 1, sizeof(material))},
                                    {"hit_words", table(words.data(), 1, 8)},
                                    {"hit_moving_values", table(corners.data(), corners.size(), sizeof(HitCorner))},
                                    {"hit_frame", table(frame.data(), 1, 64)},
                                    {"hit_texture_table", table(textures.data(), 3, sizeof(textures[0]))},
                                    {"hit_texture_views", {.resource = map.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}}});
    gpu->Dispatch(reader, static_cast<uint32_t>(count), 1, 1);
    gpu->Finish();
    return gpu->Read<Decoded>(answers.Get(), count);
  }

  // Each way's share of the rope's width that Occluded and OccludedSolid see.
  std::vector<std::array<double, 2>> Widths(Kernels* kernels, const RopeScene& scene, std::vector<Way> ways) {
    ways.resize((ways.size() + 15) / 16 * 16, ways.back());
    const Resource upload = gpu->Upload(ways.data(), ways.size() * sizeof(Way));
    const Resource met = gpu->Buffer(ways.size() * 8);
    Ask(&kernels->widths, scene, upload.Get(), ways.size(), {{"widths", {.resource = met.Get(), .elements = static_cast<UINT>(ways.size()), .stride = 8}}});
    gpu->Dispatch(&kernels->widths, static_cast<uint32_t>(ways.size() / 16), 1, 1);
    gpu->Finish();
    std::vector<std::array<double, 2>> shares;
    for (const auto& [any, solid] : gpu->Read<std::array<uint32_t, 2>>(met.Get(), ways.size())) {
      const double each = ways[shares.size()].reach / (WIDTH_RAYS * RADIUS);
      shares.push_back({any * each, solid * each});
    }
    return shares;
  }

  // `camera`: its registers, for the starts out of the picture.
  std::vector<Answer> Rays(Kernels* kernels, const RopeScene& scene, std::vector<Way> ways, const std::array<float, 16>& camera = {}, const Real& eye = {}) {
    const size_t count = ways.size();
    ways.resize((count + 63) / 64 * 64, ways.back());
    const Resource upload = gpu->Upload(ways.data(), ways.size() * sizeof(Way));
    const Resource answers = gpu->Buffer(ways.size() * sizeof(Answer));
    Ask(&kernels->rays, scene, upload.Get(), ways.size(), {{"answers", {.resource = answers.Get(), .elements = static_cast<UINT>(ways.size()), .stride = sizeof(Answer)}}});
    gpu->Set(&kernels->rays, "Settings", "width", 3840u);
    gpu->Set(&kernels->rays, "Settings", "height", 2160u);
    gpu->Set(&kernels->rays, "Paths", "view_projection", camera);
    const auto from = Single(eye);
    gpu->Set(&kernels->rays, "Paths", "eye", std::array{from[0], from[1], from[2], 1.f});
    gpu->Dispatch(&kernels->rays, static_cast<uint32_t>(ways.size() / 64), 1, 1);
    gpu->Finish();
    return gpu->Read<Answer>(answers.Get(), count);
  }

  gpu::Device* gpu;

 private:
  void Ask(gpu::Pass* pass, const RopeScene& scene, ID3D12Resource* ways, size_t count, gpu::Views views) {
    views.insert({{"ways", {.resource = ways, .elements = static_cast<UINT>(count), .stride = sizeof(Way)}},
                  {"records", {.resource = scene.records.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = 2}},
                  {"position_pool", {.resource = position_pool_.Get(), .elements = (CORNER_PLACES_OFFSET + 256) / 4}},
                  {"scene_pieces[0]", {.resource = scene.own.Get(), .elements = scene.own_corners * 4}},
                  {std::format("scene_pieces[{}]", CORNER_STREAMED_PIECE), {.resource = scene.source.Get(), .elements = scene.pieces * 6 * 4}}});
    gpu->Bind(pass, views, scene.top->GetGPUVirtualAddress());
  }

  std::string test_;
  std::string helper_;
  tw_ray_scene::Variants variants_;
  Resource position_pool_;
};

// Whether a ray from `start` that has left every rope it began in meets another one (or the same one again): the ropes as round bodies with balls
// at their joints, `radius` thick. A start inside does not darken itself [NV: Falcor 2 lss_geometry.slang:668-673].
bool RoundDark(const std::vector<Line>& ropes, const Real& start, const Real& way) {
  std::vector<std::array<double, 2>> stays;
  const auto ball = [&](const Real& middle, std::array<double, 2>* stay) {
    const Real from = start - middle;
    const double b = Dot(from, way);
    const double root = (b * b) - Dot(from, from) + (RADIUS * RADIUS);
    if (root <= 0.) return;
    (*stay)[0] = std::min((*stay)[0], -b - std::sqrt(root));
    (*stay)[1] = std::max((*stay)[1], -b + std::sqrt(root));
  };
  for (const Line& line : ropes) {
    for (size_t piece = 0; piece + 1 < line.size(); ++piece) {
      std::array<double, 2> stay = {std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest()};
      ball(line[piece], &stay);
      ball(line[piece + 1], &stay);
      const double length = Length(line[piece + 1] - line[piece]);
      const Real along = (line[piece + 1] - line[piece]) * (1. / length);
      const Real from = start - line[piece];
      const double height = Dot(from, along);
      const double rise = Dot(way, along);
      const Real flat = from - (along * height);
      const Real flat_way = way - (along * rise);
      const double a = Dot(flat_way, flat_way);
      const double b = Dot(flat, flat_way);
      const double root = (b * b) - (a * (Dot(flat, flat) - (RADIUS * RADIUS)));
      if (root > 0. && a > 1e-15) {
        double in = (-b - std::sqrt(root)) / a;
        double out = (-b + std::sqrt(root)) / a;
        if (std::abs(rise) > 1e-12) {
          const double one = -height / rise;
          const double other = (length - height) / rise;
          in = std::max(in, std::min(one, other));
          out = std::min(out, std::max(one, other));
        } else if (height < 0. || height > length) {
          out = in;
        }
        if (in < out) stay = {std::min(stay[0], in), std::max(stay[1], out)};
      }
      if (stay[1] > 0. && stay[0] < stay[1]) stays.push_back(stay);
    }
  }
  std::ranges::sort(stays);
  double left = 0.;
  for (const auto& [in, out] : stays) {
    if (in > left) return true;
    left = std::max(left, out);
  }
  return false;
}

void Corners(Lab* lab, Kernels* kernels, bool fault = false) {
#ifdef RTXCR_GEOMETRY
  constexpr uint32_t COUNT = 2000;
  for (const bool far_out : {false, true}) {
    std::mt19937 random(7);
    std::uniform_real_distribution<double> part(-1., 1.);
    std::vector<Corner> ribbons;
    std::vector<Line> lines;
    std::vector<rtxcr::geometry::LineSegment> segments(COUNT);
    for (uint32_t piece = 0; piece < COUNT; ++piece) {
      const Real from = Real{part(random), part(random), part(random)} + (far_out ? FAR_EYE : Real{});
      lines.push_back(Rope(from, from + (AnyWay(&random) * (0.4 + (0.3 * part(random)))), 0., 1));
      AddRibbon(&ribbons, lines.back(), from + (AnyWay(&random) * 20.));
      for (size_t end = 0; end < 2; ++end) {
        const auto place = Single(lines.back()[end]);
        std::copy_n(place.begin(), 3, segments[piece].vertices[end].position);
        segments[piece].vertices[end].radius = static_cast<float>(RADIUS);
      }
    }
    std::vector<float> places(size_t{COUNT} * HAIR_PIECE_CORNERS * 3);
    std::vector<float> radii(size_t{COUNT} * HAIR_PIECE_CORNERS);
    rtxcr::geometry::convertToDisjointOrthogonalTriangleStrips(segments, COUNT, nullptr, places.data(), nullptr, nullptr, nullptr, radii.data());
    const std::vector<Corner> own = lab->Own(lab->Build(kernels, ribbons, 1, {}));
    double most = 0.;
    for (size_t number = 0; number < places.size(); ++number) {
      const double off = std::abs(double{own[number / 3][number % 3]} - places[number]);
      most = (off <= most) ? most : off;  // a NaN stays
    }
    Report(most <= (far_out ? 2e-4 : 1e-6), fault, std::format("corners {}: {} pieces {}, {:.2e} m off NVIDIA's at most", kernels->name, COUNT, far_out ? "1 km out" : "near the map's middle", most));
  }
#else
  std::printf("SKIPPED corners %s: no RTXCR-Geometry-Library\n", kernels->name.c_str());
  failures += fault ? 0 : 1;
#endif
}

void Places(Lab* lab, Kernels* kernels, bool fault = false) {
  std::vector<Line> lines;
  std::vector<Corner> ribbons;
  for (int rope = 0; rope < 3; ++rope) {
    lines.push_back(Rope({4. * rope, 1., 2.}, {(4. * rope) + 1., 3., 5.}, 0.2));
    AddRibbon(&ribbons, lines.back(), {0., 20., 0.});
  }
  // The second rope: one joint cut off, one torn far away. A joint is in the two pieces beside it.
  const auto spoil = [&](size_t joint, float x) {
    const size_t first = PIECES * 6;
    const size_t strip_corner = joint * 2;
    for (size_t triangle = 0; triangle < PIECES * 2; ++triangle) {
      for (size_t corner = 0; corner < 3; ++corner) {
        if (triangle + corner == strip_corner || triangle + corner == strip_corner + 1) ribbons[first + (triangle * 3) + corner][0] = x;
      }
    }
  };
  spoil(2, std::numeric_limits<float>::quiet_NaN());
  spoil(6, 1e9f);
  const RopeScene scene = lab->Build(kernels, ribbons, PIECES, {});
  const std::vector<Corner> own = lab->Own(scene);
  uint32_t standing = 0;
  uint32_t out = 0;
  uint32_t wrong = 0;
  for (uint32_t piece = 0; piece < scene.pieces; ++piece) {
    const bool cut = piece / PIECES == 1 && (piece % PIECES == 1 || piece % PIECES == 2 || piece % PIECES == 5 || piece % PIECES == 6);
    uint32_t finite = 0;
    uint32_t empty = 0;
    for (uint32_t corner = 0; corner < HAIR_PIECE_CORNERS; ++corner) {
      const Corner& place = own[(piece * HAIR_PIECE_CORNERS) + corner];
      const bool at_end = corner % 6 == 1 || corner % 6 == 2 || corner % 6 == 5;
      const Real joint = lines[piece / PIECES][(piece % PIECES) + (at_end ? 1 : 0)];
      finite += (std::abs(Length(Wide(place.data()) - joint) - STORED) < 1e-5) ? 1 : 0;
      empty += std::isnan(place[0]) ? 1 : 0;
    }
    standing += (!cut && finite == HAIR_PIECE_CORNERS) ? 1 : 0;
    out += (cut && empty == HAIR_PIECE_CORNERS) ? 1 : 0;
    wrong += ((cut ? empty : finite) == HAIR_PIECE_CORNERS) ? 0 : 1;
  }
  uint32_t points_wrong = 0;
  for (uint32_t point = 0; point < scene.pieces + scene.ropes; ++point) {
    const uint32_t rope = point / (PIECES + 1);
    const uint32_t joint = point % (PIECES + 1);
    const Corner& place = own[scene.Points() + point];
    const bool cut = rope == 1 && (joint == 2 || joint == 6);
    const bool right = cut ? std::isnan(place[0]) : (Length(Wide(place.data()) - lines[rope][joint]) < 1e-5 && std::abs(place[3] - RADIUS) < 1e-6);
    points_wrong += right ? 0 : 1;
  }
  uint32_t past = 0;
  for (size_t corner = scene.Points() + scene.pieces + scene.ropes; corner < own.size(); ++corner) past += (own[corner] == Corner{-1.f, -2.f, -3.f, -4.f}) ? 0 : 1;
  Report(wrong == 0 && points_wrong == 0 && past == 0, fault,
         std::format("places {}: {} pieces stand, {} cut off are left out, {} wrong; {} of {} points wrong; {} corners written past the end", kernels->name, standing, out, wrong, points_wrong, scene.pieces + scene.ropes, past));
}

Way Across(const Real& place, const Real& along, const Real& direction, const Real& eye) {
  return {.origin = Single(place - eye), .direction = Single(direction), .reach = static_cast<float>(1.5 * RADIUS), .across = Single(Unit(Cross(along, direction))), .range = 2.f};
}

void Width(Lab* lab, Kernels* kernels, Form form = Form::STRIPS, bool fault = false) {
  std::mt19937 random(11);
  std::uniform_real_distribution<double> share(0.3, 0.7);
  constexpr int ROPES = 16;
  constexpr int SIDES = 10000;
  std::vector<Line> lines;
  std::vector<Corner> ribbons;
  for (int rope = 0; rope < ROPES; ++rope) {
    const Real middle = FAR_EYE + Real{30. * ((rope % 4) - 1.5), 0., 30. * ((rope / 4) - 1.5)};
    const Real along = AnyWay(&random);
    lines.push_back(Rope(middle - (along * 5.), middle + (along * 5.), 0.));
    AddRibbon(&ribbons, lines.back(), FAR_EYE);
  }
  const RopeScene scene = lab->Build(kernels, ribbons, PIECES, FAR_EYE, form);
  std::vector<Way> ways;
  std::vector<Way> ends;
  std::vector<Way> past;
  while (ways.size() < SIDES) {
    const Line& line = lines[ways.size() % ROPES];
    const Real along = Unit(line.back() - line.front());
    const Real direction = AnyWay(&random);
    if (std::abs(Dot(along, direction)) > 0.9) continue;
    ways.push_back(Across(line.front() + ((line.back() - line.front()) * share(random)), along, direction, FAR_EYE));
    // Square to the rope at its open end: 1 cm before it and 1 mm past it.
    const Real square = Unit(direction - (along * Dot(along, direction)));
    ends.push_back(Across(line.back() - (along * 0.01), along, square, FAR_EYE));
    past.push_back(Across(line.back() + (along * 0.001), along, square, FAR_EYE));
  }
  std::array<double, 2> mean = {};
  double least = 1e9;
  double most = 0.;
  const auto shares = lab->Widths(kernels, scene, ways);
  for (int way = 0; way < SIDES; ++way) {
    for (size_t loop = 0; loop < 2; ++loop) {
      mean[loop] += shares[way][loop] / SIDES;
      least = std::min(least, shares[way][loop]);
      most = std::max(most, shares[way][loop]);
    }
  }
  const bool right = std::ranges::all_of(mean, [](double one) { return one >= 0.98 && one <= 1.02; }) && least >= 0.78 && most <= 1.12;
  Report(right, fault, std::format("width {}: {:.4f} of the rope's own in the mean ({:.4f} by the solids' ray), {:.3f} to {:.3f}, {} sides", kernels->name, mean[0], mean[1], least, most, SIDES));
  if (fault) return;
  double end_mean = 0.;
  double past_most = 0.;
  const auto end_shares = lab->Widths(kernels, scene, ends);
  const auto past_shares = lab->Widths(kernels, scene, past);
  for (int way = 0; way < SIDES; ++way) {
    end_mean += end_shares[way][0] / SIDES;
    past_most = std::max(past_most, past_shares[way][0]);
  }
  Report(end_mean >= 0.98 && end_mean <= 1.02 && past_most == 0., false, std::format("width at the open end: {:.4f} 1 cm before it, {:.4f} at most 1 mm past it", end_mean, past_most));
}

void Headings(Lab* lab, Kernels* kernels, Form form = Form::STRIPS, bool fault = false) {
  constexpr int HEADINGS = 12;
  std::mt19937 random(13);
  const Line stay = Rope(FAR_EYE + Real{3., -6., 2.}, FAR_EYE + Real{-2., 12., 5.}, 0.3);
  std::vector<Way> suns;
  for (int number = 0; number < 64; ++number) {
    const size_t piece = number % PIECES;
    const Real along = Unit(stay[piece + 1] - stay[piece]);
    Real sun = AnyWay(&random);
    while (std::abs(Dot(sun, along)) > 0.9) sun = AnyWay(&random);
    suns.push_back(Across((stay[piece] + stay[piece + 1]) * 0.5, along, sun, FAR_EYE));
  }
  std::vector<Corner> first;
  std::vector<std::array<double, 2>> first_widths;
  double corners_off = 0.;
  double width_off = 0.;
  for (int heading = 0; heading < HEADINGS; ++heading) {
    const double angle = heading * 2. * 3.14159265358979 / HEADINGS;
    std::vector<Corner> ribbon;
    AddRibbon(&ribbon, stay, FAR_EYE + Real{40. * std::cos(angle), 1., 40. * std::sin(angle)});
    const RopeScene scene = lab->Build(kernels, ribbon, PIECES, FAR_EYE, form);
    const std::vector<Corner> own = lab->Own(scene);
    const auto widths = lab->Widths(kernels, scene, suns);
    if (heading == 0) {
      first = own;
      first_widths = widths;
    }
    for (uint32_t corner = 0; corner < scene.Points(); ++corner) corners_off = std::max(corners_off, Length(Wide(own[corner].data()) - Wide(first[corner].data())));
    for (size_t sun = 0; sun < widths.size(); ++sun) width_off = std::max(width_off, std::abs(widths[sun][0] - first_widths[sun][0]) / std::max(first_widths[sun][0], 1e-6));
  }
  Report(width_off <= 0.02 && corners_off <= 2e-4 * std::sqrt(3.), fault,
         std::format("headings {}: a stay's shadow is {:.2f} % wider or thinner at most over {} places of the camera, its strips {:.1e} m off", kernels->name, 100. * width_off, HEADINGS, corners_off));
}

// -> how many points more often dark than the round ropes at each distance, the most and the least.
void Start(Lab* lab, Kernels* kernels, Form form = Form::STRIPS, bool fault = false) {
  constexpr int ROPES = 8;
  constexpr int SAMPLES = 1 << 16;
  constexpr double NEAR_PLANE = 1.;
  constexpr double FAR_PLANE = 10000.;
  const Real forward = Unit({-0.7, -0.05, 0.714});
  const Real right = Unit(Cross({0., 1., 0.}, forward));
  const Real up = Cross(forward, right);
  constexpr double COTANGENT = 2.1;  // 51 degrees high
  constexpr double RISE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  std::array<float, 16> camera = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    camera[axis] = static_cast<float>(right[axis] * COTANGENT * 9. / 16.);
    camera[4 + axis] = static_cast<float>(up[axis] * COTANGENT);
    camera[8 + axis] = static_cast<float>(forward[axis] * RISE);
    camera[12 + axis] = static_cast<float>(forward[axis]);
  }
  camera[11] = static_cast<float>(-RISE * NEAR_PLANE);
  double darker = -1.;
  double lighter = -1.;
  std::string said;
  for (const double away : {5., 30., 100.}) {
    std::mt19937 random(17);
    std::uniform_real_distribution<double> part(0., 1.);
    std::vector<Line> lines;
    std::vector<Corner> ribbons;
    for (int rope = 0; rope < ROPES; ++rope) {
      const Real middle = FAR_EYE + (Unit(forward + (right * (0.08 * (rope - 3.5)))) * away);
      const Real along = Unit(AnyWay(&random) + (up * 0.7));
      const Real beside = Unit(Cross(along, AnyWay(&random))) * 0.1;
      for (const Real& step : {Real{}, beside}) {
        lines.push_back(Rope(middle + step - (along * 3.), middle + step + (along * 3.), 0.15));
        AddRibbon(&ribbons, lines.back(), FAR_EYE);
      }
    }
    const RopeScene scene = lab->Build(kernels, ribbons, PIECES, FAR_EYE, form);
    std::vector<Way> ways;
    for (int sample = 0; sample < SAMPLES; ++sample) {
      const Line& line = lines[sample % lines.size()];
      const double at = part(random) * PIECES;
      const size_t piece = std::min(static_cast<size_t>(at), size_t{PIECES - 1});
      const double share = at - static_cast<double>(piece);
      const Real across = (RibbonAcross(line, piece, FAR_EYE) * (1. - share)) + (RibbonAcross(line, piece + 1, FAR_EYE) * share);
      const Real drawn = (line[piece] * (1. - share)) + (line[piece + 1] * share) + (across * (RADIUS * ((2. * part(random)) - 1.))) - FAR_EYE;
      // The picture's place: along the camera's ray, by its depth of 24 bits.
      const double deep = Dot(drawn, forward);
      constexpr double STEPS = 16777215.;
      const double depth = std::round((RISE - (RISE * NEAR_PLANE / deep)) * STEPS) / STEPS;
      const Real place = drawn * (RISE * NEAR_PLANE / (RISE - depth) / deep);
      Real normal = Unit(Cross(line[piece + 1] - line[piece], across));
      if (Dot(normal, place) > 0.) normal = normal * -1.;
      Real sun = AnyWay(&random);
      sun[1] = std::abs(sun[1]) + 0.05;
      ways.push_back({.origin = Single(place), .depth = static_cast<float>(Length(place)), .direction = Single(Unit(sun)), .across = Single(normal), .range = 1e4f});
    }
    const std::vector<Answer> answers = lab->Rays(kernels, scene, ways, camera, FAR_EYE);
    double ours = 0.;
    double truth = 0.;
    for (int sample = 0; sample < SAMPLES; ++sample) {
      ours += ((answers[sample].occluded & 1) != 0) ? 1. : 0.;
      truth += RoundDark(lines, Wide(answers[sample].origin.data()) + FAR_EYE, Unit(Wide(ways[sample].direction.data()))) ? 1. : 0.;
    }
    const double off = (ours - truth) * 100. / SAMPLES;
    darker = std::max(darker, off);
    lighter = std::max(lighter, -off);
    said += std::format("; {} m: {:.2f} % dark, round ropes {:.2f} %", away, ours * 100. / SAMPLES, truth * 100. / SAMPLES);
  }
  Report(darker <= 1. && lighter <= 1., fault, std::format("start {}{}", kernels->name, said));
}

void Between(Lab* lab, Kernels* kernels, bool fault = false) {
  std::mt19937 random(19);
  std::uniform_real_distribution<double> part(-1., 1.);
  // Many ropes, each with a sun of its own: from one side alone the strips are up to a fifth thinner or a tenth wider than the rope.
  constexpr int SITES = 256;
  constexpr int SAMPLES = 1 << 16;
  struct Site {
    Real middle;
    Real sun;
    Real along;
    Real beside;
  };
  std::vector<Site> sites;
  std::vector<Line> lines;
  std::vector<Corner> ribbons;
  std::vector<std::array<Real, 3>> solids;
  for (int number = 0; number < SITES; ++number) {
    const Real sun = AnyWay(&random);
    const Real along = Unit(Cross(sun, AnyWay(&random)));
    const Site site = {.middle = FAR_EYE + Real{12. * ((number % 16) - 7.5), 0., 12. * ((number / 16) - 7.5)}, .sun = sun, .along = along, .beside = Cross(sun, along)};
    sites.push_back(site);
    lines.push_back(Rope(site.middle - (along * 2.), site.middle + (along * 2.), 0.));
    AddRibbon(&ribbons, lines.back(), FAR_EYE + Real{3., 90., 9.});
    // A sail 5 cm behind the rope from the sun, a wall 2 m before it, both square to the sun.
    for (const double height : {-0.05, 2.}) {
      const Real middle = site.middle + (sun * height);
      const Real one = (along + site.beside) * 3.;
      const Real other = (along - site.beside) * 3.;
      solids.push_back({middle - one, middle + other, middle - other});
      solids.push_back({middle + other, middle + one, middle - other});
    }
  }
  const RopeScene scene = lab->Build(kernels, ribbons, PIECES, FAR_EYE, Form::STRIPS, solids);
  std::vector<Way> ways;
  for (int sample = 0; sample < SAMPLES * 2; ++sample) {
    const Site& site = sites[sample % SITES];
    const Real on_rope = site.middle - FAR_EYE + (site.along * (1.5 * part(random)));
    const Real to = Unit(site.sun + (site.along * (0.2 * part(random))) + (site.beside * (0.2 * part(random))));
    if (sample < SAMPLES) {
      ways.push_back({.origin = Single(on_rope + (site.beside * (0.1 * part(random))) - (site.sun * 0.049)), .direction = Single(to), .range = 1.f});  // from the sail, not as far as the wall
    } else {
      ways.push_back({.origin = Single(on_rope), .direction = Single(to), .range = 1e4f});  // from inside the rope
    }
  }
  const std::vector<Answer> answers = lab->Rays(kernels, scene, ways);
  std::array<double, 3> dark = {};
  double truth = 0.;
  uint32_t walled = 0;
  for (int sample = 0; sample < SAMPLES; ++sample) {
    for (int loop = 0; loop < 3; ++loop) dark[loop] += (((answers[sample].occluded >> loop) & 1) != 0) ? 100. / SAMPLES : 0.;
    truth += RoundDark({lines[sample % SITES]}, Wide(ways[sample].origin.data()) + FAR_EYE, Unit(Wide(ways[sample].direction.data()))) ? 100. / SAMPLES : 0.;
    const Answer& from_rope = answers[SAMPLES + sample];
    walled += (from_rope.occluded == 7 && from_rope.record == 1) ? 1 : 0;
  }
  const bool sails = std::ranges::all_of(dark, [&](double one) { return std::abs(one - truth) <= 1.; });
  Report(sails && walled == SAMPLES, fault, std::format("between {}: the sails behind {} ropes {:.2f} / {:.2f} / {:.2f} % dark in the three loops, behind round ones {:.2f} %; the walls darken {} of {} rays from the ropes",
                                                        kernels->name, SITES, dark[0], dark[1], dark[2], truth, walled, SAMPLES));
}

void Surface(Lab* lab, Kernels* kernels, bool fault = false) {
  std::mt19937 random(23);
  std::uniform_real_distribution<double> part(-1., 1.);
  constexpr int ROPES = 16;
  constexpr int SAMPLES = 1 << 16;
  std::vector<Line> lines;
  std::vector<Corner> ribbons;
  for (int rope = 0; rope < ROPES; ++rope) {
    const Real middle = FAR_EYE + Real{30. * ((rope % 4) - 1.5), 0., 30. * ((rope / 4) - 1.5)};
    const Real along = AnyWay(&random);
    lines.push_back(Rope(middle - (along * 3.), middle + (along * 3.), 0.));
    AddRibbon(&ribbons, lines.back(), FAR_EYE);
  }
  const RopeScene scene = lab->Build(kernels, ribbons, PIECES, FAR_EYE);
  std::vector<Way> ways;
  while (ways.size() < SAMPLES) {
    const Line& line = lines[ways.size() % ROPES];
    const Real along = Unit(line.back() - line.front());
    const Real direction = AnyWay(&random);
    if (std::abs(Dot(along, direction)) > 0.9) continue;
    const Real target = line.front() + ((line.back() - line.front()) * (0.5 + (0.3 * part(random)))) + (Unit(Cross(along, direction)) * (RADIUS * part(random)));
    ways.push_back({.origin = Single(target - (direction * 2.) - FAR_EYE), .direction = Single(direction), .range = 4.f});
  }
  const std::vector<Answer> answers = lab->Rays(kernels, scene, ways);
  uint32_t hits = 0;
  double place_off = 0.;
  double light_off = 0.;
  double light = 0.;
  for (int sample = 0; sample < SAMPLES; ++sample) {
    const Answer& answer = answers[sample];
    if ((answer.occluded & 4) == 0) continue;
    const Line& line = lines[sample % ROPES];
    const Real along = Unit(line.back() - line.front());
    const Real direction = Unit(Wide(ways[sample].direction.data()));
    const Real from = Wide(ways[sample].origin.data()) + FAR_EYE - line.front();
    const Real flat = from - (along * Dot(from, along));
    const Real flat_way = direction - (along * Dot(direction, along));
    const double a = Dot(flat_way, flat_way);
    const double b = Dot(flat, flat_way);
    const double root = (b * b) - (a * (Dot(flat, flat) - (STORED * STORED)));
    if (root <= 0.) continue;
    ++hits;
    const Real normal = Unit(flat + (flat_way * ((-b - std::sqrt(root)) / a)));
    const Real place = Wide(answer.position.data()) + FAR_EYE - line.front();
    place_off = std::max(place_off, std::abs(Length(place - (along * Dot(place, along))) - STORED));
    const Real sun = AnyWay(&random);
    light += std::max(Dot(normal, sun), 0.);
    light_off += std::abs(std::max(Dot(normal, sun), 0.) - std::max(Dot(Wide(answer.normal.data()), sun), 0.));
  }
  Report(hits > SAMPLES / 2 && place_off <= 2e-4 && light_off <= 0.02 * light, fault,
         std::format("surface {}: {} hits, their places {:.1e} m off the round body at most, their light {:.2f} % off a round rope's", kernels->name, hits, place_off, 100. * light_off / light));
}

// rt_material.hlsli MaterialDirection's word.
uint32_t Packed(const Real& way) {
  const double sum = std::abs(way[0]) + std::abs(way[1]) + std::abs(way[2]);
  std::array<double, 2> flat = {way[0] / sum, way[1] / sum};
  if (way[2] < 0.) flat = {(1. - std::abs(flat[1])) * (flat[0] >= 0. ? 1. : -1.), (1. - std::abs(flat[0])) * (flat[1] >= 0. ? 1. : -1.)};
  const auto half = [](double part) { return static_cast<uint32_t>(static_cast<uint16_t>(static_cast<int16_t>(std::lround(part * 32767.)))); };
  return half(flat[0]) | (half(flat[1]) << 16);
}

void Picture(Lab* lab, Kernels* kernels, const std::string& name, const tw_ray_scene::Files& changes, bool fault = false) {
  std::mt19937 random(29);
  std::uniform_real_distribution<double> part(-1., 1.);
  constexpr int ROPES = 16;
  constexpr int SAMPLES = 4096;
  constexpr double TURN = 40. * 3.14159265358979 / 180.;
  const auto in_ship = [&](const Real& way) { return Real{(way[0] * std::cos(TURN)) - (way[2] * std::sin(TURN)), way[1], (way[0] * std::sin(TURN)) + (way[2] * std::cos(TURN))}; };
  std::vector<Line> lines;
  std::vector<Corner> ribbons;
  std::vector<Lab::HitCorner> words;
  for (int rope = 0; rope < ROPES; ++rope) {
    const Real middle = FAR_EYE + Real{30. * ((rope % 4) - 1.5), 0., 30. * ((rope / 4) - 1.5)};
    const Real along = AnyWay(&random);
    lines.push_back(Rope(middle - (along * 3.), middle + (along * 3.), 0.));
    AddRibbon(&ribbons, lines.back(), FAR_EYE);
    for (uint32_t triangle = 0; triangle < PIECES * 2; ++triangle) {
      for (uint32_t corner = 0; corner < 3; ++corner) {
        const uint32_t joint = (triangle + corner) / 2;
        // As 3926A823 writes them: the rope's way as its mesh has it, the look as the world has it.
        const Real mesh_way = in_ship(along);
        const Real look = Unit(lines.back()[joint] - FAR_EYE);
        const Real across = Unit(Cross(mesh_way, look));
        const Real normal = Unit(Cross(across, mesh_way));
        words.push_back({{std::bit_cast<uint32_t>(((triangle + corner) % 2 == 0) ? 0.f : 1.f), std::bit_cast<uint32_t>(0.05f + (0.1f * static_cast<float>(joint))), 0, 0, 0, Packed(normal), Packed(across), Packed(mesh_way * -1.)}});
      }
    }
  }
  const RopeScene scene = lab->Build(kernels, ribbons, PIECES, FAR_EYE);
  std::vector<Lab::Asked> rays;
  while (rays.size() < SAMPLES) {
    const Line& line = lines[rays.size() % ROPES];
    const Real along = Unit(line.back() - line.front());
    const Real direction = AnyWay(&random);
    if (std::abs(Dot(along, direction)) > 0.9) continue;
    const Real target = line.front() + ((line.back() - line.front()) * (0.5 + (0.45 * part(random)))) + (Unit(Cross(along, direction)) * (RADIUS * part(random)));
    rays.push_back({.origin = Single(target - (direction * 2.) - FAR_EYE), .reach = 4.f, .direction = Single(direction)});
  }
  gpu::Pass reader = lab->Reader(changes);
  const auto answers = lab->Pictures(&reader, scene, words, rays);
  int hits = 0;
  double light = 0.;
  double light_off = 0.;
  std::array<double, 2> place_off = {};
  for (int sample = 0; sample < SAMPLES; ++sample) {
    const Lab::Decoded& answer = answers[sample];
    constexpr uint32_t THERE = 2;
    if ((std::bit_cast<uint32_t>(answer.between[5][3]) & THERE) == 0) continue;
    const Line& line = lines[sample % ROPES];
    const double length = Length(line.back() - line.front());
    const Real along = (line.back() - line.front()) * (1. / length);
    const Real direction = Unit(Wide(rays[sample].direction.data()));
    const Real from = Wide(rays[sample].origin.data()) + FAR_EYE - line.front();
    const Real flat = from - (along * Dot(from, along));
    const Real flat_way = direction - (along * Dot(direction, along));
    const double a = Dot(flat_way, flat_way);
    const double b = Dot(flat, flat_way);
    const double root = (b * b) - (a * (Dot(flat, flat) - (STORED * STORED)));
    if (root <= 0.) continue;
    const Real normal = Unit(flat + (flat_way * ((-b - std::sqrt(root)) / a)));
    // The picture's right edge lies toward cross(rope's way, look).
    const double side = Dot(normal, Unit(Cross(along, direction)));
    if (std::abs(side) > 0.95) continue;
    ++hits;
    const Real sun = AnyWay(&random);
    light += std::max(Dot(normal, sun), 0.);
    light_off += std::abs(std::max(Dot(normal, sun), 0.) - std::max(Dot(Wide(answer.between[0].data()), sun), 0.));
    // Along the rope the hit lies on the strip, on either side of the middle: up to a stored radius' slant off the round body's.
    const double strip_height = Dot(from + (direction * (-b / a)), along) / length * PIECES;
    place_off[0] += std::abs(answer.colour[0] - (0.5 + (0.5 * side)));
    place_off[1] += std::abs(answer.colour[1] - (0.05 + (0.1 * strip_height)));
  }
  for (double& off : place_off) off /= std::max(hits, 1);
  Report(hits > SAMPLES / 2 && light_off <= 0.02 * light && place_off[0] <= 0.01 && place_off[1] <= 0.01, fault,
         std::format("picture {}: {} hits, their light {:.2f} % off a round rope's, the picture's place {:.4f} across and {:.4f} along off", name, hits, 100. * light_off / std::max(light, 1e-9), place_off[0], place_off[1]));
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc != 4) return 2;
  const std::string root = argv[1];
  gpu::Device device(argv[2]);
  Lab lab(&device, root + "\\test\\tw_rope_strips", root + "\\src\\games\\twattila\\dlaa_helper", argv[3]);
  {
    Kernels good = lab.Make("strips", {});
    Corners(&lab, &good);
    Places(&lab, &good);
    Width(&lab, &good);
    Headings(&lab, &good);
    Start(&lab, &good);
    Between(&lab, &good);
    Surface(&lab, &good);
    Picture(&lab, &good, "strips", {});
    Picture(&lab, &good, "the rope's way as its mesh has it", {{"rt_material_hits.hlsli", {{"hit.along = (dot(hit.along, way) < 0.f) ? -way : way;", ""}}}}, true);
    Picture(&lab, &good, "the strips' triangle for the ribbon's", {{"rt_material_hits.hlsli", {{"(primitive >> 2) * 2u : primitive", "primitive : primitive"}}}}, true);
    good.name = "the game's ribbon";
    Width(&lab, &good, Form::RIBBON, true);
    Headings(&lab, &good, Form::RIBBON, true);
    good.name = "strips left with the solids";
    Start(&lab, &good, Form::STRIPS_AS_SOLIDS, true);
  }
  const auto fault = [&](const std::string& name, const tw_ray_scene::Files& changes, const std::function<void(Kernels*)>& cell, const std::string& define = "") {
    Kernels kernels = lab.Make(name, changes, define);
    cell(&kernels);
  };
  fault("without the 1.1107", {{"rt_hair_strands.h", {{"HAIR_STORED_RADIUS = 1.11072073f", "HAIR_STORED_RADIUS = 1.f"}}}}, [&](Kernels* kernels) {
    Corners(&lab, kernels, true);
    Width(&lab, kernels, Form::STRIPS, true);
  });
  fault("both strips the same way", {{"rt_crossed_strips.hlsli", {{"across[1] = cross(along, across[0]);", "across[1] = across[0];"}}}}, [&](Kernels* kernels) { Width(&lab, kernels, Form::STRIPS, true); });
  fault("the ray in the world, not in the structure",
        {{"rt_scene.hlsli", {{"(query).CandidateObjectRayOrigin(), (query).CandidateObjectRayDirection())", "(query).WorldRayOrigin(), (query).WorldRayDirection())"}}}},
        [&](Kernels* kernels) { Width(&lab, kernels, Form::STRIPS, true); });
  fault("no start rule", {}, [&](Kernels* kernels) { Start(&lab, kernels, Form::STRIPS, true); }, "MUTANT_ROPE_START");
  fault("the start rule 20 cm long", {{"rt_crossed_strips.hlsli", {{"if (way + to_start < 0.f) return false;", "if (way + to_start < 0.2f) return false;"}}}}, [&](Kernels* kernels) {
    Start(&lab, kernels, Form::STRIPS, true);
    Between(&lab, kernels, true);
  });
  fault("the strips' own normal",
        {{"rt_scene.hlsli", {{"rope ? normalize(mul((float3x3)object_to_world, round_normal)) : FlatNormal(v0, v1, v2, object_to_world)", "FlatNormal(v0, v1, v2, object_to_world)"}}}},
        [&](Kernels* kernels) { Surface(&lab, kernels, true); });
  fault("a rope's points without its number", {{"rt_rope_strips.hlsl", {{"(points + piece + thing) * 16u", "(points + piece) * 16u"}}}}, [&](Kernels* kernels) { Places(&lab, kernels, true); });
  fault("a torn joint kept", {{"rt_rope_strips.hlsl", {{"GarbageCorner(a) || GarbageCorner(b) || ", ""}}}}, [&](Kernels* kernels) { Places(&lab, kernels, true); });
  std::printf("%s: %d failed\n", (failures == 0) ? "PASS" : "FAIL", failures);
  return (failures == 0) ? 0 : 1;
}
