/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Fires as lights (rt_fire_lights.hlsl; run.ps1), R-2386's T8 (a)-(b3): planted burning meshes, whose light on an open
// floor is known, through the fire passes, NVIDIA's own list passes and its light sampler, and as a path's rays meet them; the
// matches, the room, the votes; the fire formula against the game's own shaders. Every planted fault must be caught.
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
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <DirectXPackedVector.h>

#include "./game_draw.hpp"

#include "../../src/games/twattila/dlaa_helper/rt_fire_host.hpp"

using namespace twattila::dlaa_helper;

namespace {

using Vector = std::array<double, 3>;
constexpr double PI = 3.14159265358979323846;
constexpr uint32_t NO_LIGHT = NEEAT_INVALID_LIGHT_INDEX;

int failures = 0;
bool Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  return passed;
}

Vector operator-(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double Dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vector Cross(const Vector& a, const Vector& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double Length(const Vector& a) { return std::sqrt(Dot(a, a)); }

struct Paths {
  std::string repository;
  std::string dxc;
  std::string rtxdi;
  std::string rtxpt;
  std::string donut;
  std::string scratch;
  std::string truth;
  std::string shaders;
  std::string mod_shaders;
  std::string maps;  // empty: without them
};

// rt_fire_inputs.hlsli's records.
constexpr uint32_t FORM_NONE = 0;
constexpr uint32_t FORM_MESH = 1;
constexpr uint32_t FORM_BRANCH = 2;
constexpr uint32_t FORM_LEAF = 3;
constexpr uint32_t FORM_ROPE = 4;
constexpr uint32_t FORM_CLOTH = 5;
constexpr uint32_t NO_KEY = 0xFFFFFFFFu;
using Rows = std::array<std::array<float, 4>, 3>;
struct Slot {
  Rows rows;
  Rows box_rows;
  std::array<float, 3> box_low;
  uint32_t triangles;
  std::array<float, 3> box_high;
  uint32_t first_corner;
  uint32_t form;
  float burn;
  uint32_t maps;
  uint32_t key;
};
struct Torch {
  std::array<float, 3> place;
  float reach;
  std::array<float, 3> colour;
  uint32_t kind;  // dlaa_bridge.h RtLight::kind
};
struct Corner {
  std::array<float, 3> place;
  std::array<float, 2> uv;
};
// rt_fire_lights.hlsl's.
struct Run {
  uint32_t slot;
  uint32_t triangles;
  uint32_t first;
  uint32_t cluster;
  uint32_t task;
  float area;
  std::array<float, 3> scale;
};
struct Counts {
  uint32_t triangles_wanted, clusters_wanted, tasks_wanted, left_out, twins, runs, triangles, clusters, burning, watched_key;
  float watched_burn, watched_time;
  uint32_t no_box;
};
using Entry = std::array<uint32_t, 4>;

struct Scene {
  std::vector<Slot> slots;
  std::vector<Torch> torches;
  std::vector<Corner> corners;
  std::vector<uint32_t> torch_past;  // the torches' places in the last frame's list; none: all are new
  float diffuse_scale = 1.f;         // the game's; 0: not known yet
};
struct Blocks {
  uint32_t triangles = 4096;
  uint32_t clusters = 512;
  uint32_t tasks = 256;
};

constexpr uint32_t MAX_SLOTS = 32768;
constexpr uint32_t MAX_TORCHES = 32768;
// The picks compiled in (rt_neeat.hlsli), each list's part of them too, as RTXPT does [NV: Sample.cpp:1319-1326].
const std::array<std::string, 4> PICKS = {"RTXPT_NEE_TOTAL_CANDIDATE_SAMPLE_COUNT=3", "RTXPT_NEE_FULL_SAMPLE_COUNT=2", "RTXPT_NEE_LOCAL_CANDIDATE_SAMPLE_COUNT=2", "RTXPT_NEE_GLOBAL_CANDIDATE_SAMPLE_COUNT=1"};
constexpr uint32_t MAX_CORNERS = 3 * 131072;
constexpr uint32_t MAX_TASKS = 4096;
constexpr uint32_t MAX_BLOCK = 131072;
constexpr uint32_t MAX_FLOOR = 4096;

// Planted fire maps. Set 0: eight columns whose x channel is 0.2 x COLUMN_WEIGHTS (0.2: a full glow). Set 1: a checkerboard of
// 0.2 and 0, a square 1 / 32 of the map. Both with z 1 and w 0, over a black material: FireWeight is FULL_WEIGHT x the
// column's at BURN. Set 2: noise, for the formula's own test. Set 3: a full glow without embers over a wall whose colour is a
// checkerboard, black and too bright to glow; or one of the game's own walls (PartMaterials).
constexpr float BURN = 0.5f;
constexpr double FULL_WEIGHT = 2. * (0.53 * 0.2126 + 0.07 * 0.7152) * 0.5 * (1. - 0.475);
constexpr std::array<double, 8> COLUMN_WEIGHTS = {1., 0.25, 0., 0.5, 0.75, 0.1, 0.35, 0.9};
constexpr uint32_t MAP_SIZE = 256;
// All of a torch's light from this area x weight on, at BURN (rt_fire_weight.hlsli FireReach, FireAlight).
constexpr double WHOLE_AREA = 0.2 * 0.0855;
constexpr uint32_t PROBE_SAMPLES = 16384;
constexpr double TURN_SECONDS = 4. / 60.;  // rt_fire_lights.hlsl FIRE_TURN_SECONDS
constexpr double SCROLL = 0.05;            // FIRE_SCROLL
constexpr double BURN_FACTOR = 0.5 * (1. - 0.475);  // FireBurnFactor of BURN

// A UV in the middle of the column with that weight (FireUv: x 1.2).
std::array<float, 2> ColumnUv(double weight) {
  const auto column = std::ranges::find(COLUMN_WEIGHTS, weight) - COLUMN_WEIGHTS.begin();
  if (column == static_cast<ptrdiff_t>(COLUMN_WEIGHTS.size())) gpu::Fail("no column of that weight");
  return {static_cast<float>((static_cast<double>(column) + 0.5) / COLUMN_WEIGHTS.size() / 1.2), 0.3f};
}

struct Triangle {
  std::array<Vector, 3> corners;  // the world's
  std::array<std::array<float, 2>, 3> uvs;
};

double Area(const Triangle& triangle) {
  return 0.5 * Length(Cross(triangle.corners[1] - triangle.corners[0], triangle.corners[2] - triangle.corners[0]));
}

Triangle Plain(const std::array<Vector, 3>& corners, double weight) { return {corners, {ColumnUv(weight), ColumnUv(weight), ColumnUv(weight)}}; }

// Each triangle as four, `times` over.
std::vector<Triangle> Split(std::vector<Triangle> triangles, int times) {
  for (int time = 0; time < times; ++time) {
    std::vector<Triangle> smaller;
    for (const Triangle& triangle : triangles) {
      std::array<Vector, 3> middles;
      std::array<std::array<float, 2>, 3> middle_uvs;
      for (size_t side = 0; side < 3; ++side) {
        for (size_t axis = 0; axis < 3; ++axis) middles[side][axis] = 0.5 * (triangle.corners[side][axis] + triangle.corners[(side + 1) % 3][axis]);
        for (size_t axis = 0; axis < 2; ++axis) middle_uvs[side][axis] = 0.5f * (triangle.uvs[side][axis] + triangle.uvs[(side + 1) % 3][axis]);
      }
      smaller.push_back({{triangle.corners[0], middles[0], middles[2]}, {triangle.uvs[0], middle_uvs[0], middle_uvs[2]}});
      smaller.push_back({{middles[0], triangle.corners[1], middles[1]}, {middle_uvs[0], triangle.uvs[1], middle_uvs[1]}});
      smaller.push_back({{middles[2], middles[1], triangle.corners[2]}, {middle_uvs[2], middle_uvs[1], triangle.uvs[2]}});
      smaller.push_back({middles, middle_uvs});
    }
    triangles = std::move(smaller);
  }
  return triangles;
}

// A turn about y, a scale (x's may mirror), a place.
struct Transform {
  double degrees = 40.;
  Vector scale = {2., 2., 2.};
  Vector place = {20., 0., -7.};
  std::array<Vector, 3> Turned() const {
    const double c = std::cos(degrees * PI / 180.);
    const double s = std::sin(degrees * PI / 180.);
    return {{{c * scale[0], 0., s * scale[2]}, {0., scale[1], 0.}, {-s * scale[0], 0., c * scale[2]}}};
  }
  Vector ToWorld(const Vector& mesh) const {
    const std::array<Vector, 3> rows = Turned();
    return {Dot(rows[0], mesh) + place[0], Dot(rows[1], mesh) + place[1], Dot(rows[2], mesh) + place[2]};
  }
  Vector ToMesh(const Vector& world) const {
    const Vector from = world - place;
    const double c = std::cos(degrees * PI / 180.);
    const double s = std::sin(degrees * PI / 180.);
    return {(c * from[0] - s * from[2]) / scale[0], from[1] / scale[1], (s * from[0] + c * from[2]) / scale[2]};
  }
};

// Where a placement takes the corners that `build` put into the world; none: the mesh's own.
Rows RowsOf(const Transform& placement, const Transform* build = nullptr) {
  const auto place = [&](const Vector& corner) { return placement.ToWorld((build != nullptr) ? build->ToMesh(corner) : corner); };
  const Vector origin = place({});
  Rows rows;
  for (size_t column = 0; column < 3; ++column) {
    Vector unit = {};
    unit[column] = 1.;
    const Vector along = place(unit) - origin;
    for (size_t row = 0; row < 3; ++row) rows[row][column] = static_cast<float>(along[row]);
  }
  for (size_t row = 0; row < 3; ++row) rows[row][3] = static_cast<float>(origin[row]);
  return rows;
}

// Adds a placement whose triangles stand at those places of the world; its box holds its corners and no more.
Slot* Place(Scene* scene, const std::vector<Triangle>& triangles, const Transform& transform = {}, uint32_t maps = 0, uint32_t key = NO_KEY) {
  Slot slot = {.box_low = {1e30f, 1e30f, 1e30f}, .triangles = static_cast<uint32_t>(triangles.size()), .box_high = {-1e30f, -1e30f, -1e30f}, .first_corner = static_cast<uint32_t>(scene->corners.size()), .form = FORM_MESH, .burn = BURN, .maps = maps, .key = key};
  slot.rows = RowsOf(transform);
  slot.box_rows = slot.rows;
  for (const Triangle& triangle : triangles) {
    for (size_t corner = 0; corner < 3; ++corner) {
      const Vector mesh = transform.ToMesh(triangle.corners[corner]);
      Corner stored = {.uv = triangle.uvs[corner]};
      for (size_t axis = 0; axis < 3; ++axis) {
        stored.place[axis] = static_cast<float>(mesh[axis]);
        slot.box_low[axis] = std::min(slot.box_low[axis], stored.place[axis]);
        slot.box_high[axis] = std::max(slot.box_high[axis], stored.place[axis]);
      }
      scene->corners.push_back(stored);
    }
  }
  scene->slots.push_back(slot);
  return &scene->slots.back();
}

// The last slot's mesh as the helper has a still one: its corners in the world, where `build`, its first placement, put them
// (rt_place.cs_6_5.hlsl); and `placements` of it in that slot's place.
void PlaceStill(Scene* scene, const Transform& build, const std::vector<Transform>& placements) {
  Slot slot = scene->slots.back();
  scene->slots.pop_back();
  for (size_t index = slot.first_corner; index < scene->corners.size(); ++index) {
    std::array<float, 3>& place = scene->corners[index].place;
    const Vector world = build.ToWorld({place[0], place[1], place[2]});
    for (size_t axis = 0; axis < 3; ++axis) place[axis] = static_cast<float>(world[axis]);
  }
  for (const Transform& placement : placements) {
    slot.rows = RowsOf(placement, &build);
    slot.box_rows = RowsOf(placement);
    scene->slots.push_back(slot);
  }
}

Torch TorchAt(const Vector& place, bool linear, std::array<float, 3> colour = {1.f, 1.f, 1.f}, float reach = 10.f) {
  return {.place = {static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2])}, .reach = reach, .colour = colour, .kind = twattila::dlaa_bridge::RT_LIGHT_OF_FIRE | (linear ? 1u : 0u)};
}

// F, a torch's light in all.
double Flux(const Torch& torch, size_t channel = 0) {
  return 4. * PI * PI * ((torch.kind & 1) != 0 ? 1. / 12. : 1. / 30.) * double{torch.colour[channel]} * double{torch.reach} * double{torch.reach};
}

// A solid box's twelve triangles, facing out.
std::vector<Triangle> Solid(const Vector& low, const Vector& high, double weight) {
  std::vector<Triangle> triangles;
  const auto quad = [&](Vector a, Vector b, Vector c, Vector d) {
    triangles.push_back(Plain({a, b, c}, weight));
    triangles.push_back(Plain({a, c, d}, weight));
  };
  const auto& [x0, y0, z0] = low;
  const auto& [x1, y1, z1] = high;
  quad({x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1});
  quad({x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0});
  quad({x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1});
  quad({x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0});
  quad({x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0});
  quad({x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1});
  return triangles;
}

struct Fault {
  std::string file;  // of rt_fire_*
  std::string from;
  std::string to;
};

// Other forms of a triangle's mean weight (TriangleGlow).
const std::string POINT_READ = "FireGlowAt(slot, triangle_index, at, uv, FIRE_TIME)";
const Fault WIDE_READ = {"rt_fire_lights.hlsl", POINT_READ, "FireWeight(slot.form, FireRead(slot, (uvs[0] + uvs[1] + uvs[2]) / 3.f, (uvs[1] - uvs[0]) * (2.f / 3.f), (uvs[2] - uvs[0]) * (2.f / 3.f), fire_time))"};
Fault Reads(int count) { return {"rt_fire_lights.hlsl", "FIRE_READS = 128u", std::format("FIRE_READS = {}u", count)}; }
Fault ShareRead(int side) { return {"rt_fire_lights.hlsl", POINT_READ, std::format("FireWeight(slot.form, FireRead(slot, uv, (uvs[1] - uvs[0]) / {}.f, (uvs[2] - uvs[0]) / {}.f, fire_time))", side, side)}; }
const std::string FRAME_TURNS = "a turn every sixth of the height, by the count of frames";
const std::vector<std::pair<std::string, std::vector<Fault>>> READ_FORMS = {
    {FRAME_TURNS, {{"rt_fire_lights.hlsl", "min(height / 12.f, FIRE_SCROLL * FIRE_TURN_SECONDS)", "height / 6.f"},
                   {"rt_fire_lights.hlsl", "const float turn = floor(FIRE_SCROLL * now / pace + offset);", "const uint turns = (uint)clamp(pace / max(FIRE_SCROLL * abs(fire_time - fire_past_time), 1e-9f), 1.f, 8.f); const uint turn = (task.y + index + fire_frame) / turns;"},
                   {"rt_fire_lights.hlsl", "if (turn == floor(FIRE_SCROLL * before / pace + offset)) continue;", "if ((task.y + index + fire_frame) % turns != 0u) continue;"}}},
    {"one wide read a map", {WIDE_READ}},
    {"4 points", {Reads(4)}},
    {"16 points", {Reads(16)}},
    {"32 points", {Reads(32)}},
    {"64 points", {Reads(64)}},
    {"256 points", {Reads(256)}},
    {"16 reads, each a 16th of the triangle wide", {Reads(16), ShareRead(4)}},
    {"64 reads, each a 64th of the triangle wide", {Reads(64), ShareRead(8)}},
};

enum Mode : uint32_t { CLEAR,
                       LIST,
                       MATCH,
                       FIT,
                       AREA,
                       SUM,
                       TWIN,
                       SCALE,
                       WRITE,
                       FILL,
                       PATCH,
                       MODES };

