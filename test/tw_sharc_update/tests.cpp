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
//    Remix's order on the same ones. Every reading is printed. Last, a night's light: 100 samples of 0.004061 in one voxel and
//    frame (dim.hlsl) are 0.004061 to 0.1 % after the shipped resolve; at the fixed point 10,000 they are 1.5 % less.
//    H (R-2673): the closed room through the game's battle fog, which leaves half of every part's light and adds 1.5.
// 2. The same as RTX Remix's order: remix_order.hlsl, a second loop with its own rays and numbers, voxel by voxel: the ball
//    with a bright spot and a hole, a closed ball whose light comes from 1/256 of it, a box with a torch and a slab, a box with
//    three torches, the sun and the sky through a hole and a roof of cloth (there the shipped shader's own light, no formula). The
//    ReGIR twins' torch light is judged in plays alone (tools\tw's references), the _omm twins too: this program's device has no
//    shader model 6.9.
// 3. The key of a surface point met by two rays: the update's and the reader's. With Leaves Share Cells a leaf's from both its sides,
//    nothing else's (R-2380); parts 1 and 5 have the ball's walls as leaves.
//    NVIDIA room: none (nv_rooms' balls, plates and Cornell box have no leaves; these are keys and sums, no pictures).
// 4. The start pixels over 128 frames and the grid held at a number of records (rt_sharc_host.hpp), the shader's count of them, and the
//    host's own numbers, last camera and clears (rt_d3d12.hpp's text).
// 5. The reader (rt_sharc_path.hlsli): known light in the ball with a voxel's answer drawn by a coin, the update's own voxels read
//    by the shipped gates, both gates ray by ray.
// 6. The frames a voxel keeps and lasts, the light it takes over when the camera has moved, a turned, moved, off-axis camera at
//    another picture size, the voxels' places and levels by the scene scale. The cells of the base colours that the picture left, which the
//    update renews for the hits that ask them, with and without the hits' own materials (cells.hlsl).
// 7. A hit's normal under turned, stretched and mirrored instances (turned.hlsl).
// 8. SHaRC's own rule against old light (SHARC_ENABLE_FADE_ACCELERATION, off as NVIDIA ships it, R-2843): how fast a light that goes
//    out leaves the voxels, and that the helper leaves it off while steady light does not keep its mean under it.
// 9. The sun's size (R-2764) and RTXPT's firefly filter on the sky (R-2780) in the update's three builds: a plate behind a straight
//    edge, an open floor, an open box. A floor seen past a thing that the game fades out lies in that thing's shade (R-2386). The shared
//    point on the sun's disk and the ray to it have their faults in tw_path_lights' s.
// S. A hit's own material (rt_material_slot.hlsli) in the update. The closed ball of stone, leaf or sheet, a sky of 8 outside it: what goes
//    through comes from that sky, x = (A + 8 B) / (1 - A), A the share of a draw's light from the ball, B from outside; with the shading
//    normal 50 degrees off its triangle too. And the hit's own light: a plate in the sun and under a torch, from its front and from behind,
//    over a stone plate's. The sun half covered by a straight edge and a torch a hand from a wall give the light of their whole faces; a floor
//    of small bright and dark squares keeps the light of each, not of their mean.
// W. Water (R-2386) between a dark floor and a bright ceiling, both without end: the light of the cells under it and over it, by hand from the shares
//    that a sheet mirrors and lets through and what the water takes, the straight way and the bent one, with haze on every part too.
//    NVIDIA room: none (her "pool" has no light cache's numbers; these are two sums over the angle).
// h. The hit a ray's caller gets (rt_scene.hlsli SurfaceHit) against the same ray's query (hit.hlsl), in the builds without micromaps.
// J. RTX Remix's one dispatch of the update and the paths (Radiance Cache Updates at 32,768): every block and texel once at three sizes, with a
//    checkerboard and without; the same kernel in two dispatches, the two kernels of every other number; what comes a frame later.
//    NVIDIA room: none (counts and equal bits of our own wiring; the light in NVIDIA's rooms is a play's: review by RENODX_TW_SHARC_ONE_PASS).
// 0. (alone) Two frames of both loops, the resolve and the reader in the box, under D3D12's debug layer with GPU-based validation: the first
//    run of a changed shader. No message.
// Each of `faults` must fail the cell named.
// tests.exe <repository> <folder of dxcompiler.dll> <RTXDI Include> <SHaRC include> <scratch folder> [part 3's triangles, nine
// floats each; -: made up over a battlefield's size] [parts, all: 123456789ShVJW] [RTXPT's shader folder, part 9's]
#include <algorithm>
#include <array>
#include <bit>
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
#include <optional>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_ray_scene.hpp"
#include "../tw_rt_neeat/gpu.hpp"

#include <DirectXPackedVector.h>

using uint = uint32_t;
#include "../../src/games/twattila/dlaa_helper/rt_fade_word.hlsli"
#include "../../src/games/twattila/dlaa_helper/rt_sharc_bits.h"
#include "../../src/games/twattila/dlaa_helper/rt_sharc_host.hpp"
#include "../part_names.hpp"
#include "../tw_fog_of_war.hpp"
#include "../tw_haze_curve.hpp"

using namespace twattila::dlaa_helper;
using namespace tw_ray_scene;
using gpu::ComPtr;

namespace {

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t ENTRIES = 1u << 22u;
constexpr float SCALE = 10.f;  // voxels of 0.4 m on the ball: thousands of samples each
constexpr float HELPER_RADIANCE_SCALE = 50000.f;  // the helper's fixed point (part 4 reads it in rt_d3d12.hpp)
constexpr float RADIANCE_SCALE = 10000.f;         // these rooms': lit 100 times as bright as a night, up to 9,000 paths a voxel
constexpr float LENS_X = 1.f;  // the picture's half width at 1 m
constexpr float LENS_Y = 0.5625f;
constexpr float RADIUS = 5.f;
// rt_sharc.hlsli: every surface a leaf.
const Changes ALL_LEAVES = {{"const bool leaf = (record_flags & (RECORD_MASKED | RECORD_GRASS)) == RECORD_MASKED;", "const bool leaf = true;"}};
constexpr uint32_t PATH_TRACING = 1;  // rt_path.hlsli's
constexpr uint32_t PATH_GUIDES = 64;
constexpr uint32_t PATH_LOCAL_LIGHTS = 8192;
constexpr uint32_t PATH_REFLECT_FOG = 16384;
constexpr uint32_t PATH_AMBIENT = 262144;

int failures = 0;
bool Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  std::fflush(stdout);
  return passed;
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

// What lights a room but the formula.
struct Lamps {
  std::array<std::array<float, 4>, 3> torches = {};  // each one's place and reach
  std::array<float, 4> lights = {};
  uint32_t count = 0;
  Vector to_sun = {0.f, 1.f, 0.f};
  float sun = 0.f;
  float sky = 0.f;
  uint32_t cloth = 0;  // the first triangle of the scene's second mesh, cloth (0: none)
  bool water = false;  // that mesh is water
  bool all_cloth = false;
};
constexpr float TORCH_SIZE = 0.25f;
constexpr float LEAF_LIGHT = 0.38f;  // Light Through Leaves
constexpr uint32_t THIN = 2u << 16u;  // rt_scene.hlsli RECORD_THIN in a record's third word
constexpr uint32_t WATER = 1024u << 16u;  // RECORD_WATER there
constexpr Lamps DARK;
constexpr Lamps ONE_TORCH = {.torches = {{{1.f, 1.1f, 1.f, 8.f}}}, .lights = {20.f}, .count = 1};
constexpr Lamps OUTSIDE = {.torches = {{{1.f, 1.1f, 1.f, 8.f}, {-2.f, -0.5f, -1.5f, 5.f}, {-1.f, 0.6f, 2.f, 6.f}}},
                           .lights = {20.f, 10.f, 15.f},
                           .count = 3,
                           .to_sun = {0.36f, 0.8f, 0.48f},
                           .sun = 10.f,
                           .sky = 0.5f,
                           .cloth = 14};
// A box of 6 x 3 x 6 m around the camera, a slab under its first torch; `open`: a quarter of its roof a hole, a quarter cloth.
std::vector<Triangle> MakeBox(bool open = false) {
  std::vector<Triangle> triangles;
  const auto quad = [&](const Vector& a, const Vector& b, const Vector& c, const Vector& d) { triangles.insert(triangles.end(), {Triangle{a, b, c}, Triangle{a, c, d}}); };
  const float x = 3.f;
  const float y = 1.5f;
  const float z = 3.f;
  quad({-x, -y, -z}, {x, -y, -z}, {x, -y, z}, {-x, -y, z});
  if (open) {
    quad({-x, y, -z}, {0.f, y, -z}, {0.f, y, z}, {-x, y, z});
  } else {
    quad({-x, y, -z}, {x, y, -z}, {x, y, z}, {-x, y, z});
  }
  quad({-x, -y, -z}, {-x, y, -z}, {-x, y, z}, {-x, -y, z});
  quad({x, -y, -z}, {x, y, -z}, {x, y, z}, {x, -y, z});
  quad({-x, -y, -z}, {x, -y, -z}, {x, y, -z}, {-x, y, -z});
  quad({-x, -y, z}, {x, -y, z}, {x, y, z}, {-x, y, z});
  quad({0.6f, 0.013f, 0.6f}, {1.4f, 0.013f, 0.6f}, {1.4f, 0.013f, 1.4f}, {0.6f, 0.013f, 1.4f});
  if (open) quad({0.f, y, 0.f}, {x, y, 0.f}, {x, y, z}, {0.f, y, z});  // OUTSIDE's cloth
  return triangles;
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
  bool haze = false;  // the game's battle fog on every part of the paths: tw_haze::HALF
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
  uint32_t stale = 0;  // frames since its last sample
};
using Voxels = std::map<uint64_t, Voxel>;

// The picture whose paths fill the cache: its size, lens, camera and the cache's scene scale.
struct Picture {
  uint32_t width = WIDTH;
  uint32_t height = HEIGHT;
  float scale = SCALE;
  Vector camera = {};
  Vector last_camera = {};
  Vector ahead = {0.f, 0.f, 1.f};
  std::array<float, 2> shift = {};  // an off-axis lens: the way ahead's place in the picture (-1 to 1)
  Vector Right() const { return Sized(Cross({0.f, 1.f, 0.f}, ahead), 1.f); }
  Vector Up() const { return Cross(ahead, Right()); }
};

class Cache {
 public:
  // `wide`: the resolved means as 32-bit floats (the test's copy of the headers).
  Cache(gpu::Device* gpu, const Scene* scene, const Lamps& lamps, bool wide = false) : gpu_(gpu), scene_(scene), lamps_(lamps), strides_({8, 16, wide ? 24u : 16u}) {
    for (size_t index = 0; index < buffers_.size(); ++index) buffers_[index] = gpu->Buffer(uint64_t{ENTRIES} * strides_[index]);
    zero_ = gpu->Buffer(uint64_t{ENTRIES} * strides_[2]);
    count_ = gpu->Buffer(sizeof(uint32_t));
    sun_ = gpu->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    fog_sky_ = gpu->Texture(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);  // the fog's cube (new memory is 0); without one there is no haze
    const std::array<std::array<float, 4>, 5> kept = {{{lamps.sky, lamps.sky, lamps.sky, 1.f}, {lamps.sun, lamps.sun, lamps.sun, 1.f}, {}, {0.5f, 0.5f, 0.5f, 1.f}, {}}};
    kept_ = gpu->Buffer(sizeof(kept));
    gpu->Write(kept_.Get(), kept.data(), sizeof(kept));
    const std::array<std::array<uint32_t, 4>, 2> records = {{{0u, 0u, lamps.all_cloth ? THIN : 0u, 0u}, {0u, lamps.cloth, lamps.water ? WATER : THIN, 0u}}};
    records_ = gpu->Buffer(sizeof(records));
    gpu->Write(records_.Get(), records.data(), sizeof(records));
    std::array<float, 16> hits = {};  // rt_hit_materials.hlsli HitFrame
    hits[12] = LEAF_LIGHT;
    hit_frame_ = gpu->Buffer(sizeof(hits));
    gpu->Write(hit_frame_.Get(), hits.data(), sizeof(hits));
    Show({});
  }
  // Another picture, from the next Start on.
  void Show(const Picture& picture) {
    picture_ = picture;
    std::array<std::array<float, 4>, 16> sun = {};
    sun[0] = {lamps_.to_sun[0], lamps_.to_sun[1], lamps_.to_sun[2], (lamps_.sun > 0.f) ? 1.f : 0.f};
    sun[1] = {picture.camera[0], picture.camera[1], picture.camera[2], 1.f};
    std::ranges::copy(tw_haze::HALF, sun.begin() + tw_haze::FOG_TEXEL);  // read where the room asks for it
    gpu_->WriteTexture(sun_.Get(), sun.data(), 16);
    gpu_->Finish();
  }