// The buffers and maps of a frame.
struct Buffers {
  explicit Buffers(gpu::Device* gpu) {
    const auto make = [&](const char* name, uint32_t elements, uint32_t stride, DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN) {
      made[name] = gpu->Buffer(uint64_t{elements} * stride);
      views[name] = {made[name].Get(), format, elements, stride};
    };
    make("fire_slots", MAX_SLOTS, sizeof(Slot));
    make("fire_torches", MAX_TORCHES, sizeof(Torch));
    make("fire_corners", MAX_CORNERS, sizeof(Corner));
    make("fire_slot_bits", MAX_SLOTS / 32, 4);
    make("fire_torch_bits", MAX_TORCHES / 32, 4);
    make("fire_twin_bits", MAX_TORCHES / 32, 4);
    make("fire_torch_shares", MAX_TORCHES, 8);
    make("fire_runs", MAX_TASKS, sizeof(Run));
    make("fire_tasks", MAX_TASKS, 8);
    make("fire_task_areas", MAX_TASKS, 4);
    make("fire_means", MAX_BLOCK, 8);
    make("fire_past_means", MAX_BLOCK, 8);
    make("fire_past", MAX_SLOTS, 16);
    make("fire_args", 6, 4);
    make("fire_counts", sizeof(Counts) / 4, 4);
    make("fire_burning", MAX_SLOTS, 4);
    make("fire_diffuse_scales", 1, 4);
    make("fire_entries", MAX_SLOTS, 16);
    make("probe_floor", MAX_FLOOR, 16);
    make("probe_light", MAX_FLOOR, 16);
    // NVIDIA's own (rt_neeat_host.hpp), at the smallest size: no pass of the screen runs here; room for the fires behind the torches.
    for (const NeeatResource& resource : NeeatResources(8, 8, 0, NEEAT_MAX_LIGHTS)) {
      if (resource.kind == NeeatResource::Kind::TEXTURE) {
        made[resource.name] = gpu->Texture(resource.width, resource.height, resource.format);
      } else {
        made[resource.name] = gpu->Buffer(uint64_t{resource.width} * resource.stride);
      }
      views[resource.name] = {made[resource.name].Get(), resource.format, resource.width, resource.stride};
    }
    for (const auto& [ours, theirs] : std::map<std::string, std::string>{
             {"fire_lights", "u_lightsBuffer"}, {"fire_lights_ex", "u_lightsExBuffer"}, {"fire_current_to_past", "u_historyRemapCurrentToPast"}, {"fire_past_to_current", "u_historyRemapPastToCurrent"}, {"neeat_control", "u_controlBuffer"}, {"neeat_lights", "u_lightsBuffer"}, {"neeat_lights_ex", "u_lightsExBuffer"}, {"neeat_proxy_counts", "u_perLightProxyCounters"}, {"neeat_proxies", "u_lightSamplingProxies"}, {"neeat_tiles", "u_localSamplingBuffer"}, {"neeat_boost", "u_lightWeightsBoost"}, {"neeat_vote_weight", "u_feedbackTotalWeight"}, {"neeat_vote_light", "u_feedbackCandidates"}, {"probe_shares", "fire_torch_shares"}, {"probe_entries", "fire_entries"}}) {
      views[ours] = views.at(theirs);
    }

    std::mt19937 random(11);
    maps["fire_maps[0]"] = Map(gpu, MAP_SIZE, [](uint32_t x, uint32_t) { return Texel{static_cast<float>(0.2 * COLUMN_WEIGHTS[x * COLUMN_WEIGHTS.size() / MAP_SIZE]), 0.f, 1.f, 0.f}; });
    maps["fire_maps[1]"] = Map(gpu, MAP_SIZE, [](uint32_t x, uint32_t y) { return Texel{((x / 8 + y / 8) % 2 == 0) ? 0.2f : 0.f, 0.f, 1.f, 0.f}; });
    const auto noise = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
    maps["fire_maps[2]"] = Map(gpu, MAP_SIZE, [&](uint32_t, uint32_t) { return Texel{noise(0.f, 0.3f), 0.5f, noise(0.f, 0.5f), noise(0.f, 1.f)}; });
    // The same without its x: what a game shader draws with it, less what it draws with this, is the glow.
    std::mt19937 again(11);
    const auto repeat = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(again); };
    maps["no_glow"] = Map(gpu, MAP_SIZE, [&](uint32_t, uint32_t) {
      repeat(0.f, 0.3f);
      const float still = repeat(0.f, 0.5f);
      return Texel{0.f, 0.5f, still, repeat(0.f, 1.f)};
    });
    maps["fire_maps[3]"] = Map(gpu, MAP_SIZE, [](uint32_t, uint32_t) { return Texel{0.2f, 0.f, 0.f, 0.f}; });
    maps["fire_colour_maps[3]"] = Map(gpu, MAP_SIZE, [](uint32_t x, uint32_t y) {
      const float grey = ((x / 8 + y / 8) % 2 == 0) ? 0.1f : 0.f;
      return Texel{grey, grey, grey, 1.f};
    });
    maps["black"] = Map(gpu, MAP_SIZE, [](uint32_t, uint32_t) { return Texel{0.f, 0.f, 0.f, 1.f}; });
    maps["white"] = Map(gpu, MAP_SIZE, [](uint32_t, uint32_t) { return Texel{1.f, 1.f, 1.f, 1.f}; });
    maps["fire_colour_maps[2]"] = Map(gpu, MAP_SIZE, [](uint32_t, uint32_t) { return Texel{0.02f, 0.03f, 0.04f, 0.9f}; });
    maps["premultiplied"] = Map(gpu, MAP_SIZE, [](uint32_t, uint32_t) { return Texel{0.02f * 0.9f, 0.03f * 0.9f, 0.04f * 0.9f, 0.9f}; });
    maps["fire_burnt_maps[2]"] = Map(gpu, MAP_SIZE, [](uint32_t, uint32_t) { return Texel{0.01f, 0.012f, 0.008f, 0.95f}; });
    gpu->Finish();
  }

  using Texel = std::array<float, 4>;
  // A square map with all its levels, each the mean of four texels.
  gpu::ComPtr<ID3D12Resource> Map(gpu::Device* gpu, uint32_t map_size, const std::function<Texel(uint32_t, uint32_t)>& texel) {
    std::vector<std::vector<Texel>> levels(1, std::vector<Texel>(map_size * map_size));
    for (uint32_t y = 0; y < map_size; ++y) {
      for (uint32_t x = 0; x < map_size; ++x) levels[0][y * map_size + x] = texel(x, y);
    }
    for (uint32_t size = map_size / 2; size > 0; size /= 2) {
      std::vector<Texel> level(size_t{size} * size);
      const std::vector<Texel>& finer = levels.back();
      for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
          for (size_t channel = 0; channel < 4; ++channel) {
            const size_t at = size_t{y} * 2 * size * 2 + x * 2;
            level[size_t{y} * size + x][channel] = 0.25f * (finer[at][channel] + finer[at + 1][channel] + finer[at + size * 2][channel] + finer[at + size * 2 + 1][channel]);
          }
        }
      }
      levels.push_back(std::move(level));
    }
    const D3D12_HEAP_PROPERTIES card = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = map_size, .Height = map_size, .DepthOrArraySize = 1, .MipLevels = static_cast<UINT16>(levels.size()), .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    gpu::ComPtr<ID3D12Resource> texture;
    game::Check(gpu->device->CreateCommittedResource(&card, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture)), "map");
    for (UINT level = 0; level < levels.size(); ++level) {
      D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
      uint64_t total = 0;
      gpu->device->GetCopyableFootprints(&desc, level, 1, 0, &footprint, nullptr, nullptr, &total);
      std::vector<uint8_t> rows(total);
      const uint32_t size = map_size >> level;
      for (uint32_t y = 0; y < size; ++y) std::memcpy(rows.data() + size_t{y} * footprint.Footprint.RowPitch, levels[level].data() + size_t{y} * size, size * sizeof(Texel));
      uploads.push_back(gpu->Upload(rows.data(), rows.size()));
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = texture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = level};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = uploads.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
      gpu->list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    return texture;
  }

  // The pass's table, and its maps with all their levels.
  void Bind(gpu::Device* gpu, gpu::Pass* pass) const {
    gpu->Bind(pass, views);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    const UINT step = gpu->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    gpu::Device::ForEachBinding(*pass, [&](const D3D12_SHADER_INPUT_BIND_DESC& bind) {
      if (bind.Type == D3D_SIT_SAMPLER || bind.Type == D3D_SIT_CBUFFER) return;
      const std::string name = bind.Name;
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element, handle.ptr += step) {
        if (name != "fire_maps" && name != "fire_colour_maps" && name != "fire_burnt_maps") continue;
        const auto found = maps.find(std::format("{}[{}]", name, element));
        gpu->device->CreateShaderResourceView(((found != maps.end()) ? found->second : maps.at("black")).Get(), nullptr, handle);
      }
    });
  }

  ID3D12Resource* Get(const std::string& name) const { return made.at(name).Get(); }

  std::map<std::string, gpu::ComPtr<ID3D12Resource>> made;
  std::map<std::string, gpu::ComPtr<ID3D12Resource>> maps;
  std::vector<gpu::ComPtr<ID3D12Resource>> uploads;
  gpu::Views views;
};

// The fire passes, with a fault or without. A faulty build takes the passes its fault does not touch from `good`.
class FirePasses {
 public:
  FirePasses(gpu::Device* gpu, const Paths& paths, const Buffers& buffers, const std::vector<Fault>& faults = {}, const std::set<Mode>& touched = {}, FirePasses* good = nullptr, const std::vector<std::string>& more_flags = {}) : good_(good) {
    std::filesystem::path folder = std::filesystem::path(paths.repository) / "src/games/twattila/dlaa_helper";
    if (!faults.empty()) {
      const std::filesystem::path copy = std::filesystem::path(paths.scratch) / "fault";
      std::filesystem::create_directories(copy);
      std::filesystem::copy_file(folder.parent_path() / "torch_falloff.hlsli", copy.parent_path() / "torch_falloff.hlsli", std::filesystem::copy_options::overwrite_existing);
      for (const char* file : {"rt_fire_lights.hlsl", "rt_fire_inputs.hlsli", "rt_fire_weight.hlsli", "rt_fire_pack.hlsli"}) {
        std::ifstream input(folder / file);
        std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        for (const Fault& fault : faults) {
          if (fault.file != file) continue;
          const size_t at = text.find(fault.from);
          if (at == std::string::npos || text.find(fault.from, at + 1) != std::string::npos) gpu::Fail("the fault's line is not there once: " + fault.from);
          text.replace(at, fault.from.size(), fault.to);
        }
        std::ofstream(copy / file) << text;
      }
      folder = copy;
    }
    for (uint32_t mode = 0; mode < MODES; ++mode) {
      if (good != nullptr && !touched.contains(static_cast<Mode>(mode))) continue;
      std::vector<std::string> flags = {"-I", paths.rtxpt + "\\Rtxpt\\Shaders", "-D", "TARGET_D3D12", "-D", std::format("FIRE_MODE={}", mode)};
      flags.insert(flags.end(), more_flags.begin(), more_flags.end());
      gpu::Pass& pass = passes_[mode];
      pass = gpu->Compile((folder / "rt_fire_lights.hlsl").string(), "main", flags);
      buffers.Bind(gpu, &pass);
    }
  }

  gpu::Pass* Get(uint32_t mode) { return passes_.contains(mode) ? &passes_.at(mode) : good_->Get(mode); }

 private:
  FirePasses* good_;
  std::map<uint32_t, gpu::Pass> passes_;
};

// probe.hlsl; with faults, a copy of it and of the helper's files it includes, at their places in the repository.
std::string ProbeFile(const Paths& paths, const std::vector<Fault>& faults) {
  const std::filesystem::path root = paths.repository;
  const std::filesystem::path probe = "test/tw_rt_fire/probe.hlsl";
  if (faults.empty()) return (root / probe).string();
  const std::filesystem::path copy = std::filesystem::path(paths.scratch) / "fault_tree";
  const std::filesystem::path helper = "src/games/twattila/dlaa_helper";
  std::filesystem::create_directories(copy / helper);
  std::filesystem::create_directories((copy / probe).parent_path());
  std::filesystem::copy_file(root / helper.parent_path() / "torch_falloff.hlsli", copy / helper.parent_path() / "torch_falloff.hlsli", std::filesystem::copy_options::overwrite_existing);
  for (const char* file : {"rt_neeat.hlsli", "rt_fire_hits.hlsli", "rt_fire_inputs.hlsli", "rt_fire_weight.hlsli"}) {
    std::ifstream input(root / helper / file);
    std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    for (const Fault& fault : faults) {
      if (fault.file != file) continue;
      const size_t at = text.find(fault.from);
      if (at == std::string::npos) gpu::Fail("the fault's line is not there: " + fault.from);
      text.replace(at, fault.from.size(), fault.to);
    }
    std::ofstream(copy / helper / file) << text;
  }
  std::filesystem::copy_file(root / probe, copy / probe, std::filesystem::copy_options::overwrite_existing);
  return (copy / probe).string();
}

std::vector<std::string> ProbeFlags(const Paths& paths, uint32_t fault) {
  return {"-I", paths.rtxpt + "\\Rtxpt\\Shaders", "-I", paths.rtxdi, "-D", "TARGET_D3D12", "-D", PICKS[0], "-D", PICKS[1], "-D", PICKS[2], "-D", PICKS[3], "-D", "NEEAT_QUALITY_PRESET=0", "-D", std::format("PROBE_FAULT={}", fault)};
}

struct FrameNumbers {
  uint32_t frame = 1;
  bool past_valid = false;
  float time = 0.f;
  uint32_t watched = NO_KEY;
  float watched_above = 0.f;
};

// A frame of the light list: the fire passes, and NVIDIA's own.
class Frame {
 public:
  Frame(gpu::Device* gpu, const Paths& paths, Buffers* buffers) : gpu_(gpu), buffers_(buffers) {
    const std::vector<std::string> flags = {"-Zsb", "-D", "RTXPT_SHADER_DEBUG=0", "-D", "NEEAT_QUALITY_PRESET=0", "-D", "TARGET_D3D12", "-I", paths.donut};
    for (const char* entry : {"ResetLightProxyCounters", "ResetPastToCurrentHistory", "ComputeWeights", "ProcessClusters", "ComputeProxyCounts", "ComputeProxyBaselineOffsets", "CreateProxyJobs", "ExecuteProxyJobs"}) {
      nvidia_[entry] = gpu->Compile(paths.rtxpt + "\\Rtxpt\\Shaders\\Libraries\\LightsBaker\\LightsBaker.hlsl", entry, flags);
      gpu->Bind(&nvidia_[entry], buffers->views);
    }
    const D3D12_INDIRECT_ARGUMENT_DESC argument = {.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH};
    const D3D12_COMMAND_SIGNATURE_DESC desc = {.ByteStride = 12, .NumArgumentDescs = 1, .pArgumentDescs = &argument};
    game::Check(gpu->device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&signature_)), "command signature");
  }

  void Load(const Scene& scene) {
    if (scene.slots.size() > MAX_SLOTS || scene.torches.size() > MAX_TORCHES || scene.corners.size() > MAX_CORNERS) gpu::Fail("the scene is too large");
    slots = static_cast<uint32_t>(scene.slots.size());
    torches = static_cast<uint32_t>(scene.torches.size());
    gpu_->Write(buffers_->Get("fire_slots"), scene.slots.data(), scene.slots.size() * sizeof(Slot));
    gpu_->Execute();
    gpu_->Write(buffers_->Get("fire_torches"), scene.torches.data(), scene.torches.size() * sizeof(Torch));
    gpu_->Execute();
    gpu_->Write(buffers_->Get("fire_diffuse_scales"), &scene.diffuse_scale, sizeof(scene.diffuse_scale));
    gpu_->Execute();
    // In parts of the list's upload memory.
    const std::vector<gpu::ComPtr<ID3D12Resource>> kept = {gpu_->Upload(scene.corners.data(), std::max<size_t>(scene.corners.size(), 1) * sizeof(Corner))};
    gpu_->list->CopyBufferRegion(buffers_->Get("fire_corners"), 0, kept[0].Get(), 0, scene.corners.size() * sizeof(Corner));
    torch_past_ = scene.torch_past;
    torch_past_.resize(scene.torches.size(), NO_LIGHT);
    records_.clear();
    for (const Torch& torch : scene.torches) records_.push_back(PackTorch({.place = torch.place, .reach = torch.reach}, torch.colour, torch.kind));
    gpu_->Finish();
  }

  // The fire passes, in the order and groups rt_fire_lights.hlsl gives.
  // `times`: two timestamps a pass, before and after it, and FIRE_AREA again until it has run AREA_TIMES times in a row. `modes`:
  // only so many of them.
  static constexpr uint32_t AREA_TIMES = 5;
  void Burn(FirePasses* passes, const Blocks& blocks, const FrameNumbers& numbers, ID3D12QueryHeap* times = nullptr, uint32_t modes = MODES) {
    const auto groups = [](uint32_t items) { return (items + 63) / 64; };
    const auto stamp = [&](UINT index) {
      if (times != nullptr) gpu_->list->EndQuery(times, D3D12_QUERY_TYPE_TIMESTAMP, index);
    };
    // The helper swaps the two buffers.
    gpu_->list->CopyResource(buffers_->Get("fire_past_means"), buffers_->Get("fire_means"));
    gpu_->Write(buffers_->Get("u_historyRemapCurrentToPast"), torch_past_.data(), torch_past_.size() * 4);
    gpu_->Execute();
    for (uint32_t mode = 0; mode < modes; ++mode) {
      gpu::Pass* pass = passes->Get(mode);
      stamp(2 * mode);
      const auto set = [&](const char* name, auto value) { gpu::Device::Set(pass, "Fire", name, value); };
      set("fire_slot_count", slots);
      set("fire_torch_count", torches);
      set("fire_frame", numbers.frame);
      set("fire_time", numbers.time);
      set("fire_first", torches);
      set("fire_block", blocks.triangles);
      set("fire_cluster_first", torches + blocks.triangles);
      set("fire_cluster_block", blocks.clusters);
      set("fire_task_block", blocks.tasks);
      set("fire_past_valid", numbers.past_valid ? 1u : 0u);
      set("fire_past_first", past_first_);
      set("fire_past_time", past_time_);
      set("fire_watched", numbers.watched);
      set("fire_watched_above", numbers.watched_above);
      const bool by_runs = mode == SUM || mode == SCALE || mode == PATCH;
      if (by_runs || mode == AREA || mode == WRITE) {
        gpu_->Dispatch(pass, 0, 0, 0);
        gpu_->list->ExecuteIndirect(signature_.Get(), 1, buffers_->Get("fire_args"), by_runs ? 12 : 0, nullptr, 0);
        stamp(2 * mode + 1);
        for (uint32_t again = MODES; mode == AREA && times != nullptr && again < MODES + AREA_TIMES - 1; ++again) {
          gpu_->Dispatch(pass, 0, 0, 0);
          stamp(2 * again);
          gpu_->list->ExecuteIndirect(signature_.Get(), 1, buffers_->Get("fire_args"), 0, nullptr, 0);
          stamp(2 * again + 1);
        }
        continue;
      }
      uint32_t count = 1;
      if (mode == CLEAR) count = groups(std::max({slots, torches, static_cast<uint32_t>(sizeof(Counts) / 4)}));
      if (mode == LIST) count = groups(slots);
      if (mode == MATCH || mode == TWIN) count = groups(torches);
      if (mode == FILL) count = groups(blocks.triangles + blocks.clusters);
      gpu_->Dispatch(pass, count, 1, 1);
      stamp(2 * mode + 1);
      if (mode == FIT) gpu_->Execute();  // fire_args: back in COMMON, then read as arguments
    }
    gpu_->Execute();
    past_first_ = torches;
    past_time_ = numbers.time;
  }

  // The whole list: what NVIDIA's host does in a frame without votes, with the fire passes after the torches' upload and
  // ProcessClusters after ComputeWeights [NV: LightsBaker.cpp:1228-1345].
  void Build(FirePasses* passes, const Blocks& blocks, bool clusters, const FrameNumbers& numbers = {}) {
    NeeatState state;
    // From above, far away: the clusters look small.
    NeeatFrame frame = state.Begin({.trace = 1, .width = 8, .height = 8, .torches = torches, .fire_triangles = blocks.triangles, .fire_clusters = blocks.clusters, .camera = {0.f, 3000.f, 0.f}, .view_projection = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 0.f, 0.f, 0.1f}, {0.f, -1.f, 0.f, 3000.f}}}, .reversed_depth = true}, {.light_room = NEEAT_MAX_LIGHTS});
    if (!clusters) frame.control.BakerConstants.EnableLightClusters = 0;
    gpu_->Write(buffers_->Get("u_controlBuffer"), &frame.control, sizeof(frame.control));
    gpu_->Execute();
    for (const NeeatStep& step : frame.early) {
      if (step.entry != nullptr) {
        gpu_->Dispatch(&nvidia_.at(step.entry), step.groups[0], step.groups[1], step.groups[2], step.barrier);
        continue;
      }
      gpu_->Execute();
      const std::vector<nvidia::PolymorphicLightInfoEx> records_ex(records_.size(), nvidia::PolymorphicLightInfoEx::empty());
      gpu_->Write(buffers_->Get("u_lightsBuffer"), records_.data(), records_.size() * sizeof(records_[0]));
      gpu_->Write(buffers_->Get("u_lightsExBuffer"), records_ex.data(), records_ex.size() * sizeof(records_ex[0]));
      gpu_->Execute();
      Burn(passes, blocks, numbers);
    }
    gpu_->Execute();
  }

  uint32_t slots = 0;
  uint32_t torches = 0;

 private:
  gpu::Device* gpu_;
  Buffers* buffers_;
  uint32_t past_first_ = 0;
  float past_time_ = 0.f;
  std::map<std::string, gpu::Pass> nvidia_;
  gpu::ComPtr<ID3D12CommandSignature> signature_;
  std::vector<nvidia::PolymorphicLightInfo> records_;
  std::vector<uint32_t> torch_past_;
};

// A triangle light as NVIDIA's lists store it, read back.
struct StoredTriangle {
  double area;
  Vector radiance;
  Vector normal;
  Vector centre;
};

Vector StoredColour(const nvidia::PolymorphicLightInfo& light) {
  // [NV: PolymorphicLight.hlsli:845-895]
  if ((light.LogRadiance & 0xFFFFu) == 0) return {};
  const double range = nvidia::kPolymorphicLightMaxLog2Radiance - nvidia::kPolymorphicLightMinLog2Radiance;
  const double brightest = std::exp2((static_cast<double>((light.LogRadiance & 0xFFFFu) - 1u) / 65534.) * range + nvidia::kPolymorphicLightMinLog2Radiance);
  return {(light.ColorTypeAndFlags & 0xFFu) / 255. * brightest, ((light.ColorTypeAndFlags >> 8) & 0xFFu) / 255. * brightest, ((light.ColorTypeAndFlags >> 16) & 0xFFu) / 255. * brightest};
}

uint32_t TypeOf(const nvidia::PolymorphicLightInfo& light) { return (light.ColorTypeAndFlags >> nvidia::kPolymorphicLightTypeShift) & nvidia::kPolymorphicLightTypeMask; }

StoredTriangle Stored(const nvidia::PolymorphicLightInfo& light) {
  const auto half = [](uint32_t bits) { return double{DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(bits))}; };
  const Vector edge1 = {half(light.Direction1 & 0xFFFFu), half(light.Direction2 & 0xFFFFu), half(light.Scalars & 0xFFFFu)};
  const Vector edge2 = {half(light.Direction1 >> 16), half(light.Direction2 >> 16), half(light.Scalars >> 16)};
  const Vector cross = Cross(edge1, edge2);
  const double length = Length(cross);
  return {.area = 0.5 * length, .radiance = StoredColour(light), .normal = (length > 0.) ? Vector{cross[0] / length, cross[1] / length, cross[2] / length} : Vector{}, .centre = {light.Center.x, light.Center.y, light.Center.z}};
}

struct Result {
  std::vector<nvidia::PolymorphicLightInfo> lights;
  std::vector<nvidia::PolymorphicLightInfoEx> lights_ex;
  std::vector<uint32_t> to_past;
  std::vector<uint32_t> to_current;
  std::vector<uint32_t> twins;
  std::vector<Entry> entries;
  std::vector<Run> runs;
  Counts counts;
  bool IsTwin(uint32_t torch) const { return ((twins[torch / 32] >> (torch % 32)) & 1u) != 0; }
};

Result Read(gpu::Device* gpu, const Buffers& buffers, const Frame& frame, const Blocks& blocks) {
  const size_t total = size_t{frame.torches} + blocks.triangles + blocks.clusters;
  Result result;
  result.lights = gpu->Read<nvidia::PolymorphicLightInfo>(buffers.Get("u_lightsBuffer"), total);
  result.lights_ex = gpu->Read<nvidia::PolymorphicLightInfoEx>(buffers.Get("u_lightsExBuffer"), total);
  result.to_past = gpu->Read<uint32_t>(buffers.Get("u_historyRemapCurrentToPast"), total);
  result.to_current = gpu->Read<uint32_t>(buffers.Get("u_historyRemapPastToCurrent"), total);
  result.twins = gpu->Read<uint32_t>(buffers.Get("fire_twin_bits"), MAX_TORCHES / 32);
  result.entries = gpu->Read<Entry>(buffers.Get("fire_entries"), std::max(frame.slots, 1u));
  result.counts = gpu->Read<Counts>(buffers.Get("fire_counts"), 1)[0];
  result.runs = gpu->Read<Run>(buffers.Get("fire_runs"), std::max(result.counts.runs, 1u));
  return result;
}

// The sum of pi x radiance x area over a run's triangles.
Vector RunFlux(const Result& result, const Run& run) {
  Vector sum = {};
  for (uint32_t index = 0; index < run.triangles; ++index) {
    const StoredTriangle triangle = Stored(result.lights[run.first + index]);
    for (size_t channel = 0; channel < 3; ++channel) sum[channel] += PI * triangle.radiance[channel] * triangle.area;
  }
  return sum;
}

// A planted table: its triangles with their weights, its light, and the light of both on the floor (r2386\s0, rev5).
struct Table {
  bool linear = false;
  Vector light = {};
  std::vector<std::pair<std::array<Vector, 3>, double>> triangles;
  std::vector<double> radiance;
  std::vector<std::array<double, 4>> floor;  // x, z, the triangles' light, the point's
};

Table ReadTable(const std::string& path) {
  std::ifstream file(path);
  if (!file) gpu::Fail("no " + path);
  Table table;
  std::string line;
  while (std::getline(file, line)) {
    std::istringstream words(line);
    std::string word;
    if (line.starts_with("# reach")) {
      while (words >> word) {
        if (word == "height") words >> table.light[1];
        if (word == "light") words >> table.light[0] >> table.light[1] >> table.light[2];
        if (word == "kind") {
          words >> word;
          table.linear = word == "linear";
        }
        if (word == "radiance") {
          for (double value = 0.; words >> value;) table.radiance.push_back(value);
        }
      }
    } else if (line.starts_with("#")) {
      words >> word;
      double weight = -1.;
      if (line.starts_with("# w")) words >> word >> weight;
      std::array<Vector, 3> corners;
      for (Vector& corner : corners) words >> corner[0] >> corner[1] >> corner[2];
      table.triangles.emplace_back(corners, weight);
    } else if (!line.starts_with("x")) {
      std::array<double, 4> row;
      if (words >> row[0] >> row[1] >> row[2] >> row[3]) table.floor.push_back(row);
    }
  }
  if (!table.radiance.empty()) {
    const double brightest = std::ranges::max(table.radiance);
    for (size_t index = 0; index < table.triangles.size(); ++index) table.triangles[index].second = std::round(table.radiance[index] / brightest * 100.) / 100.;
  }
  return table;
}

// rt_neeat.hlsli's sampler over the list, on the table's floor.
class Probe {
 public:
  Probe(gpu::Device* gpu, const Paths& paths, const Buffers& buffers, uint32_t fault) : gpu_(gpu), buffers_(&buffers) {
    pass_ = gpu->Compile(ProbeFile(paths, {}), "Light", ProbeFlags(paths, fault));
    buffers.Bind(gpu, &pass_);
  }

  std::vector<std::array<float, 4>> Light(const std::vector<std::array<double, 4>>& floor, bool twins_kept) {
    std::vector<std::array<float, 4>> places;
    for (const auto& row : floor) places.push_back({static_cast<float>(row[0]), 0.f, static_cast<float>(row[1]), 0.f});
    gpu_->Write(buffers_->Get("probe_floor"), places.data(), places.size() * sizeof(places[0]));
    gpu_->Execute();
    const auto set = [&](const char* name, uint32_t value) { gpu::Device::Set(&pass_, "Probe", name, value); };
    set("probe_count", static_cast<uint32_t>(places.size()));
    set("probe_samples", PROBE_SAMPLES);
    set("probe_seed", 1);
    set("probe_twins_kept", twins_kept ? 1 : 0);
    gpu_->Dispatch(&pass_, static_cast<uint32_t>(places.size() + 63) / 64, 1, 1);
    gpu_->Execute();
    return gpu_->Read<std::array<float, 4>>(buffers_->Get("probe_light"), places.size());
  }

 private:
  gpu::Device* gpu_;
  const Buffers* buffers_;
  gpu::Pass pass_;
};

// The other way to a fire: a path's rays, on the table's floor.
class RayProbe {
 public:
  // `fires`: with the helper's own picks and weights at a path's hit (probe.hlsl PROBE_FIRES); 0: NVIDIA's sampler alone.
  RayProbe(gpu::Device* gpu, const Paths& paths, const Buffers& buffers, bool votes, const std::vector<Fault>& faults = {}, uint32_t fault = 0, uint32_t fires = 0) : gpu_(gpu), buffers_(&buffers) {
    std::vector<std::string> flags = ProbeFlags(paths, fault);
    if (fires != 0) flags.insert(flags.end(), {"-D", "PATH_FIRES", "-D", std::format("PROBE_FIRES={}u", fires)});
    if (!votes) flags.insert(flags.end(), {"-D", "RTXPT_SKIP_NEEAT_FEEDBACK=1"});
    const std::string file = ProbeFile(paths, faults);
    rays_ = gpu->Compile(file, "Rays", flags);
    glow_ = gpu->Compile(file, "Glow", flags);
    buffers.Bind(gpu, &rays_);
    buffers.Bind(gpu, &glow_);
  }

  // RAYS_WEIGHED: with their weight, but without the light samples, which vote too.
  enum Ways : uint32_t { RAYS_ALONE,
                         BOTH_WEIGHED,
                         RAYS_WEIGHED };

  // The light samples' part and the rays'.
  std::vector<std::array<float, 4>> Rays(const std::vector<std::array<double, 4>>& floor, uint32_t triangles, Ways ways, uint32_t samples, uint32_t slots = 1) {
    std::vector<std::array<float, 4>> places;
    for (const auto& row : floor) places.push_back({static_cast<float>(row[0]), 0.f, static_cast<float>(row[1]), 0.f});
    gpu_->Write(buffers_->Get("probe_floor"), places.data(), places.size() * sizeof(places[0]));
    gpu_->Execute();
    gpu::Device::Set(&rays_, "Paths", "neeat_firefly_threshold", 0.f);
    return Run(&rays_, static_cast<uint32_t>(places.size()), triangles, ways, samples, slots, 0.f);
  }

  // Each triangle's mean weight at that time of the game, from `samples` points.
  std::vector<std::array<float, 4>> Glow(uint32_t triangles, uint32_t samples, float time) { return Run(&glow_, triangles, triangles, RAYS_ALONE, samples, 1, time); }

  // After other maps.
  void BindMaps() { buffers_->Bind(gpu_, &glow_); }

 private:
  std::vector<std::array<float, 4>> Run(gpu::Pass* pass, uint32_t count, uint32_t triangles, Ways ways, uint32_t samples, uint32_t slots, float time) {
    const auto set = [&](const char* name, auto value) { gpu::Device::Set(pass, "Probe", name, value); };
    set("probe_count", count);
    set("probe_samples", samples);
    set("probe_seed", 3u);
    set("probe_twins_kept", 0u);
    set("probe_ways", static_cast<uint32_t>(ways));
    set("probe_triangles", triangles);
    set("probe_slots", slots);
    set("probe_time", time);
    gpu_->Dispatch(pass, (count + 63) / 64, 1, 1);
    gpu_->Execute();
    return gpu_->Read<std::array<float, 4>>(buffers_->Get("probe_light"), count);
  }

  gpu::Device* gpu_;
  const Buffers* buffers_;
  gpu::Pass rays_;
  gpu::Pass glow_;
};

struct Tools {
  gpu::Device* gpu;
  const Paths* paths;
  Buffers* buffers;
  Frame* frame;
  FirePasses* good;
  std::array<Probe*, 3> probes;  // by PROBE_FAULT
  RayProbe* rays;
};

// planted_ground.py's bar, T8 (a): the floor's sum and each ring's within 5 % of the truth; at most 0.1 % of the brightest
// truth where the truth is 0.
struct Judged {
  double worst = 0.;
  double dark = 0.;
  double sum = 0.;
  double chance = 0.;
  double through_clusters = 0.;
  bool Passes() const { return worst <= 0.05 && dark <= 0.001; }
};

Judged Judge(const std::vector<std::array<double, 4>>& floor, const std::vector<std::array<float, 4>>& light) {
  constexpr std::array<double, 7> RINGS = {0., 1., 2., 3., 4., 6., 8.};
  Judged judged;
  std::array<double, RINGS.size() + 1> truths = {};
  std::array<double, RINGS.size() + 1> values = {};
  std::array<int, RINGS.size() + 1> counts = {};
  double brightest = 0.;
  for (size_t index = 0; index < floor.size(); ++index) {
    const double truth = floor[index][2];
    const double value = double{light[index][0]} + double{light[index][1]};
    brightest = std::max(brightest, truth);
    judged.chance = std::max(judged.chance, double{light[index][2]});
    judged.through_clusters += light[index][3];
    if (!(truth > 0.)) {
      judged.dark = std::max(judged.dark, value);
      continue;
    }
    const auto add = [&](size_t part) {
      truths[part] += truth;
      values[part] += value;
      ++counts[part];
    };
    add(RINGS.size());
    const double distance = std::hypot(floor[index][0], floor[index][1]);
    for (size_t ring = 0; ring + 1 < RINGS.size(); ++ring) {
      if (distance >= RINGS[ring] && distance < RINGS[ring + 1]) add(ring);
    }
  }
  judged.dark /= brightest;
  judged.sum = values[RINGS.size()];
  for (size_t part = 0; part <= RINGS.size(); ++part) {
    if (counts[part] >= 16) judged.worst = std::max(judged.worst, std::abs(values[part] / truths[part] - 1.));
  }
  return judged;
}

const std::vector<std::string> TABLES = {"sheet_smooth", "sheet_linear", "box_smooth", "box_linear", "box_weights_smooth", "box_weights_linear"};
Table GroundTable(const Paths& paths, const std::string& name) { return ReadTable(paths.truth + "\\s0\\planted_ground_" + name + ".tsv"); }
Table CornerTable(const Paths& paths, bool linear) { return ReadTable(paths.truth + "\\rev5\\planted_corner_" + (linear ? "linear" : "smooth") + ".tsv"); }

std::vector<Triangle> TrianglesOf(const Table& table) {
  std::vector<Triangle> triangles;
  for (const auto& [corners, weight] : table.triangles) triangles.push_back(Plain(corners, weight));
  return triangles;
}

Judged RunTable(const Tools& tools, const Table& table, int splits, bool clusters, FirePasses* passes = nullptr, uint32_t probe = 0) {
  Scene scene;
  scene.torches.push_back(TorchAt(table.light, table.linear));
  Place(&scene, Split(TrianglesOf(table), splits));
  tools.frame->Load(scene);
  tools.frame->Build((passes != nullptr) ? passes : tools.good, {}, clusters);
  return Judge(table.floor, tools.probes[probe]->Light(table.floor, false));
}

// (a)
void PartGround(const Tools& tools) {
  for (const std::string& name : TABLES) {
    const Table table = GroundTable(*tools.paths, name);
    const Judged few = RunTable(tools, table, 0, true);
    const Judged on = RunTable(tools, table, 2, true);
    const Judged off = RunTable(tools, table, 2, false);
    const Result result = Read(tools.gpu, *tools.buffers, *tools.frame, {});
    // What the table's own rule gives each triangle.
    double worst_radiance = 0.;
    for (uint32_t index = 0; index < result.runs[0].triangles; ++index) {
      const double wanted = table.radiance[index / 16];
      worst_radiance = std::max(worst_radiance, std::abs(Stored(result.lights[result.runs[0].first + index]).radiance[0] - wanted) / table.radiance[0]);
    }
    const bool picks = (table.triangles.size() > 4 || few.through_clusters == 0.) && on.through_clusters > 0. && off.through_clusters == 0.;
    Report(few.Passes() && on.Passes() && off.Passes() && worst_radiance <= 0.005 && picks && std::max({few.chance, on.chance, off.chance}) <= 1e-5 && std::abs(on.sum / off.sum - 1.) <= 0.01,
           std::format("(a) {}: total and rings off by {:.2f} % at most ({} triangles), {:.2f} % ({} triangles, clusters on), {:.2f} % (off), bar 5 %; where the truth is 0: {:.3f} % of the brightest, bar 0.1 %; radiance off by {:.3f} %; a light's chance by {:.1e}; {:.0f} % of the picks through clusters",
                       name, 100. * few.worst, table.triangles.size(), 100. * on.worst, table.triangles.size() * 16, 100. * off.worst, 100. * std::max({few.dark, on.dark, off.dark}), 100. * worst_radiance, std::max({few.chance, on.chance, off.chance}), 100. * on.through_clusters / (static_cast<double>(PROBE_SAMPLES) * static_cast<double>(table.floor.size()))));
  }
  // The wall with a checkerboard: the sheet, its fire map once across the wall's height; the truth is the board's own light,
  // summed over its squares.
  for (const char* name : {"sheet_smooth", "sheet_linear"}) {
    Table table = GroundTable(*tools.paths, name);
    std::vector<Triangle> triangles;
    for (const auto& [corners, weight] : table.triangles) {
      Triangle triangle = {.corners = corners};
      for (size_t corner = 0; corner < 3; ++corner) triangle.uvs[corner] = {static_cast<float>((corners[corner][2] + 1.) / 1.5 / 1.2), static_cast<float>((corners[corner][1] - 0.5) / 1.5 / 1.5)};
      triangles.push_back(triangle);
    }
    constexpr double SQUARE = 1.5 / 32.;
    const double board_radiance = Flux(TorchAt(table.light, table.linear)) / (PI * 0.5 * 3.);
    for (auto& row : table.floor) {
      double light = 0.;
      for (int y = 0; y < 32; ++y) {
        for (int z = 0; z * SQUARE < 2.; ++z) {
          if ((y + z) % 2 != 0) continue;
          const double width = std::min(SQUARE, 2. - z * SQUARE);
          const Vector to_square = Vector{0., 0.5 + (y + 0.5) * SQUARE, -1. + z * SQUARE + 0.5 * width} - Vector{row[0], 0., row[1]};
          const double square = Dot(to_square, to_square);
          light += std::max(row[0], 0.) * to_square[1] / (square * square) * SQUARE * width;
        }
      }
      row[2] = board_radiance * light / PI;
    }
    std::array<Judged, 3> judged;
    double worst_weight = 0.;
    for (size_t cell = 0; cell < 3; ++cell) {
      Scene scene;
      scene.torches.push_back(TorchAt(table.light, table.linear));
      Place(&scene, Split(triangles, (cell == 0) ? 0 : 2), {}, 1);
      tools.frame->Load(scene);
      tools.frame->Build(tools.good, {}, cell != 2);
      judged[cell] = Judge(table.floor, tools.probes[0]->Light(table.floor, false));
      if (cell == 0) {
        for (const float weight : tools.gpu->Read<float>(tools.buffers->Get("fire_means"), 4)) worst_weight = std::max(worst_weight, std::abs(weight * BURN_FACTOR / (0.5 * FULL_WEIGHT) - 1.));
      }
    }
    Report(judged[0].Passes() && judged[1].Passes() && judged[2].Passes(),
           std::format("(a) checkerboard {}: off by {:.2f} % at most (2 triangles, each one's mean off by {:.2f} %), {:.2f} % (32, clusters on), {:.2f} % (off), bar 5 %; where the truth is 0: {:.3f} %",
                       name, 100. * judged[0].worst, 100. * worst_weight, 100. * judged[1].worst, 100. * judged[2].worst, 100. * std::max({judged[0].dark, judged[1].dark, judged[2].dark})));
  }
}

// (b2): R, the light of the corner's triangles over the point light's on the same floor.
double CornerRatio(const Tools& tools, bool linear, bool twins_kept, FirePasses* passes = nullptr) {
  const Table table = CornerTable(*tools.paths, linear);
  Scene scene;
  scene.torches.push_back(TorchAt(table.light, table.linear));
  Place(&scene, Split(TrianglesOf(table), 1));
  tools.frame->Load(scene);
  tools.frame->Build((passes != nullptr) ? passes : tools.good, {}, true);
  double light = 0.;
  double point = 0.;
  const std::vector<std::array<float, 4>> got = tools.probes[0]->Light(table.floor, twins_kept);
  for (size_t index = 0; index < got.size(); ++index) {
    light += double{got[index][0]} + double{got[index][1]};
    point += table.floor[index][3];
  }
  return light / point;
}

void PartCorner(const Tools& tools) {
  for (const bool linear : {false, true}) {
    const double wanted = linear ? 2.37 : 1.48;
    const double ratio = CornerRatio(tools, linear, false);
    const double kept = CornerRatio(tools, linear, true);
    Report(std::abs(ratio - wanted) <= 0.05 && std::abs(kept - ratio - 1.) <= 0.05,
           std::format("(b2) corner, {}: R {:.3f}, wanted {:.2f} +- 0.05; planted fault caught: the twin kept beside its triangles raises it by {:.3f}", linear ? "linear" : "smooth", ratio, wanted, kept - ratio));
  }
}

// The town of (b), (i): placements of every kind, turned, scaled, some mirrored, and torches in them, between them and in two
// at once; the answer worked out here in doubles.
Scene Town(std::mt19937* random) {
  const auto number = [random](double low, double high) { return std::uniform_real_distribution<double>(low, high)(*random); };
  Scene scene;
  for (int index = 0; index < 300; ++index) {
    const Vector place = {number(-60., 60.), number(0., 4.), number(-60., 60.)};
    const Transform transform = {.degrees = number(0., 360.), .scale = {number(0.5, 2.) * ((index % 5 == 0) ? -1. : 1.), number(0.5, 2.), number(0.5, 2.)}, .place = place};
    const Vector half = {number(0.5, 4.), number(0.5, 3.), number(0.5, 4.)};
    std::vector<Triangle> triangles;
    for (Triangle& triangle : Split(Solid({place[0] - half[0], place[1], place[2] - half[2]}, {place[0] + half[0], place[1] + 2. * half[1], place[2] + half[2]}, 1.), index % 3)) {
      const std::array<float, 2> uv = ColumnUv(COLUMN_WEIGHTS[(*random)() % COLUMN_WEIGHTS.size()]);
      triangles.push_back({triangle.corners, {uv, uv, uv}});
    }
    if (index % 17 == 0) triangles.resize(1 + index % 4);
    Slot* slot = Place(&scene, triangles, transform, 0, static_cast<uint32_t>(index));
    if (index % 11 == 0) slot->burn = 0.f;
    if (index % 13 == 0) slot->form = FORM_NONE;
    if ((*random)() % 3 != 0) scene.torches.push_back(TorchAt({place[0] + number(-0.3, 0.3), place[1] + half[1], place[2] + number(-0.3, 0.3)}, index % 2 == 0, {static_cast<float>(number(0.5, 200.)), static_cast<float>(number(0.5, 100.)), static_cast<float>(number(0.1, 20.))}, static_cast<float>(number(4., 16.))));
    if (index % 3 == 0) scene.torches.push_back(TorchAt({number(-60., 60.), number(0., 6.), number(-60., 60.)}, false, {50.f, 30.f, 10.f}));
  }
  return scene;
}