  // The passes' tables and the constants that stay.
  void Start(gpu::Pass* update, gpu::Pass* resolve, const Room& room, const Numbers& numbers) {
    update_ = update;
    resolve_ = resolve;
    const Vector right = picture_.Right();
    const Vector up = picture_.Up();
    const Vector& ahead = picture_.ahead;
    std::array<std::array<float, 4>, 4> view = {};  // clip = (dot(position, view[0]), ...)
    for (size_t axis = 0; axis < 3; ++axis) {
      view[0][axis] = (right[axis] / LENS_X) + (picture_.shift[0] * ahead[axis]);
      view[1][axis] = (up[axis] / LENS_Y) + (picture_.shift[1] * ahead[axis]);
      view[3][axis] = ahead[axis];
    }
    for (std::array<float, 4>& row : view) row[3] = -Dot({row[0], row[1], row[2]}, picture_.camera);
    view[2][3] = 0.1f;
    tables_ = {{"sharc_keys", {.resource = buffers_[0].Get(), .elements = ENTRIES, .stride = 8}},
               {"sharc_accumulated", {.resource = buffers_[1].Get(), .elements = ENTRIES, .stride = 16}},
               {"sharc_resolved", {.resource = buffers_[2].Get(), .elements = ENTRIES, .stride = strides_[2]}},
               {"sharc_records", {.resource = count_.Get(), .elements = 1, .stride = 4}},
               {"position_pool", {.resource = scene_->positions.Get(), .elements = scene_->words}},
               {"records", {.resource = records_.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = 2}},
               {"hit_frame", {.resource = hit_frame_.Get(), .elements = 1, .stride = 64}},
               {"light_kept", {.resource = kept_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT, .elements = 5}},
               {"sun", {.resource = sun_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
               {"fog_sky", {.resource = fog_sky_.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}};
    for (gpu::Pass* pass : {update, resolve}) {
      gpu_->Bind(pass, tables_, scene_->tlas->GetGPUVirtualAddress());
      gpu_->Set(pass, "Settings", "width", picture_.width);
      gpu_->Set(pass, "Settings", "height", picture_.height);
      gpu_->Set(pass, "Settings", "light_size", TORCH_SIZE);
      gpu_->Set(pass, "Paths", "view_projection", view);
      gpu_->Set(pass, "Paths", "path_flags", ((lamps_.count > 0) ? PATH_LOCAL_LIGHTS : 0u) | (room.haze ? PATH_REFLECT_FOG : 0u));
      gpu_->Set(pass, "Paths", "bounce_range", 1.f);  // the player's range must not reach these rays
      gpu_->Set(pass, "Paths", "sharc_scene_scale", picture_.scale);
      gpu_->Set(pass, "Paths", "sharc_last_camera", picture_.last_camera);
      gpu_->Set(pass, "Paths", "sharc_frames", numbers.frames);
      gpu_->Set(pass, "Paths", "sharc_stale_frames", 64u);
      gpu_->Set(pass, "Paths", "sharc_flags", numbers.flags);
      gpu_->Set(pass, "Paths", "sharc_too_bright", numbers.too_bright);
      gpu_->Set(pass, "Paths", "sharc_radiance_scale", RADIANCE_SCALE);
      gpu_->Set(pass, "Lights", "lights", lamps_.torches);
      gpu_->Set(pass, "Lights", "light_count", lamps_.count);
      std::array<std::array<float, 4>, 3> colours = {};
      for (size_t index = 0; index < colours.size(); ++index) colours[index] = {lamps_.lights[index], lamps_.lights[index], lamps_.lights[index], 0.f};
      gpu_->Set(pass, "Lights", "light_colours", colours);
      gpu_->Set(pass, "Own", "own_lens", std::array<float, 4>{LENS_X, LENS_Y, WIDTH, HEIGHT});
      gpu_->Set(pass, "Own", "own_torches", lamps_.torches);
      gpu_->Set(pass, "Own", "own_lights", lamps_.lights);
      gpu_->Set(pass, "Own", "own_torch_count", lamps_.count);
      gpu_->Set(pass, "Own", "own_torch_size", TORCH_SIZE);
      gpu_->Set(pass, "Own", "own_to_sun", lamps_.to_sun);
      gpu_->Set(pass, "Own", "own_sun", lamps_.sun);
      gpu_->Set(pass, "Own", "own_sky", lamps_.sky);
      gpu_->Set(pass, "Own", "own_cloth", lamps_.cloth);
      gpu_->Set(pass, "Own", "own_lamps", (lamps_.count > 0) ? 1u : 0u);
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
  void ZeroCount() { gpu_->list->CopyBufferRegion(count_.Get(), 0, zero_.Get(), 0, sizeof(uint32_t)); }
  // The constants of `frame`, for one pass: its grid.
  SharcGrid Numbered(gpu::Pass* pass, uint32_t frame) {
    const std::array<uint32_t, 2> blocks = counted_blocks_.value_or(std::array{(picture_.width + 3) / 4, (picture_.height + 3) / 4});
    const SharcGrid grid = SharcGridOf(frame, {picture_.width, picture_.height}, blocks);
    gpu_->Set(pass, "Settings", "frame", frame);
    gpu_->Set(pass, "Paths", "sharc_grid", SharcGridWord(blocks, counted_blocks_ ? counted_hits_ : 4u, counted_blocks_.has_value()));
    gpu_->Set(pass, "Paths", "sharc_jitter", grid.jitter);
    gpu_->Set(pass, "Own", "own_grid", std::array<float, 4>{grid.jitter[0], grid.jitter[1], 4.f, picture_.scale});
    gpu_->Set(pass, "Own", "own_seed", frame);
    return grid;
  }
  void Frame(uint32_t frame, bool resolve = true, bool update = true) {
    ZeroCount();
    Numbered(resolve_, frame);
    const SharcGrid grid = Numbered(update_, frame);
    if (update) gpu_->Dispatch(update_, (grid.blocks[0] + 7) / 8, (grid.blocks[1] + 7) / 8, 1);
    if (resolve) gpu_->Dispatch(resolve_, ENTRIES / 256, 1, 1);
    gpu_->Execute();
  }
  // The next frames' grid as at a number of records a frame (`hits` after the first, counted; the host's 4); none: a path a 4 x 4 block.
  void Hold(const std::optional<std::array<uint32_t, 2>>& blocks, uint32_t hits = 4u) {
    counted_blocks_ = blocks;
    counted_hits_ = hits;
  }
  // What the shader counted in the last frame.
  uint32_t Counted() { return gpu_->Read<uint32_t>(count_.Get(), 1)[0]; }
  // Every cell's sums of the frame just updated (not resolved), its copies as one, and how many cells have more than one key.
  std::pair<std::map<uint64_t, std::array<uint32_t, 4>>, size_t> Summed() {
    const std::vector<uint64_t> keys = Keys();
    const std::vector<std::array<uint32_t, 4>> all = gpu_->Read<std::array<uint32_t, 4>>(buffers_[1].Get(), ENTRIES);
    std::map<uint64_t, std::array<uint32_t, 4>> sums;
    size_t doubles = 0;
    for (size_t index = 0; index < keys.size(); ++index) {
      if (keys[index] == 0) continue;
      const auto [cell, first] = sums.try_emplace(keys[index], all[index]);
      if (first) continue;
      ++doubles;
      for (size_t channel = 0; channel < 4; ++channel) cell->second[channel] += all[index][channel];
    }
    return {std::move(sums), doubles};
  }
  std::vector<uint64_t> Keys() { return gpu_->Read<uint64_t>(buffers_[0].Get(), ENTRIES); }
  // Every voxel's resolved light and samples.
  Voxels Read() {
    const std::vector<uint64_t> keys = Keys();
    Voxels voxels;
    const auto add = [&](size_t index, double light, double samples, uint32_t stale) {
      if (keys[index] != 0 && samples > 0.0) voxels[keys[index]] = {.light = light, .samples = samples, .stale = stale};
    };
    if (strides_[2] == 24) {
      const std::vector<std::array<float, 6>> lights = gpu_->Read<std::array<float, 6>>(buffers_[2].Get(), ENTRIES);
      for (size_t index = 0; index < keys.size(); ++index) add(index, lights[index][0], lights[index][3], std::bit_cast<uint32_t>(lights[index][4]) >> 16);
    } else {
      const std::vector<std::array<uint16_t, 8>> lights = gpu_->Read<std::array<uint16_t, 8>>(buffers_[2].Get(), ENTRIES);
      for (size_t index = 0; index < keys.size(); ++index) add(index, DirectX::PackedVector::XMConvertHalfToFloat(lights[index][0]), DirectX::PackedVector::XMConvertHalfToFloat(lights[index][3]), lights[index][5]);
    }
    return voxels;
  }
  // What a sample of the frame just updated (not resolved) carries, and their number.
  Voxel Handed() {
    const std::vector<std::array<uint32_t, 4>> sums = gpu_->Read<std::array<uint32_t, 4>>(buffers_[1].Get(), ENTRIES);
    double light = 0.0;
    double samples = 0.0;
    for (const auto& sum : sums) {
      light += sum[0];
      samples += sum[3];
    }
    return {.light = light / RADIANCE_SCALE / std::max(samples, 1.0), .samples = samples};
  }

 private:
  gpu::Device* gpu_;
  const Scene* scene_;
  Lamps lamps_;
  Picture picture_;
  std::array<uint32_t, 3> strides_;
  std::array<ComPtr<ID3D12Resource>, 3> buffers_;
  ComPtr<ID3D12Resource> zero_;
  ComPtr<ID3D12Resource> sun_, fog_sky_;
  ComPtr<ID3D12Resource> kept_;
  ComPtr<ID3D12Resource> records_;
  ComPtr<ID3D12Resource> count_;
  std::optional<std::array<uint32_t, 2>> counted_blocks_;
  uint32_t counted_hits_ = 4u;
  ComPtr<ID3D12Resource> hit_frame_;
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

double Samples(const Voxels& voxels) {
  double samples = 0.0;
  for (const auto& [key, voxel] : voxels) samples += voxel.samples;
  return samples;
}

// A voxel's place: its cell and level, as the 64-bit key holds them [NV: SHARC include\HashGridCommon.h:63-74, :178-220] and as a
// point's distance from the camera gives them (:144-176).
struct Place {
  std::array<int, 3> cell = {};
  int level = 0;
  double Size(double scale) const { return std::exp2(level) / scale; }
  Vector Middle(double scale) const {
    Vector middle = {};
    for (size_t axis = 0; axis < 3; ++axis) middle[axis] = static_cast<float>((cell[axis] + 0.5) * Size(scale));
    return middle;
  }
};
Place PlaceOf(uint64_t key) {
  Place place = {.level = static_cast<int>((key >> 51u) & 0x1FFu)};
  for (size_t axis = 0; axis < 3; ++axis) place.cell[axis] = static_cast<int32_t>(static_cast<uint32_t>((key >> (17u * axis)) & 0x1FFFFu) << 15u) >> 15;
  return place;
}
double Far(const Vector& a, const Vector& b) { return std::sqrt(static_cast<double>(Dot(Minus(a, b), Minus(a, b)))); }
int LevelAt(double distance) { return static_cast<int>(std::max(1.0, std::log2(std::max(distance, 1e-5)))); }
Place PlaceOf(const Vector& point, const Vector& camera, double scale) {
  Place place = {.level = LevelAt(Far(point, camera))};
  for (size_t axis = 0; axis < 3; ++axis) place.cell[axis] = static_cast<int>(std::floor(point[axis] / place.Size(scale)));
  return place;
}
// The voxel one level up that `key`'s lies in, of the same face.
uint64_t ParentOf(uint64_t key) {
  const Place place = PlaceOf(key);
  uint64_t parent = (key & (uint64_t{7} << 60u)) | (static_cast<uint64_t>(place.level + 1) << 51u);
  for (size_t axis = 0; axis < 3; ++axis) parent |= (static_cast<uint64_t>(place.cell[axis] >> 1) & 0x1FFFFu) << (17u * axis);
  return parent;
}

struct Fault {
  const char* name;
  Changes changes;  // in rt_sharc_update.hlsli
  char cell;        // the one that must fail
  double known;     // its reading there over the right answer, worked out before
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
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include> <SHaRC include> <scratch folder> [triangles or -] [parts] [RTXPT Shaders]\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string rtxdi = argv[3];
  const std::string sharc = argv[4];
  const std::string scratch = argv[5];
  const std::string triangles_file = (argc > 6) ? argv[6] : "-";
  const std::string parts = (argc > 7) ? argv[7] : "123456789ShVJW";
  const std::string rtxpt = (argc > 8) ? argv[8] : "";
  const std::string helper = repository + "\\src\\games\\twattila\\dlaa_helper";
  const std::string own = repository + "\\test\\tw_sharc_update";
  renodx_test::PartNames(parts, {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "S", "h", "V", "J", "W"});
  const bool validated = parts == "0";
  if (!validated && parts.find('0') != std::string::npos) gpu::Fail("part 0 (the debug layer) runs alone: -Parts 0");
  if (validated) {
    ComPtr<ID3D12Debug1> debug;
    if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) gpu::Fail("no debug layer");
    debug->EnableDebugLayer();
    debug->SetEnableGPUBasedValidation(TRUE);
  }
  gpu::Device gpu(argv[2]);
  const auto begun = std::chrono::steady_clock::now();
  const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count(); };

  constexpr auto text_of = TextOf;
  Variants variants(helper, scratch);
  const auto copy_of = [&](const Files& files) { return variants.Copy(files); };
  // A copy of NVIDIA's headers that keeps the resolved means as 32-bit floats, not 16-bit: what that rounding does.
  const std::string sharc_wide = scratch + "\\sharc_wide";
  std::filesystem::create_directories(sharc_wide);
  for (const auto& header : std::filesystem::directory_iterator(sharc)) {
    std::string text = text_of(header.path());
    for (const auto& [from, to] : {std::pair<std::string, std::string>{"float16_t4 radianceData;", "float4 radianceData;"}, {"= float16_t4(", "= float4("}}) {
      for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + 1)) text.replace(at, from.size(), to);
    }
    std::ofstream(std::filesystem::path(sharc_wide) / header.path().filename(), std::ios::binary) << text;
  }
  // The shipped update, `changes` made in its text and `more` in the files it includes, its rooms by formula or its own light, `build`'s
  // flags more.
  const auto update_of = [&](const Changes& changes, uint32_t depth, bool by_formula, bool wide = false, Files more = {}, const std::vector<std::string>& build = {}) {
    more["rt_sharc_update.hlsl"] = {};
    more["rt_sharc_update.hlsli"] = changes;
    const std::string folder = copy_of(more);
    std::vector<std::string> flags = {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", wide ? sharc_wide : sharc, "-D", "SHARC", "-D", "SHARC_UPDATE=1", "-D", std::format("SHARC_PROPAGATION_DEPTH={}", depth)};
    if (depth == 3) flags.insert(flags.end(), {"-D", "SHARC_ENABLE_CACHE_RESAMPLING=1", "-D", "SHARC_RESAMPLING_DEPTH_MIN=2"});
    flags.insert(flags.end(), build.begin(), build.end());
    if (by_formula) flags.insert(flags.end(), {"-D", "SHARC_ROOM=\"" + own + "\\room.hlsli\""});
    return gpu.Compile(folder + "\\rt_sharc_update.hlsl", "main", flags);
  };
  // The shipped resolve, with `changes`.
  const auto resolve_of = [&](const Changes& changes, bool wide, Files more = {}, const std::vector<std::string>& more_flags = {}) {
    more["rt_sharc_resolve.hlsl"] = changes;
    std::vector<std::string> flags = {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", wide ? sharc_wide : sharc, "-D", "SHARC"};
    flags.insert(flags.end(), more_flags.begin(), more_flags.end());
    return gpu.Compile(copy_of(more) + "\\rt_sharc_resolve.hlsl", "main", flags);
  };
  gpu::Pass resolve = resolve_of({}, false);
  gpu::Pass shipped = update_of({}, REMIX.depth, true);

  if (validated) {
    const Scene box = BuildScene(&gpu, MakeBox());
    Cache cache(&gpu, &box, ONE_TORCH);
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
  Cache closed_cache(&gpu, &closed_scene, DARK);
  Cache open_cache(&gpu, &open_scene, DARK);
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
      case 'H':
        // Every part leaves half of the light behind it and adds 1.5: a (1.5 + (E + L) / 2) = L.
        closed_used->Start(update, resolve_used, {.haze = true}, numbers);
        settle(closed_used, numbers.settle);
        reading.value = averaged(closed_used);
        reading.known = 4.0 / 3;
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
          reading.value += open_used->Handed().light / 10;
        }
        reading.known = FirstFrame(static_cast<int>(numbers.depth), 4, (numbers.flags & SHARC_LAST_RAY) != 0, 0.5, s, 2.0);
        break;
      case 'L':
        // A room of 0.1 whose light goes to 100 (the limit counts in means): the same counts a voxel as 1 and 1,000 had at the fixed
        // point 1,000. At 10,000 those pass 2^32 where the picture's edge puts 9,000 paths into one voxel.
        closed_used->Start(update, resolve_used, {.base = 0.1f}, numbers);
        settle(closed_used, numbers.settle);
        closed_used->Light({.base = 100.f});
        closed_used->Frame(frame++, false);
        reading.value = closed_used->Handed().light;
        reading.known = 0.1 * BrightFrame(static_cast<int>(numbers.depth), 0.5, 1000.0, 100.0);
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
    gpu::Pass wide_resolve = resolve_of({}, true);
    gpu::Pass wide_2 = update_of({}, REMIX.depth, true, true);
    gpu::Pass wide_3 = update_of({}, RTXPT.depth, true, true);
    Cache wide_closed(&gpu, &closed_scene, DARK, true);
    Cache wide_open(&gpu, &open_scene, DARK, true);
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
    for (const char cell : std::string("BBBBLKCH")) {
      Numbers numbers = REMIX;
      if (cell == 'C') {
        numbers.flags = SHARC_WHOLE_LIGHT;
        numbers.too_bright = 0.f;
      }
      const Reading reading = read_cell(cell, &wide_2, numbers);
      Report(Within(cell, reading), "RTX Remix's numbers, " + Text(cell, reading));
    }
    for (const char cell : std::string("AFBLH")) {
      const Reading reading = read_cell(cell, &wide_3, RTXPT);
      Report(Within(cell, reading), "RTXPT's numbers, " + Text(cell, reading));
    }
    std::printf("[%.1f s]\n", seconds());

    {
      // Leaves Share Cells with every wall a leaf: the same light, in fewer voxels (the cells the ball's octants part).
      gpu::Pass leafy_2 = update_of({}, REMIX.depth, true, true, {{"rt_path.hlsli", {}}, {"rt_sharc.hlsli", ALL_LEAVES}});
      Numbers together = REMIX;
      together.flags |= SHARC_LEAVES_ONE_CELL;
      std::array<size_t, 2> used = {};
      for (const bool one : {false, true}) {
        const Reading reading = read_cell('B', &leafy_2, one ? together : REMIX);
        used[one ? 1 : 0] = open_used->Read().size();
        Report(Within('B', reading), std::format("all leaves, Leaves Share Cells {}: {}", one ? "On" : "Off", Text('B', reading)));
      }
      const Reading first = read_cell('F', &leafy_2, together);
      Report(Within('F', first), "all leaves in one cell: " + Text('F', first));
      Report(used[1] < used[0], std::format("they use {} voxels, by their triangles {}", used[1], used[0]));
    }

    const std::string hit = "MakeSharcHit(position, normal, records[record_index].z >> 16, whole ? 0.f : handed, SharcDemodulation(colour))";
    const std::string update_hit = "SharcUpdateHit(sharc, state, hit, whole ? handed : 0.f,";
    const std::string store = "    if (writes) {\n      const float3 handed";
    const std::string through = "      SharcSetThroughput(state, colour);\n";
    const std::string onward = "    throughput *= colour;\n";
    const std::string last = "    if (vertex > SHARC_BOUNCES) {\n";
    const auto with = [](Numbers numbers, const std::function<void(Numbers*)>& change) {
      change(&numbers);
      return numbers;
    };
    const std::vector<Fault> faults = {
        {"own light stored in the voxel too", {{update_hit, "SharcUpdateHit(sharc, state, hit, handed,"}}, 'B', 2.53},
        {"own light lost", {{hit, "MakeSharcHit(position, normal, 0u, 0.f, 1.f)"}}, 'B', 0.46},
        {"throughput not set back at each hit", {{through, "      SharcSetThroughput(state, throughput * colour);\n"}}, 'B', 0.76},
        {"the reader's answer inside the update",
         {{store, R"(    float3 read;
    if (vertex != 0u && SharcGetCachedRadiance(sharc, MakeSharcHit(position, normal, 0u, 0.f, 1.f), read, false)) {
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
        {"one hit too few", {{"SHARC_BOUNCES = (sharc_grid >> 26u) & 7u;", "SHARC_BOUNCES = 3u;"}}, 'F', 0.715 / 0.773},
        {"one hit too many", {{"SHARC_BOUNCES = (sharc_grid >> 26u) & 7u;", "SHARC_BOUNCES = 5u;"}}, 'F', 0.809 / 0.773},
        {"the limit at 10 means", {}, 'L', 12.1 / 117.1, with(REMIX, [](Numbers* numbers) { numbers->too_bright = 10.f; })},
        {"the limit without the path's weight", {{"SharcLuma(light * state.sampleWeights[0])", "SharcLuma(light)"}}, 'L', 58.8 / 117.1},
        {"no limit", {}, 'L', 584.0 / 117.1, with(REMIX, [](Numbers* numbers) { numbers->too_bright = 0.f; })},
        {"the player's range on its rays", {{"ray.TMax = SHARC_RAY_LENGTH;", "ray.TMax = (vertex == 0u) ? SHARC_RAY_LENGTH : bounce_range;"}}, 'A', 0.0},
        {"RTXPT's last ray missing", {}, 'F', 0.822 / 0.868, with(RTXPT, [](Numbers* numbers) { numbers->flags &= ~uint32_t{SHARC_LAST_RAY}; })},
        {"RTXPT's numbers at depth 2", {}, 'F', 0.812 / 0.868, with(RTXPT, [](Numbers* numbers) { numbers->depth = 2; })},
        {"the haze's own light left out", {{"const float3 haze = SharcInput(fog.light) * ((direction.y > 0.f) ? water_left : 1.f);", "const float3 haze = 0.f;"}}, 'H', 0.25},
        {"the haze's dimming left out", {{"SharcSetThroughput(state, fog.left);", "SharcSetThroughput(state, 1.f);"}}, 'H', 1.875},
        {"the haze's own light dimmed by its own part", {{"const float3 haze = SharcInput(fog.light) * ((direction.y > 0.f) ? water_left : 1.f);", "const float3 haze = SharcInput(fog.light) * fog.left;"}}, 'H', 0.625},
        {"RTXPT's last hit lit and handed back", {{last, last + "      SharcUpdateMiss(sharc, state, 1.f);\n"}}, 'F', 0.921 / 0.868, RTXPT},
    };
    for (const Fault& fault : faults) {
      gpu::Pass update = update_of(fault.changes, fault.numbers.depth, true, true);
      Reading reading = read_cell(fault.cell, &update, fault.numbers);
      const bool as_rtxpt = fault.numbers.frames == RTXPT.frames;
      if (fault.cell == 'F') reading.known = FirstFrame(as_rtxpt ? 3 : 2, 4, as_rtxpt, 0.5, s, 2.0);
      Report(!Within(fault.cell, reading), std::format("fault \"{}\" caught, {}; worked out before {:+.1f} %", fault.name, Text(fault.cell, reading), 100 * (fault.known - 1.0)));
    }
    gpu::Pass old_resolve = resolve_of({}, true, {{"rt_path.hlsli", {}}, {"rt_sharc.hlsli", {{"parameters.radianceScale = sharc_radiance_scale;", "parameters.radianceScale = 1000.f;"}}}});
    resolve_used = &old_resolve;
    const Reading apart = read_cell('A', &wide_2, REMIX);
    resolve_used = &wide_resolve;
    Report(!Within('A', apart), "fault \"the resolve at the fixed point 1,000, the update at 10,000\" caught, " + Text('A', apart));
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
    // A sample is cut to a whole number of counts [NV: SHARC include\SharcCommon.h:494]: 0.004061 is 203 of 203.05 at the helper's 50,000,
    // 40 of 40.6 at 10,000, 4 of 4.06 at NVIDIA's start value.
    gpu::Pass dim = gpu.Compile(own + "\\dim.hlsl", "main", {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", sharc, "-D", "SHARC", "-D", "SHARC_UPDATE=1", "-D", "SHARC_PROPAGATION_DEPTH=2"});
    closed_cache.Start(&dim, &resolve, room_a, REMIX);
    for (const float scale : {HELPER_RADIANCE_SCALE, 10000.f}) {
      for (gpu::Pass* pass : {&dim, &resolve}) gpu.Set(pass, "Paths", "sharc_radiance_scale", scale);
      closed_cache.Clear();
      gpu.Dispatch(&dim, 25, 1, 1);
      closed_cache.Frame(frame++, true, false);
      const Voxels voxels = closed_cache.Read();
      const double off = (Mean(voxels) / 0.004061) - 1.0;
      const bool whole = voxels.size() == 1 && Samples(voxels) == 100.0;
      const bool shipped_scale = scale == HELPER_RADIANCE_SCALE;
      Report(whole && (std::abs(off) <= 0.001) == shipped_scale,
             std::format("{}{} voxel, {:.0f} samples of 0.004061 at the fixed point {:.0f}: {:+.3f} %", shipped_scale ? "" : "fault \"too few counts for a night\" caught: ", voxels.size(), Samples(voxels), scale, 100 * off));
    }
    std::printf("[%.1f s]\n", seconds());
  }

  if (parts.find('2') != std::string::npos) {
    gpu::Pass own_light = update_of({}, REMIX.depth, false);
    gpu::Pass remix = gpu.Compile(own + "\\remix_order.hlsl", "main", {"-T", "cs_6_6", "-I", sharc});
    const Scene box_scene = BuildScene(&gpu, MakeBox());
    Cache box_cache(&gpu, &box_scene, ONE_TORCH);
    const Scene outside_scene = BuildScene(&gpu, MakeBox(true), OUTSIDE.cloth);
    Cache outside_cache(&gpu, &outside_scene, OUTSIDE);
    // The shipped update with its own light and a fault, by the file it is in.
    const auto lit_fault = [&](const char* name, const std::string& in, const std::string& from, const std::string& to) {
      const bool own_file = in == "rt_sharc_update.hlsli";
      return std::pair<const char*, gpu::Pass>{name, update_of(own_file ? Changes{{from, to}} : Changes{}, REMIX.depth, false, false, own_file ? Files{} : Files{{in, {{from, to}}}})};
    };
    std::vector<std::pair<const char*, gpu::Pass>> torch_faults;
    torch_faults.push_back(lit_fault("the torch a point, not a sphere", "rt_path.hlsli", "= LightPoint(surface, place, light_size, random, ", "= LightPoint(surface, place, 0.f, random, "));
    std::vector<std::pair<const char*, gpu::Pass>> outside_faults;
    outside_faults.push_back(lit_fault("the sun left out", "rt_path.hlsli", "float3 emitted = HitSunLight(surface, behind, normal, albedo, transmittance, -1.f, light_seed);", "float3 emitted = 0.f;"));
    outside_faults.push_back(lit_fault("the first torch only", "rt_path.hlsli", "index < min(light_count, 32u)", "index < min(light_count, 1u)"));
    outside_faults.push_back(lit_fault("a torch's odds not put back", "rt_path.hlsli", "weight = total / max(pick.weight, 1e-30f);", "weight = 1.f;"));
    const std::string update_file = "rt_sharc_update.hlsli";
    outside_faults.push_back(lit_fault("cloth passes no sun and no path", update_file, "const float transmittance = SurfaceTransmittance(COMMITTED_FLAGS(query));", "const float transmittance = 0.f;"));
    outside_faults.push_back(lit_fault("no path goes through cloth", update_file, "const bool through = transmittance > 0.f &&", "const bool through = false &&"));
    outside_faults.push_back(lit_fault("the sky left out", update_file, "SharcInput(SkyLight(direction, shade, 0.f) * SkyCalibration(leaving_normal))", "0.f"));
    outside_faults.push_back(lit_fault("the hit's colour a tenth too bright", update_file, "const float3 colour = HitColour(position, normal);", "const float3 colour = 1.1f * HitColour(position, normal);"));
    struct Case {
      const char* name;
      Cache* cache;
      gpu::Pass* update;
      Room room;
      std::vector<int> at;
      double least_samples;
      double mean_bar;
      int seeds;
      std::vector<std::pair<const char*, gpu::Pass>>* faults = nullptr;
    };
    const std::vector<Case> cases = {
        {"the ball with a spot of 1/64 and a hole", &open_cache, &shipped, room_b, {300}, 1000.0, 0.005, 8},
        {"the box with a torch and a slab", &box_cache, &own_light, {.base = 0.f}, {300}, 1000.0, 0.005, 8, &torch_faults},
        {"the box with three torches, sun, sky and cloth", &outside_cache, &own_light, {.base = 0.f}, {300}, 1000.0, 0.005, 8, &outside_faults},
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
      // [the shipped loop, the second, the second with other numbers, the faults][time][voxel]. Each from the same place of the
      // jitter's 128.
      std::vector<std::vector<std::map<uint64_t, Sum>>> sums(3 + ((each.faults != nullptr) ? each.faults->size() : 0));
      std::vector<std::vector<double>> means(sums.size());
      for (size_t loop = 0; loop < sums.size(); ++loop) {
        frame = static_cast<uint32_t>(128 * 1000 * (loop + 1));
        sums[loop].resize(each.at.size());
        means[loop].resize(each.at.size());
        each.cache->Start((loop == 0) ? each.update : ((loop < 3) ? &remix : &(*each.faults)[loop - 3].second), &resolve, each.room, REMIX);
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
        for (size_t loop = 0; loop < sums.size(); ++loop) {
          if (loop == 1) continue;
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
          const bool equal_loops = judged > 100 && share >= 0.98 && std::abs(off) <= each.mean_bar;
          if (loop == 0) {
            Report(equal_loops, text);
          } else if (loop == 2) {
            std::printf("     (the second loop with other numbers: %s)\n", text.c_str());
          } else {
            Report(!equal_loops, std::format("fault \"{}\" caught: {}", (*each.faults)[loop - 3].first, text));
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
    // The shares of the points whose two keys are equal and whose reader's key is by the triangle's own normal.
    const auto shares = [&](const std::vector<std::string>& build, uint32_t record_flags, uint32_t sharc_flags) {
      const std::array<uint32_t, 4> flagged = {0u, 0u, record_flags << 16, 0u};
      gpu.Write(records.Get(), flagged.data(), sizeof(flagged));
      std::vector<std::string> flags = {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", sharc, "-D", "SHARC", "-D", "SHARC_UPDATE=1", "-D", "SHARC_PROPAGATION_DEPTH=2"};
      flags.insert(flags.end(), build.begin(), build.end());
      gpu::Pass keys = gpu.Compile(own + "\\keys.hlsl", "main", flags);
      const ComPtr<ID3D12Resource> counts = gpu.Buffer(12);
      const std::array<uint32_t, 3> none = {};
      gpu.Write(counts.Get(), none.data(), sizeof(none));
      gpu.Finish();
      gpu.Bind(&keys, {{"position_pool", {.resource = pool.Get(), .elements = count * 9}},
                       {"records", {.resource = records.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT}},
                       {"sun", {.resource = sun_texture.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                       {"key_counts", {.resource = counts.Get(), .elements = 3, .stride = 4}}});
      gpu.Set(&keys, "Settings", "width", count);
      gpu.Set(&keys, "Paths", "sharc_flags", sharc_flags);
      gpu.Set(&keys, "Paths", "sharc_scene_scale", 50.f);
      gpu.Dispatch(&keys, (count + 63) / 64, 1, 1);
      gpu.Finish();
      const std::vector<uint32_t> read = gpu.Read<uint32_t>(counts.Get(), 3);
      const double all = std::max(read[0], 1u);
      return std::tuple{read[1] / all, read[2] / all, read[0]};
    };
    for (const bool wrong : {false, true}) {
      const auto [equal, plain, points] = shares(wrong ? std::vector<std::string>{"-D", "WRONG_NORMAL"} : std::vector<std::string>{}, 0u, 0u);
      const std::string text = std::format("the update's key equals the reader's at {:.3f} % of {} points ({})", 100 * equal, points, (triangles_file == "-") ? "made up" : "a battle's triangles");
      if (wrong) {
        Report(equal < 0.999, "fault \"a G-buffer's normal in one of them\" caught: " + text);
      } else {
        Report(equal >= 0.999 && points > 5000, text);
      }
    }
    // rt_scene.hlsli's RECORD_*: a leaf is MASKED without GRASS, as for the light it lets through (SurfaceTransmittance).
    constexpr uint32_t MASKED = 1;
    constexpr uint32_t THIN = 2;
    constexpr uint32_t GRASS = 8;
    for (const auto& [name, words] : {std::pair{"a wall", 0u}, {"a leaf", MASKED}, {"a unit's cut-out", MASKED | GRASS}, {"cloth", THIN}}) {
      for (const uint32_t bit : {0u, SHARC_LEAVES_ONE_CELL}) {
        const bool one = words == MASKED && bit != 0;
        const auto [equal, plain, points] = shares({"-D", "OTHER_SIDE"}, words, bit);
        Report(points > 5000 && (one ? (equal >= 0.999 && plain < 0.5) : (equal < 0.001 && plain == 1.0)),
               std::format("Leaves Share Cells {}: {} from both sides has one key at {:.3f} % of the points, the reader's by its triangle at {:.3f} %", (bit != 0) ? "On" : "Off", name,
                           100 * equal, 100 * plain));
      }
    }
    const auto [lost, lost_plain, lost_points] = shares({"-D", "OTHER_SIDE", "-D", "FLAGS_LOST"}, MASKED, SHARC_LEAVES_ONE_CELL);
    Report(lost < 0.999, std::format("fault \"the update hands over no record flags\" caught: a leaf's two keys equal at {:.3f} %", 100 * lost));
  }

  if (parts.find('5') != std::string::npos) {
    // The shipped reader, with `changes`; `cone_changes`: in the file of its cones, `key_changes`: of the voxels' keys.
    const auto reader_of = [&](const Changes& changes, bool wide, bool reflection = false, const Changes& cone_changes = {}, const Changes& key_changes = {}) {
      const std::string folder = copy_of({{"rt_sharc_path.hlsli", changes}, {"rt_path.hlsli", cone_changes}, {"rt_sharc.hlsli", key_changes}});
      CopyFileA((own + "\\reader.hlsl").c_str(), (folder + "\\reader.hlsl").c_str(), FALSE);
      std::vector<std::string> arguments = {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", wide ? sharc_wide : sharc, "-I", own, "-D", "SHARC", "-D", "SHARC_QUERY=1"};
      if (reflection) arguments.insert(arguments.end(), {"-D", "REFLECT"});
      return gpu.Compile(folder + "\\reader.hlsl", "main", arguments);
    };
    const Scene far_scene = BuildScene(&gpu, [&] {
      std::vector<Triangle> triangles = closed.triangles;
      for (Triangle& triangle : triangles) {
        for (Vector& corner : triangle) corner = {corner[0] * 12.f, corner[1] * 12.f, corner[2] * 12.f};
      }
      return triangles;
    }());
    Cache far_cache(&gpu, &far_scene, DARK);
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
    const auto known_light = [&](uint32_t bounces, bool ambient, double answered = G) {
      double light = 0.0;
      double alive = 1.0;
      for (uint32_t vertex = 0; vertex <= bounces + 1; ++vertex) {
        const double met = (vertex <= bounces) ? 1.0 + answered : 2.0 * answered;
        light += alive * (((vertex == 0 && !ambient) ? 0.0 : s * 2.0) + ((1.0 - s) * met));
        alive *= (1.0 - s) * (1.0 - answered) * 0.5;
      }
      return light;
    };
    const std::string own_call = "UnseenLight(LeavingOrigin(position, normal, surface_point.error_scale), LeavingOrigin(position, -normal, surface_point.error_scale), SHADING_NORMAL(normal), colour,\n                              transmittance, uint4(seed, frame, DIM_PATH_LIGHTS + path * 32u + vertex * 2u))";
    const std::string cache_call = "CacheRead(position, normal, records[record_index].z >> 16, ray_length, cone, SharcDemodulation(colour), light_there)";
    const std::string lookup = "  return SharcGetCachedRadiance(Sharc(), MakeSharcHit(position, normal, record_flags, 0.f, demodulation), light_there, false);\n";
    const std::string take = "    if (known) radiance += throughput * light_there;\n";
    const std::string sky_call = "if (EscapedSky(throughput, vertex, origin, direction, range, first_t_min, sky_calibration, leaving_normal, KeptShade(), sky)) radiance += sky * WATER_LEFT(vertex == 0u, origin, direction, ray.TMax);";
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
    {
      // Bounces 0 (R-3238) is a number, not "not asked": no light made fresh at the second surface, the voxel's still counts there.
      gpu::Pass raised = reader_of(coin, false, false, {{"#define PATH_BOUNCES path_bounces", "#define PATH_BOUNCES max(path_bounces, 1u)"}});
      judge(&open_cache, &raised, {}, known_light(0, true), 0.005, "0 bounces taken as 1", "0 bounces, first colour 1");
    }
    {
      // Bounces 3 and 4 (R-1995) each add their own surface's light where no voxel answers.
      const Changes unanswered = {{own_call, "1.f"}, {cache_call, "false"}};
      gpu::Pass whole_paths = reader_of(unanswered, false);
      gpu::Pass capped = reader_of(unanswered, false, false, {{"#define PATH_BOUNCES path_bounces", "#define PATH_BOUNCES min(path_bounces, 2u)"}});
      for (uint32_t bounces = 2; bounces < 5; ++bounces) {
        judge(&open_cache, &whole_paths, {.bounces = bounces}, known_light(bounces, true, 0.0), 0.005, "", std::format("{} bounces, no voxel answers", bounces));
        if (bounces == 3) judge(&open_cache, &capped, {.bounces = bounces}, known_light(bounces, true, 0.0), 0.005, "bounces capped at 2", std::format("{} bounces, no voxel answers", bounces));
      }
    }
    const auto coin_fault = [&](const std::string& name, const Changes& changes, const Read& read) {
      gpu::Pass reader = reader_of(also(coin, changes), false);
      judge(&open_cache, &reader, read, known_light(read.bounces, read.ambient), 0.005, name, std::format("{} bounces, first colour {}", read.bounces, read.first_colour));
    };
    coin_fault("the extra hit not lit", {{"if (vertex > PATH_BOUNCES && !known) {", "if (vertex > PATH_BOUNCES) {"}}, {});
    coin_fault("a cached hit not lit fresh", {{whole, "    if (known) break;\n"}}, {.bounces = 0});
    const std::string boost = "(roulette_ended ? 1.f : roulette_boost)";
    coin_fault("the boost on the cached light", {{take, "    if (known) radiance += throughput * " + boost + " * light_there;\n"}}, {.first_colour = 0.1f});
    coin_fault("the boost on the sky", {{"radiance += sky * WATER_LEFT(", "radiance += sky * " + boost + " * WATER_LEFT("}}, {.first_colour = 0.1f});
    coin_fault("the first ray's sky counted beside the game's", {{sky_call, "radiance += throughput * KeptShade();"}}, {.ambient = false});
    {
      const Changes dark = {{own_call, "0.f"}, {cache_call, "false"}};
      gpu::Pass far_reader = reader_of(dark, false);
      judge(&far_cache, &far_reader, {.bounces = 1, .frames = 4}, 0.0, 0.0, "", "a closed ball of 60 m, no light in it, a sky of 2 around it");
      gpu::Pass short_rays = reader_of(also(dark, {{later_rays, "ray.TMax = (vertex == 0u) ? range : bounce_range;"}}), false);
      judge(&far_cache, &short_rays, {.bounces = 1, .frames = 4}, 0.0, 0.0, "the later rays end at 50 m", "that ball");
    }

    // The update's own cache read by the shipped gate and lookup: own light 1, walls of 0.5: 1 + the voxels' later light arrives.
    gpu::Pass wide_resolve = resolve_of({}, true);
    gpu::Pass wide_update = update_of({}, REMIX.depth, true, true);
    Cache wide_closed(&gpu, &closed_scene, DARK, true);
    wide_closed.Start(&wide_update, &wide_resolve, room_a, REMIX);
    settle(&wide_closed, REMIX.settle);
    const double later = Mean(wide_closed.Read());
    const Changes lit = {{own_call, "1.f"}};
    for (const bool reflection : {false, true}) {
      gpu::Pass real_reader = reader_of(lit, true, reflection);
      for (const float cone : {0.f, 3.5f}) {
        judge(&wide_closed, &real_reader, {.bounces = 2, .sky = 0.f, .cone = cone, .frames = 8}, 1.0 + later, 0.005, "",
              std::format("{}the update's own voxels ({:.4f}), gate {}", reflection ? "the reflections' build, " : "", later, (cone > 0.f) ? "RTXPT's" : "Remix's"));
      }
    }
    for (const auto& [name, before, after] : {std::tuple{"the reflections read no voxel", "  light_there = 0.f;\n  const float voxel", "  light_there = 0.f;\n#if defined(REFLECT)\n  return false;\n#endif\n  const float voxel"},
                                              std::tuple{"a reflected hit's own light twice", "    radiance += throughput\n                * 1.f;", "    radiance += throughput * (bounce ? 1.f : 2.f);"}}) {
      gpu::Pass reader = reader_of(also(lit, {{before, after}}), true, true);
      judge(&wide_closed, &reader, {.bounces = 2, .sky = 0.f, .frames = 8}, 1.0 + later, 0.005, name, "those voxels");
    }
    const auto real_fault = [&](const std::string& name, const std::string& changed) {
      gpu::Pass reader = reader_of(also(lit, {{lookup, changed}}), true);
      judge(&wide_closed, &reader, {.bounces = 2, .sky = 0.f, .frames = 8}, 1.0 + later, 0.005, name, "those voxels");
    };
    real_fault("a glow of 1 in the reader's hit", "  return SharcGetCachedRadiance(Sharc(), MakeSharcHit(position, normal, record_flags, 1.f, demodulation), light_there, false);\n");
    real_fault("the reader's normal the other way", "  return SharcGetCachedRadiance(Sharc(), MakeSharcHit(position, -normal, record_flags, 0.f, demodulation), light_there, false);\n");
    {
      // Leaves Share Cells, every wall a leaf: the update's one entry is the one the reader asks.
      const Files leafy = {{"rt_path.hlsli", {}}, {"rt_sharc.hlsli", ALL_LEAVES}};
      gpu::Pass leafy_update = update_of({}, REMIX.depth, true, true, leafy);
      Numbers together = REMIX;
      together.flags |= SHARC_LEAVES_ONE_CELL;
      wide_closed.Start(&leafy_update, &wide_resolve, room_a, together);
      settle(&wide_closed, REMIX.settle);
      const double shared = Mean(wide_closed.Read());
      for (const bool lost : {false, true}) {
        // Read at the bounces' last surface alone: what no voxel answers there brings nothing.
        gpu::Pass reader = reader_of(lit, true, false, {}, lost ? Changes{} : ALL_LEAVES);
        judge(&wide_closed, &reader, {.bounces = 0, .sky = 0.f, .numbers = together, .frames = 8}, 1.0 + shared, 0.005, lost ? "the reader takes no wall for a leaf" : "",
              std::format("the walls' one entry a cell ({:.4f})", shared));
      }
    }
    // Two colours in every voxel, their factor out of it and put back: 1 / (1 - 0.45) arrives.
    Numbers demodulated = REMIX;
    demodulated.flags |= SHARC_DEMODULATED;
    demodulated.too_bright = 0.f;
    const Room two = {.colour = 0.8f, .colour_2 = 0.1f};
    wide_closed.Start(&wide_update, &wide_resolve, two, demodulated);
    settle(&wide_closed, REMIX.settle);
    const Changes coloured = also(lit, {{"// The light a voxel at a path's hit knows", "#include \"room.hlsli\"\n// The light a voxel at a path's hit knows"}, {"HitColour(position, normal)", "RoomColour(position)"}});
    for (const bool without : {false, true}) {
      gpu::Pass reader = reader_of(without ? also(coloured, {{"SharcDemodulation(colour), light_there)", "1.f, light_there)"}}) : coloured, true);
      judge(&wide_closed, &reader, {.bounces = 2, .sky = 0.f, .numbers = demodulated, .frames = 8, .room = two}, 1.0 / 0.55, 0.02, without ? "the reader's colour factor left out" : "", "two colours in each voxel");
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
    const Changes unscattered = {{"  return ScatteredCone(cone, density, roughness, lobe_share);\n", "  return cone;\n"}};
    for (const bool late : {false, true}) {
      gpu::Pass reader = reader_of(answers, false, false, late ? unscattered : Changes{});
      for (const bool by_cone : {true, false}) {
        for (const bool lobes : {false, true}) {
          if (late && (by_cone || lobes)) continue;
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
        const SharcGrid grid = SharcGridOf(each, {WIDTH, HEIGHT}, {(WIDTH + 3) / 4, (HEIGHT + 3) / 4});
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
    // The grid at a number of records a frame, in a made-up picture whose paths add `a_path` records each (from frame 200 on `later`). Bars
    // from RTX Remix's rule by hand (12-25, before the first run): it settles where 0.98 x the count is the number asked and both sides'
    // rounding up changes nothing more: at 3 a path 1.0254 at 65,536, 1.0327 at 32,768; at most 1.0381 (fewer a path, 5:4 pictures too).
    {
      constexpr uint32_t AGE = 3;  // rt_d3d12.hpp SLOTS
      constexpr uint32_t FRAMES = 400;
      using Blocks = std::array<uint32_t, 2>;
      struct Play {
        std::vector<Blocks> blocks;
        std::vector<uint32_t> records;
      };
      const auto play = [&](const Blocks& size, uint32_t target, double a_path, double later, const std::function<uint32_t(uint32_t, const Play&)>& told) {
        SharcTarget held;
        Play result;
        for (uint32_t each = 0; each < FRAMES; ++each) {
          result.blocks.push_back(held.Blocks(each, size, target, told(each, result), AGE));
          result.records.push_back(static_cast<uint32_t>(result.blocks.back()[0] * result.blocks.back()[1] * (each < 200 ? a_path : later)));
        }
        return result;
      };
      const auto late = [&](uint32_t each, const Play& so_far) { return (each >= AGE) ? so_far.records[each - AGE] : 0u; };
      const auto settled = [&](const Play& result, uint32_t from, uint32_t target) {
        const double share = static_cast<double>(result.records[from + 199]) / target;
        const bool still = std::all_of(result.blocks.begin() + from + 150, result.blocks.begin() + from + 200, [&](const Blocks& blocks) { return blocks == result.blocks[from + 199]; });
        return std::pair{still && share >= 1.0 && share <= 1.04, share};
      };
      for (const auto& [target, start, at_640] : {std::tuple{65536u, Blocks{279, 157}, Blocks{160, 90}}, {32768u, Blocks{198, 111}, Blocks{160, 90}}}) {
        const Play full = play({3840, 2160}, target, 3.0, 1.6, late);
        const auto [first, first_share] = settled(full, 0, target);
        const auto [second, second_share] = settled(full, 200, target);
        const bool inside = std::ranges::all_of(full.blocks, [&](const Blocks& blocks) { return blocks[0] <= start[0] && blocks[1] <= start[1]; });
        Report(first && second && inside && full.blocks[0] == start && play({160, 90}, target, 3.0, 3.0, [](uint32_t, const Play&) { return 0u; }).blocks[0] == at_640,
               std::format("{} records a frame from {} x {} paths on: {:.4f} of them at 3 a path, {:.4f} at 1.6", target, full.blocks[0][0], full.blocks[0][1], first_share, second_share));
        const Play sky = play({3840, 2160}, target, 1.2, 1.2, late);
        Report(std::ranges::all_of(sky.blocks, [&](const Blocks& blocks) { return blocks == start; }) && sky.records.back() < target,
               std::format("a view into the sky: never past the first grid ({:.4f} of {})", static_cast<double>(sky.records.back()) / target, target));
        if (target == 65536u) {
          const Play paths = play({3840, 2160}, target, 3.0, 3.0, [&](uint32_t each, const Play& so_far) { return late(each, so_far) / 3; });
          Report(!settled(paths, 0, target).first, std::format("fault \"paths counted for records\" caught: {:.4f} of {}", settled(paths, 0, target).second, target));
        }
        // Two plays whose counts arrive after 1 to 3 frames, each in its own way: the same grids only by the fixed count.
        const auto newest = [&](uint32_t turn) {
          return [&, turn](uint32_t each, const Play& so_far) {
            const uint32_t age = 1 + (((each * 7) + (turn * 5)) % 3);
            return (each >= age) ? so_far.records[each - age] : 0u;
          };
        };
        Report(play({3840, 2160}, target, 3.0, 1.6, late).blocks == full.blocks && play({3840, 2160}, target, 3.0, 1.6, newest(0)).blocks != play({3840, 2160}, target, 3.0, 1.6, newest(1)).blocks,
               std::format("two plays at {}: the same grids; fault \"the newest count that arrived\" caught", target));
        // What starts it again: another size, another number, a frame left out, a frame without a count, an emptied cache.
        for (const char what : {'n', 's', 't', 'f', 'c', 'e'}) {
          SharcTarget held;
          for (uint32_t each = 0; each < 200; ++each) held.Blocks(each, {3840, 2160}, target, late(each, full), AGE);
          if (what == 'e') held.Restart();
          const Blocks next = held.Blocks((what == 'f') ? 201 : 200, (what == 's') ? Blocks{3840, 2158} : Blocks{3840, 2160}, (what == 't') ? target / 2 : target,
                                          (what == 'c') ? 0u : late(200, full), AGE);
          const Blocks fresh = SharcTarget{}.Blocks(0, (what == 's') ? Blocks{3840, 2158} : Blocks{3840, 2160}, (what == 't') ? target / 2 : target, 0, AGE);
          Report((next == fresh) == (what != 'n'), std::format("{} at {}: {} x {}", what == 'n' ? "a frame like the last goes on" : std::format("'{}' starts again", what), target, next[0], next[1]));
        }
      }
    }
    // The shader's count in the closed ball, where every path has all its hits: 5 a path, its start too, and the voxels hold as many samples.
    {
      constexpr std::array<uint32_t, 2> PATHS = {279, 157};
      gpu::Pass paths_alone = update_of({{"      if ((sharc_grid >> 31u) != 0u) {\n", "      if ((sharc_grid >> 31u) != 0u && vertex == 0u) {\n"}}, REMIX.depth, true);
      for (const bool fault : {false, true}) {
        closed_cache.Start(fault ? &paths_alone : &shipped, &resolve, room_a, REMIX);
        closed_cache.Hold(PATHS);
        closed_cache.Clear();
        closed_cache.Frame(frame++, false);
        const double counted = closed_cache.Counted();
        const double samples = closed_cache.Handed().samples;
        const double known = 5.0 * PATHS[0] * PATHS[1];
        const bool right = counted >= samples && counted <= samples * 1.001 && std::abs((counted / known) - 1.0) <= 0.001;
        const std::string text = std::format("{:.0f} records counted, {:.0f} samples in the voxels, known {:.0f}", counted, samples, known);
        Report(right != fault, fault ? "fault \"the shader counts paths\" caught: " + text : text);
      }
      closed_cache.Hold({});
      closed_cache.Start(&shipped, &resolve, room_a, REMIX);
      closed_cache.Clear();
      closed_cache.Frame(frame++, false);
      Report(closed_cache.Counted() == 0, "a path a 4 x 4 block: nothing counted");
    }
    // The light the voxels settle at with a number of records a frame, in the closed ball: the known one at both depths. 2 hits would be
    // enough at depth 2 alone (worked out before the first run: at depth 3 -41 %, half of the paths end there without an answer).
    {
      Numbers deep = REMIX;
      deep.depth = 3;
      gpu::Pass wide_resolve = resolve_of({}, true);
      gpu::Pass wide_2 = update_of({}, REMIX.depth, true, true);
      gpu::Pass wide_3 = update_of({}, deep.depth, true, true);
      Cache wide_closed(&gpu, &closed_scene, DARK, true);
      closed_used = &wide_closed;
      resolve_used = &wide_resolve;
      for (const auto& [numbers, hits] : {std::pair{REMIX, 4u}, {REMIX, 2u}, {deep, 4u}, {deep, 2u}}) {
        const bool fault = numbers.depth > hits;
        wide_closed.Hold(std::array{279u, 157u}, hits);
        const Reading reading = read_cell('A', (numbers.depth == 3) ? &wide_3 : &wide_2, numbers);
        Report(Within('A', reading) != fault, std::format("{}depth {}, {} hits at a number of records: {}", fault ? "fault caught, " : "", numbers.depth, hits, Text('A', reading)));
      }
      closed_used = &closed_cache;
      resolve_used = &resolve;
    }
    // The host's text: what it must say, and a fault each of which must be seen.
    struct Rule {
      const char* name;
      std::string must;
      std::string fault;
    };
    const std::string host = text_of(helper + "\\rt_d3d12.hpp") + text_of(helper + "\\rt_path.hlsli") + text_of(helper + "\\..\\rt_core.hpp") + text_of(helper + "\\..\\rt_scene.hpp")
                             + text_of(helper + "\\..\\anti_aliasing.hpp") + text_of(helper + "\\build.ps1")
                             + text_of(helper + "\\rt_gi_temporal.hlsl");
    const std::vector<Rule> rules = {
        {"100 frames kept", "uint32_t sharc_frames = 100;", "uint32_t sharc_frames = 10;"},
        {"a voxel goes after 64 frames", "uint32_t sharc_stale_frames = 64;", "uint32_t sharc_stale_frames = 32;"},
        {"a path a 4 x 4 block", "uint32_t sharc_downscale = 4;", "uint32_t sharc_downscale = 5;"},
        {"RTX Remix's forms", "uint32_t sharc_flags = 0;", "uint32_t sharc_flags = 1;"},
        {"the SHaRC guide's form whole, a path a 5 x 5 block",
         "            constants.sharc_frames = 32;\n            sharc_downscale = 5;\n            constants.sharc_flags = SHARC_RANDOM_PIXEL | SHARC_WHOLE_LIGHT;\n"
         "            constants.sharc_too_bright = 0.f;\n            break;\n",
         "            constants.sharc_frames = 32;\n            constants.sharc_flags = SHARC_RANDOM_PIXEL | SHARC_WHOLE_LIGHT;\n"
         "            constants.sharc_too_bright = 0.f;\n            break;\n"},
        {"RTXPT's form whole, its last ray too",
         "            constants.sharc_frames = 10;\n            constants.sharc_flags = SHARC_RANDOM_PIXEL | SHARC_LAST_RAY | SHARC_WHOLE_LIGHT | SHARC_DEMODULATED;\n"
         "            constants.sharc_too_bright = 0.f;\n            constants.sharc_cone_voxels = 3.5f;\n            break;\n",
         "            constants.sharc_frames = 10;\n            constants.sharc_flags = SHARC_RANDOM_PIXEL | SHARC_WHOLE_LIGHT | SHARC_DEMODULATED;\n"
         "            constants.sharc_too_bright = 0.f;\n            constants.sharc_cone_voxels = 3.5f;\n            break;\n"},
        {"both before the tests' numbers",
         "          default:\n            break;\n        }\n        // Leaves Share Cells: a Light Bounce request's bit.\n",
         "        // Leaves Share Cells: a Light Bounce request's bit.\n"},
        {"the limit at 100 means", "float sharc_too_bright = 100.f;", "float sharc_too_bright = 0.f;"},
        {"RTX Remix's read gate", "float sharc_cone_voxels = 0.f;", "float sharc_cone_voxels = 3.5f;"},
        {"the fixed point 50,000", "float sharc_radiance_scale = 50000.f;", "float sharc_radiance_scale = 10000.f;"},
        {"the resolve gets the last update's camera", "constants.sharc_last_camera = sharc_camera_.value_or(camera);", "constants.sharc_last_camera = camera;"},
        {"which is set after the update alone", "          sharc_frame_ = frame;\n          sharc_camera_ = camera;\n        };\n", "          sharc_frame_ = frame;\n        };\n        sharc_camera_ = camera;\n"},
        {"every number, depth, torch row, the hits' materials and size empties the cache when it changes",
         "        if (const SharcFill fill = {.scene_scale = constants.sharc_scene_scale,\n"
         "                                    .frames = constants.sharc_frames,\n"
         "                                    .stale_frames = constants.sharc_stale_frames,\n"
         "                                    .flags = constants.sharc_flags,\n"
         "                                    .too_bright = constants.sharc_too_bright,\n"
         "                                    .radiance_scale = constants.sharc_radiance_scale,\n"
         "                                    .depth_3 = sharc_depth_3,\n"
         "                                    .torch_light = (requested & dlaa_bridge::RT_PATH_TORCH_LIGHT) != 0,\n"
         "                                    .sky_form = ((SkyFault() == 5) ? 0u : sky_form_),\n"
         "                                    .hit_materials = HitsReadMaterials(),\n"
         "                                    .size = {width, height}};\n"
         "            sharc && !reflections && sharc_frame_ != frame && fill != sharc_fill_) {\n",
         "        if (const SharcFill fill = {.scene_scale = constants.sharc_scene_scale};\n            sharc && !reflections && sharc_frame_ != frame && fill != sharc_fill_) {\n"},
        {"all of them compared", "bool operator==(const SharcFill&) const = default;", "bool operator==(const SharcFill& other) const { return scene_scale == other.scene_scale; }"},
        {"a changed grid or number of records empties nothing", "    uint32_t stale_frames = 0;\n    uint32_t flags = 0;  // rt_sharc_bits.h\n",
         "    uint32_t stale_frames = 0;\n    uint32_t downscale = 0;\n    uint32_t flags = 0;  // rt_sharc_bits.h\n"},
        {"4 hits after the first at a number of records too, counted there", "SharcGridWord(sharc_blocks, 4u, sharc_target != 0);", "SharcGridWord(sharc_blocks, (sharc_target != 0) ? 2u : 4u, sharc_target != 0);"},
        {"always the count of the same number of frames ago", "          const uint32_t counted = frame - static_cast<uint32_t>(SLOTS);\n", "          const uint32_t counted = sharc_newest_;\n"},
        {"of that frame", "(sharc_records_frames_[place] == counted && !timed_out_) ? sharc_records_data_[place] : 0u;", "sharc_records_data_[place];"},
        {"an emptied cache starts the grid again", "    sharc_frame_ = UINT32_MAX;\n    sharc_target_.Restart();\n  }\n", "    sharc_frame_ = UINT32_MAX;\n  }\n"},
        {"every play starts it again", "    sharc_fill_ = objects.sharc_fill;\n    sharc_target_.Restart();\n    sharc_records_frames_ = {};\n", "    sharc_fill_ = objects.sharc_fill;\n"},
        {"a camera cut empties it", "      if ((di_flags & dlaa_bridge::RT_DI_RESET) != 0) {\n        ClearSharc();\n", "      if ((di_flags & dlaa_bridge::RT_DI_RESET) != 0) {\n"},
        {"a new buffer starts empty", "sharc_buffers_[index].Get() != kept) {\n            ClearSharc();\n", "sharc_buffers_[index].Get() != kept) {\n"},
        {"the resolve waits for the update", "          list->ResourceBarrier(1, &uav_barrier);\n          list->SetPipelineState(sharc_resolve_pipeline_.Get());\n",
         "          list->SetPipelineState(sharc_resolve_pipeline_.Get());\n"},
        {"the readers wait for the resolve", "          list->Dispatch(SHARC_ENTRIES / SHARC_RESOLVE_THREADS, 1, 1);\n          list->ResourceBarrier(1, &uav_barrier);\n",
         "          list->Dispatch(SHARC_ENTRIES / SHARC_RESOLVE_THREADS, 1, 1);\n"},
        {"every request for the cache is noted", "        if (sharc) {\n          sharc_asked_frame_ = frame;\n        }\n", ""},
        {"the memory goes back after the last request, not after a clear", "        if (sharc_buffers_[0] && frame - sharc_asked_frame_ > 1u) {\n",
         "        if (!sharc && sharc_buffers_[0] && frame - sharc_frame_ > 1u) {\n"},
        {"it is read at the size it was filled with", "        if (sharc_fill_.scene_scale > 0.f && (reflections || sharc_frame_ == frame)) {\n          constants.sharc_scene_scale = sharc_fill_.scene_scale;\n",
         "        if (sharc_fill_.scene_scale > 0.f && (reflections || sharc_frame_ == frame)) {\n"},
        {"and with its leaves under their normal", "          constants.sharc_flags = (constants.sharc_flags & ~SHARC_LEAVES_ONE_CELL) | (sharc_fill_.flags & SHARC_LEAVES_ONE_CELL);\n", ""},
        {"Leaves Share Cells reaches the paths' request", "          constants.sharc_flags |= SHARC_LEAVES_ONE_CELL;\n", ""},
        {"by its row, off to start with", "  float sharc_leaves = 0.f;  // Leaves Share Cells\n", "  float sharc_leaves = 1.f;  // Leaves Share Cells\n"},
        {"a recording says how its leaves lie", "    return {.normal = ((fill.flags & SHARC_LEAVES_ONE_CELL) != 0) ? recording::SHARC_NORMAL_LEAVES_ONE : recording::SHARC_NORMAL_TRIANGLE,\n            .light",
         "    return {.light"},
        {"the paths alone fill it", "sharc_updates = sharc && !reflections && sharc_frame_ != frame && !sharc_held;\n", "sharc_updates = sharc && sharc_frame_ != frame && !sharc_held;\n"},
        {"the reflections read this frame's or the last one's", "          sharc = sharc && sharc_buffers_[0] && sharc_uncleared_ == 0 && (sharc_held || frame - sharc_frame_ <= 1u);\n", "          sharc = sharc && sharc_buffers_[0];\n"},
        {"their hits get the torches' own light", "const bool torch_light = (path_traced || reflections) && torches", "const bool torch_light = path_traced && torches"},
        {"in their SHaRC builds", "#if defined(REFLECT) && !defined(SHARC) && !defined(PATH_REGIR)\n#define TORCH_LIGHT_IN_PATHS false\n", "#if defined(REFLECT) && !defined(PATH_REGIR)\n#define TORCH_LIGHT_IN_PATHS false\n"},
        {"a diffuse ray's width and roughness", "path_start = ScreenCone(position.w, side_share * dot(leaving_normal, direction) / 3.14159265f, 1.f, side_share);\n", "path_start = ScreenCone(position.w, 1.f, 1.f);\n"},
        {"a reflected ray's", "      path_start = ScreenCone(position.w, mirror ? 1e30f : (GgxReflectionDensity(n_dot_v, saturate(dot(normal, normalize(view + direction))), alpha) / cap_share),\n"
                              "                              mirror ? 0.f : sqrt(alpha));\n",
         "      path_start = ScreenCone(position.w, 1.f, 1.f);\n"},
        {"the add-on tells every camera cut", "                  | (camera_cut::untold_cut.load(std::memory_order_relaxed) ? dlaa_bridge::RT_DI_RESET : 0u),\n",
         "                  | ((runtime.settings.sharc && camera_cut::untold_cut.load(std::memory_order_relaxed)) ? dlaa_bridge::RT_DI_RESET : 0u),\n"},
        {"the reflections ask for the cache the paths fill", "const bool shares_cache = runtime.settings.reflections && runtime.settings.sharc && runtime.settings.path_tracing;\n",
         "const bool shares_cache = runtime.settings.sharc;\n"},
        {"with the paths' torches", "                 | (((runtime.settings.reflections && internal::TorchReal()) || (shares_cache && runtime.settings.path_torch_light)) ? dlaa_bridge::RT_PATH_TORCH_LIGHT : 0u)\n",
         "                 | ((runtime.settings.reflections && internal::TorchReal()) ? dlaa_bridge::RT_PATH_TORCH_LIGHT : 0u)\n"},
        {"one it saw waits for a trace", "  if (cut) {\n    camera_cut::untold_cut.store(true, std::memory_order_relaxed);\n  }\n", ""},
        {"that was made", "  if (traced) {\n    camera_cut::untold_cut.store(!counts, std::memory_order_relaxed);\n  }\n", "  camera_cut::untold_cut.store(false, std::memory_order_relaxed);\n"},
        {"the trace's own pass looks for it", "      anti_aliasing::NoteMainCamera(camera.Get());\n    }\n    bool traces_here = true;\n",
         "    }\n    bool traces_here = true;\n"},
        {"the reflections run their build that reads it", "            if (twin->state) return twin->state.Get();\n",
         ""},
        {"their torches have their size", "        if (sharc && reflections) {\n          set_light_size(shared.rt_light_size);\n        }\n",
         ""},
        {"the torches' cells are this frame's", "    if (regir_frame_ == frame) return;\n",
         "    if (regir_frame_ != UINT32_MAX) return;\n"},
        {"its buffers are bound for every reader", "        if (sharc) {\n          list->SetComputeRootUnorderedAccessView(ROOT_MICROMAP_DATA, sharc_buffers_[0]->GetGPUVirtualAddress());\n",
         "        if (sharc && !reflections) {\n          list->SetComputeRootUnorderedAccessView(ROOT_MICROMAP_DATA, sharc_buffers_[0]->GetGPUVirtualAddress());\n"},
        {"the sun draw's trace looks for the cut too", "    anti_aliasing::NoteMainCamera(camera.Get());\n    if (!internal::Trace(native, depth.Get(), camera.Get()) && (",
         "    if (!internal::Trace(native, depth.Get(), camera.Get()) && ("},
        {"the paths ask for it, ReSTIR PT's too", "| (runtime.settings.sharc ? dlaa_bridge::RT_PATH_SHARC : 0u)\n",
         "| ((runtime.settings.sharc && !runtime.unified_runs) ? dlaa_bridge::RT_PATH_SHARC : 0u)\n"},
        {"the paths get the sun's size", "          std::bit_cast<uint32_t>(std::tan(((version >= 6) ? std::clamp(shared.rt_sun_softness, 0.f, 5.000012f) : 0.f) * 3.14159265f / 180.f)),\n", "          0u,\n"},
        {"the firefly thresholds of the player's DLSS mode, without a word on torches",
         "#if defined(RENODX_NEEAT)\n"
         "        // Not by NEE-AT's lists: the sky and the sun a path meets are filtered without a torch in sight too [NV: RTXPT\n"
         "        // Rtxpt\\Sample.cpp:2271 in every frame].\n"
         "        const FireflyThresholds firefly = FireflyThresholdsOf(NeeatMode(shared, version), MiddleGrey(shared, version));\n"
         "        // None for the Rays step's one ray [NV: RTXPT 1.9.0 IntroSample/RTGI.hlsl:153-159 has none].\n"
         "        constants.neeat_firefly_threshold = rays_step ? 0.f : firefly.paths;\n"
         "        // The cache's own paths: RTXPT's form alone.",
         "        const FireflyThresholds firefly = FireflyThresholdsOf(dlaa_bridge::RENDER_SIZES_DLAA, MiddleGrey(shared, version));\n"
         "        if (neeat_paths) {\n"
         "          constants.neeat_firefly_threshold = firefly.training;\n"
         "          constants.neeat_firefly_training = firefly.paths;\n"
         "        }\n"},
        {"the cache's own paths are cut under RTXPT's form alone",
         "        constants.neeat_firefly_training = (sharc_form == dlaa_bridge::RT_SHARC_FORM_RTXPT) ? firefly.training : 0.f;\n",
         "        constants.neeat_firefly_training = firefly.training;\n"},
        {"NEE-AT's lists leave their threshold as it is",
         "    std::memcpy(slot->paths_data + offsetof(PathConstants, neeat_firefly_threshold), &lists.firefly_threshold, sizeof(lists.firefly_threshold));\n",
         "    const std::array<float, 2> thresholds = {lists.firefly_threshold, lists.firefly_training};\n"
         "    std::memcpy(slot->paths_data + offsetof(PathConstants, neeat_firefly_threshold), thresholds.data(), sizeof(thresholds));\n"},
        {"no filter for the Rays step alone, not for Path Tracing at 0 Bounces",
         "        const bool rays_step = path_traced && (restir_flags & dlaa_bridge::RT_RESTIR_ONE_RAY) != 0;\n",
         "        const bool rays_step = path_traced && shared.rt_path_bounces == 0;\n"},
        {"and no roulette", "                                | (rays_step ? LIGHTS_ONE_RAY : 0u)\n", ""},
        {"NEE-AT's own at the same mode", "                      .dlss_mode = NeeatMode(shared, version),\n", "                      .dlss_mode = dlaa_bridge::RENDER_SIZES_DLAA,\n"},
        {"and the same grey", "                      .middle_grey = MiddleGrey(shared, version)};\n", "                      .middle_grey = shared.rt_middle_grey};\n"},
        {"the scene's grey is asked for wherever rays bring light", "  aa->middle_grey = settings.path_tracing || settings.reflections || aa->torch_di;\n", "  aa->middle_grey = aa->torch_di;\n"},
        {"and noted then", "                          && (settings.middle_grey || (settings.ray_reconstruction && !dlaa_bridge::bridge.rr_refused));\n",
         "                          && (settings.torch_di || (settings.ray_reconstruction && !dlaa_bridge::bridge.rr_refused));\n"},
        {"the game's environment in rough shine is cut too, a mirror's not",
         "        if (!mirror) environment_light *= FireflyShare(environment_light, path_start.firefly_k);\n",
         "        environment_light *= FireflyShare(environment_light, path_start.firefly_k);\n"},
        {"no fade of a near hit in the samples the reflections read", "    shown.light = GiLightAt(surface, filtered.radiance, sample_distance);\n",
         "    shown.light = GiLightAt(surface, filtered.radiance, sample_distance) * saturate(sample_distance / 0.3f);\n"},
        {"the update without torches is built with the filter", "$own = if ($file -eq 'rt_sharc_update' -and $compile -ne 'DxcHits') { $firefly } else { @() }\n", "$own = @()\n"},
        {"every build that lights a hit too", "  & $compile @firefly @args\n", "  & $compile @args\n"},
        {"a new scene gives the buffers back", "set.bytes_hash = 0;\n      for (ComPtr<ID3D12Resource>& buffer : sharc_buffers_) {\n",
         "set.bytes_hash = 0;\n"},
    };
    const auto broken = [&](const std::string& text) {
      std::string names;
      for (const Rule& rule : rules) {
        const size_t at = text.find(rule.must);
        if (at == std::string::npos || text.find(rule.must, at + 1) != std::string::npos) names += std::format("{}{}", names.empty() ? "" : "; ", rule.name);
      }
      return names;
    };
    const std::string wrong_rules = broken(host);
    Report(wrong_rules.empty(), std::format("the host's text keeps {} rules{}", rules.size(), wrong_rules.empty() ? "" : ", not: " + wrong_rules));
    for (const Rule& rule : rules) {
      std::string text = host;
      if (const size_t at = text.find(rule.must); at != std::string::npos) text.replace(at, rule.must.size(), rule.fault);
      Report(broken(text) == rule.name, std::format("fault in the host's text caught: not \"{}\"", rule.name));
    }
  }

  if (parts.find('6') != std::string::npos) {
    // Frames kept: the closed room at rest, its voxels' samples over one frame's: the 100 kept and the last. A small picture: SHaRC
    // stores at most 65,504 samples a voxel (float16Max, SharcCommon.h:427-429), which 4K's 1,200 a frame here reach in 56 frames.
    gpu::Pass wide_update = update_of({}, REMIX.depth, true, true);
    Cache wide_closed(&gpu, &closed_scene, DARK, true);
    wide_closed.Show({.width = 960, .height = 540});
    for (const bool fault : {false, true}) {
      gpu::Pass kept = resolve_of(fault ? Changes{{"resolve.accumulationFrameNum = sharc_frames;", "resolve.accumulationFrameNum = 32u;"}} : Changes{}, true);
      wide_closed.Start(&wide_update, &kept, room_a, REMIX);
      settle(&wide_closed, 300);
      const double all = Samples(wide_closed.Read());
      double one = 0.0;
      for (int step = 0; step < 4; ++step) {
        wide_closed.Frame(frame++, false);
        one += wide_closed.Handed().samples;
      }
      // The four frames lie on each other: 1 + 2 + 3 + 4 of them read.
      const double frames = all / (one / 10.0);
      Report((std::abs((frames / 101.0) - 1.0) <= 0.01) != fault, std::format("{}a voxel's samples are {:.2f} frames', known 101", fault ? "fault \"32 frames kept\" caught: " : "", frames));
    }
    // A voxel without samples stays 63 frames and goes with the 64th: counted from the voxels the last lit frame reached.
    for (const bool fault : {false, true}) {
      gpu::Pass stale = resolve_of(fault ? Changes{{"resolve.staleFrameNumMax = sharc_stale_frames;", "resolve.staleFrameNumMax = sharc_frames;"}} : Changes{}, false);
      closed_cache.Start(&shipped, &stale, room_a, REMIX);
      settle(&closed_cache, 20);
      const Voxels lit = closed_cache.Read();
      const auto filled = static_cast<size_t>(std::ranges::count(lit, 0u, [](const auto& voxel) { return voxel.second.stale; }));
      for (int step = 0; step < 63; ++step) closed_cache.Frame(frame++, true, false);
      const size_t before = closed_cache.Read().size();
      closed_cache.Frame(frame++, true, false);
      const size_t after = closed_cache.Read().size();
      Report((filled > 1000 && before == filled && after == 0) != fault,
             std::format("{}of {} voxels lit in the last frame {} are there after 63 frames without samples, {} after 64", fault ? "fault \"gone after the frames kept\" caught: " : "", filled, before, after));
    }
    // The camera moves 2 m: the wall before it is a level finer, its new voxels take over the light of the coarser ones they lie in.
    for (const bool fault : {false, true}) {
      gpu::Pass moved = resolve_of(fault ? Changes{{"resolve.cameraPositionPrev = sharc_last_camera;", "resolve.cameraPositionPrev = Camera();"}} : Changes{}, false);
      closed_cache.Show({});
      closed_cache.Start(&shipped, &moved, room_a, REMIX);
      settle(&closed_cache, 60);
      const Voxels old = closed_cache.Read();
      closed_cache.Show({.camera = {0.f, 0.f, 2.f}});
      closed_cache.Start(&shipped, &moved, room_a, REMIX);
      closed_cache.Frame(frame++);
      size_t finer = 0;
      size_t taken = 0;
      for (const auto& [key, voxel] : closed_cache.Read()) {
        if (PlaceOf(key).level != 1 || old.contains(key)) continue;
        const auto parent = old.find(ParentOf(key));
        if (parent == old.end()) continue;
        ++finer;
        taken += (voxel.samples >= 0.9 * parent->second.samples) ? 1 : 0;
      }
      const double share = static_cast<double>(taken) / static_cast<double>(std::max<size_t>(finer, 1));
      Report((finer > 1000 && share >= 0.99) != fault, std::format("{}after a move {:.2f} % of {} finer voxels start with their coarser one's samples", fault ? "fault \"the last camera is this frame's\" caught: " : "", 100 * share, finer));
    }
    // A turned, moved camera with an off-axis lens, another picture size and the shipped scene scale: the first frame after a clear
    // stores 5 samples a path, one of each on the wall the picture shows, 4 of each evenly on all of it.
    const Picture turned = {.width = 2227, .height = 1253, .scale = 50.f, .camera = {1.2f, -0.8f, 1.5f}, .last_camera = {1.2f, -0.8f, 1.5f}, .ahead = Sized({0.5f, 0.35f, 0.8f}, 1.f), .shift = {0.2f, -0.3f}};
    const auto shown = [&](const Vector& middle, double size) {
      const Vector way = Minus(middle, turned.camera);
      const double depth = Dot(way, turned.ahead);
      const double margin = 0.87 * size;
      return depth > margin && std::abs(Dot(way, turned.Right()) + (turned.shift[0] * LENS_X * depth)) <= (LENS_X * depth) + (3 * margin)
             && std::abs(Dot(way, turned.Up()) + (turned.shift[1] * LENS_Y * depth)) <= (LENS_Y * depth) + (3 * margin);
    };
    std::vector<double> areas;
    for (const Triangle& triangle : closed.triangles) areas.push_back(Area(triangle));
    std::mt19937 random(11);
    std::discrete_distribution<size_t> pick(areas.begin(), areas.end());
    std::uniform_real_distribution<float> even(0.f, 1.f);
    constexpr int POINTS = 1000000;
    int seen = 0;
    for (int index = 0; index < POINTS; ++index) {
      const auto& [a, b, c] = closed.triangles[pick(random)];
      float u = even(random);
      float v = even(random);
      if (u + v > 1.f) {
        u = 1.f - u;
        v = 1.f - v;
      }
      Vector point = {};
      for (size_t axis = 0; axis < 3; ++axis) point[axis] = a[axis] + ((b[axis] - a[axis]) * u) + ((c[axis] - a[axis]) * v);
      const Place place = PlaceOf(point, turned.camera, turned.scale);
      seen += shown(place.Middle(turned.scale), place.Size(turned.scale)) ? 1 : 0;
    }
    const double known = 1.0 + (4.0 * seen / POINTS);
    const uint32_t blocks = ((turned.width + 3) / 4) * ((turned.height + 3) / 4);
    struct Looked {
      const char* fault;  // null: none
      Changes changes;    // in rt_sharc_update.hlsli
      Files more;
      int fails;          // the line that must: 0 the paths, 1 the picture's part, 2 the voxels' places
    };
    const std::vector<Looked> looks = {
        {nullptr, {}, {}, -1},
        {"start pixels past the picture's edge", {{"(float2(cell) + sharc_jitter) * block)", "(float2(cell) + sharc_jitter) * 4.f)"}}, {}, 0},
        // Not here: the picture upside down. Its even start pixels then cover the same picture, so the cache is the same.
        {"twice the picture", {{"* 2.f - 1.f) * float2(1.f, -1.f);", "* 4.f - 2.f) * float2(1.f, -1.f);"}}, {}, 1},
        {"the paths start at the world's origin", {{"  float3 origin = camera;\n", "  float3 origin = 0.f;\n"}}, {}, 1},
        {"voxels at a scale of 35", {}, {{"rt_path.hlsli", {}}, {"rt_sharc.hlsli", {{"sceneScale = sharc_scene_scale;", "sceneScale = 35.f;"}}}}, 2},
        {"levels around the world's origin", {}, {{"rt_path.hlsli", {}}, {"rt_sharc.hlsli", {{"cameraPosition = GlobalPlace(Camera());", "cameraPosition = 0.f;"}}}}, 2},
    };
    closed_cache.Show(turned);
    for (const Looked& look : looks) {
      gpu::Pass update = update_of(look.changes, REMIX.depth, true, false, look.more);
      gpu::Pass resolved = resolve_of({}, false, look.more);
      closed_cache.Start(&update, &resolved, room_a, REMIX);
      double samples = 0.0;
      double in_picture = 0.0;
      double in_place = 0.0;
      for (uint32_t step = 0; step < 8; ++step) {
        closed_cache.Clear();
        closed_cache.Frame(step);
        for (const auto& [key, voxel] : closed_cache.Read()) {
          const Place place = PlaceOf(key);
          const double size = place.Size(turned.scale);
          const Vector middle = place.Middle(turned.scale);
          const double distance = Far(middle, turned.camera);
          samples += voxel.samples;
          if (shown(middle, size)) in_picture += voxel.samples;
          if (std::abs(Far(middle, {}) - RADIUS) <= 0.9 * size && place.level >= LevelAt(distance - (0.9 * size)) && place.level <= LevelAt(distance + (0.9 * size))) in_place += voxel.samples;
        }
      }
      const double paths = 8.0 * blocks;
      const std::array<std::pair<bool, std::string>, 3> lines = {{
          {samples == 5 * paths, std::format("{:.0f} samples of {:.0f} paths of 5 hits", samples, paths)},
          {std::abs((in_picture / paths / known) - 1.0) <= 0.02, std::format("{:.4f} samples a path on the wall the picture shows, known {:.4f}", in_picture / paths, known)},
          {in_place >= 0.9999 * samples, std::format("{:.3f} % of the samples in voxels on the wall, of their distance's level", 100 * in_place / std::max(samples, 1.0))},
      }};
      if (look.fault == nullptr) {
        for (const auto& [right, text] : lines) Report(right, "a turned camera, 2227 x 1253, scale 50: " + text);
      } else {
        Report(!lines[look.fails].first, std::format("fault \"{}\" caught: {}", look.fault, lines[look.fails].second));
      }
    }
    closed_cache.Show({});
    // The base colours' cells (rt_path.hlsli HitAlbedo) after one update from the ball's middle. Those a picture from there left are
    // renewed. Where the last picture was taken 30 m away and left cells of twice the size, the paths make the ones asked for now, with
    // their colour. In the build with the hits' materials (RT_HIT_MATERIALS) both hold for the hits that still ask a cell, without a
    // material or with a colour texture that is not on the card, and for no other.
    constexpr uint32_t CELL_ENTRIES = 1u << 20u;                              // rt_path.hlsli CACHE_ENTRIES
    constexpr uint32_t CELL_COLOUR = 200u | (100u << 8u) | (50u << 16u);
    constexpr uint32_t CELL_KNOWN = 255u << 24u;                              // its alpha; a colour carried over has none in its first frame
    constexpr uint32_t CELL_FRAME = 1000;
    using Cells = std::map<uint32_t, std::array<uint32_t, 2>>;  // by key: the colour, the frame it was last asked for + 1
    enum class Hits { BARE, TEXTURE_MISSING, MATERIAL };
    gpu::Pass picture_cells = gpu.Compile(own + "\\cells.hlsl", "main", {"-T", "cs_6_6", "-I", helper, "-I", rtxdi});
    const auto cells_of = [&](gpu::Pass* update, Hits hits, const Vector& last_camera, bool updated = true) {
      const ComPtr<ID3D12Resource> keys = gpu.Buffer(uint64_t{CELL_ENTRIES} * 4);
      const ComPtr<ID3D12Resource> colours = gpu.Buffer(uint64_t{CELL_ENTRIES} * 8);
      gpu::Views views = {{"cache_keys", {.resource = keys.Get(), .format = DXGI_FORMAT_R32_UINT, .elements = CELL_ENTRIES}},
                          {"cache_albedo", {.resource = colours.Get(), .format = DXGI_FORMAT_R32G32_UINT, .elements = CELL_ENTRIES}}};
      closed_cache.Show({.camera = last_camera});
      closed_cache.Start(update, &resolve, room_a, REMIX);
      closed_cache.BindMore(&picture_cells, views);
      gpu.Set(&picture_cells, "Cells", "cells_triangles", static_cast<uint32_t>(closed.triangles.size()));
      gpu.Set(&picture_cells, "Cells", "cells_colour", CELL_COLOUR | CELL_KNOWN);
      gpu.Dispatch(&picture_cells, static_cast<uint32_t>((closed.triangles.size() + 63) / 64), 1, 1);
      gpu.Finish();

      // rt_hit_materials.hlsli's records: the instance's entry names surface 1, a rigid mesh of material 0, whose form is the floor's.
      std::array<uint32_t, 32> entry = {};
      std::array<uint32_t, 64> surfaces = {};
      std::array<uint32_t, 40> material = {};
      entry[16] = 1;                                                // HitEntry::surface
      surfaces[32 + 3] = 1;                                         // HitSurface::layout
      material[1] = (hits == Hits::TEXTURE_MISSING) ? 1u : 0u;      // HitMaterialRecord::textures[MATERIAL_MAP_DIFFUSE]; the table is empty
      const ComPtr<ID3D12Resource> entry_buffer = gpu.Upload(entry.data(), sizeof(entry));
      const ComPtr<ID3D12Resource> surface_buffer = gpu.Upload(surfaces.data(), sizeof(surfaces));
      const ComPtr<ID3D12Resource> material_buffer = gpu.Upload(material.data(), sizeof(material));
      if (hits != Hits::BARE) {
        views["hit_entries"] = {.resource = entry_buffer.Get(), .elements = 1, .stride = sizeof(entry)};
        views["hit_surfaces"] = {.resource = surface_buffer.Get(), .elements = 2, .stride = sizeof(surfaces) / 2};
        views["hit_materials"] = {.resource = material_buffer.Get(), .elements = 1, .stride = sizeof(material)};
      }
      closed_cache.Show({});
      closed_cache.Start(update, &resolve, room_a, REMIX);
      closed_cache.BindMore(update, views);
      closed_cache.Clear();
      if (updated) closed_cache.Frame(CELL_FRAME, false);
      const std::vector<uint32_t> found_keys = gpu.Read<uint32_t>(keys.Get(), CELL_ENTRIES);
      const std::vector<std::array<uint32_t, 2>> found_colours = gpu.Read<std::array<uint32_t, 2>>(colours.Get(), CELL_ENTRIES);
      Cells cells;
      for (size_t index = 0; index < found_keys.size(); ++index) {
        if (found_keys[index] != 0) cells[found_keys[index]] = found_colours[index];
      }
      return cells;
    };
    const std::vector<std::string> with_materials = {"-D", "RT_HIT_MATERIALS"};
    const std::string renews = "const bool renews = writes && material.from_cell;";
    gpu::Pass plain = update_of({}, REMIX.depth, false);
    gpu::Pass material_update = update_of({}, REMIX.depth, false, false, {}, with_materials);
    gpu::Pass none_renew = update_of({{renews, "const bool renews = false;"}}, REMIX.depth, false, false, {}, with_materials);
    gpu::Pass all_renew = update_of({{renews, "const bool renews = writes;"}}, REMIX.depth, false, false, {}, with_materials);
    gpu::Pass no_stand_in = update_of({}, REMIX.depth, false, false, {{"rt_path.hlsli", {}}, {"rt_material_hits.hlsli", {{"      result.from_cell = true;\n", ""}}}}, with_materials);
    const Vector far_camera = {0.f, 0.f, 30.f};
    const Cells asked = cells_of(&plain, Hits::BARE, {}, false);
    struct CellRow {
      const char* name;
      gpu::Pass* update;
      Hits hits;
      bool kept;
      const char* fault = nullptr;
    };
    for (const CellRow& row : {CellRow{"the build without materials", &plain, Hits::BARE, true},
                               CellRow{"hits without a material", &material_update, Hits::BARE, true},
                               CellRow{"materials whose colour texture is not on the card", &material_update, Hits::TEXTURE_MISSING, true},
                               CellRow{"hits with a material", &material_update, Hits::MATERIAL, false},
                               CellRow{"hits without a material", &none_renew, Hits::BARE, true, "a build with materials renews no cell"},
                               CellRow{"materials whose colour texture is not on the card", &no_stand_in, Hits::TEXTURE_MISSING, true, "a stand-in's cell is not renewed"},
                               CellRow{"hits with a material", &all_renew, Hits::MATERIAL, false, "every hit renews its cell"}}) {
      const auto share_of = [&](const Cells& cells, uint32_t colour) {
        size_t right = 0;
        for (const auto& [key, words] : asked) {
          const auto cell = cells.find(key);
          right += (cell != cells.end() && cell->second == std::array{colour, CELL_FRAME + 1}) ? 1 : 0;
        }
        return static_cast<double>(right) / static_cast<double>(std::max<size_t>(asked.size(), 1));
      };
      const double renewed = share_of(cells_of(row.update, row.hits, {}), CELL_COLOUR | CELL_KNOWN);
      const double carried = share_of(cells_of(row.update, row.hits, far_camera), CELL_COLOUR);
      const bool right = asked.size() > 1000 && (row.kept ? (renewed >= 0.99 && carried >= 0.99) : (renewed == 0.0 && carried == 0.0));
      Report(right == (row.fault == nullptr),
             std::format("{}{}: {:.2f} % of {} base colour cells renewed, {:.2f} % made from cells of twice the size, known {}", (row.fault != nullptr) ? std::format("fault \"{}\" caught, ", row.fault) : "",
                         row.name, 100 * renewed, asked.size(), 100 * carried, row.kept ? "at least 99 each" : "0 each"));
    }
    std::printf("[%.1f s]\n", seconds());
  }
  if (parts.find('7') != std::string::npos) {
    // turned.hlsl: the normal of a hit under 10,000 turned instances, a third of them mirrored, against the normal of the
    // triangle's corners in the world. Bar: at most 0.05 degrees. Fault: the transform itself.
    std::mt19937 random(11);
    std::uniform_real_distribution<float> near_by(-1.f, 1.f);
    std::vector<Triangle> triangles(10000);
    for (Triangle& triangle : triangles) {
      for (Vector& corner : triangle) corner = {near_by(random), near_by(random), near_by(random)};
    }
    const auto count = static_cast<uint32_t>(triangles.size());
    const ComPtr<ID3D12Resource> pool = gpu.Buffer(count * sizeof(Triangle));
    gpu.Write(pool.Get(), triangles.data(), count * sizeof(Triangle));
    const ComPtr<ID3D12Resource> records = gpu.Buffer(16);
    const std::array<uint32_t, 4> record = {};
    gpu.Write(records.Get(), record.data(), sizeof(record));
    const ComPtr<ID3D12Resource> angles = gpu.Buffer(count * sizeof(float));
    gpu.Finish();
    const auto worst_of = [&](const Changes& changes, bool even) {
      const std::string folder = copy_of({{"rt_scene.hlsli", changes}});
      CopyFileA((own + "\\turned.hlsl").c_str(), (folder + "\\turned.hlsl").c_str(), FALSE);
      std::vector<std::string> flags = {"-T", "cs_6_6", "-I", helper};
      if (even) flags.insert(flags.end(), {"-D", "EVEN"});
      gpu::Pass turned = gpu.Compile(folder + "\\turned.hlsl", "main", flags);

      gpu.Bind(&turned, {{"position_pool", {.resource = pool.Get(), .elements = count * 9}},
                         {"records", {.resource = records.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT}},
                         {"angles", {.resource = angles.Get(), .elements = count, .stride = 4}}});
      gpu.Set(&turned, "Settings", "width", count);
      gpu.Dispatch(&turned, (count + 63) / 64, 1, 1);
      gpu.Finish();
      float worst = 0.f;
      size_t judged = 0;
      for (const float angle : gpu.Read<float>(angles.Get(), count)) {
        if (angle < 0.f) continue;
        ++judged;
        worst = std::max(worst, angle);
      }
      if (judged < 9000) gpu::Fail(std::format("only {} triangles judged", judged));
      return worst;
    };
    const Changes by_transform = {{"return mul(float3x3(cross(turn[1], turn[2]), cross(turn[2], turn[0]), cross(turn[0], turn[1])), normal);",
                                   "return mul(turn, normal);"}};
    constexpr float DEGREES = 0.05f;
    for (const bool even : {false, true}) {
      const float worst = worst_of({}, even);
      Report(worst <= DEGREES, std::format("a hit's normal, instances {}: at most {:.4f} degrees off", even ? "of one scale" : "stretched 0.5 to 1.8", worst));
    }
    const float worst = worst_of(by_transform, false);
    Report(worst > DEGREES, std::format("fault \"by the transform itself\" caught: {:.1f} degrees off", worst));
  }
  if (parts.find('8') != std::string::npos) {
    // The mean over the voxels, each counted once, as a reader meets them (Mean weighs them by their samples, which the rule changes).
    const auto by_voxel = [](const Voxels& voxels) {
      double light = 0.0;
      for (const auto& [key, voxel] : voxels) light += voxel.light;
      return light / static_cast<double>(std::max<size_t>(voxels.size(), 1));
    };
    const std::vector<std::string> rule = {"-D", "SHARC_ENABLE_FADE_ACCELERATION=1"};
    gpu::Pass faded = resolve_of({}, false, {}, rule);
    gpu::Pass held = resolve_of({{"resolve.frameIndex = frame;", "resolve.frameIndex = 7u;"}}, false, {}, rule);
    Numbers numbers = REMIX;
    numbers.too_bright = 0.f;
    // The walls' light goes out: the frames until a tenth of it is left.
    closed_cache.Show({.width = 960, .height = 540});
    std::map<gpu::Pass*, int> gone;
    for (gpu::Pass* used : {&resolve, &faded, &held}) {
      closed_cache.Start(&shipped, used, room_a, numbers);
      settle(&closed_cache, 200);
      const double lit = by_voxel(closed_cache.Read());
      closed_cache.Light({.base = 0.f});
      int frames = 0;
      for (double left = lit; left > 0.1 * lit && frames < 600; left = by_voxel(closed_cache.Read())) {
        for (int step = 0; step < 4; ++step) closed_cache.Frame(frame++);
        frames += 4;
      }
      gone[used] = frames;
    }
    Report(gone[&resolve] >= 228 && gone[&faded] <= 60, std::format("a light that goes out: a tenth is left after {} frames, with SHaRC's fade rule after {}", gone[&resolve], gone[&faded]));
    Report(gone[&held] >= 228, std::format("fault \"the frame number stands still\" caught: {} frames", gone[&held]));
    // Light that does not change, from 1 / 256 of the wall: few bright samples a voxel (a small picture) and many (4K). The rule reads 32
    // frames under the mean as a light that fades; where bright samples are rare such a row is only chance.
    const Room spot = {.spot_cosine = SpotCosine(closed, 1.0 / 256), .bright = 256.f, .base = 0.f};
    bool steady = true;
    for (const Picture& picture : {Picture{.width = 960, .height = 540}, Picture{}}) {
      closed_cache.Show(picture);
      std::array<double, 2> means = {};
      double samples = 0.0;
      for (gpu::Pass* used : {&resolve, &faded}) {
        closed_cache.Start(&shipped, used, spot, numbers);
        settle(&closed_cache, 600);
        for (int read = 0; read < 10; ++read) {
          for (int step = 0; step < 20; ++step) closed_cache.Frame(frame++);
          means[(used == &faded) ? 1 : 0] += by_voxel(closed_cache.Read()) / 10;
        }
        if (used == &resolve) samples = Samples(closed_cache.Read()) / 101 / static_cast<double>(closed_cache.Read().size());
      }
      steady = steady && std::abs((means[1] / means[0]) - 1.0) <= 0.01;
      std::printf("     steady light, %.0f samples a voxel a frame: the mean %.4f, with the fade rule %.4f (%+.1f %%)\n", samples, means[0], means[1], 100 * ((means[1] / means[0]) - 1.0));
    }
    // The rule may come on only when both keep their mean within 1 %.
    const std::string sources = text_of(helper + "\\rt_sharc.hlsli") + text_of(helper + "\\rt_sharc_resolve.hlsl") + text_of(helper + "\\build.ps1");
    const auto allowed = [&](const std::string& text) { return steady || text.find("SHARC_ENABLE_FADE_ACCELERATION") == std::string::npos; };
    Report(allowed(sources), std::format("the helper leaves the fade rule off or steady light keeps its mean under it ({})", steady ? "it does" : "it does not"));
    if (!steady) Report(!allowed(sources + "#define SHARC_ENABLE_FADE_ACCELERATION 1\n"), "fault \"the rule on\" caught");
    closed_cache.Show({});
  }
  if (parts.find('9') != std::string::npos) {
    // The builds a player's helper has (build.ps1): without torches, with the light grid's, with NEE-AT's.
    const std::vector<std::string> filter = {"-D", "PATH_FIREFLY", "-D", "TARGET_D3D12", "-I", rtxpt};
    std::vector<std::string> grid = filter;
    grid.insert(grid.end(), {"-D", "PATH_REGIR", "-D", "RTXPT_SKIP_NEEAT_FEEDBACK=1", "-D", "RTXPT_NEE_FULL_SAMPLE_COUNT=1"});
    std::vector<std::string> lists = grid;
    lists.insert(lists.end(), {"-D", "PATH_NEEAT"});
    const std::array<std::pair<const char*, const std::vector<std::string>*>, 3> builds = {{{"without torches", &filter}, {"with the light grid's torches", &grid}, {"with NEE-AT's", &lists}}};
    // 32-bit means: light that every sample brings alike loses up to 3 % in NVIDIA's 16-bit ones (part 1).
    gpu::Pass wide_resolve = resolve_of({}, true);
    const auto quad = [](const Vector& a, const Vector& b, const Vector& c, const Vector& d) { return std::array{Triangle{a, b, c}, Triangle{a, c, d}}; };
    const auto wall = [&](float from, float to, float side, float z) { return quad({from, -side, z}, {to, -side, z}, {to, side, z}, {from, side, z}); };
    Numbers numbers = REMIX;
    numbers.too_bright = 0.f;

    // The sun as RTXPT's disk: a plate of 0.1 m that faces it, 5 m behind the straight edge of a half plane, 0.22 m on the dark side of
    // the hard shadow's line. At a half angle of 5 degrees the disk is 0.4374 m wide there: a share of (acos(q) - q sqrt(1 - q^2)) / pi,
    // q = 0.22 / 0.4374, of it lights the plate.
    constexpr float PLATE = 1.05f;
    const float cone = std::tan(5.f * std::numbers::pi_v<float> / 180.f);
    const auto plate = wall(-0.05f, 0.05f, 0.05f, PLATE);
    const auto edge = wall(-20.f, 0.22f, 20.f, PLATE - 5.f);
    const std::vector<Triangle> open_plate(plate.begin(), plate.end());
    std::vector<Triangle> behind_edge = open_plate;
    behind_edge.insert(behind_edge.end(), edge.begin(), edge.end());
    const Lamps sun_ahead = {.to_sun = {0.f, 0.f, -1.f}, .sun = 1.f};
    const Scene open_plate_scene = BuildScene(&gpu, open_plate);
    const Scene behind_edge_scene = BuildScene(&gpu, behind_edge);
    Cache open_plate_cache(&gpu, &open_plate_scene, sun_ahead, true);
    Cache behind_edge_cache(&gpu, &behind_edge_scene, sun_ahead, true);
    Numbers whole = numbers;
    whole.flags = SHARC_WHOLE_LIGHT;  // the plate's own light is in its voxels then
    const auto lit = [&](Cache* cache, gpu::Pass* update, float sun_cone) {
      cache->Start(update, &wide_resolve, {}, whole);
      gpu.Set(update, "Settings", "sun_cone", sun_cone);
      frame = 128 * 5000;
      settle(cache, 100);
      Voxels voxels = cache->Read();
      std::erase_if(voxels, [](const auto& voxel) { return std::abs(PlaceOf(voxel.first).Middle(SCALE)[2] - PLATE) > 0.3f; });
      return Voxel{.light = Mean(voxels), .samples = Samples(voxels)};
    };
    const auto disk_share = [&](gpu::Pass* update, float sun_cone) {
      const Voxel shaded = lit(&behind_edge_cache, update, sun_cone);
      return Voxel{.light = shaded.light / std::max(lit(&open_plate_cache, update, sun_cone).light, 1e-6), .samples = shaded.samples};
    };
    const auto on_share = [](const Voxel& share) { return std::abs(share.light - 0.194) <= 0.02 && share.samples >= 3600.0; };
    std::vector<gpu::Pass> updates;
    for (const auto& [name, build] : builds) {
      updates.push_back(update_of({}, REMIX.depth, false, true, {}, *build));
      const Voxel share = disk_share(&updates.back(), cone);
      Report(on_share(share), std::format("the update {}: a plate 0.22 m behind a hard shadow's line gets {:.4f} of a sun of 5 degrees, known 0.194 ({:.0f} draws)", name, share.light, share.samples));
      const double size = (lit(&open_plate_cache, &updates.back(), cone).light / lit(&open_plate_cache, &updates.back(), 0.f).light) - 1.0;
      Report(std::abs(size) <= 0.005, std::format("the update {}: in the open that sun against one of size 0: {:+.2f} %, by hand -0.19 %", name, 100 * size));
    }
    {
      const Voxel share = disk_share(updates.data(), 0.f);
      Report(!on_share(share), std::format("fault \"the update is given size 0\" caught: {:.4f}, worked out before 0", share.light));
    }

    // A floor behind a plate that is half gone, the sun behind the camera. RTX Remix's paths start at what its G-buffer pass sees through the
    // plate by the pixel's number, and their rays ask the plate by the update's own [NV: dxvk-remix a437ee8 gbuffer.slang:72-83,
    // integrate_indirect.slangh:172-180, noise.slangh:210-215]: the plate's share of the floor's sun is gone. With one number for the whole
    // path a floor that is seen always has the whole sun. No bounces: the plate's far side sends no light to the floor. (No blue noise is bound
    // here: FadeNumber takes its white numbers, so the share is exact; the masks' own is 127 / 256.) A player's voxels hold no light of the start's own
    // (RTX Remix's set): there the same share of a sky of 1 is asked, by one last ray from the floor; the plate covers all but .0001 of these.
    constexpr uint32_t HALF = 128;  // of FADE_WHOLE
    const auto far_floor = wall(-1.f, 1.f, 1.f, PLATE);
    const auto half_gone = wall(-50.f, 50.f, 50.f, 0.5f);
    std::vector<Triangle> behind_plate(far_floor.begin(), far_floor.end());
    behind_plate.insert(behind_plate.end(), half_gone.begin(), half_gone.end());
    const Scene far_floor_scene = BuildScene(&gpu, {far_floor.begin(), far_floor.end()});
    const Scene behind_plate_scene = BuildScene(&gpu, behind_plate, 2, FADE_MARK | FADE_BY_NUMBER | (HALF << FADE_SHARE_SHIFT));
    Cache far_floor_cache(&gpu, &far_floor_scene, {.to_sun = sun_ahead.to_sun, .sun = sun_ahead.sun, .sky = 1.f}, true);
    Cache behind_plate_cache(&gpu, &behind_plate_scene, {.to_sun = sun_ahead.to_sun, .sun = sun_ahead.sun, .sky = 1.f, .cloth = 2}, true);
    for (Cache* cache : {&far_floor_cache, &behind_plate_cache}) cache->Hold(std::array{(WIDTH + 3) / 4, (HEIGHT + 3) / 4}, 0);
    constexpr double SUNLIT = 1.0 - (static_cast<double>(HALF) / FADE_WHOLE);
    const auto past_plate = [&](gpu::Pass* update, uint32_t flags) {
      whole.flags = flags;
      const Voxel seen = lit(&behind_plate_cache, update, 0.f);
      return Voxel{.light = seen.light / std::max(lit(&far_floor_cache, update, 0.f).light, 1e-6), .samples = seen.samples};
    };
    constexpr std::array<std::pair<const char*, uint32_t>, 2> LIGHTS = {{{"sun", SHARC_WHOLE_LIGHT}, {"sky", SHARC_LAST_RAY}}};
    const auto in_its_shade = [&](const Voxel& share) { return std::abs((share.light / SUNLIT) - 1.0) <= 0.02 && share.samples >= 1.0e5; };
    for (const auto& [light, flags] : LIGHTS) {
      for (size_t index = 0; index < builds.size(); ++index) {
        const Voxel share = past_plate(&updates[index], flags);
        Report(in_its_shade(share), std::format("the update {}: a floor seen past a plate that is half gone has {:.4f} of the {}, known {:.4f} ({:.0f} draws)", builds[index].first, share.light, light, SUNLIT, share.samples));
      }
    }
    {
      gpu::Pass update = update_of({{"    fade_pixel = cell;\n", ""}}, REMIX.depth, false, true, {}, filter);
      const Voxel share = past_plate(&update, SHARC_LAST_RAY);
      Report(std::abs(share.light - 1.0) <= 0.02 && share.samples >= 1.0e5, std::format("fault \"the first ray's number for the whole path\" caught: {:.4f} of the sky, worked out before 1", share.light));
    }

    // RTXPT's firefly filter on the sky. A floor alone under a sky of 1: at a training threshold of 1 a path's sky is cut to the filter's
    // part of it for that ray, whose mean over a matt surface's rays is 0.7746 (RTXPT's formula summed). In the open box every path's sky
    // is cut, so half the threshold is half the light. The other paths' threshold stands at 7 all the while. SHaRC adds whole counts, each part
    // rounded down [NV: SharcCommon.h:494]: that dim box is 0.4 % off at 10,000 counts for 1 of light, 0.04 % at 100,000.
    const auto floor = wall(-1.f, 1.f, 1.f, 2.05f);
    const Scene floor_scene = BuildScene(&gpu, {floor.begin(), floor.end()});
    const Scene open_box_scene = BuildScene(&gpu, MakeBox(true));
    const Lamps white_sky = {.sky = 1.f};
    Cache floor_cache(&gpu, &floor_scene, white_sky, true);
    Cache open_box_cache(&gpu, &open_box_scene, white_sky, true);
    const auto under_sky = [&](Cache* cache, gpu::Pass* update, float training) {
      cache->Start(update, &wide_resolve, {}, numbers);
      for (gpu::Pass* pass : {update, &wide_resolve}) gpu.Set(pass, "Paths", "sharc_radiance_scale", 100000.f);
      gpu.Set(update, "Paths", "neeat_firefly_threshold", 7.f);
      gpu.Set(update, "Paths", "neeat_firefly_training", training);
      frame = 128 * 6000;
      settle(cache, 200);
      return Mean(cache->Read());
    };
    const auto kept_share = [&](gpu::Pass* update) { return under_sky(&floor_cache, update, 1.f) / under_sky(&floor_cache, update, 0.f); };
    const auto on_filter = [](double share) { return std::abs((share / 0.7746) - 1.0) <= 0.01; };
    for (size_t index = 0; index < builds.size(); ++index) {
      const double share = kept_share(&updates[index]);
      Report(on_filter(share), std::format("the update {}: the firefly filter leaves {:.4f} of an open floor's sky, known 0.7746", builds[index].first, share));
      const double ratio = under_sky(&open_box_cache, &updates[index], 0.8f) / under_sky(&open_box_cache, &updates[index], 0.4f);
      Report(std::abs((ratio / 2.0) - 1.0) <= 0.001, std::format("the update {}: the open box at twice the threshold has {:.4f} times the light, known 2", builds[index].first, ratio));
    }
    for (const auto& [name, own_change, files] : {std::tuple<const char*, Changes, Files>{"the share without the ray's part", {{"FireflyShare(sky, cone.firefly_k)", "FireflyShare(sky, 1.f)"}}, {}},
                                                  {"the training paths take the other paths' threshold", {}, {{"rt_path.hlsli", {}}, {"rt_neeat.hlsli", {{"neeat_firefly = neeat_firefly_training;", "neeat_firefly = neeat_firefly_threshold;"}}}}}}) {
      gpu::Pass update = update_of(own_change, REMIX.depth, false, true, files, filter);
      const double share = kept_share(&update);
      Report(!on_filter(share), std::format("fault \"{}\" caught: {:.4f}, worked out before 1", name, share));
    }
    std::printf("[%.1f s]\n", seconds());
  }
  if (parts.find('S') != std::string::npos) {
    enum Kind : uint32_t { RIGID = 1, BRANCH = 3, LEAF = 4 };  // rt_material_forms.h MATERIAL_KIND_*
    struct Material {
      std::string name;
      uint32_t kind = RIGID;
      float base = 0.3f;
      float opacity = 0.5f;
      float bent = 0.f;
      bool cloth = false;
      bool there = true;
      float base_2 = 0.f;  // slots.hlsli's
      // What goes through, of the red light: a leaf's by the forest sample's lobe, 2 pi (0.25 + 0.3) round its far side, at most what the front leaves.
      double Back() const { return cloth ? base * 0.35 : ((kind == LEAF) ? std::min(base * 0.85 * LEAF_LIGHT * (1.5 - (1.2 * opacity * opacity)) * 2.0 * std::numbers::pi * 0.55, 1.0 - base) : 0.0); }
      double Front() const { return cloth ? base * 0.65 : base; }
      double BackShape(double cosine) const { return cloth ? cosine : ((0.25 + (0.75 * std::pow(cosine, 1.5))) / 1.1); }  // pi x the lobe's value
    };
    const std::vector<std::string> materials = {"-D", "RT_HIT_MATERIALS", "-D", "HIT_MATERIAL_ROOM=\"" + own + "\\slots.hlsli\""};
    const auto built = [&](bool by_formula, const std::string& mutant = "") {
      std::vector<std::string> flags = materials;
      if (!mutant.empty()) flags.insert(flags.end(), {"-D", mutant});
      return update_of({}, REMIX.depth, by_formula, true, {}, flags);
    };
    const auto set = [&](gpu::Pass* update, const Material& material) {
      gpu.Set(update, "Slots", "slots_base", material.base);
      gpu.Set(update, "Slots", "slots_opacity", material.opacity);
      gpu.Set(update, "Slots", "slots_kind", material.kind);
      gpu.Set(update, "Slots", "slots_bent", material.bent);
      gpu.Set(update, "Slots", "slots_there", material.there ? 1u : 0u);
      gpu.Set(update, "Slots", "slots_base_2", material.base_2);
    };
    gpu::Pass wide_resolve = resolve_of({}, true);
    Numbers numbers = REMIX;
    numbers.too_bright = 0.f;

    constexpr float BENT = 50.f * std::numbers::pi_v<float> / 180.f;
    constexpr double SKY = 8.0;
    // The share of a side's lobe that lies past the triangle's plane; the lobe stands `bent` off it. By sums over the half sphere.
    const auto past_plane = [](const Material& material, bool back) {
      double past = 0.0;
      double all = 0.0;
      for (int y = 0; y < 500; ++y) {
        const double cosine = (y + 0.5) / 500;
        const double value = back ? material.BackShape(cosine) : cosine;
        for (int x = 0; x < 500; ++x) {
          const double across = std::sqrt(1.0 - (cosine * cosine)) * std::cos(2.0 * std::numbers::pi * (x + 0.5) / 500);
          all += value;
          if ((cosine * std::cos(material.bent)) + (across * std::sin(material.bent)) < 0.0) past += value;
        }
      }
      return past / all;
    };
    // A.
    const auto inside_of = [&](const Material& material) { return (material.Front() * (1.0 - past_plane(material, false))) + (material.Back() * past_plane(material, true)); };
    const auto known = [&](const Material& material) {
      const double front_past = past_plane(material, false);
      const double back_past = past_plane(material, true);
      const bool solid = material.Back() == 0.0;  // a solid takes nothing from between the two planes
      const double inside = inside_of(material);
      const double outside = solid ? 0.0 : ((material.Front() * front_past) + (material.Back() * (1.0 - back_past)));
      return (inside + (SKY * outside)) / (1.0 - inside);
    };
    Cache ball(&gpu, &closed_scene, DARK, true);
    Cache cloth_ball(&gpu, &closed_scene, {.all_cloth = true}, true);
    const auto light_of = [&](gpu::Pass* update, const Material& material) {
      Cache* cache = material.cloth ? &cloth_ball : &ball;
      cache->Start(update, &wide_resolve, {.sky = static_cast<float>(SKY)}, numbers);
      set(update, material);
      // The cache feeds itself A of its light: its way to rest is 1 / (1 - A) times as long. numbers.settle is for A of 0.5.
      settle(cache, static_cast<int>(numbers.settle * std::max(0.5 / (1.0 - inside_of(material)), 1.0)));
      return averaged(cache);
    };
    const auto right_ball = [&](double light, const Material& material) { return std::abs((light / known(material)) - 1.0) <= 0.01; };
    const Material leaf = {.name = "half-open leaves", .kind = LEAF};
    const Material bent_leaf = {.name = "half-open leaves, their normals 50 degrees off", .kind = LEAF, .bent = BENT};
    const Material bright_leaf = {.name = "bright leaves, held to what arrives", .kind = LEAF, .base = 0.8f};
    const Material trunk = {.name = "trunks (BRANCH)", .kind = BRANCH, .base = 0.5f};
    const Material flag = {.name = "cloth of a thin record", .base = 0.8f, .cloth = true};
    Material unknown = flag;
    unknown.name += ", its material not known";
    unknown.there = false;
    gpu::Pass shaded = built(true);
    for (const Material& material : {Material{.name = "stone", .base = 0.5f}, Material{.name = "stone, its normals 50 degrees off", .base = 0.5f, .bent = BENT}, leaf, bent_leaf, bright_leaf, trunk, flag, unknown}) {
      const double light = light_of(&shaded, material);
      Report(right_ball(light, material), std::format("a ball of {}: {:.4f}, known {:.4f} ({:+.2f} %)", material.name, light, known(material), 100 * ((light / known(material)) - 1.0)));
    }
    for (const auto& [mutant, material] : {std::pair<const char*, Material>{"MUTANT_SLOT_UPDATE_EARLY", leaf},
                                           {"MUTANT_SLOT_LEAF_SIDE", bent_leaf},
                                           {"MUTANT_SLOT_LEAF_UNBOUND", bright_leaf},
                                           {"MUTANT_SLOT_BRANCH_LEAF", trunk}}) {
      gpu::Pass update = built(true, mutant);
      const double light = light_of(&update, material);
      Report(!right_ball(light, material), std::format("fault {} caught, a ball of {}: {:.4f} for {:.4f}", mutant, material.name, light, known(material)));
    }
    {
      // Flags are among the rigid models: by its kind this one is solid.
      gpu::Pass update = built(true, "MUTANT_SLOT_SHEET_BY_KIND");
      const double light = light_of(&update, flag);
      Report(!right_ball(light, flag), std::format("fault MUTANT_SLOT_SHEET_BY_KIND caught, a ball of {}: {:.4f} for {:.4f}", flag.name, light, known(flag)));
    }

    {
      // The ray that leaves a leaf meets the sky: a sky sample beside it counts that sky twice.
      gpu::Pass update = update_of({{"    if (!any(kept > 0.f)) break;", "    if (!any(kept > 0.f)) break;\n    if (writes) SharcUpdateMiss(sharc, state, SharcInput(RoomSky() * slot.back));"}}, REMIX.depth, true, true, {}, materials);
      const double light = light_of(&update, leaf);
      Report(!right_ball(light, leaf), std::format("fault \"the sky sampled beside the next ray\" caught, a ball of {}: {:.4f} for {:.4f}", leaf.name, light, known(leaf)));
    }
    {
      // Two colours inside one voxel: what it keeps is the light that arrives, 1 / (1 - 0.45), and a reader's own colour goes on top.
      const Material squares = {.name = "squares of 0.8 and 0.1", .base = 0.8f, .base_2 = 0.1f};
      Numbers demodulated = numbers;
      demodulated.flags |= SHARC_DEMODULATED;
      const auto off_by = [&](gpu::Pass* update) {
        ball.Start(update, &wide_resolve, {}, demodulated);
        set(update, squares);
        settle(&ball, numbers.settle);
        const double voxel = averaged(&ball);
        const double arriving = 1.0 / (1.0 - 0.45);
        return std::pair{(voxel * (0.8 + (0.02 / 21)) / (0.8 * arriving)) - 1.0, (voxel * (0.1 + (0.02 / 21)) / (0.1 * arriving)) - 1.0};
      };
      const auto [bright, dark] = off_by(&shaded);
      Report(std::abs(bright) <= 0.05 && std::abs(dark) <= 0.05, std::format("a ball of {}: the bright ones' light {:+.2f} %, the dark ones' {:+.2f} %", squares.name, 100 * bright, 100 * dark));
      gpu::Pass update = update_of({{"SharcDemodulation(colour)", "SharcDemodulation(1.f)"}}, REMIX.depth, true, true, {}, materials);
      const auto [bright_off, dark_off] = off_by(&update);
      Report(std::abs(bright_off) > 0.05 || std::abs(dark_off) > 0.05, std::format("fault \"the voxel keeps the mean colour\" caught: {:+.2f} %, {:+.2f} %", 100 * bright_off, 100 * dark_off));
    }

    // The hit's own light: a plate of 0.1 m, 1.05 m ahead, its own light in its voxels. Light from its front comes from (0, 0, -1).
    constexpr float PLATE = 1.05f;
    const std::vector<Triangle> plate = {Triangle{Vector{-0.05f, -0.05f, PLATE}, Vector{0.05f, -0.05f, PLATE}, Vector{0.05f, 0.05f, PLATE}}, Triangle{Vector{-0.05f, -0.05f, PLATE}, Vector{0.05f, 0.05f, PLATE}, Vector{-0.05f, 0.05f, PLATE}}};
    const Scene plate_scene = BuildScene(&gpu, plate);
    Numbers whole = numbers;
    whole.flags = SHARC_WHOLE_LIGHT;
    struct Light {
      std::string name;
      Lamps lamps;
      Vector toward;
    };
    const auto sun = [](const std::string& name, const Vector& toward) { return Light{name, {.to_sun = toward, .sun = 1.f}, toward}; };
    const auto torch = [](const std::string& name, float side) { return Light{name, {.torches = {{{0.f, 0.f, PLATE + side, 8.f}}}, .lights = {20.f}, .count = 1}, {0.f, 0.f, side}}; };
    const Light sun_front = sun("the sun before it", {0.f, 0.f, -1.f});
    const Light sun_behind = sun("the sun behind it", {0.f, 0.f, 1.f});
    const Light sun_low = sun("the sun behind it, 60 degrees off", {0.8660254f, 0.f, 0.5f});
    const Light sun_between = sun("the sun between its two normals", {-0.8660254f, 0.f, -0.5f});
    const Light torch_front = torch("a torch before it", -1.f);
    const Light torch_behind = torch("a torch behind it", 1.f);
    const auto lit = [&](gpu::Pass* update, const Light& light, const Material& material) {
      Lamps lamps = light.lamps;
      lamps.all_cloth = material.cloth;
      Cache cache(&gpu, &plate_scene, lamps, true);
      cache.Start(update, &wide_resolve, {}, whole);
      set(update, material);
      settle(&cache, 100);
      return Mean(cache.Read());
    };
    // Over the stone plate's in the same lamp from the front: the slot's value over the stone's 0.5.
    const auto share_of = [](const Light& light, const Material& material) {
      const Vector normal = {std::sin(material.bent), 0.f, -std::cos(material.bent)};
      const double cosine = Dot(normal, light.toward);
      return ((cosine > 0.0) ? (material.Front() * cosine) : (material.Back() == 0.0 ? 0.0 : (material.Back() * material.BackShape(-cosine)))) / 0.5;
    };
    const Material stone = {.name = "stone", .base = 0.5f};
    gpu::Pass lamps_update = built(false);
    const double by_sun = lit(&lamps_update, sun_front, stone);
    const double by_torch = lit(&lamps_update, torch_front, stone);
    Report(by_sun > 0.0 && by_torch > 0.0, std::format("the stone plate is lit: the sun {:.4f}, a torch {:.4f}", by_sun, by_torch));
    const auto share = [&](gpu::Pass* update, const Light& light, const Material& material) { return lit(update, light, material) / ((light.lamps.count > 0) ? by_torch : by_sun); };
    const auto right_share = [&](double found, const Light& light, const Material& material) { return std::abs(found - share_of(light, material)) <= std::max(0.01 * share_of(light, material), 1e-4); };
    for (const auto& [light, material] : {std::pair<Light, Material>{sun_behind, stone}, {torch_behind, stone}, {sun_front, leaf}, {sun_behind, leaf}, {sun_low, leaf}, {sun_between, bent_leaf}, {torch_front, leaf}, {torch_behind, leaf},
                                          {sun_front, flag}, {sun_behind, flag}, {sun_low, flag}, {torch_behind, flag}, {sun_behind, unknown}}) {
      const double found = share(&lamps_update, light, material);
      Report(right_share(found, light, material), std::format("a plate of {}, {}: {:.4f} of the stone's in front, known {:.4f}", material.name, light.name, found, share_of(light, material)));
    }
    {
      gpu::Pass update = built(false, "MUTANT_SLOT_START_FRONT");
      const double found = share(&update, sun_behind, leaf);
      Report(!right_share(found, sun_behind, leaf), std::format("fault MUTANT_SLOT_START_FRONT caught, a plate of {}, {}: {:.4f} for {:.4f}", leaf.name, sun_behind.name, found, share_of(sun_behind, leaf)));
    }

    // The stone plate's mean light over 3,000 frames, with the sun or the torch of this size.
    const auto sized = [&](gpu::Pass* update, const Light& light, const char* size_name, float size) {
      Cache cache(&gpu, &plate_scene, light.lamps, true);
      cache.Start(update, &wide_resolve, {}, whole);
      set(update, stone);
      gpu.Set(update, "Settings", size_name, size);
      settle(&cache, 0);
      double sum = 0.0;
      for (int piece = 0; piece < 30; ++piece) {
        for (int step = 0; step < 100; ++step) cache.Frame(frame++);
        sum += Mean(cache.Read());
      }
      return sum / 30;
    };
    // A sun that the plate's own plane covers half: the mean of the cosine over its disk's upper half, 2 r / (3 pi). 200 of light: whole
    // numbers round it down.
    constexpr float STRONG = 200.f;
    Light sun_half = sun("a sun the plate's plane covers half", {1.f, 0.f, 0.f});
    sun_half.lamps.sun = STRONG;
    const auto half_share = [&](gpu::Pass* update, float degrees, double* known_share) {
      const float radius = std::tan(degrees * std::numbers::pi_v<float> / 180.f);
      *known_share = 2.0 * radius / (3.0 * std::numbers::pi);
      return sized(update, sun_half, "sun_cone", radius) / (by_sun * STRONG);
    };
    gpu::Pass centre_update = built(false, "MUTANT_SLOT_SUN_CENTRE");
    for (const float degrees : {0.53f, 2.f}) {
      double known_share = 0.0;
      const double found = half_share(&lamps_update, degrees, &known_share);
      Report(std::abs((found / known_share) - 1.0) <= 0.02, std::format("a plate of stone, {}, {} degrees: {:.5f} of the sun before it, known {:.5f}", sun_half.name, degrees, found, known_share));
      if (degrees > 1.f) continue;
      const double centre = half_share(&centre_update, degrees, &known_share);
      Report(std::abs((centre / known_share) - 1.0) > 0.02, std::format("fault MUTANT_SLOT_SUN_CENTRE caught, {} degrees: {:.5f} for {:.5f}", degrees, centre, known_share));
    }

    // A torch of the Game's Look 5 and 10 cm before the plate's plane, 0.5 m beside it, 0.25 m its softness: its middle's light for the share
    // of its sphere's points seen from the plate that stand before the plane.
    gpu::Pass solid_update = built(false, "MUTANT_SLOT_SOLID_BEHIND");
    for (const float before : {0.05f, 0.1f}) {
      const Light close = {std::format("a torch {} m before its plane", before), {.torches = {{{0.5f, 0.f, PLATE - before, 8.f}}}, .lights = {20.f}, .count = 1}, {}};
      double open = 0.0;
      double all = 0.0;
      for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
          const std::array<double, 3> way = {0.5 - ((x - 4.5) * 0.01), -(y - 4.5) * 0.01, double{before}};  // z: out of the plate
          const double length = std::sqrt((way[0] * way[0]) + (way[1] * way[1]) + (way[2] * way[2]));
          const double height = way[2] / length;
          const double edge = std::sqrt(1.0 - (TORCH_SIZE * TORCH_SIZE / (length * length)));
          for (int ring = 0; ring < 32; ++ring) {
            const double cosine = 1.0 - ((1.0 - edge) * (ring + 0.5) / 32);
            for (int step = 0; step < 64; ++step) {
              const double up = (cosine * height) + (std::sqrt((1.0 - (cosine * cosine)) * (1.0 - (height * height))) * std::cos(2.0 * std::numbers::pi * (step + 0.5) / 64));
              all += height;
              open += (up > 0.0) ? height : 0.0;
            }
          }
        }
      }
      for (gpu::Pass* update : {&lamps_update, &solid_update}) {
        if (update == &solid_update && before > 0.05f) continue;
        const double found = sized(update, close, "light_size", TORCH_SIZE) / sized(&lamps_update, close, "light_size", 0.f);
        const bool right = std::abs((found / (open / all)) - 1.0) <= 0.02;
        const bool fault = update == &solid_update;
        Report(right != fault, std::format("{}a plate of stone, {}: {:.4f} of its middle's light, known {:.4f}", fault ? "fault MUTANT_SLOT_SOLID_BEHIND caught, " : "", close.name, found, open / all));
      }
    }
    std::printf("[%.1f s]\n", seconds());
  }
  if (parts.find('W') != std::string::npos) {
    // The floor 1 m under the sheet, the ceiling 2.5 m over it, walls 100 m away: all but 0.1 % of what a cell near the camera sees is these two.
    // The ceiling's own light is 1, the floor's 0, both give back half.
    constexpr float FLOOR = -2.f;
    constexpr float SHEET = -1.f;
    constexpr float CEILING = 1.5f;
    constexpr float FAR_AWAY = 100.f;
    constexpr double INDEX = 1.333;
    std::vector<Triangle> triangles;
    const auto quad = [&](const Vector& a, const Vector& b, const Vector& c, const Vector& d) { triangles.insert(triangles.end(), {Triangle{a, b, c}, Triangle{a, c, d}}); };
    const auto level = [&](float height) { quad({-FAR_AWAY, height, -FAR_AWAY}, {FAR_AWAY, height, -FAR_AWAY}, {FAR_AWAY, height, FAR_AWAY}, {-FAR_AWAY, height, FAR_AWAY}); };
    level(FLOOR);
    level(CEILING);
    for (const float side : {-FAR_AWAY, FAR_AWAY}) {
      quad({side, FLOOR, -FAR_AWAY}, {side, CEILING, -FAR_AWAY}, {side, CEILING, FAR_AWAY}, {side, FLOOR, FAR_AWAY});
      quad({-FAR_AWAY, FLOOR, side}, {FAR_AWAY, FLOOR, side}, {FAR_AWAY, CEILING, side}, {-FAR_AWAY, CEILING, side});
    }
    const auto sheet = static_cast<uint32_t>(triangles.size());
    level(SHEET);
    constexpr uint32_t WATER_MASK = 2;  // rt_scene.hlsli WATER_AT_HITS
    const Scene pool = BuildScene(&gpu, triangles, sheet, 0, {}, WATER_MASK);
    Cache cache(&gpu, &pool, {.cloth = sheet, .water = true}, true);

    struct Sheet {
      std::string name;
      bool there = true;
      bool bent = true;
      float f0 = 0.02f;
      float loss = 0.f;       // rt_hit_materials.hlsli HIT_CONSTANT_WATER_LOSS
      float loss_way = -1.f;  // and _LOSS_WAY; under 0: a sea
      bool haze = false;
      bool shroud = false;  // under the campaign's fog of war
    };
    // The floor's light and the ceiling's: a the mean over the half sphere of what arrives, each part of a way through the haze by itself.
    struct Lights {
      double floor = 0.0;
      double ceiling = 0.0;
    };
    const auto known = [&](const Sheet& water) {
      const double added = water.haze ? 1.5 : 0.0;
      const double left = water.haze ? 0.5 : 1.0;
      const double seen = water.shroud ? tw_fog_of_war::Left() : 1.0;  // of what a way gets that meets the sheet from above
      const auto mirrored = [&](double cosine) { return water.there ? 1.0 - ((1.0 - water.f0) * (1.0 - std::pow(1.0 - cosine, 5.0))) : 0.0; };
      const auto taken = [&](double cosine) {  // over the metre under the sheet
        if (!water.there) return 1.0;
        return (water.loss_way < 0.f) ? std::exp(-water.loss / cosine) : std::exp(-water.loss - (water.loss_way / cosine));
      };
      Lights lights;
      for (int turn = 0; turn < 60; ++turn) {
        double floor = 0.0;
        double ceiling = 0.0;
        constexpr int STEPS = 20000;
        for (int step = 0; step < STEPS; ++step) {
          const double cosine = (step + 0.5) / STEPS;
          const double weight = 2.0 * cosine / STEPS;
          const double over = 1.0 + lights.ceiling;
          if (!water.there || !water.bent) {
            const double through = 1.0 - mirrored(cosine);
            floor += weight * through * (added + (left * over));  // a way up has its haze dimmed too
            ceiling += weight * (added + (left * seen * through * taken(cosine) * lights.floor));
            continue;
          }
          const auto other = [&](double index) { return 1.0 - ((1.0 - (cosine * cosine)) * index * index); };  // the squared cosine on the sheet's other side
          const double under = std::sqrt(other(1.0 / INDEX));
          const double back = mirrored(cosine);
          ceiling += weight * (added + (left * seen * ((back * (added + (left * over))) + ((1.0 - back) * (added + (left * taken(under) * lights.floor))))));
          const double air = other(INDEX);
          const double whole = (air <= 0.0) ? 1.0 : mirrored(std::sqrt(air));
          floor += weight * (added + (left * ((whole * (added + (left * taken(cosine) * lights.floor))) + ((1.0 - whole) * (added + (left * over))))));
        }
        lights = {.floor = 0.5 * floor, .ceiling = 0.5 * ceiling};
      }
      return lights;
    };

    const auto built = [&](const Changes& changes, Files more = {}) {
      return update_of(changes, REMIX.depth, true, true, std::move(more), {"-D", "RT_HIT_MATERIALS", "-D", "HIT_MATERIAL_ROOM=\"" + own + "\\slots.hlsli\""});
    };
    gpu::Pass wide_resolve = resolve_of({}, true);
    Numbers numbers = REMIX;
    numbers.too_bright = 0.f;
    struct Found {
      Lights lights;
      size_t on_sheet = 0;  // cells between the two: water is none
    };
    const auto light_of = [&](gpu::Pass* update, const Sheet& water) {
      const auto word = [](float value) { return std::bit_cast<uint32_t>(value); };
      std::array<uint32_t, 16> hit_frame = {};  // HitFrame
      if (water.there) hit_frame[14] = hit_frame[15] = ~word(SHEET);  // WaterHeight's word of a place under 0
      std::array<std::array<uint32_t, 32>, 2> surfaces = {};  // HitSurface; 1: the water's
      surfaces[1][8] = word(water.f0);
      for (size_t channel = 0; channel < 3; ++channel) surfaces[1][9 + channel] = word(water.loss);
      surfaces[1][12] = word(water.loss_way);
      const std::array<std::array<uint32_t, 2>, 2> words = {{{0, 0}, {1, 0}}};  // by record
      const ComPtr<ID3D12Resource> frame_buffer = gpu.Upload(hit_frame.data(), sizeof(hit_frame));
      const ComPtr<ID3D12Resource> surface_buffer = gpu.Upload(surfaces.data(), sizeof(surfaces));
      const ComPtr<ID3D12Resource> word_buffer = gpu.Upload(words.data(), sizeof(words));
      cache.Start(update, &wide_resolve, {.spot_cosine = 0.f, .bright = 1.f, .base = 0.f, .haze = water.haze}, numbers);
      const std::vector<std::array<uint32_t, 4>> ground = water.shroud ? tw_fog_of_war::Ground() : std::vector<std::array<uint32_t, 4>>(GROUND_FRAME + 1);
      const ComPtr<ID3D12Resource> ground_buffer = gpu.Upload(ground.data(), ground.size() * sizeof(ground[0]));
      cache.BindMore(update, {{"hit_ground", {.resource = ground_buffer.Get(), .elements = static_cast<UINT>(ground.size()), .stride = sizeof(ground[0])}},
                              {"hit_frame", {.resource = frame_buffer.Get(), .elements = 1, .stride = sizeof(hit_frame)}},
                              {"hit_surfaces", {.resource = surface_buffer.Get(), .elements = 2, .stride = sizeof(surfaces) / 2}},
                              {"hit_words", {.resource = word_buffer.Get(), .elements = 2, .stride = sizeof(words) / 2}}});
      gpu.Set(update, "Room", "room_axis", Vector{0.f, 1.f, 0.f});
      gpu.Set(update, "Paths", "lights_in_bounce", water.bent ? 8192u : 0u);  // rt_camera.hlsli LIGHTS_WATER_BENT
      gpu.Set(update, "Slots", "slots_base", 0.5f);
      gpu.Set(update, "Slots", "slots_opacity", 1.f);
      gpu.Set(update, "Slots", "slots_kind", 1u);  // MATERIAL_KIND_RIGID
      gpu.Set(update, "Slots", "slots_bent", 0.f);
      gpu.Set(update, "Slots", "slots_there", 1u);
      gpu.Set(update, "Slots", "slots_base_2", 0.f);
      settle(&cache, numbers.settle);
      Found found;
      for (int piece = 0; piece < 5; ++piece) {
        for (int step = 0; step < 20; ++step) cache.Frame(frame++);
        Voxels floor;
        Voxels ceiling;
        for (const auto& [key, voxel] : cache.Read()) {
          const Vector middle = PlaceOf(key).Middle(SCALE);
          if (std::max(std::abs(middle[0]), std::abs(middle[2])) > 8.f) continue;
          if (middle[1] < -1.5f) {
            floor[key] = voxel;
          } else if (middle[1] > 1.f) {
            ceiling[key] = voxel;
          } else {
            ++found.on_sheet;
          }
        }
        found.lights.floor += Mean(floor) / 5;
        found.lights.ceiling += Mean(ceiling) / 5;
      }
      return found;
    };
    const auto right = [&](const Found& found, const Lights& light) {
      return found.on_sheet == 0 && std::abs((found.lights.floor / light.floor) - 1.0) <= 0.01 && std::abs((found.lights.ceiling / light.ceiling) - 1.0) <= 0.01;
    };
    const auto numbers_of = [](const Found& found, const Lights& light) {
      return std::format("the floor {:.4f}, known {:.4f} ({:+.2f} %), the ceiling {:.4f}, known {:.4f} ({:+.2f} %), {} cells between them", found.lights.floor, light.floor,
                         100 * ((found.lights.floor / light.floor) - 1.0), found.lights.ceiling, light.ceiling, 100 * ((found.lights.ceiling / light.ceiling) - 1.0), found.on_sheet);
    };
    const Sheet dry = {.name = "no water", .there = false};
    const Sheet river = {.name = "a river, bent", .f0 = 0.15f, .loss = 0.3f, .loss_way = 0.2f};
    Sheet misty = river;
    misty.name += ", in haze";
    misty.haze = true;
    Sheet straight = river;
    straight.name = "a river, straight";
    straight.bent = false;
    Sheet straight_misty = straight;
    straight_misty.name += ", in haze";
    straight_misty.haze = true;
    Sheet dark = river;
    dark.name += ", in the fog of war";
    dark.shroud = true;
    Sheet straight_dark = straight;
    straight_dark.name += ", in the fog of war";
    straight_dark.shroud = true;
    gpu::Pass shipped_water = built({});
    for (const Sheet& water : {dry, Sheet{.name = "clear sea, bent"}, Sheet{.name = "a sea, bent", .loss = 0.4f}, river, misty, dark, straight, straight_misty, straight_dark}) {
      const Found found = light_of(&shipped_water, water);
      const Lights light = known(water);
      Report(right(found, light), std::format("cells at {}: {}", water.name, numbers_of(found, light)));
    }
    const std::string part_left = "PART_WATER_LEFT(met_water, false, origin, direction, query.CommittedRayT())";
    const Files with_way = {{"rt_path.hlsli", {}}, {"rt_water_way.hlsli", {{"WATER_INDEX = 1.333f", "WATER_INDEX = 1.f"}}}};
    for (const auto& [name, water, changes, more] : {std::tuple<const char*, const Sheet*, Changes, Files>{"the cells are not told what a crossing leaves", &misty, {{"        SharcSetThroughput(state, crossings_left);\n", ""}}, {}},
                                                     {"nor its haze", &misty, {{"if ((path_flags & PATH_REFLECT_FOG) != 0u) SharcUpdateMiss(sharc, state, haze);\n        SharcSetThroughput", "SharcSetThroughput"}}, {}},
                                                     {"nothing taken behind the sheet", &river, {{part_left, "1.f"}}, {}},
                                                     {"a sheet asked to bend is gone through straight", &river, {{"(lights_in_bounce & LIGHTS_WATER_BENT) != 0u && vertex != 0u", "false"}}, {}},
                                                     {"water without an index", &river, {}, with_way},
                                                     {"the cells are not told what the straight way leaves", &straight, {{"      if (writes) SharcSetThroughput(state, water_left);\n", ""}}, {}}}) {
      gpu::Pass update = built(changes, more);
      const Found found = light_of(&update, *water);
      const Lights light = known(*water);
      Report(!right(found, light), std::format("fault \"{}\" caught, cells at {}: {}", name, water->name, numbers_of(found, light)));
    }
    std::printf("[%.1f s]\n", seconds());
  }
  if (parts.find('h') != std::string::npos) {
    // Two meshes of 32 triangles under 24 stretched and turned instances. Bar: every answer the query's, bit for bit. Faults: each answer
    // lost on its way, seen in that answer alone.
    constexpr uint32_t RAYS = 1u << 16u;
    std::mt19937 random(5);
    std::uniform_real_distribution<float> share(-1.f, 1.f);
    std::vector<Triangle> triangles(64);
    for (Triangle& triangle : triangles) {
      for (Vector& corner : triangle) corner = {share(random), share(random), share(random)};
    }
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> places(24);
    for (UINT index = 0; index < places.size(); ++index) {
      for (auto& row : places[index].Transform) {
        for (size_t column = 0; column < 4; ++column) row[column] = share(random) * ((column == 3) ? 6.f : 1.f);
      }
      places[index].InstanceID = (index * 5) + 3;
      places[index].InstanceMask = 1;
    }
    const Scene bodies = BuildScene(&gpu, triangles, 32, 0, places);
    const ComPtr<ID3D12Resource> rays = gpu.Buffer(RAYS * sizeof(std::array<uint32_t, 4>));
    struct Answers {
      uint32_t met = 0;
      uint32_t differ = 0;     // rays
      uint32_t which = 0;      // the answers that differ, a bit each
      uint32_t instances = 0;  // met, a bit each
      uint32_t meshes = 0;
    };
    const auto ask = [&](const Changes& changes) {
      const std::string folder = copy_of({{"rt_scene.hlsli", changes}});
      CopyFileA((own + "\\hit.hlsl").c_str(), (folder + "\\hit.hlsl").c_str(), FALSE);
      gpu::Pass hit = gpu.Compile(folder + "\\hit.hlsl", "main", {"-I", helper});
      gpu.Bind(&hit, {{"rays", {.resource = rays.Get(), .elements = RAYS, .stride = 16}}}, bodies.tlas->GetGPUVirtualAddress());
      gpu.Set(&hit, "Settings", "width", RAYS);
      gpu.Dispatch(&hit, RAYS / 64, 1, 1);
      gpu.Finish();
      Answers answers;
      for (const auto& [met, differs, instance, mesh] : gpu.Read<std::array<uint32_t, 4>>(rays.Get(), RAYS)) {
        answers.differ += (differs != 0) ? 1 : 0;
        answers.which |= differs;
        if (met == 0) continue;
        ++answers.met;
        answers.instances |= 1u << instance;
        answers.meshes |= 1u << mesh;
      }
      return answers;
    };
    const Answers answers = ask({});
    Report(answers.met > RAYS / 8 && answers.met < RAYS && answers.instances == 0xFFFFFFu && answers.meshes == 3,
           std::format("the rays ask everything: {} of {} meet something, instances {:X}, meshes {:X}", answers.met, RAYS, answers.instances, answers.meshes));
    Report(answers.differ == 0, std::format("a ray's hit is its query's: {} rays differ (answers {:X})", answers.differ, answers.which));
    uint32_t answer = 1;
    for (const auto& [right, wrong] : std::to_array<std::pair<std::string, std::string>>({{"hit.status = query.CommittedStatus();", "hit.status = COMMITTED_NOTHING;"},
                                                                                         {"hit.ray_t = query.CommittedRayT();", "hit.ray_t = ray.TMax;"},
                                                                                         {"hit.instance_id = query.CommittedInstanceID();", "hit.instance_id = query.CommittedInstanceIndex();"},
                                                                                         {"hit.instance_index = query.CommittedInstanceIndex();", "hit.instance_index = query.CommittedInstanceID();"},
                                                                                         {"hit.geometry_index = query.CommittedGeometryIndex();", "hit.geometry_index = 0u;"},
                                                                                         {"hit.primitive_index = query.CommittedPrimitiveIndex();", "hit.primitive_index = 0u;"},
                                                                                         {"hit.object_to_world = query.CommittedObjectToWorld3x4();", "hit.object_to_world = query.CommittedWorldToObject3x4();"},
                                                                                         {"hit.world_to_object = query.CommittedWorldToObject3x4();", "hit.world_to_object = query.CommittedObjectToWorld3x4();"},
                                                                                         {"hit.barycentrics = query.CommittedTriangleBarycentrics();", "hit.barycentrics = query.CommittedTriangleBarycentrics().yx;"}})) {
      const Answers planted = ask({{right, wrong}});
      Report(planted.which == answer && planted.differ > 0, std::format("fault \"{}\" caught: {} rays differ (answers {:X})", wrong, planted.differ, planted.which));
      answer <<= 1u;
    }
  }
  if (parts.find('V') != std::string::npos) {
    // The Debug View's pictures (rt_sharc_view.hlsl), on the way ahead of the camera in the middle of the ball.
    const auto view_of = [&](const Changes& changes) {
      return gpu.Compile(copy_of({{"rt_sharc_view.hlsl", changes}}) + "\\rt_sharc_view.hlsl", "main",
                         {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", sharc, "-D", "SHARC", "-D", "SHARC_QUERY=1", "-D", "PATH_ONE_SAMPLE"});
    };
    using Colour = std::array<float, 4>;
    std::vector<Colour> places(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const Vector way = Sized({((x + 0.5f) / WIDTH * 2.f - 1.f) * LENS_X, (1.f - (y + 0.5f) / HEIGHT * 2.f) * LENS_Y, 1.f}, RADIUS * 0.998f);
        places[(size_t{y} * WIDTH) + x] = {way[0], way[1], way[2], RADIUS * 0.998f};
      }
    }
    places[0] = {};  // the sky
    const ComPtr<ID3D12Resource> positions = gpu.Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    gpu.WriteTexture(positions.Get(), places.data(), sizeof(Colour));
    const ComPtr<ID3D12Resource> picture = gpu.Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto look = [&](Cache* cache, gpu::Pass* view, uint32_t number) {
      cache->Start(view, view, {}, REMIX);
      cache->BindMore(view, {{"positions", {.resource = positions.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                             {"bounce", {.resource = picture.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}}});
      gpu.Set(view, "Settings", "frame", frame++);
      gpu.Set(view, "Paths", "bounce_width", WIDTH);
      gpu.Set(view, "Paths", "bounce_height", HEIGHT);
      gpu.Set(view, "Paths", "bounce_scale", 1u);
      gpu.Set(view, "Paths", "bounce_range", 50.f);
      gpu.Set(view, "Paths", "path_bounces", 2u);
      gpu.Set(view, "Paths", "sharc_flags", REMIX.flags | (number << SHARC_VIEW_SHIFT));
      gpu.Dispatch(view, WIDTH / 8, HEIGHT / 8, 1);
      gpu.Execute();  // the copy in ReadTexture waits for nothing in its own list
      return gpu.ReadTexture<Colour>(picture.Get());
    };
    const auto share = [](const std::vector<Colour>& seen, const Colour& colour) {
      return static_cast<double>(std::ranges::count(seen, colour)) / static_cast<double>(seen.size());
    };
    constexpr Colour BLACK = {};
    constexpr Colour RED = {1.f, 0.f, 0.f, 0.f};
    constexpr Colour GREEN = {0.f, 1.f, 0.f, 0.f};
    constexpr Colour BLUE = {0.f, 0.f, 1.f, 0.f};
    const double sky = 1.0 / static_cast<double>(places.size());
    // How far the cells' light is from the room's (1, shown as 1 / 2), and how much of the wall has none.
    const auto light_seen = [&](gpu::Pass* view) {
      double light = 0.0;
      size_t lit = 0;
      for (const Colour& texel : look(&closed_cache, view, SHARC_VIEW_LIGHT)) {
        lit += (texel[0] > 0.f) ? 1 : 0;
        light += (texel[0] > 0.f) ? texel[0] : 0.0;
      }
      return std::pair{light / static_cast<double>(std::max<size_t>(lit, 1)), static_cast<double>(lit) / static_cast<double>(places.size())};
    };
    gpu::Pass view = view_of({});
    closed_cache.Start(&shipped, &resolve, room_a, REMIX);
    settle(&closed_cache, 200);
    const auto [light, lit] = light_seen(&view);
    Report(std::abs(light - 0.5) < 0.01 && lit > 0.98, std::format("the cells' light: {:.4f} on {:.4f} of the wall, known 0.5", light, lit));
    const std::vector<Colour> searches = look(&closed_cache, &view, SHARC_VIEW_SEARCHES);
    const std::vector<Colour> cells = look(&closed_cache, &view, SHARC_VIEW_CELLS);
    Report(share(searches, BLUE) > 0.95 && share(searches, RED) < 0.02, std::format("the searches of a small cache: {:.4f} at the first place, {:.4f} red", share(searches, BLUE), share(searches, RED)));
    // A cell's colour is its own: as many colours as cells the camera sees, and next to a texel mostly the same.
    size_t same = 0;
    for (size_t index = 1; index < cells.size(); ++index) same += (cells[index] == cells[index - 1]) ? 1 : 0;
    const std::set<Colour> colours(cells.begin(), cells.end());
    const size_t kept = closed_cache.Read().size();
    Report(colours.size() > kept / 16 && colours.size() <= kept * 2 && static_cast<double>(same) / static_cast<double>(cells.size()) > 0.95,
           std::format("the cells: {} colours, {} cells kept, {:.4f} of the texels as the one before", colours.size(), kept, static_cast<double>(same) / static_cast<double>(cells.size())));
    // The places, by the keys themselves [NV: SHARC include\HashGridCommon.h:360-379: columns of 16 places, 8 texels each].
    const auto places_wrong = [&](gpu::Pass* pass) {
      const std::vector<Colour> shown = look(&closed_cache, pass, SHARC_VIEW_PLACES);
      const std::vector<uint64_t> keys = closed_cache.Keys();
      size_t wrong = 0;
      size_t filled = 0;
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const size_t place = ((x / 8 / 16) * (HEIGHT / 8) * 16) + (size_t{y} / 8 * 16) + (x / 8 % 16);
          const bool full = x % 8 < 7 && y % 8 < 7 && place < keys.size() && keys[place] != 0;
          filled += full ? 1 : 0;
          wrong += ((shown[(size_t{y} * WIDTH) + x] != BLACK) != full) ? 1 : 0;
        }
      }
      return std::pair{wrong, filled};
    };
    const auto [wrong, filled] = places_wrong(&view);
    Report(wrong == 0 && filled > 0, std::format("the places: {} texels filled, {} not as the keys", filled, wrong));
    // One ray from the ball's wall lands evenly on the ball: through its hole as often as the hole is large. A path ends on the wall all the same
    // where the roulette stopped it before (rt_path.hlsli RouletteEnds: a surface of 0.35, the first number's share of 24 is under its bound).
    const double stopped = std::pow(0.85 - std::sqrt(0.35), 2.0);
    const double one_ray = s + ((1.0 - s) * stopped);
    open_cache.Clear();
    const std::vector<Colour> empty = look(&open_cache, &view, SHARC_VIEW_HEAT);
    Report(std::abs(share(empty, GREEN) - one_ray) < 0.003 && std::abs(share(empty, RED) - (1.0 - one_ray)) < 0.003 && share(empty, BLACK) >= sky,
           std::format("the rays without a cell: {:.4f} one, {:.4f} more, known {:.4f} and {:.4f}", share(empty, GREEN), share(empty, RED), one_ray, 1.0 - one_ray));
    const std::vector<Colour> known = look(&closed_cache, &view, SHARC_VIEW_HEAT);
    Report(share(known, GREEN) > 0.8, std::format("the rays with the cells: {:.4f} one", share(known, GREEN)));
    closed_cache.Clear();
    // SHaRC ends a search at the third empty place [NV: SHARC include\SharcCommon.h:134-135], where her picture is yellow.
    constexpr Colour YELLOW = {1.f, 1.f, 0.f, 0.f};
    const double nothing_there = share(look(&closed_cache, &view, SHARC_VIEW_SEARCHES), YELLOW);
    Report(nothing_there >= 1.0 - (2 * sky), std::format("the searches of an empty cache: {:.6f} yellow", nothing_there));

    closed_cache.Start(&shipped, &resolve, room_a, REMIX);
    settle(&closed_cache, 200);
    gpu::Pass turned = view_of({{"surface_point.face_normal, records", "-surface_point.face_normal, records"}});
    const double turned_lit = light_seen(&turned).second;
    Report(turned_lit < 0.5, std::format("fault \"the cells asked by the other side\" caught: {:.4f} of the wall", turned_lit));
    gpu::Pass miscounted = view_of({{"path_rays > 1u", "path_rays > 2u"}});
    const double one = share(look(&open_cache, &miscounted, SHARC_VIEW_HEAT), GREEN);
    Report(std::abs(one - one_ray) > 0.003, std::format("fault \"two rays shown as one\" caught: {:.4f}, known {:.4f}", one, one_ray));
    gpu::Pass shifted = view_of({{"HashGridDebugOccupancy(id.xy,", "HashGridDebugOccupancy(id.yx,"}});
    Report(places_wrong(&shifted).first > 0, "fault \"the places' rows as columns\" caught");
    std::printf("[%.1f s]\n", seconds());
  }
  if (parts.find('J') != std::string::npos) {
    // RTX Remix's one dispatch (Radiance Cache Updates at 32,768): rt_path.cs_6_5.hlsl with the update's rows in front, against (A) the same
    // kernel in two dispatches, bit for bit, and (B) the two kernels every other number runs.
    using Colour = std::array<float, 4>;
    using Sums = std::map<uint64_t, std::array<uint32_t, 4>>;
    enum class Order : uint8_t { ONE_PASS, ONE_KERNEL, PATHS_FIRST, UPDATE_FIRST };  // UPDATE_FIRST: the resolve in front of the paths
    struct Shot {
      uint32_t width = 480;
      uint32_t height = 270;
      std::array<uint32_t, 2> blocks = {198, 111};
      uint32_t field = 0;     // the checkerboard's
      uint32_t bounces = 1;
      uint32_t frames = 2;
      uint32_t dim = 0;       // so many frames with the torches at a hundredth
      Vector step = {};       // the camera's way a frame
      float scale = SCALE;
      uint32_t stale = 64;
      uint32_t flags = 0;     // the cache's
    };
    struct Seen {
      std::vector<Colour> light;
      Sums sums;  // the last frame's, by cell
      size_t doubles = 0;  // cells with a second key in that frame
      uint32_t records = 0;
      std::vector<double> means;  // each frame's light
    };
    struct Forms {
      gpu::Pass joined, paths, update;
    };
    const std::vector<std::string> filter = {"-D", "PATH_FIREFLY", "-D", "TARGET_D3D12", "-I", rtxpt};
    const auto paths_of = [&](const Files& files, std::vector<std::string> more = {}) {
      Files copied = files;
      copied["rt_path.cs_6_5.hlsl"];
      copied["rt_path.hlsli"];
      copied["rt_sharc_update.hlsli"];
      more.insert(more.end(), filter.begin(), filter.end());
      std::vector<std::string> flags = {"-T", "cs_6_6", "-I", helper, "-I", rtxdi, "-I", sharc, "-D", "SHARC", "-D", "SHARC_QUERY=1", "-D", "PATH_ONE_SAMPLE"};
      flags.insert(flags.end(), more.begin(), more.end());
      return gpu.Compile(copy_of(copied) + "\\rt_path.cs_6_5.hlsl", "main", flags);
    };
    const std::vector<std::string> both = {"-D", "SHARC_UPDATE=1", "-D", "SHARC_PROPAGATION_DEPTH=2"};
    Forms forms = {.joined = paths_of({}, both), .paths = paths_of({}), .update = update_of({}, REMIX.depth, false, false, {}, filter)};

    // What the camera sees of `triangles`.
    std::map<std::pair<uint32_t, uint32_t>, std::map<std::string, ComPtr<ID3D12Resource>>> stages;
    const auto show = [&](const std::vector<Triangle>& triangles, const Shot& shot, const Vector& camera) -> gpu::Views {
      const size_t texels = size_t{shot.width} * shot.height;
      std::vector<Colour> places(texels);
      std::vector<Colour> normals(texels);
      for (size_t index = 0; index < texels; ++index) {
        const Vector ray = {(((static_cast<float>(index % shot.width) + 0.5f) / static_cast<float>(shot.width) * 2.f) - 1.f) * LENS_X,
                            (1.f - ((static_cast<float>(index / shot.width) + 0.5f) / static_cast<float>(shot.height) * 2.f)) * LENS_Y, 1.f};
        float nearest = 1e30f;
        for (const Triangle& triangle : triangles) {
          const Vector face = Cross(Minus(triangle[1], triangle[0]), Minus(triangle[2], triangle[0]));
          const float way = Dot(Minus(triangle[0], camera), face) / Dot(ray, face);
          if (!(way > 0.f) || way >= nearest) continue;
          const Vector place = {camera[0] + (ray[0] * way), camera[1] + (ray[1] * way), camera[2] + (ray[2] * way)};
          bool inside = true;
          for (size_t corner = 0; corner < 3; ++corner) {
            inside = inside && Dot(Cross(Minus(triangle[(corner + 1) % 3], triangle[corner]), Minus(place, triangle[corner])), face) >= 0.f;
          }
          if (!inside) continue;
          nearest = way;
          const Vector normal = Sized(face, (Dot(face, ray) > 0.f) ? -1.f : 1.f);
          places[index] = {place[0], place[1], place[2], way * std::sqrt(Dot(ray, ray))};
          normals[index] = {normal[0], normal[1], normal[2], 0.f};
        }
      }
      std::map<std::string, ComPtr<ID3D12Resource>>& stage = stages[{shot.width, shot.height}];
      if (stage.empty()) {
        for (const char* name : {"positions", "guide_normals", "guide_albedo", "bounce", "light"}) stage[name] = gpu.Texture(shot.width, shot.height, DXGI_FORMAT_R32G32B32A32_FLOAT);
        gpu.WriteTexture(stage["guide_albedo"].Get(), std::vector<Colour>(texels, {0.5f, 0.5f, 0.5f, 1.f}).data(), sizeof(Colour));
        gpu.Execute();
      }
      gpu.WriteTexture(stage["positions"].Get(), places.data(), sizeof(Colour));
      gpu.Execute();
      gpu.WriteTexture(stage["guide_normals"].Get(), normals.data(), sizeof(Colour));
      gpu.Execute();
      gpu.WriteTexture(stage["bounce"].Get(), std::vector<Colour>(texels).data(), sizeof(Colour));  // a texel no path writes stays black
      gpu.Finish();
      gpu::Views views;
      for (const auto& [name, texture] : stage) views[name] = {.resource = texture.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
      return views;
    };
    const auto play = [&](Cache* cache, const std::vector<Triangle>& triangles, Order order, Forms* used, const Shot& shot, bool every_frame = false) {
      Seen seen;
      cache->Clear();
      cache->Hold(shot.blocks);
      const bool one_kernel = order == Order::ONE_PASS || order == Order::ONE_KERNEL;
      const std::vector<gpu::Pass*> passes = (one_kernel ? std::vector{&used->joined} : std::vector{&used->paths, &used->update});
      const uint32_t row_width = (shot.field != 0) ? (shot.width + 1) / 2 : shot.width;
      const uint32_t rows = SharcUpdateRows(shot.blocks[0] * shot.blocks[1], row_width);
      const uint32_t across = (row_width + 7) / 8;
      const uint32_t down = (shot.height + 7) / 8;
      constexpr Vector EYE = {0.0137f, 0.0211f, 0.0073f};  // off the room's middle: a ray along a border of cells falls in either by the last bit
      Vector camera = EYE;
      ComPtr<ID3D12Resource> bounce;
      for (uint32_t step = 0; step < shot.frames; ++step) {
        const Vector last_camera = camera;
        for (size_t axis = 0; axis < 3; ++axis) camera[axis] = EYE[axis] + (shot.step[axis] * static_cast<float>(step));
        if (step == 0 || step == shot.dim || shot.step != Vector{}) {
          const gpu::Views stage = show(triangles, shot, camera);
          bounce = stage.at("bounce").resource;
          cache->Show({.width = shot.width, .height = shot.height, .scale = shot.scale, .camera = camera, .last_camera = last_camera});
          for (gpu::Pass* pass : passes) {
            cache->Start(pass, &resolve, {}, {.flags = shot.flags});
            cache->BindMore(pass, stage);
            gpu.Set(pass, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_AMBIENT | PATH_LOCAL_LIGHTS);
            gpu.Set(pass, "Paths", "path_bounces", shot.bounces);
            gpu.Set(pass, "Paths", "path_samples", 1u);
            gpu.Set(pass, "Paths", "bounce_width", shot.width);
            gpu.Set(pass, "Paths", "bounce_height", shot.height);
            gpu.Set(pass, "Paths", "bounce_scale", 1u);
            gpu.Set(pass, "Paths", "bounce_field", shot.field);
            gpu.Set(pass, "Paths", "bounce_range", 100.f);
            gpu.Set(pass, "Paths", "sky_range", 100.f);
            gpu.Set(pass, "Paths", "neeat_firefly_threshold", 50.f);
            gpu.Set(pass, "Paths", "neeat_firefly_training", 0.5f);
          }
          gpu.Set(&resolve, "Paths", "sharc_stale_frames", shot.stale);
        }
        cache->ZeroCount();
        gpu.Execute();
        for (gpu::Pass* pass : {passes.front(), passes.back(), &resolve}) {
          cache->Numbered(pass, step);
          if (step < shot.dim) gpu.Set(pass, "Lights", "light_colours", std::array{Colour{0.01f * ONE_TORCH.lights[0], 0.01f * ONE_TORCH.lights[0], 0.01f * ONE_TORCH.lights[0], 0.f}});
        }
        const auto update = [&] { gpu.Dispatch(&used->update, (shot.blocks[0] + 7) / 8, (shot.blocks[1] + 7) / 8, 1); };
        const auto rest = [&] {
          if (step + 1 == shot.frames) {
            gpu.Execute();  // the copies wait for nothing in their own list
            seen.records = cache->Counted();
            std::tie(seen.sums, seen.doubles) = cache->Summed();
          }
          gpu.Dispatch(&resolve, ENTRIES / 256, 1, 1);
        };
        if (order == Order::ONE_PASS) {
          gpu.Dispatch(&used->joined, across, down + (rows / 8), 1);
          rest();
        } else if (order == Order::ONE_KERNEL) {
          gpu.Set(&used->joined, "Paths", "sharc_grid", 0u);
          gpu.Dispatch(&used->joined, across, down, 1);
          cache->Numbered(&used->joined, step);
          gpu.Dispatch(&used->joined, across, rows / 8, 1);
          rest();
        } else if (order == Order::PATHS_FIRST) {
          gpu.Dispatch(&used->paths, across, down, 1);
          update();
          rest();
        } else {
          update();
          rest();
          gpu.Dispatch(&used->paths, across, down, 1);
        }
        gpu.Execute();
        if (!every_frame && step + 1 != shot.frames) continue;
        seen.light = gpu.ReadTexture<Colour>(bounce.Get());
        double sum = 0.0;
        for (const Colour& texel : seen.light) sum += (double{texel[0]} + texel[1] + texel[2]) / 3.0;
        seen.means.push_back(sum / static_cast<double>(seen.light.size()));
      }
      return seen;
    };
    // (A) Nothing differs. (B) Bars set before the first run: the counts are the same; a cell's light is off by at most a unit a sample, which the
    // conversion cuts off, and 1e-4 of it; 0.1 % of the texels by more than 1e-3 of their light.
    const auto same = [](const Seen& a, const Seen& b) {
      return a.records == b.records && a.sums == b.sums && a.light.size() == b.light.size() && std::memcmp(a.light.data(), b.light.data(), a.light.size() * sizeof(Colour)) == 0;
    };
    struct Judged {
      int64_t records;      // more in the one pass
      size_t samples_off = 0;  // cells with another number of samples, or only in one of the two
      size_t cells_off = 0;    // cells with another light
      double texels_off = 0.0;
      bool Passed() const { return records == 0 && samples_off == 0 && cells_off == 0 && texels_off <= 0.001; }
      std::string Text() const { return std::format("{:+} records, {} cells with other samples, {} with other light, {:.4f} % of the texels", records, samples_off, cells_off, 100 * texels_off); }
    };
    const auto judge = [](const Seen& a, const Seen& b) {
      Judged judged = {.records = int64_t{a.records} - b.records};
      for (const auto& [key, sum] : b.sums) judged.samples_off += a.sums.contains(key) ? 0 : 1;
      for (const auto& [key, sum] : a.sums) {
        const auto other = b.sums.find(key);
        if (other == b.sums.end() || other->second[3] != sum[3]) {
          ++judged.samples_off;
          continue;
        }
        for (size_t channel = 0; channel < 3; ++channel) {
          if (std::abs(static_cast<double>(sum[channel]) - other->second[channel]) > (sum[3] & 0xFFFFu) + (1e-4 * sum[channel])) {
            ++judged.cells_off;
            break;
          }
        }
      }
      size_t off = 0;
      for (size_t index = 0; index < a.light.size(); ++index) {
        for (size_t channel = 0; channel < 3; ++channel) {
          if (!(std::abs(a.light[index][channel] - b.light[index][channel]) <= 1e-3f * std::abs(b.light[index][channel]))) {
            ++off;
            break;
          }
        }
      }
      judged.texels_off = static_cast<double>(off) / static_cast<double>(std::max<size_t>(a.light.size(), 1));
      return judged;
    };

    const std::vector<Triangle> room = MakeBox(true);
    const std::vector<Triangle> closed_room = MakeBox();
    const Scene room_scene = BuildScene(&gpu, room, OUTSIDE.cloth);
    // Its cloth fades: half of the pixels' rays go through, by the pixel's own number.
    const Scene fading_scene = BuildScene(&gpu, room, OUTSIDE.cloth, FADE_MARK | FADE_BY_NUMBER | (127u << FADE_SHARE_SHIFT));
    const Scene closed_room_scene = BuildScene(&gpu, closed_room);
    Cache room_cache(&gpu, &room_scene, OUTSIDE);
    Cache fading_cache(&gpu, &fading_scene, OUTSIDE);
    Cache dark_cache(&gpu, &closed_room_scene, ONE_TORCH);
    Lamps day = OUTSIDE;
    day.count = 0;
    Cache day_cache(&gpu, &room_scene, day);

    // Every block and every texel once.
    std::vector<Shot> shots;
    for (const std::array<uint32_t, 2>& size : {std::array{480u, 270u}, {961u, 541u}, {13u, 7u}}) {
      for (const uint32_t field : {0u, 1u, 2u}) {
        for (const std::array<uint32_t, 2>& blocks : {std::array{198u, 111u}, {279u, 157u}, {500u, 20u}}) {
          // More blocks than pixels: many start on a pixel's border, which the last bit of each kernel's arithmetic decides. A random place in the block has none.
          shots.push_back({.width = size[0], .height = size[1], .blocks = blocks, .field = field, .flags = (size[0] < blocks[0] && size[1] < blocks[1]) ? SHARC_RANDOM_PIXEL : 0u});
        }
      }
    }
    for (const Shot& shot : shots) {
      const Seen one = play(&room_cache, room, Order::ONE_PASS, &forms, shot);
      const Judged b = judge(one, play(&room_cache, room, Order::PATHS_FIRST, &forms, shot));
      const bool a = same(one, play(&room_cache, room, Order::ONE_KERNEL, &forms, shot));
      double samples = 0.0;
      for (const auto& [key, sum] : one.sums) samples += sum[3] & 0xFFFFu;
      Report(a && b.Passed() && samples > 0 && one.means.back() > 0.0,
             std::format("one pass, {} x {}{}, {} x {} updates: {} the same kernel in two; against the two kernels {} ({} records, {} cells, light {:.4f})", shot.width, shot.height,
                         (shot.field == 0) ? "" : std::format(" field {}", shot.field), shot.blocks[0], shot.blocks[1], a ? "as" : "NOT as", b.Text(), one.records, one.sums.size(), one.means.back()));
    }
    // 64 frames, whose light goes through the cells again and again.
    struct Kept {
      const char* name;
      Cache* cache;
      uint32_t bounces;
    };
    for (const auto& [name, cache, bounces] : {Kept{"three torches, sun and sky", &room_cache, 1}, Kept{"the same at Bounces 0", &room_cache, 0}, Kept{"sun and sky alone", &day_cache, 1},
                                               Kept{"a thing that fades", &fading_cache, 1}}) {
      const Shot shot = {.bounces = bounces, .frames = 64};
      const Seen one = play(cache, room, Order::ONE_PASS, &forms, shot);
      const bool a = same(one, play(cache, room, Order::ONE_KERNEL, &forms, shot));
      const Judged b = judge(one, play(cache, room, Order::PATHS_FIRST, &forms, shot));
      Report(a && b.Passed() && one.means.back() > 0.0, std::format("64 frames, {}: {} the same kernel in two; against the two kernels {} (light {:.4f})", name, a ? "as" : "NOT as", b.Text(), one.means.back()));
    }
    // The torch in a closed room goes up a hundred times, the cells holding a hit's whole light (else only its later bounces, its own is made
    // fresh): the paths meet it one frame after today's order, no later: each frame has the light of that order's frame before (the same cells, asked
    // by other rays: within 5 %), and the first has not yet its own. What light it has are hits without a cell, made fresh.
    {
      const Shot shot = {.width = 961, .height = 541, .blocks = {279, 157}, .bounces = 0, .frames = 8, .dim = 4, .flags = SHARC_WHOLE_LIGHT};
      const std::vector<double> one = play(&dark_cache, closed_room, Order::ONE_PASS, &forms, shot, true).means;
      const std::vector<double> two = play(&dark_cache, closed_room, Order::UPDATE_FIRST, &forms, shot, true).means;
      const auto as = [](double a, double b) { return std::abs((a / b) - 1.0) <= 0.05; };
      Report(as(one[5], two[4]) && as(one[6], two[5]) && as(one[7], two[6]) && !as(one[4], two[4]) && !as(one[5], two[5]),
             std::format("a torch 100 times as bright from frame 4 on: two passes {:.5f} {:.5f} {:.5f}, one pass {:.5f} {:.5f} {:.5f}", two[3], two[4], two[5], one[4], one[5], one[6]));
      // Numbers, no bar: a cache just emptied, and a camera that goes 5 cm a frame.
      for (const uint32_t bounces : {0u, 1u}) {
        for (const bool moves : {false, true}) {
          const Shot walk = {.width = 961, .height = 541, .blocks = {279, 157}, .bounces = bounces, .frames = moves ? 24u : 6u, .step = {0.f, 0.f, moves ? 0.05f : 0.f}};
          const std::vector<double> joined = play(&room_cache, room, Order::ONE_PASS, &forms, walk, true).means;
          const std::vector<double> apart = play(&room_cache, room, Order::UPDATE_FIRST, &forms, walk, true).means;
          std::string text;
          for (size_t index = 0; index < joined.size(); ++index) text += std::format(" {:.3f}", joined[index] / apart[index]);
          std::printf("     Bounces %u, %s, one pass over two, by frame from an empty cache:%s\n", bounces, moves ? "5 cm a frame" : "still", text.c_str());
        }
      }
      // A cell whose first copy goes while its second lives has two for this one frame: the paths then meet the new, empty one.
      const Shot crowded = {.width = 961, .height = 541, .blocks = {558, 314}, .frames = 24, .step = {0.f, 0.f, 0.05f}, .scale = 300.f, .stale = 2};
      const Seen seen = play(&room_cache, room, Order::ONE_PASS, &forms, crowded);
      std::printf("     cells with two copies in a crowded cache: %zu of %zu\n", seen.doubles, seen.sums.size());
    }

    // Each fault in the joined kernel, on the shot that shows it.
    struct JoinedFault {
      const char* name;
      Files files;
      Shot shot;
      Cache* cache = nullptr;
      std::vector<std::string> flags = {};
    };
    const std::string thread = "  if (SharcOnePassThread(id.xy)) return;\n#endif\n";
    const std::vector<JoinedFault> joined_faults = {
        {"the rows not taken off", {{"rt_sharc_update.hlsli", {{"    id.y -= rows;\n", ""}}}}, {}, &room_cache},
        {"the paths' own number with the rows in it", {{"rt_path.cs_6_5.hlsl", {{thread + "  fade_pixel = id.xy;\n", "  fade_pixel = id.xy;\n" + thread}}}}, {}, &fading_cache},
        {"a thread past the row's end counts", {{"rt_sharc_update.hlsli", {{"id.x < row_width && ", ""}}}}, {.width = 961, .height = 541}, &room_cache},
        {"the row as wide as the picture on a checkerboard", {{"rt_sharc_update.hlsli", {{"(bounce_field != 0u) ? (bounce_width + 1u) / 2u : bounce_width;", "bounce_width;"}}}}, {.field = 1}, &room_cache},
        {"the update's threads as the paths'", {{"rt_sharc_update.hlsli", {{"    cache_path = true;\n", ""}}}}, {}, &room_cache},
        {"two torches a hit in the update", {{"rt_path.hlsli", {{"(CACHE_PATH || TORCH_REGIR) ? 1u", "TORCH_REGIR ? 1u"}}}}, {}, &room_cache},
        {"the update at the frame's firefly limit", {{"rt_neeat.hlsli", {{"(CACHE_PATH ? neeat_firefly_training : neeat_firefly_threshold)", "neeat_firefly_threshold"}}}}, {}, &room_cache},
        {"the paths' own factor on a cell's light", {}, {}, &room_cache, {"-D", "CONTROL_SHARC_READ_FACTOR_2"}},
    };
    for (const JoinedFault& fault : joined_faults) {
      std::vector<std::string> flags = both;
      flags.insert(flags.end(), fault.flags.begin(), fault.flags.end());
      Forms broken = {.joined = paths_of(fault.files, flags)};
      const Judged judged = judge(play(fault.cache, room, Order::ONE_PASS, &broken, fault.shot), play(fault.cache, room, Order::PATHS_FIRST, &forms, fault.shot));
      Report(!judged.Passed(), std::format("fault \"{}\" caught: {}", fault.name, judged.Text()));
    }

    // What this room does not reach, by the text: the votes for NEE-AT's lights and the textures' coarser level belong to one kind of path each; the
    // host empties the count in front of the dispatch, whichever it is, and resolves and copies the count behind it.
    const auto kept_apart = [](const std::string& votes, const std::string& hits, const std::string& host) {
      const auto after = [&](size_t at, const char* what) { return (at == std::string::npos) ? at : host.find(what, at); };
      const auto once = [](const std::string& text, const char* what) {
        const size_t at = text.find(what);
        return at != std::string::npos && text.find(what, at + 1) == std::string::npos;
      };
      const size_t resolves = host.find("const auto resolve_sharc = [&] {");
      const size_t barrier = after(resolves, "list->ResourceBarrier(1, &uav_barrier);");
      const size_t resolved = after(barrier, "list->Dispatch(SHARC_ENTRIES / SHARC_RESOLVE_THREADS, 1, 1);");
      const size_t counted = after(resolved, "list->CopyBufferRegion(sharc_records_readback_.Get(), place * sizeof(uint32_t), sharc_records_.Get()");
      const size_t updates = after(counted, "          if (sharc_updates) {\n");
      const size_t emptied = after(updates, "list->WriteBufferImmediate(1, &none, nullptr);");
      const size_t apart = after(emptied, "            if (!sharc_joined) {\n");
      const size_t traced = after(apart, "dispatch_hits(hits_build(path_state), paths_launch[0], paths_launch[1] + sharc_rows, paths_in_lines);");
      const size_t behind = after(traced, "          if (sharc_joined) {\n            resolve_sharc();\n");
      return once(votes, "if (!CACHE_PATH && light_sampler.IsTemporalFeedbackRequired())") && once(hits, "const float bias = CACHE_PATH ? (frame.level_bias + 1.f) : frame.level_bias;")
             && behind != std::string::npos && behind - traced < 300;
    };
    const std::string votes = text_of(helper + "\\rt_neeat.hlsli");
    const std::string hits = text_of(helper + "\\rt_material_hits.hlsli");
    const std::string host = text_of(helper + "\\rt_d3d12.hpp");
    Report(kept_apart(votes, hits, host), "votes, levels, the count and the resolve, by the text");
    const auto without = [](std::string text, const std::string& what, const std::string& by, size_t from = 0) {
      const size_t at = text.find(what, from);
      if (at == std::string::npos) gpu::Fail("not in the text: " + what);
      return text.replace(at, what.size(), by);
    };
    const size_t resolver = host.find("const auto resolve_sharc = [&] {");
    Report(!kept_apart(without(votes, "!CACHE_PATH && ", ""), hits, host), "fault \"the update votes\" caught");
    Report(!kept_apart(votes, without(hits, "CACHE_PATH ? (frame.level_bias + 1.f)", "true ? (frame.level_bias + 1.f)"), host), "fault \"the update's level on the paths' hits\" caught");
    Report(!kept_apart(votes, hits, without(without(host, "          if (sharc_joined) {\n            resolve_sharc();\n          }\n", "", resolver), "dispatch_hits(hits_build(path_state), paths_launch[0], paths_launch[1] + sharc_rows, paths_in_lines);",
                                            "resolve_sharc();\n          dispatch_hits(hits_build(path_state), paths_launch[0], paths_launch[1] + sharc_rows, paths_in_lines);", resolver)),
           "fault \"the resolve in front of the paths\" caught");
    Report(!kept_apart(votes, hits, without(host, "list->CopyBufferRegion(sharc_records_readback_.Get(), place", "// (", resolver)), "fault \"the count not copied\" caught");
    Report(!kept_apart(votes, hits, without(host, "list->WriteBufferImmediate(1, &none, nullptr);", "", resolver)), "fault \"the count not emptied\" caught");
    std::printf("[%.1f s]\n", seconds());
  }
  std::printf("%d failure(s), %.1f s\n", failures, seconds());
  return (failures == 0) ? 0 : 1;
}