struct Answer {
  std::vector<bool> twins;
  std::vector<Vector> scales;        // by slot
  std::vector<double> run_areas;     // by slot: area x weight
  std::vector<double> torch_areas;   // by torch
  Vector flux = {};                  // of all twins
};

Answer Expect(const Scene& scene) {
  Answer answer = {.twins = std::vector<bool>(scene.torches.size()), .scales = std::vector<Vector>(scene.slots.size()), .run_areas = std::vector<double>(scene.slots.size()), .torch_areas = std::vector<double>(scene.torches.size())};
  std::vector<std::vector<bool>> holds(scene.slots.size(), std::vector<bool>(scene.torches.size()));
  for (size_t index = 0; index < scene.slots.size(); ++index) {
    const Slot& slot = scene.slots[index];
    if (!(slot.burn > 0.f) || slot.form == FORM_NONE) continue;
    std::array<Vector, 3> rows;
    for (size_t row = 0; row < 3; ++row) rows[row] = {slot.rows[row][0], slot.rows[row][1], slot.rows[row][2]};
    const double determinant = Dot(rows[0], Cross(rows[1], rows[2]));
    for (size_t torch = 0; torch < scene.torches.size(); ++torch) {
      Vector from;
      for (size_t axis = 0; axis < 3; ++axis) from[axis] = double{scene.torches[torch].place[axis]} - slot.rows[axis][3];
      const Vector x = Cross(rows[1], rows[2]);
      const Vector y = Cross(rows[2], rows[0]);
      const Vector z = Cross(rows[0], rows[1]);
      bool inside = true;
      for (size_t axis = 0; axis < 3; ++axis) {
        const double mesh = (x[axis] * from[0] + y[axis] * from[1] + z[axis] * from[2]) / determinant;
        inside = inside && mesh >= slot.box_low[axis] && mesh <= slot.box_high[axis];
      }
      holds[index][torch] = inside;
    }
    for (uint32_t triangle = 0; triangle < slot.triangles; ++triangle) {
      std::array<Vector, 3> corners;
      for (size_t corner = 0; corner < 3; ++corner) {
        const Corner& stored = scene.corners[slot.first_corner + triangle * 3 + corner];
        const Vector mesh = {stored.place[0], stored.place[1], stored.place[2]};
        for (size_t row = 0; row < 3; ++row) corners[corner][row] = Dot(rows[row], mesh) + slot.rows[row][3];
      }
      const size_t column = static_cast<size_t>(scene.corners[slot.first_corner + triangle * 3].uv[0] * 1.2 * COLUMN_WEIGHTS.size());
      answer.run_areas[index] += 0.5 * Length(Cross(corners[1] - corners[0], corners[2] - corners[0])) * FULL_WEIGHT * COLUMN_WEIGHTS[column];
    }
  }
  for (size_t torch = 0; torch < scene.torches.size(); ++torch) {
    double area = 0.;
    for (size_t index = 0; index < scene.slots.size(); ++index) area += holds[index][torch] ? answer.run_areas[index] : 0.;
    answer.torch_areas[torch] = area;
    answer.twins[torch] = area > 0.;
    const double share = std::min(area / WHOLE_AREA, 1.);
    if (!answer.twins[torch]) continue;
    for (size_t channel = 0; channel < 3; ++channel) {
      answer.flux[channel] += share * Flux(scene.torches[torch], channel);
      for (size_t index = 0; index < scene.slots.size(); ++index) answer.scales[index][channel] += holds[index][torch] ? share * Flux(scene.torches[torch], channel) / (PI * area) : 0.;
    }
  }
  return answer;
}

// (b): one placement; two that share a torch; two torches in one placement; then the town.
double SumOff(const Tools& tools, const Scene& scene, FirePasses* passes, const std::vector<std::vector<uint32_t>>& slots_of, const std::vector<std::vector<uint32_t>>& torches_of) {
  tools.frame->Load(scene);
  tools.frame->Burn(passes, {}, {});
  const Result result = Read(tools.gpu, *tools.buffers, *tools.frame, {});
  double worst = 0.;
  for (size_t part = 0; part < slots_of.size(); ++part) {
    Vector sum = {};
    Vector wanted = {};
    for (const Run& run : std::vector<Run>(result.runs.begin(), result.runs.begin() + result.counts.runs)) {
      if (std::ranges::find(slots_of[part], run.slot) == slots_of[part].end()) continue;
      const Vector flux = RunFlux(result, run);
      for (size_t channel = 0; channel < 3; ++channel) sum[channel] += flux[channel];
    }
    for (const uint32_t torch : torches_of[part]) {
      for (size_t channel = 0; channel < 3; ++channel) wanted[channel] += Flux(scene.torches[torch], channel);
    }
    for (size_t channel = 0; channel < 3; ++channel) worst = std::max(worst, std::abs(sum[channel] / wanted[channel] - 1.));
  }
  return worst;
}

Scene SharedScene() {
  Scene scene;
  const std::array<float, 3> colour = {3.f, 2.f, 1.f};
  Place(&scene, Split(Solid({-1., 0., -1.}, {1., 3., 1.}, 0.75), 1));
  scene.torches.push_back(TorchAt({0.3, 1., 0.2}, false, colour));
  // Two placements that share a torch.
  Place(&scene, Split(Solid({20., 0., 0.}, {22., 3., 2.}, 1.), 1), {.degrees = 10.});
  Place(&scene, Split(Solid({20.5, 0., 0.}, {23., 2., 3.}, 0.25), 2), {.degrees = -70., .scale = {-1., 1., 3.}});
  scene.torches.push_back(TorchAt({21.5, 1., 1.}, true, colour));
  // Two torches in one placement.
  Place(&scene, Split(Solid({-24., 0., 0.}, {-20., 3., 4.}, 0.5), 1), {.degrees = 90.});
  scene.torches.push_back(TorchAt({-21., 1., 1.}, true, colour));
  scene.torches.push_back(TorchAt({-23., 1.5, 3.}, false, {0.5f, 1.f, 2.f}, 6.f));
  return scene;
}
const std::vector<std::vector<uint32_t>> SHARED_SLOTS = {{0}, {1, 2}, {3}};
const std::vector<std::vector<uint32_t>> SHARED_TORCHES = {{0}, {1}, {2, 3}};

void PartSums(const Tools& tools) {
  const double worst = SumOff(tools, SharedScene(), tools.good, SHARED_SLOTS, SHARED_TORCHES);
  Report(worst <= 0.01, std::format("(b) per twin, the sum of pi x radiance x area is its F within {:.3f} %, every channel, bar 1 %: one placement, two with one torch, one with two", 100. * worst));

  std::mt19937 random(5);
  const Scene scene = Town(&random);
  const Answer answer = Expect(scene);
  const Blocks blocks = {.triangles = 65536, .clusters = 4096, .tasks = 1024};
  tools.frame->Load(scene);
  tools.frame->Burn(tools.good, blocks, {});
  const Result result = Read(tools.gpu, *tools.buffers, *tools.frame, blocks);
  size_t twins = 0;
  size_t wrong_twins = 0;
  for (size_t torch = 0; torch < scene.torches.size(); ++torch) {
    twins += answer.twins[torch] ? 1 : 0;
    wrong_twins += (answer.twins[torch] != result.IsTwin(static_cast<uint32_t>(torch))) ? 1 : 0;
  }
  double worst_scale = 0.;
  size_t wrong_entries = 0;
  for (uint32_t slot = 0; slot < scene.slots.size(); ++slot) {
    const Entry& entry = result.entries[slot];
    const bool lit = answer.scales[slot][0] > 0.;
    if (lit != (entry[0] != NO_LIGHT) || (!lit && (entry[1] != 0 || entry[2] != 0 || entry[3] != 0))) ++wrong_entries;
    if (!lit || entry[0] == NO_LIGHT) continue;
    const std::array<uint32_t, 3> halves = {entry[1] & 0xFFFFu, entry[1] >> 16, entry[2] & 0xFFFFu};
    for (size_t channel = 0; channel < 3; ++channel) {
      worst_scale = std::max(worst_scale, std::abs(64. * DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(halves[channel])) / answer.scales[slot][channel] - 1.));
    }
    float burn = 0.f;
    std::memcpy(&burn, &entry[3], 4);
    if ((entry[2] >> 16) != scene.slots[slot].form || burn != scene.slots[slot].burn) ++wrong_entries;
  }
  Vector sum = {};
  size_t inward = 0;
  for (uint32_t index = 0; index < result.counts.runs; ++index) {
    const Run& run = result.runs[index];
    const Vector flux = RunFlux(result, run);
    for (size_t channel = 0; channel < 3; ++channel) sum[channel] += flux[channel];
    // The solids face out in the mesh's own winding, so a mirrored one is planted facing in: right after NVIDIA's swap.
    const Slot& slot = scene.slots[run.slot];
    const bool mirrored = run.slot % 5 == 0;
    if (slot.triangles < 12) continue;
    Vector middle = {};
    for (uint32_t triangle = 0; triangle < run.triangles; ++triangle) {
      const Vector centre = Stored(result.lights[run.first + triangle]).centre;
      for (size_t axis = 0; axis < 3; ++axis) middle[axis] += centre[axis] / run.triangles;
    }
    for (uint32_t triangle = 0; triangle < run.triangles; ++triangle) {
      const StoredTriangle stored = Stored(result.lights[run.first + triangle]);
      if ((Dot(stored.centre - middle, stored.normal) > 0.) == mirrored) ++inward;
    }
  }
  double worst_sum = 0.;
  for (size_t channel = 0; channel < 3; ++channel) worst_sum = std::max(worst_sum, std::abs(sum[channel] / answer.flux[channel] - 1.));
  Report(wrong_twins == 0 && wrong_entries == 0 && worst_scale <= 0.002 && worst_sum <= 0.01 && inward == 0 && result.counts.twins >= twins && twins > 50 && result.counts.left_out == 0,
         std::format("(b) a town of {} placements and {} torches, {} of them twins: {} twins wrong, {} patches wrong, the scales off by {:.3f} % at most, all fires' sum by {:.3f} %, {} triangles on the wrong side",
                     scene.slots.size(), scene.torches.size(), twins, wrong_twins, wrong_entries, 100. * worst_scale, 100. * worst_sum, inward));
}

// (b3): planted_corner.py's cells, a long thin body turned by 40 degrees, and a second placement of the same mesh turned
// otherwise. Its corners stand in the world, as the first placement of a still mesh has them. `world_box`: the box around those
// corners, in their space, which is what the ray structure alone would give.
int MatchCellsWrong(const Tools& tools, FirePasses* passes, std::string* where, bool world_box = false) {
  const Transform build = {.degrees = 40., .scale = {1., 1., 1.}};
  struct Cell {
    const char* name;
    Vector light;  // the mesh's space
    bool inside;
    Vector moved;
  };
  int wrong = 0;
  for (const Cell& cell : {Cell{"0.1 m inside the long end", {2.9, 1.5, 0.}, true, {}}, Cell{"0.3 m past the long end", {3.3, 1.5, 0.}, false, {}},
                           Cell{"0.1 m inside a long side", {1., 1.5, 0.3}, true, {}}, Cell{"0.3 m past a long side", {1., 1.5, 0.7}, false, {}},
                           Cell{"moved with the body, a frame later", {2.9, 2.9, 0.3}, true, {0.4, 0., 0.2}}}) {
    std::vector<Transform> placements = {build, {.degrees = -75., .scale = {1., 1., 1.}, .place = {-15., 0., 9.}}};
    for (Transform& placement : placements) {
      for (size_t axis = 0; axis < 3; ++axis) placement.place[axis] += cell.moved[axis];
    }
    std::vector<Triangle> triangles = Solid({-3., 0.5, -0.4}, {3., 3., 0.4}, 1.);
    for (Triangle& triangle : triangles) {
      for (Vector& corner : triangle.corners) corner = build.ToWorld(corner);
    }
    Scene scene;
    Place(&scene, triangles, build);
    PlaceStill(&scene, build, placements);
    if (world_box) {
      for (Slot& slot : scene.slots) {
        slot.box_rows = slot.rows;
        slot.box_low = {1e30f, 1e30f, 1e30f};
        slot.box_high = {-1e30f, -1e30f, -1e30f};
        for (const Corner& corner : scene.corners) {
          for (size_t axis = 0; axis < 3; ++axis) {
            slot.box_low[axis] = std::min(slot.box_low[axis], corner.place[axis]);
            slot.box_high[axis] = std::max(slot.box_high[axis], corner.place[axis]);
          }
        }
      }
    }
    for (size_t held_by = 0; held_by < placements.size(); ++held_by) {
      scene.torches = {TorchAt(placements[held_by].ToWorld(cell.light), false)};
      tools.frame->Load(scene);
      tools.frame->Burn(passes, {}, {});
      const Result result = Read(tools.gpu, *tools.buffers, *tools.frame, {});
      if (result.IsTwin(0) == cell.inside && (result.entries[held_by][0] != NO_LIGHT) == cell.inside && result.entries[1 - held_by][0] == NO_LIGHT) continue;
      ++wrong;
      *where += std::format("{}{} of placement {}", where->empty() ? "" : "; ", cell.name, held_by + 1);
    }
  }
  return wrong;
}

void PartMatch(const Tools& tools) {
  std::string where;
  const int wrong = MatchCellsWrong(tools, tools.good, &where);
  Report(wrong == 0, "(b3) the torch in a turned body and in the same mesh's second placement, inside and just outside, still and moved: " + (where.empty() ? std::string("every match right") : "wrong at " + where));
  where.clear();
  const int caught = MatchCellsWrong(tools, tools.good, &where, true);
  Report(caught > 0, "planted fault caught by (b3): the box of the ray structure's own corners: wrong at " + where);
}

// (k): the sheet's floor, its far half dark.
Judged SideCell(const Tools& tools, bool mirrored, bool turned, FirePasses* passes) {
  Table table = GroundTable(*tools.paths, "sheet_smooth");
  std::vector<Triangle> triangles = TrianglesOf(table);
  // Mirrored: the artist's front still faces +x, so the corners run the other way in the world. Turned: the front faces -x.
  if (mirrored || turned) {
    for (Triangle& triangle : triangles) std::swap(triangle.corners[1], triangle.corners[2]);
  }
  if (turned) {
    for (auto& row : table.floor) row[0] = -row[0];
  }
  Scene scene;
  scene.torches.push_back(TorchAt(table.light, table.linear));
  Place(&scene, triangles, {.scale = {mirrored ? -2. : 2., 2., 2.}});
  tools.frame->Load(scene);
  tools.frame->Build(passes, {}, true);
  return Judge(table.floor, tools.probes[0]->Light(table.floor, false));
}

void PartSides(const Tools& tools) {
  const Judged mirrored = SideCell(tools, true, false, tools.good);
  const Judged turned = SideCell(tools, false, true, tools.good);
  Report(mirrored.Passes() && turned.Passes(), std::format("(k) a mirrored placement and a turned winding: off by {:.2f} % and {:.2f} %, behind them {:.3f} % and {:.3f} % of the brightest", 100. * mirrored.worst, 100. * turned.worst, 100. * mirrored.dark, 100. * turned.dark));
}

// Meshes of 2, 12, 300, 40 and 10 triangles in a row, a torch in each.
Scene RowScene(const std::vector<uint32_t>& order, const std::array<uint32_t, 6>& sizes = {2, 12, 300, 40, 10, 7}) {
  Scene scene;
  for (const uint32_t mesh : order) {
    const double x = 20. * mesh;
    std::vector<Triangle> triangles = Split(Solid({x - 2., 0., -2.}, {x + 2., 3., 2.}, 1.), 3);
    triangles.resize(sizes[mesh]);
    Slot* slot = Place(&scene, triangles, {}, 0, (mesh == 4) ? NO_KEY : 100 + mesh);
    // A cut mesh's own box need not hold its torch.
    const Vector middle = Transform{}.ToMesh({x, 0., 0.});
    for (size_t axis = 0; axis < 3; ++axis) {
      slot->box_low[axis] = static_cast<float>(middle[axis]) - 1.5f;
      slot->box_high[axis] = static_cast<float>(middle[axis]) + 1.5f;
    }
    scene.torches.push_back(TorchAt({x, 1., 0.}, false));
  }
  return scene;
}

// (g)
void PartRoom(const Tools& tools) {
  const Scene scene = RowScene({0, 1, 2, 3, 4});
  tools.frame->Load(scene);
  tools.frame->Burn(tools.good, {}, {});
  const Result whole = Read(tools.gpu, *tools.buffers, *tools.frame, {});
  const uint32_t all = 2 + 12 + 300 + 40 + 10;
  const uint32_t all_clusters = 1 + 10 + 2 + 1;
  bool good = whole.counts.triangles_wanted == all && whole.counts.clusters_wanted == all_clusters && whole.counts.tasks_wanted == 6 && whole.counts.left_out == 0 && whole.counts.runs == 5 && whole.counts.twins == 5;
  std::string detail = good ? "" : std::format("whole: wanted {} {} {}, left out {}, runs {}, twins {}; ", whole.counts.triangles_wanted, whole.counts.clusters_wanted, whole.counts.tasks_wanted, whole.counts.left_out, whole.counts.runs, whole.counts.twins);
  // One triangle, one cluster, one task too few for the third; the two after it still fit.
  for (const Blocks& blocks : {Blocks{.triangles = 2 + 12 + 299}, Blocks{.clusters = 1 + 9}, Blocks{.tasks = 3}}) {
    tools.frame->Burn(tools.good, blocks, {});
    const Result result = Read(tools.gpu, *tools.buffers, *tools.frame, blocks);
    const uint32_t kept_runs = (blocks.tasks == 3) ? 3 : 4;  // the third mesh wants two tasks, each other one
    bool cell = result.counts.triangles_wanted == all && result.counts.clusters_wanted == all_clusters && result.counts.tasks_wanted == 6 && result.counts.runs == kept_runs && result.counts.left_out == 5 - kept_runs && !result.IsTwin(2) && result.entries[2] == Entry{NO_LIGHT, 0, 0, 0};
    for (uint32_t index = 0; index < result.counts.runs; ++index) {
      const Run& run = result.runs[index];
      const Run& before = *std::ranges::find(whole.runs, run.slot, &Run::slot);
      cell = cell && run.slot != 2 && result.IsTwin(run.slot) && result.entries[run.slot][1] == whole.entries[run.slot][1] && std::memcmp(&result.lights[run.first], &whole.lights[before.first], run.triangles * sizeof(result.lights[0])) == 0;
    }
    // The unused places: black triangles, clusters of one light, no history.
    for (uint32_t light = tools.frame->torches + result.counts.triangles; light < tools.frame->torches + blocks.triangles; ++light) {
      cell = cell && TypeOf(result.lights[light]) == uint32_t(nvidia::PolymorphicLightType::kTriangle) && StoredColour(result.lights[light]) == Vector{} && result.to_past[light] == NO_LIGHT && result.lights_ex[light].ClusterIndexAndCount == NO_LIGHT;
    }
    for (uint32_t light = tools.frame->torches + blocks.triangles + result.counts.clusters; light < result.lights.size(); ++light) {
      cell = cell && TypeOf(result.lights[light]) == uint32_t(nvidia::PolymorphicLightType::kLightCluster) && (result.lights[light].Direction1 & 0x7FFFFFu) == tools.frame->torches + blocks.triangles - 1 && ((result.lights[light].Direction1 >> 23) & 0xFFu) == 0 && result.to_past[light] == NO_LIGHT;
    }
    if (!cell) detail += std::format("blocks {} {} {} wrong (runs {}, left out {}); ", blocks.triangles, blocks.clusters, blocks.tasks, result.counts.runs, result.counts.left_out);
    good = good && cell;
  }
  // The host's room: always under NVIDIA's most lights, whatever was wanted.
  for (const uint32_t wanted : {0u, 5000u, 1u << 20u, 1u << 24u}) {
    const FireBlocks room = FireRoom(MAX_TORCHES, wanted, wanted / 5, wanted / 256);
    const bool whole = room.triangles >= 2 * wanted && room.clusters >= 2 * (wanted / 5);
    good = good && uint64_t{MAX_TORCHES} + room.triangles + room.clusters < NEEAT_MAX_LIGHTS && room.triangles >= 4096 && room.clusters >= 128 && room.tasks <= 65535 && whole == (wanted < (1u << 20u));
  }
  Report(good, "(g) room: a triangle, a cluster and a task too few for the third of five meshes; it is left out whole, its torch stays, the others are the same bytes" + (detail.empty() ? "" : ": " + detail));
}

// (h): the third of five meshes gone, another there, another order; one without a key, one with another number of triangles.
size_t HistoryWrong(const Tools& tools, FirePasses* passes) {
  const Blocks first_blocks = {.triangles = 1024, .clusters = 64, .tasks = 32};
  const Blocks blocks = {.triangles = 1100, .clusters = 80, .tasks = 32};
  tools.frame->Load(RowScene({0, 1, 2, 3, 4}));
  tools.frame->Build(tools.good, first_blocks, true, {.frame = 7});
  const Result before = Read(tools.gpu, *tools.buffers, *tools.frame, first_blocks);
  // Another number of torches too: every place in the list moves.
  Scene scene = RowScene({3, 5, 4, 0, 1}, {2, 13, 300, 40, 10, 7});
  scene.torches.push_back(TorchAt({500., 1., 0.}, false));
  tools.frame->Load(scene);
  tools.frame->Build(passes, blocks, true, {.frame = 8, .past_valid = true});
  const Result now = Read(tools.gpu, *tools.buffers, *tools.frame, blocks);
  size_t wrong = 0;
  const auto run_of = [](const Result& result, uint32_t slot) { return *std::ranges::find(result.runs, slot, &Run::slot); };
  std::map<uint32_t, uint32_t> pairs;  // now, before
  for (const auto& [slot, old_slot] : std::map<uint32_t, uint32_t>{{0, 3}, {3, 0}}) {
    const Run run = run_of(now, slot);
    const Run old_run = run_of(before, old_slot);
    for (uint32_t index = 0; index < run.triangles; ++index) pairs[run.first + index] = old_run.first + index;
    for (uint32_t cluster = 0; run.cluster != NO_LIGHT && cluster < (run.triangles + 31) / 32; ++cluster) pairs[run.cluster + cluster] = old_run.cluster + cluster;
  }
  if (pairs.size() != 40 + 2 + 2) ++wrong;
  std::set<uint32_t> used;
  for (uint32_t light = tools.frame->torches; light < now.to_past.size(); ++light) {
    const auto wanted = pairs.find(light);
    if (now.to_past[light] != ((wanted != pairs.end()) ? wanted->second : NO_LIGHT)) ++wrong;
    if (now.to_past[light] != NO_LIGHT && !used.insert(now.to_past[light]).second) ++wrong;
  }
  for (uint32_t past = 0; past < now.to_current.size(); ++past) {
    const auto wanted = std::ranges::find_if(pairs, [past](const auto& pair) { return pair.second == past; });
    if (now.to_current[past] != ((wanted != pairs.end()) ? wanted->first : NO_LIGHT)) ++wrong;
  }
  // The same scene without a valid past, and a frame too late: no history at all.
  for (const FrameNumbers& numbers : {FrameNumbers{.frame = 9, .past_valid = false}, FrameNumbers{.frame = 11, .past_valid = true}}) {
    tools.frame->Burn(passes, blocks, numbers);
    const std::vector<uint32_t> to_past = tools.gpu->Read<uint32_t>(tools.buffers->Get("u_historyRemapCurrentToPast"), now.to_past.size());
    wrong += std::count_if(to_past.begin() + tools.frame->torches, to_past.end(), [](uint32_t light) { return light != NO_LIGHT; });
  }
  return wrong;
}

void PartHistory(const Tools& tools) {
  const size_t wrong = HistoryWrong(tools, tools.good);
  Report(wrong == 0, std::format("(h) votes: a mesh gone, one new, one of another size, one without a key, another order and other blocks: {} places of the two maps wrong", wrong));
}

// (i)
void PartRepeat(const Tools& tools) {
  std::mt19937 random(6);
  tools.frame->Load(Town(&random));
  const Blocks blocks = {.triangles = 65536, .clusters = 4096, .tasks = 1024};
  tools.frame->Burn(tools.good, blocks, {.frame = 20});
  const Result first = Read(tools.gpu, *tools.buffers, *tools.frame, blocks);
  size_t same = 0;
  for (int repeat = 0; repeat < 4; ++repeat) {
    tools.frame->Burn(tools.good, blocks, {.frame = 20});
    const Result again = Read(tools.gpu, *tools.buffers, *tools.frame, blocks);
    const auto equal = [](const auto& a, const auto& b) { return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0; };
    same += (equal(first.lights, again.lights) && equal(first.lights_ex, again.lights_ex) && equal(first.to_past, again.to_past) && equal(first.to_current, again.to_current) && equal(first.entries, again.entries) && equal(first.twins, again.twins) && equal(first.runs, again.runs) && std::memcmp(&first.counts, &again.counts, sizeof(Counts)) == 0) ? 1 : 0;
  }
  Report(same == 4 && first.counts.runs > 100, std::format("(i) the town again: {} of 4 the same bytes, lists, maps, patches and counts ({} runs)", same, first.counts.runs));
}

// (j): a small fire shares the light with its torch, and what both give is always the torch's F.
void PartSmall(const Tools& tools) {
  std::string detail;
  bool good = true;
  for (const double wanted : {0., 0.02, 0.25, 0.5, 0.98, 3.}) {
    Table table = GroundTable(*tools.paths, "sheet_smooth");
    // The sheet's weight cannot be that small: its triangles shrink about the light instead.
    const double shrink = std::sqrt(((wanted > 0.) ? wanted : 1.) * WHOLE_AREA / (3. * FULL_WEIGHT));
    std::vector<Triangle> triangles;
    for (auto& [corners, weight] : table.triangles) {
      for (Vector& corner : corners) {
        for (size_t axis = 0; axis < 3; ++axis) corner[axis] = table.light[axis] + (corner[axis] - table.light[axis]) * shrink;
      }
      triangles.push_back(Plain(corners, (wanted > 0.) ? 1. : 0.));
    }
    Scene scene;
    scene.torches.push_back(TorchAt(table.light, table.linear));
    Place(&scene, triangles);
    tools.frame->Load(scene);
    tools.frame->Build(tools.good, {}, true);
    const Result result = Read(tools.gpu, *tools.buffers, *tools.frame, {});
    const std::vector<std::array<float, 4>> light = tools.probes[0]->Light(table.floor, false);
    const double share = std::min(wanted, 1.);
    bool finite = true;
    double got = 0.;
    double point = 0.;
    for (size_t index = 0; index < light.size(); ++index) {
      finite = finite && std::isfinite(light[index][0]) && std::isfinite(light[index][1]);
      got += light[index][1];
      point += table.floor[index][3];
    }
    for (const nvidia::PolymorphicLightInfo& stored : result.lights) finite = finite && std::isfinite(stored.Center.x) && std::isfinite(stored.Center.y) && std::isfinite(stored.Center.z);
    const double fire = RunFlux(result, result.runs[0])[0] / Flux(scene.torches[0]);
    good = good && finite && result.IsTwin(0) == (wanted > 0.) && (result.entries[0][0] != NO_LIGHT) == (wanted > 0.) && std::abs(got / point - (1. - share)) <= 0.02 && std::abs(fire - share) <= 0.01;
    detail += std::format(" {:.2f}: the fire gives {:.1f} %, the torch {:.1f} %{};", wanted, 100. * fire, 100. * got / point, finite ? "" : ", NOT FINITE");
  }
  // One wall while it burns down, in fine steps where the glow begins: the sum stays, and the light goes over to the fire
  // without a jump.
  double worst_sum = 0.;
  double worst_step = 0.;
  double last_share = 0.;
  double most = 0.;
  const Table sheet = GroundTable(*tools.paths, "sheet_smooth");
  for (int step = 0; step <= 200; ++step) {
    Scene burning;
    burning.torches.push_back(TorchAt(sheet.light, sheet.linear));
    Place(&burning, TrianglesOf(sheet));
    burning.slots[0].burn = static_cast<float>(std::pow(step / 200., 3.));
    tools.frame->Load(burning);
    tools.frame->Burn(tools.good, {}, {});
    const Result result = Read(tools.gpu, *tools.buffers, *tools.frame, {});
    const double fire = (result.counts.runs != 0) ? RunFlux(result, result.runs[0])[0] / Flux(burning.torches[0]) : 0.;
    const double torch = 1. - tools.gpu->Read<std::array<float, 2>>(tools.buffers->Get("fire_torch_shares"), 1)[0][0];
    worst_sum = std::max(worst_sum, std::abs(fire + torch - 1.));
    worst_step = std::max(worst_step, std::abs(fire - last_share));
    last_share = fire;
    most = std::max(most, fire);
  }
  good = good && worst_sum <= 0.01 && worst_step <= 0.15 && most >= 0.99 && last_share == 0.;
  // Values no fire has.
  Scene scene;
  const float nan = std::nanf("");
  for (int index = 0; index < 5; ++index) Place(&scene, Solid({20. * index - 2., 0., -2.}, {20. * index + 2., 3., 2.}, 1.));
  for (int index = 0; index < 5; ++index) scene.torches.push_back(TorchAt({20. * index, 1., 0.}, false));
  scene.slots[0].burn = nan;
  scene.slots[1].rows[0] = {};
  scene.slots[2].burn = 3.f;
  scene.torches[3].colour = {nan, 1.f, 1.f};
  scene.torches[4].reach = std::numeric_limits<float>::infinity();
  tools.frame->Load(scene);
  tools.frame->Burn(tools.good, {}, {});
  const Result odd = Read(tools.gpu, *tools.buffers, *tools.frame, {});
  size_t lit = 0;
  for (uint32_t light = 5; light < 5 + 4096; ++light) lit += (StoredColour(odd.lights[light]) != Vector{}) ? 1 : 0;
  Report(good && odd.counts.twins == 0 && lit == 0, "(j) small fires, in parts of the area that takes all of the light:" + detail + std::format(" a wall burning down in 200 steps: fire and torch sum up to F within {:.2f} %, the largest step {:.1f} % of it, bar 15 %, the fire's most {:.1f} %, {:.1f} % when burnt out; a burn or transform or torch that is no number: {} twins, {} lit triangles", 100. * worst_sum, 100. * worst_step, 100. * most, 100. * last_share, odd.counts.twins, lit));
}

// The part of its torch's light a burning house gives: `area` m2 in all, 5 m high, its colour a checkerboard.
double HouseShare(const Tools& tools, FirePasses* passes, double area, double burn) {
  const double half = 0.5 * (std::sqrt(25. + 0.5 * area) - 5.);
  std::vector<Triangle> walls = Solid({-half, 0., -half}, {half, 5., half}, 1.);
  for (Triangle& triangle : walls) triangle.uvs = {{{0.f, 0.f}, {1.f, 0.f}, {0.f, 1.f}}};
  Scene scene;
  scene.torches.push_back(TorchAt({0.3, 2., 0.2}, false));
  Place(&scene, walls, {}, 3);
  scene.slots[0].burn = static_cast<float>(burn);
  tools.frame->Load(scene);
  tools.frame->Burn(passes, {}, {});
  return tools.gpu->Read<std::array<float, 2>>(tools.buffers->Get("fire_torch_shares"), 1)[0][0];
}

// (o): whose the torch in a house is. A burnt-out house's walls are still over the size that takes all of its light (the review's
// 35 m2 and more), yet the torch keeps it; no house takes it within one frame.
struct HouseCells {
  double burnt_out = 0.;  // the most a ruin gives
  double burning = 1.;    // the least in full burn
  double step = 0.;       // the most in one frame, for a house that burns down in 60 s at 60 frames a second
};
HouseCells Houses(const Tools& tools, FirePasses* passes) {
  HouseCells cells;
  for (const double area : {35., 59., 410., 600.}) {
    cells.burnt_out = std::max(cells.burnt_out, HouseShare(tools, passes, area, 1.));
    cells.burning = std::min(cells.burning, HouseShare(tools, passes, area, 0.5));
  }
  for (const int frame : {0, 1, 2, 3, 10, 100, 1000, 1799, 3000, 3598, 3599}) {
    cells.step = std::max(cells.step, std::abs(HouseShare(tools, passes, 600., (frame + 1) / 3600.) - HouseShare(tools, passes, 600., frame / 3600.)));
  }
  return cells;
}

void PartHouses(const Tools& tools) {
  const HouseCells cells = Houses(tools, tools.good);
  Report(cells.burnt_out <= 0.01 && cells.burning >= 0.99 && cells.step <= 0.15, std::format("(o) houses of 35 to 600 m2: burnt out they give {:.2f} % of their torch's light, bar 1 %, in full burn at least {:.1f} %, bar 99 %; the largest step in a frame {:.2f} %, bar 15 %", 100. * cells.burnt_out, 100. * cells.burning, 100. * cells.step));
  FirePasses passes(tools.gpu, *tools.paths, *tools.buffers, {{"rt_fire_weight.hlsli", "return saturate(4.f * burn * (1.f - burn));", "return 1.f;"}}, {TWIN, SCALE}, tools.good);
  const HouseCells by_size = Houses(tools, &passes);
  Report(by_size.burnt_out > 0.01 && by_size.step > 0.15, std::format("planted fault caught by (o): the share by size alone: burnt out {:.1f} %, a step of {:.1f} % in a frame", 100. * by_size.burnt_out, 100. * by_size.step));
}

// (t), (m): a frame's length. Uneven: a game's long and short frames in turn.
double FrameSeconds(bool uneven, uint32_t frame) {
  if (!uneven) return 1. / 60.;
  return (frame % 2 == 0) ? 0.014 : 0.0193;
}

// (t): the halves of a triangle's mean are what whole frames give, each at its turn's time, through a frame in which every place
// in the list moves. The triangles that are wrong.
size_t TurnsWrong(const Tools& tools, FirePasses* passes, bool uneven) {
  std::mt19937 random(8);
  const auto number = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
  constexpr uint32_t MESHES = 3;
  constexpr uint32_t FRAMES = 28;
  const std::array<uint32_t, MESHES> sizes = {300, 5, 41};
  std::array<float, FRAMES> times = {2.0137f};
  for (uint32_t frame = 1; frame < FRAMES; ++frame) times[frame] = static_cast<float>(double{times[frame - 1]} + FrameSeconds(uneven, frame));
  std::array<std::vector<Triangle>, MESHES> meshes;
  // FIRE_AREA's `pace` and `turn`; the triangles are drawn so that rounding decides neither.
  std::array<std::vector<double>, MESHES> paces;
  const auto turn_at = [&](uint32_t frame, uint32_t index, double pace) {
    const float turns = static_cast<float>(index) * 0.618034f;
    return SCROLL * times[frame] / pace + (turns - std::floor(turns));
  };
  const auto outrun = [&](uint32_t frame, double pace) { return SCROLL * (double{times[frame]} - times[frame - 1]) / pace; };
  for (uint32_t mesh = 0; mesh < MESHES; ++mesh) {
    for (uint32_t index = 0; index < sizes[mesh]; ++index) {
      const double x = 20. * mesh + number(-2., 2.);
      Triangle triangle = Plain({Vector{x, number(0., 3.), number(-2., 2.)}, Vector{x + 1., number(0., 3.), number(-2., 2.)}, Vector{x, number(0., 3.), number(-2., 2.)}}, 1.);
      const double size = std::pow(10., number(-2.5, 0.));
      double pace = 0.;
      bool clear = false;
      for (int attempt = 0; attempt < 1000 && !clear; ++attempt) {
        for (auto& uv : triangle.uvs) uv = {static_cast<float>(size * number(0., 1.)), static_cast<float>(size * number(0., 1.))};
        const std::array<double, 2> edge1 = {1.2 * (double{triangle.uvs[1][0]} - triangle.uvs[0][0]), 1.5 * (double{triangle.uvs[1][1]} - triangle.uvs[0][1])};
        const std::array<double, 2> edge2 = {1.2 * (double{triangle.uvs[2][0]} - triangle.uvs[0][0]), 1.5 * (double{triangle.uvs[2][1]} - triangle.uvs[0][1])};
        const double height = 0.5 * std::abs(edge1[0] * edge2[1] - edge1[1] * edge2[0]) / (std::max({edge1[0], edge2[0], 0.}) - std::min({edge1[0], edge2[0], 0.}));
        pace = std::min(height / 12., SCROLL * TURN_SECONDS);
        clear = true;
        for (uint32_t frame = 1; frame < FRAMES; ++frame) {
          const double turn = turn_at(frame, index, pace);
          clear = clear && std::abs(outrun(frame, pace) - 1.) > 0.001 && (outrun(frame, pace) > 1. || std::abs(turn - std::round(turn)) > 2e-5);
        }
      }
      if (!clear) gpu::Fail("(t) no triangle away from a turn's edge");
      paces[mesh].push_back(pace);
      meshes[mesh].push_back(triangle);
    }
  }
  // Set 2: noise, so that no two times and no two triangles agree. The meshes keep their keys while their order turns round.
  const auto scene_of = [&](uint32_t frame) {
    Scene scene;
    for (uint32_t at = 0; at < MESHES; ++at) {
      const uint32_t mesh = (frame < 8) ? at : MESHES - 1 - at;
      Place(&scene, meshes[mesh], {}, 2, mesh);
      scene.slots.back().burn = 0.3f + 0.01f * static_cast<float>(frame);
      scene.torches.push_back(TorchAt({20. * mesh, 1.5, 0.}, false));
    }
    if (frame >= 8) scene.torches.push_back(TorchAt({500., 1., 0.}, false));
    return scene;
  };
  using Halves = std::array<float, 2>;
  const auto means = [&](FirePasses* by, const FrameNumbers& numbers) {
    tools.frame->Burn(by, {}, numbers);
    const std::vector<Halves> glows = tools.gpu->Read<Halves>(tools.buffers->Get("fire_means"), 4096);
    const uint32_t runs = tools.gpu->Read<Counts>(tools.buffers->Get("fire_counts"), 1)[0].runs;
    std::array<std::vector<Halves>, MESHES> by_mesh;
    for (const Run& run : tools.gpu->Read<Run>(tools.buffers->Get("fire_runs"), runs)) {
      const uint32_t mesh = static_cast<uint32_t>(std::ranges::find(sizes, run.triangles) - sizes.begin());
      by_mesh[mesh].assign(glows.begin() + (run.first - tools.frame->torches), glows.begin() + (run.first - tools.frame->torches) + run.triangles);
    }
    return by_mesh;
  };
  size_t wrong = 0;
  std::array<std::vector<Halves>, MESHES> wanted;
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    tools.frame->Load(scene_of(frame));
    const auto got = means(passes, {.frame = 30 + frame, .past_valid = frame != 0, .time = times[frame]});
    // A whole frame; the kept means and the last frame's runs come back after it.
    const std::vector<Halves> kept = tools.gpu->Read<Halves>(tools.buffers->Get("fire_means"), 4096);
    const std::vector<std::array<uint32_t, 4>> past = tools.gpu->Read<std::array<uint32_t, 4>>(tools.buffers->Get("fire_past"), MESHES);
    const std::array<std::vector<Halves>, MESHES> whole = means(tools.good, {.frame = 1000, .time = times[frame]});
    tools.gpu->Write(tools.buffers->Get("fire_means"), kept.data(), kept.size() * sizeof(kept[0]));
    tools.gpu->Write(tools.buffers->Get("fire_past"), past.data(), past.size() * sizeof(past[0]));
    tools.gpu->Execute();
    if (frame == 0) wanted = whole;
    for (uint32_t mesh = 0; mesh < MESHES; ++mesh) {
      for (uint32_t index = 0; index < sizes[mesh]; ++index) {
        const double pace = paces[mesh][index];
        if (frame == 0 || outrun(frame, pace) > 1.) {
          wanted[mesh][index] = whole[mesh][index];
        } else if (const double turn = std::floor(turn_at(frame, index, pace)); turn != std::floor(turn_at(frame - 1, index, pace))) {
          const size_t half = static_cast<size_t>(turn) % 2;
          wanted[mesh][index][half] = whole[mesh][index][half];
        }
        if (got[mesh].size() != sizes[mesh] || got[mesh][index] != wanted[mesh][index]) ++wrong;
      }
    }
  }
  return wrong;
}

void PartTurns(const Tools& tools) {
  const size_t wrong = TurnsWrong(tools, tools.good, false);
  const size_t uneven = TurnsWrong(tools, tools.good, true);
  Report(wrong == 0 && uneven == 0, std::format("(t) means kept over 28 frames in which the list moves, 346 triangles: {} not the bytes of their own turns' whole frames; with frames of 14 and 19 ms in turn {}", wrong, uneven));
  const std::string LIGHTS = "rt_fire_lights.hlsl";
  for (const auto& [what, fault] : std::vector<std::pair<std::string, Fault>>{{"this frame's places in the last frame's means", {LIGHTS, "past_means = past - fire_past_first + task.y", "past_means = run.first - fire_first + task.y"}},
                                                                              {"no turns after the first frame", {LIGHTS, "if (turn == floor(FIRE_SCROLL * before / pace + offset)) continue;", ""}},
                                                                              {"the last frame's first light left out", {LIGHTS, "past_means = past - fire_past_first + task.y", "past_means = past - fire_first + task.y"}},
                                                                              {"always the same half", {LIGHTS, "due_halves[place] = index | (((uint)turn % 2u) << 8u);", "due_halves[place] = index;"}},
                                                                              {"one half for the smallest triangles", {LIGHTS, "kept ? 1u : 2u", "1u"}},
                                                                              {"small triangles kept as long as large ones", {LIGHTS, "min(height / 12.f, FIRE_SCROLL * FIRE_TURN_SECONDS)", "FIRE_SCROLL * FIRE_TURN_SECONDS"}}}) {
    FirePasses passes(tools.gpu, *tools.paths, *tools.buffers, {fault}, {AREA}, tools.good);
    const size_t caught = TurnsWrong(tools, &passes, false);
    Report(caught > 0, std::format("planted fault caught by (t): {}: {} wrong", what, caught));
  }
}

// (w): the house whose burn is watched for the log line, whose numbers come back `late` frames later. One burns 2 % a second beside
// two ruins, and another catches fire a frame after it. Or it catches fire beside one that has halted at 5 %, which is the least
// burning one until this one is found above it.
bool WatchCell(const Tools& tools, FirePasses* passes, uint32_t late, bool halted, std::string* line) {
  FireBurnSpeed speed;
  int lines = 0;
  std::vector<Counts> read_back;
  for (uint32_t frame = 0; frame < 60; ++frame) {
    Scene scene = RowScene({0, 1, 2, 3, 4});
    const float burn = 0.01f * static_cast<float>(frame);
    const std::array<float, 5> burns = halted ? std::array{1.f, 0.05f, std::max(burn - 0.06f, 0.f), 0.f, 0.f} : std::array{1.f, 1.f, burn, 0.f, std::max(burn - 0.01f, 0.f)};
    for (uint32_t slot = 0; slot < 5; ++slot) {
      scene.slots[slot].burn = burns[slot];
      scene.slots[slot].key = slot;
    }
    tools.frame->Load(scene);
    tools.frame->Burn(passes, {}, {.time = 0.5f * static_cast<float>(frame), .watched = speed.Watched(), .watched_above = speed.WatchedAbove()});
    read_back.push_back(tools.gpu->Read<Counts>(tools.buffers->Get("fire_counts"), 1)[0]);
    if (frame < late) continue;
    const Counts& counts = read_back[frame - late];
    if (const std::optional<std::string> told = speed.Take(counts.watched_key, counts.watched_burn, counts.watched_time)) {
      ++lines;
      *line = *told;
    }
  }
  return lines == 1 && line->find("burns 2.00 % a second") != std::string::npos && line->find("at most 1.00 % in one frame") != std::string::npos;
}

void PartWatch(const Tools& tools) {
  for (const auto& [what, halted] : std::vector<std::pair<std::string, bool>>{{"another catches fire a frame later", false}, {"beside one halted at 5 %", true}}) {
    for (const uint32_t late : {0u, 3u}) {
      std::string line;
      const bool good = WatchCell(tools, tools.good, late, halted, &line);
      Report(good, std::format("(w) one log line, {}, the numbers {} frames late: \"{}\"", what, late, line));
    }
  }
  for (const auto& [what, fault, halted] : std::vector<std::tuple<std::string, Fault, bool>>{{"the ruin watched instead", {"rt_fire_lights.hlsl", "slot.burn < asfloat(watched.y)", "slot.burn > asfloat(watched.y)"}, false},
                                                                                             {"the halted one picked again", {"rt_fire_lights.hlsl", "slot.burn > fire_watched_above && ", ""}, true}}) {
    FirePasses passes(tools.gpu, *tools.paths, *tools.buffers, {fault}, {FIT}, tools.good);
    std::string line;
    Report(!WatchCell(tools, &passes, 3, halted, &line), "planted fault caught by (w): " + what);
  }
}

// (p): whose lamp the game says, for 100 frames: a street torch in the box of a large house, without its word (but with a flame's number in
// the kind's upper bits), from before the fire to its end; the fire's own lamp, with it; one without it first seen in the middle of the
// fire; one with it in no box. The house takes the second's light alone. The frames that are wrong.
size_t StreetWrong(const Tools& tools, FirePasses* passes) {
  constexpr uint32_t LIT = 37;
  constexpr uint32_t BURNS = 40;
  constexpr uint32_t ANOTHER = 60;
  constexpr uint32_t RUIN = 80;
  constexpr uint32_t GONE = 90;
  Torch street = TorchAt({3., 2., 3.}, false, {5.f, 5.f, 5.f});
  street.kind = 7u << 8;
  const Torch fire = TorchAt({0.3, 2., 0.2}, false);
  Torch another = TorchAt({-2., 3., -1.}, false);
  another.kind = 0;
  const Torch outside = TorchAt({30., 3., -1.}, false);
  size_t wrong = 0;
  for (uint32_t frame = 0; frame < 100; ++frame) {
    Scene scene;
    Place(&scene, Solid({-4., 0., -4.}, {4., 5., 4.}, 1.), {}, 0, 0);
    scene.slots[0].burn = (frame < BURNS || frame >= GONE) ? 0.f : (frame < RUIN) ? 0.3f : 1.f;
    const bool lit = frame >= LIT && frame < GONE;
    if (lit) scene.torches.push_back(fire);
    scene.torches.push_back(street);
    if (frame >= ANOTHER) scene.torches.push_back(another);
    scene.torches.push_back(outside);
    tools.frame->Load(scene);
    tools.frame->Burn(passes, {}, {.frame = 200 + frame, .past_valid = frame != 0, .time = static_cast<float>(frame) / 60.f});
    const std::vector<std::array<float, 2>> shares = tools.gpu->Read<std::array<float, 2>>(tools.buffers->Get("fire_torch_shares"), scene.torches.size());
    const float burning = (frame >= BURNS && frame < RUIN) ? 4.f * 0.3f * 0.7f : 0.f;  // FireAlight
    // The one outside, and the house's own before the burn is seen.
    const uint32_t no_box = (lit && frame < BURNS) ? 2u : 1u;
    bool right = tools.gpu->Read<Counts>(tools.buffers->Get("fire_counts"), 1)[0].no_box == no_box;
    for (size_t torch = 0; torch < shares.size(); ++torch) {
      right = right && std::abs(shares[torch][0] - ((lit && torch == 0) ? burning : 0.f)) <= 0.01f;
    }
    if (!right) ++wrong;
  }
  return wrong;
}

void PartStreet(const Tools& tools) {
  const size_t wrong = StreetWrong(tools, tools.good);
  Report(wrong == 0, std::format("(p) a house takes the light of the lamp whose fire the game hung on a mesh, and of no other in its box; one in no box is counted: {} of 100 frames wrong", wrong));
  const std::string LIGHTS = "rt_fire_lights.hlsl";
  for (const auto& [what, fault] : std::vector<std::pair<std::string, Fault>>{{"the game's word not asked", {LIGHTS, "if ((torch.kind & TORCH_OF_FIRE) == 0u) return;", ""}},
                                                                              {"a flame's number asked in its place", {LIGHTS, "(torch.kind & TORCH_OF_FIRE) == 0u", "(torch.kind & 0xFF00u) == 0u"}},
                                                                              {"one in no box not counted", {LIGHTS, "InterlockedAdd(fire_counts[COUNT_NO_BOX], 1u);", ""}}}) {
    FirePasses passes(tools.gpu, *tools.paths, *tools.buffers, {fault}, {MATCH}, tools.good);
    const size_t caught = StreetWrong(tools, &passes);
    Report(caught > 0, std::format("planted fault caught by (p): {}: {} frames wrong", what, caught));
  }
}

// (q): one unit in the list. A lamp and the burning box that takes all of its light have the same power there, whatever the game's
// diffuse scale (NVIDIA's own powers [NV: PolymorphicLight.hlsli: a point light 4 pi x its flux, a triangle pi x area x radiance]). The
// triangles' over the lamp's.
double PowerRatio(const Tools& tools, FirePasses* passes, float diffuse_scale) {
  Scene scene;
  Place(&scene, Solid({-4., 0., -4.}, {4., 5., 4.}, 1.), {}, 0, 0);
  scene.slots[0].burn = 0.5f;  // FireAlight 1
  // The torches' colours come at that scale, the list's records of them do not (rt_neeat_host.hpp PackTorch).
  Torch lamp = TorchAt({0.3, 2., 0.2}, false, {30.f, 16.f, 5.f});
  scene.torches.push_back(lamp);
  scene.diffuse_scale = diffuse_scale;
  const float scale = (diffuse_scale > 0.f) ? diffuse_scale : 1.f;
  for (float& channel : scene.torches[0].colour) channel *= scale;
  tools.frame->Load(scene);
  tools.frame->Burn(passes, {}, {.frame = 7, .past_valid = false, .time = 1.f});
  const Result result = Read(tools.gpu, *tools.buffers, *tools.frame, {});
  double power = 0.;
  for (uint32_t light = 1; light <= result.counts.triangles; ++light) {
    const StoredTriangle triangle = Stored(result.lights[light]);
    power += PI * triangle.area * triangle.radiance[0];
  }
  return power / (4. * PI * StoredColour(PackTorch({.place = lamp.place, .reach = lamp.reach}, lamp.colour, lamp.kind))[0]);
}

void PartOneUnit(const Tools& tools) {
  FirePasses undivided(tools.gpu, *tools.paths, *tools.buffers, {{"rt_fire_lights.hlsl", " / FireDiffuseScale() * run.scale", " * run.scale"}}, {WRITE}, tools.good);
  for (const float scale : {0.004f, 1.f, 0.f}) {
    const double ratio = PowerRatio(tools, tools.good, scale);
    const double fault = PowerRatio(tools, &undivided, scale);
    Report(std::abs(ratio - 1.) <= 0.01, std::format("(q) at a diffuse scale of {} a wall has {:.4f} of its lamp's power in the list, wanted 1 +- 0.01", scale, ratio));
    if (scale == 0.004f) Report(std::abs(fault - 1.) > 0.01, std::format("planted fault caught by (q): the wall in the lit scene's unit: {:.4f}", fault));
  }
}

// The sheet as a wall whose colour is a checkerboard, 32 squares over 1.5 m; what its rays alone bring against its list alone.
Judged BoardByRays(const Tools& tools, FirePasses* passes, int splits) {
  Table table = GroundTable(*tools.paths, "sheet_smooth");
  std::vector<Triangle> triangles = TrianglesOf(table);
  for (Triangle& triangle : triangles) {
    for (size_t corner = 0; corner < 3; ++corner) triangle.uvs[corner] = {static_cast<float>((triangle.corners[corner][2] + 1.) / 1.5), static_cast<float>((triangle.corners[corner][1] - 0.5) / 1.5)};
  }
  Scene scene;
  scene.torches.push_back(TorchAt(table.light, table.linear));
  Place(&scene, Split(triangles, splits), {}, 3);
  tools.frame->Load(scene);
  tools.frame->Build(passes, {}, true);
  const std::vector<std::array<float, 4>> list = tools.probes[0]->Light(table.floor, false);
  for (size_t index = 0; index < list.size(); ++index) table.floor[index][2] = list[index][0];
  return Judge(table.floor, tools.rays->Rays(table.floor, scene.slots[0].triangles, RayProbe::RAYS_ALONE, PROBE_SAMPLES));
}

// The sheet and a second placement of the same mesh 6 m in front of it, turned towards it, its torch a quarter as bright: the rays
// alone against the list alone.
Judged TwoPlacementsByRays(const Tools& tools, RayProbe* rays) {
  Table table = GroundTable(*tools.paths, "sheet_smooth");
  const Transform build = {.scale = {1., 1., 1.}, .place = {}};
  const Transform turned = {.degrees = 220., .scale = {1., 1., 1.}, .place = {6., 0., 0.}};
  Scene scene;
  Place(&scene, TrianglesOf(table), build);
  PlaceStill(&scene, build, {build, turned});
  scene.torches = {TorchAt(table.light, table.linear), TorchAt(turned.ToWorld(build.ToMesh(table.light)), table.linear, {0.25f, 0.25f, 0.25f})};
  tools.frame->Load(scene);
  tools.frame->Build(tools.good, {}, true);
  const std::vector<std::array<float, 4>> list = tools.probes[0]->Light(table.floor, false);
  for (size_t index = 0; index < list.size(); ++index) table.floor[index][2] = list[index][0];
  return Judge(table.floor, rays->Rays(table.floor, scene.slots[0].triangles, RayProbe::RAYS_ALONE, PROBE_SAMPLES, 2));
}

// The sheet at the game's HDR scale: light samples and rays, weighed, against the truth in the lit scene's unit.
Judged AtScale(const Tools& tools, RayProbe* rays, float scale) {
  Table table = GroundTable(*tools.paths, "sheet_smooth");
  Scene scene;
  scene.torches.push_back(TorchAt(table.light, table.linear, {scale, scale, scale}));
  scene.diffuse_scale = scale;
  Place(&scene, TrianglesOf(table), {});
  tools.frame->Load(scene);
  tools.frame->Build(tools.good, {}, true);
  for (auto& row : table.floor) row[2] *= scale;
  return Judge(table.floor, rays->Rays(table.floor, scene.slots[0].triangles, RayProbe::BOTH_WEIGHED, PROBE_SAMPLES));
}

// (r): the helper's own picks and weights at a path's hit, in both of NVIDIA's forms: the light samples' part and the rays' add up to the truth,
// also through clusters; the sample gives its light in the lit scene's unit.
void PartHits(const Tools& tools) {
  for (const uint32_t form : {1u, 3u}) {
    const char* name = (form == 1u) ? "exact" : "approximate";
    RayProbe hits(tools.gpu, *tools.paths, *tools.buffers, false, {}, 0, form);
    for (const std::string cell : {"sheet_smooth", "box_weights_smooth"}) {
      const Table table = GroundTable(*tools.paths, cell);
      for (const int splits : {0, 2}) {
        RunTable(tools, table, splits, true);
        const Judged judged = Judge(table.floor, hits.Rays(table.floor, static_cast<uint32_t>(table.triangles.size()) << (2 * splits), RayProbe::BOTH_WEIGHED, PROBE_SAMPLES));
        Report(judged.Passes(), std::format("(r) {} weights, {}, {} triangles: light samples and rays off by {:.2f} % at most, dark places {:.2f} %, bar 5 % and .1 %", name, cell, table.triangles.size() << (2 * splits), 100. * judged.worst, 100. * judged.dark));
      }
    }
    const Judged scaled = AtScale(tools, &hits, 0.004f);
    Report(scaled.Passes(), std::format("(r) {} weights at a diffuse scale of 0.004: off by {:.2f} % at most, bar 5 %", name, 100. * scaled.worst));
  }
  RayProbe unscaled(tools.gpu, *tools.paths, *tools.buffers, false, {{"rt_fire_hits.hlsli", "(diffuse_scale / (3.14159265f * solid_chance))", "(1.f / (3.14159265f * solid_chance))"}}, 0, 1);
  const Judged bright = AtScale(tools, &unscaled, 0.004f);
  Report(!bright.Passes(), std::format("planted fault caught by (r): the sample's scale left out: off by {:.0f} %", 100. * bright.worst));
  const Table box = GroundTable(*tools.paths, "box_weights_smooth");
  for (const auto& [what, form, fault] : std::vector<std::tuple<std::string, uint32_t, Fault>>{
           {"the rays by the exact weights, the light samples by the approximate ones", 3u, {"rt_fire_hits.hlsli", "if (neeat_fires_approximate) {", "if (false) {"}},
           {"the light samples counted whole beside the rays", 1u, {"rt_neeat.hlsli", "if (pick.scatter_chance > 0.f) {", "if (false) {"}},
           {"a cluster not opened", 1u, {"rt_neeat.hlsli", "if (neeat_fires) LightCluster", "if (false) LightCluster"}}}) {
    RayProbe wrong(tools.gpu, *tools.paths, *tools.buffers, false, {fault}, 0, form);
    RunTable(tools, box, 2, true);
    const Judged judged = Judge(box.floor, wrong.Rays(box.floor, static_cast<uint32_t>(box.triangles.size()) << 4, RayProbe::BOTH_WEIGHED, PROBE_SAMPLES));
    Report(!judged.Passes(), std::format("planted fault caught by (r): {}: off by {:.1f} %", what, 100. * judged.worst));
  }
}

// (s): whose lamp, on recorded battles. A file of `folder`: the frame's burning rigid meshes (their boxes, rows and burns) and its lamps, those
// with the game's word marked as the game sets it, by its own emitters. Each mesh is one triangle of a full glow here: which lamps a burning mesh
// holds is asked, and which of them hand light over (a burnt-out mesh takes none).
struct RecordedCell {
  const char* name;
  uint32_t lamps, held, shared;            // with the word
  uint32_t held_more, shared_more;         // without it, were it not asked
};
constexpr std::array<RecordedCell, 4> RECORDED = {{{"29713", 519, 489, 433, 317, 161}, {"31465", 399, 397, 397, 929, 395}, {"32237", 42, 42, 42, 712, 400}, {"31379", 80, 75, 75, 178, 43}}};

void PartRecorded(const Tools& tools, const std::filesystem::path& folder) {
  FirePasses not_asked(tools.gpu, *tools.paths, *tools.buffers, {{"rt_fire_lights.hlsl", "if ((torch.kind & TORCH_OF_FIRE) == 0u) return;", ""}}, {MATCH}, tools.good);
  for (const RecordedCell& cell : RECORDED) {
    std::ifstream file(folder / (std::string(cell.name) + ".bin"), std::ios::binary);
    std::array<uint32_t, 2> counts = {};
    if (!file.read(reinterpret_cast<char*>(counts.data()), sizeof(counts))) gpu::Fail(std::format("no recorded lamps of {}", cell.name));
    Scene scene;
    scene.slots.resize(counts[0]);
    scene.torches.resize(counts[1]);
    file.read(reinterpret_cast<char*>(scene.slots.data()), static_cast<std::streamsize>(scene.slots.size() * sizeof(Slot)));
    file.read(reinterpret_cast<char*>(scene.torches.data()), static_cast<std::streamsize>(scene.torches.size() * sizeof(Torch)));
    if (!file) gpu::Fail(std::format("the recorded lamps of {} end early", cell.name));
    for (const std::array<float, 3> place : {std::array<float, 3>{0.f, 0.f, 0.f}, {0.f, 3.f, 0.f}, {3.f, 0.f, 0.f}}) scene.corners.push_back({.place = place, .uv = ColumnUv(1.)});
    tools.frame->Load(scene);
    const auto lamps = [&](FirePasses* passes) {
      tools.frame->Burn(passes, {.triangles = 4096, .clusters = 512, .tasks = MAX_TASKS}, {});
      const std::vector<uint32_t> held = tools.gpu->Read<uint32_t>(tools.buffers->Get("fire_torch_bits"), MAX_TORCHES / 32);
      const std::vector<std::array<float, 2>> shares = tools.gpu->Read<std::array<float, 2>>(tools.buffers->Get("fire_torch_shares"), scene.torches.size());
      std::array<uint32_t, 5> found = {};  // with the word: all, held, shared; without it: held, shared
      for (size_t lamp = 0; lamp < scene.torches.size(); ++lamp) {
        const bool marked = (scene.torches[lamp].kind & twattila::dlaa_bridge::RT_LIGHT_OF_FIRE) != 0;
        found[0] += marked;
        found[marked ? 1 : 3] += (held[lamp / 32] >> (lamp % 32)) & 1u;
        found[marked ? 2 : 4] += shares[lamp][0] > 0.f;
      }
      return found;
    };
    const std::array<uint32_t, 5> found = lamps(tools.good);
    const Counts counted = tools.gpu->Read<Counts>(tools.buffers->Get("fire_counts"), 1)[0];
    Report(found == std::array<uint32_t, 5>{cell.lamps, cell.held, cell.shared, 0, 0} && counted.no_box == cell.lamps - cell.held && counted.left_out == 0,
           std::format("(s) frame {}: {} meshes burn, {} lamps of {} with the game's word, {} of them in a burning mesh's box (wanted {}), {} hand light over (wanted {}); without the word {} and {} (wanted 0); in no box {}",
                       cell.name, counted.burning, found[0], scene.torches.size(), found[1], cell.held, found[2], cell.shared, found[3], found[4], counted.no_box));
    const std::array<uint32_t, 5> fault = lamps(&not_asked);
    Report(fault[3] == cell.held_more && fault[4] == cell.shared_more,
           std::format("planted fault caught by (s), frame {}: the game's word not asked: {} lamps more held (wanted {}), {} more hand light over (wanted {})", cell.name, fault[3], cell.held_more, fault[4], cell.shared_more));
  }
}

// (c): a path's rays bring what the list gives, alone and weighed against light samples.
void PartRays(const Tools& tools) {
  for (const std::string name : {"sheet_smooth", "box_weights_smooth"}) {
    const Table table = GroundTable(*tools.paths, name);
    for (const int splits : {0, 2}) {
      RunTable(tools, table, splits, true);
      const uint32_t triangles = static_cast<uint32_t>(table.triangles.size()) << (2 * splits);
      const Judged alone = Judge(table.floor, tools.rays->Rays(table.floor, triangles, RayProbe::RAYS_ALONE, PROBE_SAMPLES));
      const std::vector<std::array<float, 4>> both = tools.rays->Rays(table.floor, triangles, RayProbe::BOTH_WEIGHED, PROBE_SAMPLES);
      const Judged weighed = Judge(table.floor, both);
      double rays = 0.;
      for (const std::array<float, 4>& light : both) rays += light[1];
      Report(alone.Passes() && weighed.Passes() && rays > 0.01 * weighed.sum, std::format("(c) {}, {} triangles: rays alone off by {:.2f} % at most, light samples and rays weighed by {:.2f} % ({:.0f} % of it the rays'), bar 5 %; dark places {:.3f} %", name, triangles, 100. * alone.worst, 100. * weighed.worst, 100. * rays / weighed.sum, 100. * std::max(alone.dark, weighed.dark)));
    }
  }
  for (const int splits : {0, 2}) {
    const Judged judged = BoardByRays(tools, tools.good, splits);
    Report(judged.Passes(), std::format("(c) a wall whose colour is a checkerboard, {} triangles: rays alone against the list alone, off by {:.2f} % at most, bar 5 %", 2 << (2 * splits), 100. * judged.worst));
  }
  const Judged two = TwoPlacementsByRays(tools, tools.rays);
  Report(two.Passes(), std::format("(c) two placements of one mesh, a bright and a dim fire: rays alone against the list alone, off by {:.2f} % at most, bar 5 %", 100. * two.worst));
  RayProbe by_mesh(tools.gpu, *tools.paths, *tools.buffers, false, {}, 3);
  const Judged one = TwoPlacementsByRays(tools, &by_mesh);
  Report(!one.Passes(), std::format("planted fault caught by (c): the mesh's entry for all its placements: off by {:.1f} %", 100. * one.worst));
  FirePasses wide(tools.gpu, *tools.paths, *tools.buffers, {WIDE_READ}, {AREA}, tools.good);
  const Judged judged = BoardByRays(tools, &wide, 0);
  Report(!judged.Passes(), std::format("planted fault caught by (c): one wide read a map in place of the points: off by {:.1f} %", 100. * judged.worst));
}

// The pixels of 64 whose vote is wrong: a triangle's where rays brought its light, else none.
size_t VotesWrong(const Tools& tools, RayProbe* probe) {
  const Table table = GroundTable(*tools.paths, "sheet_smooth");
  RunTable(tools, table, 0, true);
  std::vector<std::array<double, 4>> floor;
  for (const auto& row : table.floor) {
    if (row[2] > 0. && floor.size() < 64) floor.push_back(row);
  }
  ID3D12Resource* weight = tools.buffers->Get("u_feedbackTotalWeight");
  ID3D12Resource* light = tools.buffers->Get("u_feedbackCandidates");
  const D3D12_RESOURCE_DESC desc = weight->GetDesc();
  const std::vector<uint32_t> none(static_cast<size_t>(desc.Width) * desc.Height, 0);
  tools.gpu->WriteTexture(weight, none.data(), 4);
  tools.gpu->WriteTexture(light, none.data(), 4);
  tools.gpu->Execute();
  const std::vector<std::array<float, 4>> got = probe->Rays(floor, 2, RayProbe::RAYS_WEIGHED, 4096);
  const std::vector<float> weights = tools.gpu->ReadTexture<float>(weight);
  const std::vector<uint32_t> votes = tools.gpu->ReadTexture<uint32_t>(light);
  size_t wrong = 0;
  for (size_t pixel = 0; pixel < floor.size(); ++pixel) {
    const uint32_t voted = votes[pixel] & 0x7FFFFFFFu;
    const bool for_fire = weights[pixel] > 0.f && voted >= tools.frame->torches && voted < tools.frame->torches + 2;
    if (for_fire != (got[pixel][1] > 0.f)) ++wrong;
  }
  return wrong;
}

void PartVotes(const Tools& tools) {
  RayProbe voting(tools.gpu, *tools.paths, *tools.buffers, true);
  const size_t wrong = VotesWrong(tools, &voting);
  Report(wrong == 0, std::format("(v) a ray that meets a fire votes for its triangle: {} of 64 pixels wrong", wrong));
  RayProbe silent(tools.gpu, *tools.paths, *tools.buffers, true, {{"rt_fire_hits.hlsli", "light_sampler.InsertFeedbackFromBSDF(triangle_light, NeeatNvidiaLuminance(ray.throughput * light), by_ray, NeeatRandom(rng));", ""}});
  const size_t none = VotesWrong(tools, &silent);
  Report(none > 0, std::format("planted fault caught by (v): no vote: {} pixels wrong", none));
}

// The frame after the last torch went out: FIRE_CLEAR alone takes last frame's patches back.
void PartNoTorches(const Tools& tools) {
  tools.frame->Load(SharedScene());
  tools.frame->Burn(tools.good, {}, {});
  const auto lit = [&] { return std::ranges::count_if(tools.gpu->Read<Entry>(tools.buffers->Get("fire_entries"), tools.frame->slots), [](const Entry& entry) { return entry[0] != NO_LIGHT; }); };
  const auto before = lit();
  tools.frame->torches = 0;
  tools.frame->Burn(tools.good, {}, {}, nullptr, CLEAR + 1);
  const auto after = lit();
  Report(before == 4 && after == 0, std::format("(n) without torches: {} lit placements before, {} after FIRE_CLEAR alone", before, after));
}

// (m): the list against the rays on the game's own walls: 120 triangles of each map, of four sizes in its UV, at the frame times a
// game has.
void PartMaterials(const Tools& tools) {
  using Texel = Buffers::Texel;
  const auto load = [&](const std::string& name, bool srgb) {
    std::ifstream file(tools.paths->maps + "\\" + name, std::ios::binary);
    std::array<uint32_t, 2> size = {};
    file.read(reinterpret_cast<char*>(size.data()), sizeof(size));
    std::vector<uint8_t> texels(size_t{size[0]} * size[1] * 4);
    file.read(reinterpret_cast<char*>(texels.data()), static_cast<std::streamsize>(texels.size()));
    if (!file) gpu::Fail("no " + name);
    std::array<float, 256> linear;
    for (size_t code = 0; code < linear.size(); ++code) {
      const double value = static_cast<double>(code) / 255.;
      const double decoded = (value <= 0.04045) ? (value / 12.92) : std::pow((value + 0.055) / 1.055, 2.4);
      linear[code] = static_cast<float>(srgb ? decoded : value);
    }
    // Its top left square.
    const uint32_t side = std::bit_floor(std::min({size[0], size[1], 1024u}));
    return tools.buffers->Map(tools.gpu, side, [&](uint32_t x, uint32_t y) {
      const uint8_t* texel = &texels[(size_t{y} * size[0] + x) * 4];
      return Texel{linear[texel[0]], linear[texel[1]], linear[texel[2]], static_cast<float>(texel[3]) / 255.f};
    });
  };
  std::vector<std::pair<std::string, FirePasses>> forms;
  for (const auto& [name, faults] : READ_FORMS) forms.emplace_back(name, FirePasses(tools.gpu, *tools.paths, *tools.buffers, faults, {AREA}, tools.good));
  const gpu::ComPtr<ID3D12Resource> board_fire = tools.buffers->maps.at("fire_maps[3]");
  const gpu::ComPtr<ID3D12Resource> board_colour = tools.buffers->maps.at("fire_colour_maps[3]");
  const auto bind = [&] {
    tools.gpu->Finish();
    tools.buffers->uploads.clear();
    tools.rays->BindMaps();
    tools.buffers->Bind(tools.gpu, tools.good->Get(AREA));
    for (auto& [name, form] : forms) tools.buffers->Bind(tools.gpu, form.Get(AREA));
  };
  tools.gpu->Finish();
  tools.buffers->maps["fire_maps[3]"] = load("fire.rgba", false);
  constexpr std::array<double, 4> SIZES = {0.004, 0.03, 0.12, 0.5};
  constexpr uint32_t TRIANGLES = 120;
  constexpr uint32_t DRAWS = 3;
  constexpr uint32_t WARM = 24;
  constexpr uint32_t LOOKED = 16;
  // The list over the rays, frame by frame.
  struct Spread {
    double low = 1e30;
    double high = 0.;
    double sum = 0.;
    double own = 0.;   // a triangle's own error
    double step = 0.;  // the largest from one frame to the next
    size_t count = 0;
  };
  std::vector<std::array<Spread, SIZES.size()>> spreads(forms.size() + 2);  // as built at even and at uneven frame times, then the forms
  std::mt19937 random(1);
  const auto number = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
  size_t materials = 0;
  for (; std::filesystem::exists(tools.paths->maps + std::format("\\colour_{:02}.rgba", materials)); ++materials) {
    tools.gpu->Finish();
    tools.buffers->maps["fire_colour_maps[3]"] = load(std::format("colour_{:02}.rgba", materials), true);
    bind();
    for (size_t cell = 0; cell < SIZES.size() * DRAWS; ++cell) {
      const size_t size = cell % SIZES.size();
      std::vector<Triangle> triangles;
      std::vector<double> areas;
      for (uint32_t index = 0; index < TRIANGLES; ++index) {
        const std::array<double, 2> middle = {number(0., 1.), number(0., 1.)};
        Triangle triangle;
        for (size_t corner = 0; corner < 3; ++corner) {
          const std::array<double, 2> uv = {middle[0] + number(-0.75, 0.75) * SIZES[size], middle[1] + number(-0.75, 0.75) * SIZES[size]};
          triangle.uvs[corner] = {static_cast<float>(uv[0]), static_cast<float>(uv[1])};
          triangle.corners[corner] = {4. * uv[0], 1. + 0.01 * uv[0], 4. * uv[1]};
        }
        areas.push_back(Area(triangle));
        triangles.push_back(triangle);
      }
      Scene scene;
      Place(&scene, triangles, {}, 3, 0);
      const Vector& corner = triangles[0].corners[0];
      scene.torches.push_back(TorchAt(corner, false));
      // Whatever its box is.
      scene.slots[0].box_low = {-1e6f, -1e6f, -1e6f};
      scene.slots[0].box_high = {1e6f, 1e6f, 1e6f};
      tools.frame->Load(scene);
      std::array<std::vector<std::vector<std::array<float, 4>>>, 2> truths;  // by even and uneven frame times
      for (size_t form = 0; form < ((cell < SIZES.size()) ? spreads.size() : 2); ++form) {
        // The forms that keep nothing: one frame.
        const bool keeps = form < 2 || forms[form - 2].first == FRAME_TURNS;
        const size_t uneven = (form == 1 || form >= 2) ? 1 : 0;
        FirePasses* passes = (form < 2) ? tools.good : &forms[form - 2].second;
        Spread& spread = spreads[form][size];
        double seconds = 1800.;
        double last = 0.;
        for (uint32_t frame = 0; frame < WARM + (keeps ? LOOKED : 1); ++frame) {
          seconds += FrameSeconds(uneven != 0, frame);
          const float time = static_cast<float>(seconds);
          if (frame < WARM && !keeps) continue;
          tools.frame->Burn(passes, {}, {.frame = 100 + frame, .past_valid = keeps && frame != 0, .time = time});
          if (frame < WARM) continue;
          const std::vector<std::array<float, 2>> means = tools.gpu->Read<std::array<float, 2>>(tools.buffers->Get("fire_means"), TRIANGLES);
          if (truths[uneven].size() == frame - WARM) truths[uneven].push_back(tools.rays->Glow(TRIANGLES, 4096, time));
          double list = 0.;
          double rays = 0.;
          double square = 0.;
          for (uint32_t index = 0; index < TRIANGLES; ++index) {
            const double truth = truths[uneven][frame - WARM][index][0];
            const double weight = 0.5 * (double{means[index][0]} + double{means[index][1]}) * BURN_FACTOR;
            list += areas[index] * weight;
            rays += areas[index] * truth;
            square += std::pow(areas[index] * (weight - truth), 2.);
          }
          const double ratio = list / rays;
          spread.low = std::min(spread.low, ratio);
          spread.high = std::max(spread.high, ratio);
          spread.sum += ratio;
          spread.own += std::sqrt(square * TRIANGLES) / rays;
          if (frame > WARM) spread.step = std::max(spread.step, std::abs(ratio - last));
          last = ratio;
          ++spread.count;
        }
      }
    }
  }
  tools.gpu->Finish();
  tools.buffers->maps["fire_maps[3]"] = board_fire;
  tools.buffers->maps["fire_colour_maps[3]"] = board_colour;
  bind();
  if (materials == 0) gpu::Fail("no maps in " + tools.paths->maps);
  for (size_t form = 0; form < spreads.size(); ++form) {
    std::string detail;
    bool passes = true;
    for (size_t size = 0; size < SIZES.size(); ++size) {
      const Spread& spread = spreads[form][size];
      const double mean = spread.sum / static_cast<double>(spread.count);
      const double own = spread.own / static_cast<double>(spread.count);
      passes = passes && spread.low >= 0.95 && spread.high <= 1.05 && std::abs(mean - 1.) <= 0.01 && own <= 0.15 && spread.step <= 0.03;
      detail += std::format(" UV size {}: {:.3f} to {:.3f}, mean {:.3f}, a triangle's own error {:.0f} %, a step of {:.1f} %;", SIZES[size], spread.low, spread.high, mean, 100. * own, 100. * spread.step);
    }
    if (form < 2) {
      Report(passes, std::format("(m) the list over the rays on {} of the game's wall maps, {} draws, {} frames, {}:{} bars 5 %, 1 %, 15 %, 3 %", materials, DRAWS, LOOKED, (form == 0) ? "60 frames a second" : "frames of 14 and 19 ms in turn", detail));
    } else if (forms[form - 2].first == FRAME_TURNS) {
      Report(!passes, std::format("planted fault caught by (m): {}:{}", FRAME_TURNS, detail));
    } else {
      std::printf("INFO the same, one draw, one frame, %s:%s\n", forms[form - 2].first.c_str(), detail.c_str());
    }
  }
}

// F0: the formula against the game's own shaders, one of each group with a glow.
const std::vector<game::Shader> SHADERS = {
    {"066ED02C", "ps_4_0", false, FORM_MESH, 2, 8 * 4 + 0, {0.02f, 0.3f, 0.5f, 1.f}},
    {"09498A96", "ps_4_0", false, FORM_MESH, 2, 8 * 4 + 0, {0.02f, 0.3f, 0.5f, 1.f}},
    {"0056B78C", "ps_4_0", true, FORM_MESH, 2, 8 * 4 + 0, {0.02f, 0.3f, 0.5f, 1.f}},
    {"1AC349E1", "ps_4_0", false, FORM_MESH, 2, 8 * 4 + 2, {0.02f, 0.3f, 0.5f, 1.f}},
    {"20C2F9F5", "ps_4_0", false, FORM_MESH, 2, 8 * 4 + 2, {0.02f, 0.3f, 0.5f, 1.f}},
    {"1018EC96", "ps_4_0", false, FORM_BRANCH, 3, 3 * 4 + 2, {0.02f, 0.3f, 0.5f, 1.f}},
    {"109870CB", "ps_4_0", true, FORM_BRANCH, 3, 3 * 4 + 2, {0.02f, 0.3f, 0.5f, 1.f}},
    // A leaf drops all its pixels near a burn of 1, cloth from a burn of 0.94 on (at this map's alpha).
    {"75F9138C", "ps_4_0", false, FORM_LEAF, 2, 2 * 4 + 3, {0.02f, 0.3f, 0.5f, 0.9f}},
    {"EFA58B76", "ps_5_0", false, FORM_LEAF, 2, 2 * 4 + 3, {0.02f, 0.3f, 0.5f, 0.9f}},
    {"613FCA73", "ps_4_0", true, FORM_LEAF, 2, 2 * 4 + 3, {0.02f, 0.3f, 0.5f, 0.9f}},
    {"D0A0255A", "ps_5_0", true, FORM_LEAF, 2, 2 * 4 + 3, {0.02f, 0.3f, 0.5f, 0.9f}},
    {"48582FE0", "ps_4_0", false, FORM_ROPE, 4, 1 * 4 + 3, {0.02f, 0.3f, 0.5f, 1.f}},
    {"11EF5BB2", "ps_4_0", false, FORM_CLOTH, 2, 10 * 4 + 1, {0.02f, 0.6f, 0.75f, 0.9f}},
};
const std::array<float, 3> TIMES = {0.f, 7.3f, 1234.5f};
// Outside 0 to 1, and where a UV for the wrong form reads elsewhere.
constexpr std::array<float, 2> FORMULA_UV = {3.37f, 7.71f};

struct WeighPoint {
  std::array<float, 2> uv;
  float burn;
  float time;
  uint32_t form;
};

struct Drawn {
  std::vector<WeighPoint> points;
  std::vector<double> weights;  // the shaders' own
  std::vector<size_t> shader;
  size_t dropped = 0;
};

Drawn DrawAll(const Tools& tools) {
  Drawn drawn;
  for (size_t index = 0; index < SHADERS.size(); ++index) {
    const game::Shader& shader = SHADERS[index];
    // The rigid meshes' maps hold the colour times the alpha.
    const bool premultiplied = shader.burn == 8 * 4;
    std::vector<game::Cell> cells;
    for (const float burn : shader.burns) {
      for (const float time : TIMES) {
        for (const char* fire : {"fire_maps[2]", "no_glow"}) {
          cells.push_back({.uv = FORMULA_UV, .burn = burn, .time = time, .textures = {{"s_fire_map", tools.buffers->maps.at(fire).Get()}, {"s_diffuse_map", tools.buffers->maps.at(premultiplied ? "premultiplied" : "fire_colour_maps[2]").Get()}, {"s_diffuse_burn_map", tools.buffers->maps.at("fire_burnt_maps[2]").Get()}, {"s_diffuse_damage_map", tools.buffers->maps.at("white").Get()}}});
          if (shader.form == FORM_LEAF) cells.back().textures["s_dissolve_map"] = tools.buffers->maps.at("white").Get();
        }
        drawn.points.push_back({.uv = FORMULA_UV, .burn = burn, .time = time, .form = shader.form});
        drawn.shader.push_back(index);
      }
    }
    const std::vector<std::array<float, 4>> colours = game::Draw(tools.gpu, shader.from_mod ? tools.paths->mod_shaders : tools.paths->shaders, shader, cells);
    for (size_t cell = 0; cell < cells.size(); cell += 2) {
      if (!(colours[cell][0] >= 0.f) || !(colours[cell + 1][0] >= 0.f)) ++drawn.dropped;
      drawn.weights.push_back(0.2126 * (double{colours[cell][0]} - colours[cell + 1][0]) + 0.7152 * (double{colours[cell][1]} - colours[cell + 1][1]));
    }
  }
  return drawn;
}

std::vector<float> Weigh(const Tools& tools, const std::vector<WeighPoint>& points, const std::vector<Fault>& faults) {
  gpu::Pass pass = tools.gpu->Compile(ProbeFile(*tools.paths, faults), "Weigh", ProbeFlags(*tools.paths, 0));
  const gpu::ComPtr<ID3D12Resource> input = tools.gpu->Buffer(points.size() * sizeof(WeighPoint));
  const gpu::ComPtr<ID3D12Resource> output = tools.gpu->Buffer(points.size() * 4);
  Buffers& buffers = *tools.buffers;
  buffers.views["weigh_points"] = {input.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(points.size()), sizeof(WeighPoint)};
  buffers.views["weigh_weights"] = {output.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(points.size()), 4};
  buffers.Bind(tools.gpu, &pass);
  buffers.views.erase("weigh_points");
  buffers.views.erase("weigh_weights");
  tools.gpu->Write(input.Get(), points.data(), points.size() * sizeof(WeighPoint));
  tools.gpu->Execute();
  gpu::Device::Set(&pass, "Probe", "probe_count", static_cast<uint32_t>(points.size()));
  tools.gpu->Dispatch(&pass, static_cast<uint32_t>(points.size() + 63) / 64, 1, 1);
  tools.gpu->Execute();
  return tools.gpu->Read<float>(output.Get(), points.size());
}

void PartFormula(const Tools& tools) {
  const Drawn drawn = DrawAll(tools);
  const std::vector<float> weights = Weigh(tools, drawn.points, {});
  std::vector<double> worst(SHADERS.size());
  std::vector<double> brightest(SHADERS.size());
  for (size_t point = 0; point < weights.size(); ++point) {
    worst[drawn.shader[point]] = std::max(worst[drawn.shader[point]], std::abs(weights[point] - drawn.weights[point]));
    brightest[drawn.shader[point]] = std::max(brightest[drawn.shader[point]], drawn.weights[point]);
  }
  // The bar is 1 / 255; the whole glow is 0.085 at most, so a shader must also have shown some.
  std::string detail;
  for (size_t index = 0; index < SHADERS.size(); ++index) detail += std::format(" {} {:.1e} of {:.4f};", SHADERS[index].hash, worst[index], brightest[index]);
  Report(std::ranges::max(worst) <= 1. / 255. && std::ranges::min(brightest) > 0.005 && drawn.dropped == 0,
         std::format("F0 the formula against {} of the game's shaders, 4 burns x 3 times: off by {:.1e} at most, bar 3.9e-03 ({} pixels dropped):", SHADERS.size(), std::ranges::max(worst), drawn.dropped) + detail);

  const auto caught = [&](const std::string& what, const std::vector<Fault>& faults) {
    const std::vector<float> wrong = Weigh(tools, drawn.points, faults);
    double off = 0.;
    for (size_t point = 0; point < wrong.size(); ++point) off = std::max(off, std::abs(wrong[point] - drawn.weights[point]));
    Report(off > 1. / 255., std::format("planted fault caught by F0: {}: off by {:.1e}", what, off));
  };
  caught("the fire map does not scroll", {{"rt_fire_weight.hlsli", "FIRE_SCROLL = 0.05f", "FIRE_SCROLL = 0.f"}});
  caught("one UV scale for all forms", {{"rt_fire_weight.hlsli", "if (form == FIRE_BRANCH || form == FIRE_LEAF) return uv * 0.6f;", ""}});
  caught("the burnt-out end left out", {{"rt_fire_weight.hlsli", " * (1.f - max(burn - 0.025f, 0.f))", ""}});
  caught("cloth burns as the others", {{"rt_fire_weight.hlsli", "burn = 1.f - smoothstep(0.f, 0.7f, inputs.alpha - (burn * 1.7f - 0.7f));", ""}});
}

void PartFaults(const Tools& tools) {
  const std::string LIGHTS = "rt_fire_lights.hlsl";
  const std::string RADIANCE = "dot(fire_means[light - fire_first], 1.f) * radiance);";
  const auto build = [&](const std::vector<Fault>& faults, const std::set<Mode>& touched) { return FirePasses(tools.gpu, *tools.paths, *tools.buffers, faults, touched, tools.good); };
  const Table sheet = GroundTable(*tools.paths, "sheet_smooth");
  const Table weights = GroundTable(*tools.paths, "box_weights_smooth");
  const auto by_ground = [&](const std::string& what, const Table& table, FirePasses* passes, uint32_t probe) {
    const Judged judged = RunTable(tools, table, 2, true, passes, probe);
    Report(!judged.Passes(), std::format("planted fault caught by (a): {}: off by {:.1f} %, dark places {:.1f} %", what, 100. * judged.worst, 100. * judged.dark));
  };
  for (const char* factor : {"2.f", "0.5f", "1.1f"}) {
    FirePasses passes = build({{LIGHTS, RADIANCE, std::format("dot(fire_means[light - fire_first], 1.f) * radiance * {});", factor)}}, {WRITE});
    by_ground(std::format("radiance x {}", factor), sheet, &passes, 0);
  }
  {
    FirePasses passes = build({{LIGHTS, RADIANCE, "dot(fire_means[light - fire_first], 1.f) * radiance * 1.05f);"}}, {WRITE});
    const double worst = SumOff(tools, SharedScene(), &passes, SHARED_SLOTS, SHARED_TORCHES);
    Report(worst > 0.01, std::format("planted fault caught by (b): radiance x 1.05: off by {:.2f} %", 100. * worst));
  }
  {
    FirePasses passes = build({{LIGHTS, "area += fire_runs[run].area;", "area = max(area, fire_runs[run].area);"}}, {TWIN});
    const double worst = SumOff(tools, SharedScene(), &passes, SHARED_SLOTS, SHARED_TORCHES);
    Report(worst > 0.01, std::format("planted fault caught by (b): the area of one placement instead of all: off by {:.1f} %", 100. * worst));
  }
  by_ground("both sides shine", sheet, nullptr, 1);
  by_ground("a cluster's light without its share of the chance", weights, nullptr, 2);
  {
    FirePasses passes = build({{LIGHTS, "Determinant(slot.rows) < 0.f, ", "Determinant(slot.rows) >= 0.f, "}}, {WRITE});
    by_ground("the back shines", sheet, &passes, 0);
    const Judged side = SideCell(tools, true, false, &passes);
    Report(!side.Passes(), std::format("planted fault caught by (k): the back shines: off by {:.1f} %", 100. * side.worst));
  }
  {
    FirePasses passes = build({{LIGHTS, "Determinant(slot.rows) < 0.f, ", "false, "}}, {WRITE});
    const Judged side = SideCell(tools, true, false, &passes);
    Report(!side.Passes(), std::format("planted fault caught by (k): a mirrored placement's edges not swapped: off by {:.1f} %, dark places {:.1f} %", 100. * side.worst, 100. * side.dark));
  }
  {
    FirePasses passes = build({{"rt_fire_weight.hlsli", "if (form == FIRE_NONE || !(burn > 0.f)) return 0.f;", "return 1.f;"}}, {AREA});
    by_ground("the weights ignored", weights, &passes, 0);
  }
  const std::string FROM = "const float3 from_origin = place - float3(rows[0].w, rows[1].w, rows[2].w);";
  const std::string INSIDE = "return all(in_mesh >= slot.box_low) && all(in_mesh <= slot.box_high);";
  const std::string WORLD_BOX =
      "const float3 middle = 0.5f * (slot.box_low + slot.box_high); const float3 half_box = 0.5f * (slot.box_high - slot.box_low);"
      " return all(abs(from_origin - float3(dot(rows[0].xyz, middle), dot(rows[1].xyz, middle), dot(rows[2].xyz, middle)))"
      " <= float3(dot(abs(rows[0].xyz), half_box), dot(abs(rows[1].xyz), half_box), dot(abs(rows[2].xyz), half_box)));";
  for (const auto& [what, fault] : std::vector<std::pair<std::string, Fault>>{{"the structure's transform for the box", {LIGHTS, "const float4 rows[3] = slot.box_rows;", "const float4 rows[3] = slot.rows;"}},
                                                                              {"the world box of the turned box", {LIGHTS, INSIDE, WORLD_BOX}},
                                                                              {"the transform left out", {LIGHTS, INSIDE, "return all(place >= slot.box_low) && all(place <= slot.box_high);"}},
                                                                              {"the body's origin instead of the torch", {LIGHTS, FROM, "const float3 from_origin = float3(0.f, 1.5f, 0.f);"}},
                                                                              {"within 2 m of the body", {LIGHTS, INSIDE, "return length(from_origin - float3(0.f, 1.5f, 0.f)) < 2.f;"}}}) {
    FirePasses passes = build({fault}, {MATCH, TWIN, SCALE});
    std::string where;
    const bool wrong = MatchCellsWrong(tools, &passes, &where) > 0;
    Report(wrong, "planted fault caught by (b3): " + what + ": wrong at " + where);
  }
  {
    FirePasses passes = build({{LIGHTS, "const uint past = (past_run.first != NO_LIGHT) ? past_run.first + index : NO_LIGHT;", "const uint past = (past_run.first != NO_LIGHT) ? run.first + index : NO_LIGHT;"}}, {WRITE});
    const size_t wrong = HistoryWrong(tools, &passes);
    Report(wrong > 0, std::format("planted fault caught by (h): this frame's places in the map to the last: {} wrong", wrong));
  }
}

// The unified's records: the same bytes as NEE-AT's, without clusters.
void PartUnified(const Tools& tools) {
  FirePasses passes(tools.gpu, *tools.paths, *tools.buffers, {}, {}, nullptr, {"-D", "FIRE_PACK_RTXDI=1"});
  tools.frame->Load(SharedScene());
  const Blocks blocks = {.clusters = 0};
  tools.frame->Burn(tools.good, blocks, {});
  const Result left_out = Read(tools.gpu, *tools.buffers, *tools.frame, blocks);
  tools.frame->Burn(tools.good, {}, {});
  const Result ours = Read(tools.gpu, *tools.buffers, *tools.frame, {});
  tools.frame->Burn(&passes, blocks, {});
  const Result unified = Read(tools.gpu, *tools.buffers, *tools.frame, blocks);
  const size_t lights = size_t{tools.frame->torches} + 4096;
  Report(left_out.counts.runs == 0 && unified.counts.runs == 4 && unified.counts.clusters_wanted == 0 && std::memcmp(unified.lights.data(), ours.lights.data(), lights * sizeof(ours.lights[0])) == 0,
         std::format("the unified's records are NEE-AT's bytes, without clusters: {} runs, {} clusters wanted", unified.counts.runs, unified.counts.clusters_wanted));
}

// The passes' time on the card, by the wall triangles' size in their maps: a frame that takes every mean anew against one that keeps
// them, in turns; no bar. After a pause the card's texture reads alone are up to six times slower. So three frames that take every
// mean anew run right before each timed one, and FIRE_AREA runs five times in a row.
void ReportTime(const Tools& tools) {
  constexpr uint32_t STAMPS = 2 * (MODES + Frame::AREA_TIMES - 1);
  const D3D12_QUERY_HEAP_DESC heap_desc = {.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP, .Count = STAMPS};
  gpu::ComPtr<ID3D12QueryHeap> heap;
  game::Check(tools.gpu->device->CreateQueryHeap(&heap_desc, IID_PPV_ARGS(&heap)), "query heap");
  const gpu::ComPtr<ID3D12Resource> ticks = tools.gpu->Buffer(STAMPS * 8);
  // Every direct queue of the card counts alike.
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  gpu::ComPtr<ID3D12CommandQueue> queue;
  game::Check(tools.gpu->device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)), "queue");
  uint64_t frequency = 0;
  game::Check(queue->GetTimestampFrequency(&frequency), "timestamp frequency");
  for (const auto& [triangles, size] : std::vector<std::pair<uint32_t, double>>{{4096u, 0.5}, {65536u, 0.5}, {65536u, 0.12}, {65536u, 0.03}}) {
    std::mt19937 random(3);
    const auto number = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
    Scene scene;
    const uint32_t burning = triangles / 192;
    for (uint32_t index = 0; index < 20000; ++index) {
      const Vector place = {number(-500., 500.), 0., number(-500., 500.)};
      const bool burns = index % (20000 / burning) == 0 && scene.corners.size() < size_t{triangles} * 3;
      Slot* slot = nullptr;
      if (burns) {
        std::vector<Triangle> walls = Split(Solid({place[0] - 3., 0., place[2] - 3.}, {place[0] + 3., 5., place[2] + 3.}, 1.), 2);
        for (Triangle& triangle : walls) {
          const std::array<double, 2> middle = {number(0., 1.), number(0., 1.)};
          for (auto& uv : triangle.uvs) uv = {static_cast<float>(middle[0] + number(-0.75, 0.75) * size), static_cast<float>(middle[1] + number(-0.75, 0.75) * size)};
        }
        slot = Place(&scene, walls, {}, 2 + index % 2, index);
        scene.torches.push_back(TorchAt({place[0], 2., place[2]}, false));
      } else {
        scene.slots.push_back({.rows = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}}, .triangles = 100, .form = FORM_MESH, .key = NO_KEY});
      }
    }
    while (scene.torches.size() < MAX_TORCHES) scene.torches.push_back(TorchAt({number(-500., 500.), number(10., 20.), number(-500., 500.)}, false));
    tools.frame->Load(scene);
    const Blocks blocks = {.triangles = triangles * 2, .clusters = triangles / 16, .tasks = 2048};
    std::array<std::array<std::vector<double>, MODES + 1>, 2> times;  // all anew, kept; the last: all passes
    for (uint32_t frame = 0; frame < 40; ++frame) {
      const bool kept = frame % 2 != 0;
      for (int warm = 0; warm < 3; ++warm) tools.frame->Burn(tools.good, blocks, {.frame = 49 + frame, .time = (static_cast<float>(frame) - 1.f) / 60.f});
      tools.frame->Burn(tools.good, blocks, {.frame = 50 + frame, .past_valid = kept, .time = static_cast<float>(frame) / 60.f}, heap.Get());
      tools.gpu->list->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, STAMPS, ticks.Get(), 0);
      tools.gpu->Execute();
      const std::vector<uint64_t> values = tools.gpu->Read<uint64_t>(ticks.Get(), STAMPS);
      if (frame < 8) continue;
      const auto milliseconds = [&](uint32_t pass) { return 1e3 * static_cast<double>(values[2 * pass + 1] - values[2 * pass]) / static_cast<double>(frequency); };
      double all = 0.;
      for (uint32_t mode = 0; mode < MODES; ++mode) {
        times[kept][mode].push_back(milliseconds(mode));
        all += milliseconds(mode);
      }
      for (uint32_t again = MODES; again < MODES + Frame::AREA_TIMES - 1; ++again) times[kept][AREA].push_back(milliseconds(again));
      times[kept][MODES].push_back(all);
    }
    const Counts counts = tools.gpu->Read<Counts>(tools.buffers->Get("fire_counts"), 1)[0];
    std::printf("INFO %u triangles of UV size %.2f in %u of 20,000 placements, 32,768 torches, %u twins, 60 frames a second; ms, best and median of 16 frames, FIRE_AREA (the fifth) five times a frame:\n", counts.triangles, size, counts.runs, counts.twins);
    for (const bool kept : {false, true}) {
      std::string by_pass;
      for (std::vector<double>& pass : times[kept]) {
        std::ranges::sort(pass);
        by_pass += std::format(" {:.3f}/{:.3f}", pass.front(), pass[pass.size() / 2]);
      }
      std::printf("INFO   %s:%s\n", kept ? "means kept         " : "every mean anew    ", by_pass.c_str());
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc < 11) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include> <RTXPT root> <Donut include> <scratch folder> <tables> <game shaders> <mod shaders> <plain|debug|time> [<maps>|-] [<recorded lamps>]\n");
    return 2;
  }
  const Paths paths = {argv[1], argv[2], argv[3], argv[4], argv[5], argv[6], argv[7], argv[8] + std::string("\\cso"), argv[9], (argc > 11 && std::string_view(argv[11]) != "-") ? argv[11] : ""};
  const bool debug = std::string_view(argv[10]) == "debug";
  if (debug) {
    gpu::ComPtr<ID3D12Debug1> layer;
    if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&layer)))) gpu::Fail("no debug layer");
    layer->EnableDebugLayer();
    layer->SetEnableGPUBasedValidation(TRUE);
  }
  gpu::Device gpu(paths.dxc);
  gpu::ComPtr<ID3D12InfoQueue> messages;
  if (debug) gpu.device.As(&messages);
  Buffers buffers(&gpu);
  FirePasses good(&gpu, paths, buffers);
  Frame frame(&gpu, paths, &buffers);
  std::array<Probe, 3> probes = {Probe(&gpu, paths, buffers, 0), Probe(&gpu, paths, buffers, 1), Probe(&gpu, paths, buffers, 2)};
  RayProbe rays(&gpu, paths, buffers, false);
  const Tools tools = {.gpu = &gpu, .paths = &paths, .buffers = &buffers, .frame = &frame, .good = &good, .probes = {&probes[0], &probes[1], &probes[2]}, .rays = &rays};
  std::printf("compiled\n");
  if (std::string_view(argv[10]) == "time") {
    ReportTime(tools);
    return 0;
  }
  PartFormula(tools);
  PartMatch(tools);
  PartSums(tools);
  PartRoom(tools);
  PartHistory(tools);
  PartNoTorches(tools);
  PartVotes(tools);
  if (!debug) {
    PartGround(tools);
    PartRays(tools);
    PartHits(tools);
    if (argc > 12) PartRecorded(tools, argv[12]);
  }
  PartCorner(tools);
  PartSides(tools);
  PartSmall(tools);
  PartHouses(tools);
  PartTurns(tools);
  PartWatch(tools);
  PartStreet(tools);
  PartOneUnit(tools);
  PartRepeat(tools);
  PartUnified(tools);
  if (!debug) {
    PartFaults(tools);
    if (!paths.maps.empty()) PartMaterials(tools);
    ReportTime(tools);
  }
  if (messages != nullptr) {
    // Each kind of message once.
    std::set<int> seen;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      D3D12_MESSAGE* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      messages->GetMessage(index, message, &size);
      if (message->Severity > D3D12_MESSAGE_SEVERITY_WARNING || !seen.insert(message->ID).second) continue;
      Report(message->Severity == D3D12_MESSAGE_SEVERITY_WARNING, std::format("debug layer: {:.300}", message->pDescription));
    }
  }
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return (failures == 0) ? 0 : 1;
}
