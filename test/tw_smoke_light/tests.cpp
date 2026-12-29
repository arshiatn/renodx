/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch light for smoke: the store of light in space, the helper's own pass (dlaa_helper/rt_smoke_light.hlsl) on the graphics card, and
// the smoke's own reader (rt_smoke_light.hlsli), which adds up the torches at the puff and takes the share that arrives out of the store.
// Both against sums of the processor's own. Parts 2, 3, 6, 7 and 8 judge the store's own light (probe.hlsl Puffs, read as RTX Remix
// reads it, moved by up to 2.5 cells), 4 and 9 to 12 the smoke's reader.
// 1. the torches' grid (rt_light_list.hpp): each cell holds the torches whose circle meets it, in the list's order, and no place has a
//    torch in reach that its cell lacks;
// 2. 300 torches of a town, a wall that hides half of them, 64 puffs of smoke 20 m and farther from a still camera: each puff's mean
//    is the processor's within 3 standard errors + 1 %, all 64 together within 1 %. Judged like 3 on a store without its roundings
//    (32-bit floats, the age in 16 bits), which the processor's sum does not know; the shipped formats (half floats, 8 bits) are
//    reported;
// 3. a camera that turned and moved for 639 frames, in the frame it comes to stand: the same bars, against NVIDIA's average along that
//    way (a read between the cells in every frame spreads the light); the processor's own number says how far that is from part 2's. The
//    processor has the card's two rules of so long a walk: each cell its own age, and a smooth read's place in steps of 1 / 256 cell, which add
//    up where the picture hardly moves down (on paper up to 3 % of a puff's light). Outside: the memory read by loads has the same bars to keep;
// 4. without a store the smoke has the listed lights' light; 5. two runs leave the same bytes;
// 6. a fast turn, 90 degrees in 30 frames, in the frame it ends: the bars of 3, with cells of every age from 0 to 30 frames;
// 7. RT_DI_RESET in one frame: the store is to the byte one that began there;
// 8. torches above NVIDIA's brightness limit: each point's light held at it with its hue kept, the bars of 2, in a store of 32-bit
//    floats. At the limit most of a cell's frames bring the same light and a few far less; an average in half floats [NV: RTX Remix's
//    store too] takes the few in and rounds the many small steps back away (a step is 1 / 133 of what is missing): the half store's
//    distance is reported, not judged.
// 9. the table of the torches (dlaa_bridge.h RT_SMOKE_*) by the reader's own words: every start, and at 4,096 places the light of every torch
//    in reach; without a torch 0. The helper's copies into it, and a grid kept from the frame before, are the play's (glr1's chain);
// 10. the light at the very place: "wrong place" = the sum over the puffs of |what they get - what arrives there| over the sum of what
//    arrives there. Part 2's puffs: at most 5 % for a standing camera, 8 % in the frame the fast turn ends, all light within 3 %; the old
//    reader in the same store is a planted fault: over those 5 %;
// 10b. the shadow: 64 puffs 1 to 7 m from the wall that lose at least 30 % of their light to it. The share, sum over sum, is the
//    processor's walk's within 3 standard errors + 1 % of all light, all together within 1 %, for a standing camera and in the frame the
//    fast turn ends; against the light at the very place at most 20 % standing, 45 % in that frame; 10, 30 and 90 frames later reported;
// 11. the ground: the same torches 2.5 to 4 m over a flat ground (its record RECORD_GROUND, its front down, as the game winds it), no wall,
//    64 puffs 0.3 to 3 m over it: every share at least .999 (both averages rounded to a half's 11 bits, 2^-11 each) in the shipped formats,
//    standing and in the frame the fast turn ends (planted: the light kept as red, green and blue, whose three roundings are not the whole
//    light's one). A torch 2 m under the ground
//    alone: at most .01 of it 4 to 6 m above it, standing;
// 12. the ends: past the side the edge's share, behind the camera all, within .001; a table that is not whole: the listed lights times the
//    share; without a store the listed lights' own light within a float's rounding; two runs the same bits; a place with 60 torches has all 60.
// 14. the pass alone on a dark store of full age with a lit box of 4 x 20 x 20 cells, without torches, 30 frames, the fading taken out. A
//    camera that stands: each cell keeps its own to .0001. The total light over many frames: a camera that walks a quarter of a cell a frame
//    sideways leaves it within 2 % (on paper +0.2 to +0.9 % with NVIDIA's bound, +11 % cut at 0 alone); a quarter of a cell in all three
//    directions: within 1 % of the processor's own walk with the same bound, cell by cell together within 5 % (on paper the light still
//    grows by 6 %, cut at 0 alone by 16 %). In all of it no cell is brighter than the box was.
// 19. every second torch infinite in one frame: 600 frames later the light and the share are within 1 % of the same frames' without them
//    (planted: no guard; the guard on the light alone, which leaves the share not a number). In that frame itself no puff is brighter than
//    without them: the 600 frames forget a flash of up to 5 times the light (planted: such a cell's light held at the brightness limit).
// The bound has no walk by shares (it hangs on the neighbours), so parts 3, 6 and 10b judge a turn on a copy of the pass whose sharp read
// is not cut at all; the pass as shipped is judged by part 14 and against the light at the very place (10, 10b, 11).
// 22. Grass in Ray Tracing (R-2509): the wall as grass (placed, swaying) at Every Ray leaves the solid wall's bytes, as a still copy of
//     swaying grass the open store's.
// 15. the sun's share (Sun, a run of its own: the sixth argument "sun").
// 16. the store and the torches' grid as the smoke on the paths' and the reflections' rays reads them (PathSmoke, a run of its own: "paths"): a
//    ramp of the torches' light by the depth at 1,000 places within half a cell, the sun's quarter; nothing counted: all of it; outside the store
//    none; a store of the sun alone; the sum over the grid's torches within .001 of the processor's, from two eyes; the near plane as
//    dlaa_bridge.h VolumeNear's within .0001. Planted: the other set, the store's word one place too early.
// 17. a card's light on such a ray (CardLight, a run of its own: "cards"): two cards of smoke, one of a flame, one 30 m past the store's side and
//    one behind the camera, against the game's own pixel shader 0xACE33D5D (game_card.hpp), whose cards the processor lays over each other by
//    distance: each card's mean within 3 %. One torch, the ambient cube's mean over every side, the sun, no fog; the pictures at least a fifth
//    opaque, as below that the game's shader goes over to its unlit colour. Planted: the smoke weighed by what it blocks (its picture's opacity twice), the torch's whole light
//    outside the store, the sky at each ray's own axis, the sky from above alone.
// 21. real torches in the store (RealTorches, a run of its own: "real"). A1 the store alone on light cells that the processor filled, eight torches,
//    a wall and the ground, the thickest tenth of the weathers: the mean light and the samples of 64 cells are the processor's within 3 standard errors
//    + 1 %, each colour together within 1 %. A2 the light cells' four passes before it, 300 torches, no wall: the same bars against every torch. A3 at
//    a lamp in half floats: every cell's one sample within 1 % of its brightest colour, none past the last light cell, nothing without an end. A4 the smoke in view and on rays
//    reads known values back within .001, a ray's card its 2.5 cells of move aside; before the near plane the listed torches to the bit, past the
//    sides the edge's in view and none on rays, past the end none. RealTown ("town"), a report without bars: a town with houses, the light cells in
//    NVIDIA's three forms, the store's memory and hers, torches put out. A7 the torches out of the list, the light cells' picks as they were: no light at all.
// 20. the fog before a puff (FogBefore, a run of its own: "fog"; rt_smoke_fog.hlsli): 4,096 puffs 5 to 1,200 m away in 16 frames and 16 weathers (at
//    Fog Strength 1, .5 and 2), in a store of 48 slices and of 256 with smooth values: the torches' light and the sun's share within half a step of an 8-bit picture of the processor's
//    own walk with the same random numbers; a store of either light alone; switched off nothing. The mean of 4,096 frames against 16,384 walks of the
//    processor's own numbers within 4 standard errors + .001. Planted: the half slice, the points' spacing, their weights, the way for the depth, the
//    ages' turn, the fog past the store, the walk without Fog Strength, one frame's numbers in all. One frame's jumps are told, without a bar.
// All of 1 to 12 at High; 13. parts 10, 10b and 11 at Medium and at Ultra too, 10b at most 50 % and 15 % for a standing camera.
// The bars of the walks know no count of slices: the processor's sum goes over the store's own cells (VolumeCells).
// The rays to the nearest hit light the cells as the rays to any hit did: the same bits.
// Planted faults: the age stored / 255 in the shipped formats: a read between the cells rounds it in every frame of the turn, so it runs
// slow against an age in 16 bits; twice as coarse a step, 2.2 times as slow around one puff in a processor's model of the pass. Bar: 1.25 times. Judged by
// the ages, for how far the light shows them hangs on the torches; the same in the store alone, a grid of the first 32 torches, a reader whose slices are even, a reader that counts 64 slices, the ray's torch without its share, last frame's camera
// left out while it turns, a cell new to the picture that takes the history at the picture's edge, the reset left out, the limit on
// each colour by itself. For the share: a history moved by RTX Remix's 0.025 cells (in part 14: the
// sharp read hardly shows it in the light), the share left at 1, the light without shadows counted
// only where a ray arrives, a ray from under the ground counted as shadow, the ground's side turned round, torches read as places of
// the world, 32 torches a place. For the memory: the smooth read put back, the slices' shares turned round, the bound left out (cut at 0 alone).
#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <random>
#include <map>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/rt_light_list.hpp"
#include "../../src/games/twattila/hit_textures.h"
#include "../tw_fog_march/cells_reference.hpp"
#include "../tw_haze_curve.hpp"
#include "../tw_planted.hpp"
#include "../tw_rt_neeat/gpu.hpp"
#include "../tw_smoke_scene.hpp"
#include "./game_card.hpp"

namespace {

namespace bridge = twattila::dlaa_bridge;
using twattila::dlaa_helper::GridTorch;
using twattila::dlaa_helper::TORCH_GRID_CELL;
using twattila::dlaa_helper::TORCH_GRID_CELLS;

using Vector = std::array<double, 3>;
using Cells = std::array<uint32_t, 3>;  // across, down, slices
using Four = std::array<float, 4>;
struct Box {
  Cells first;
  Cells size;
};
using Rows = std::array<float, 16>;

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr double NEAR_PLANE = 0.3;
constexpr double FAR_PLANE = 6000.;
constexpr double TAN_HALF_HEIGHT = 0.5;
constexpr size_t PUFFS = 64;
constexpr float GLOW = 1.7f;                     // the glow slider
constexpr double SMOKE_TORCH_LEVEL = 0.886226925;  // rt_smoke_light.hlsli
constexpr float DIFFUSE_SCALE = 0.004f;
constexpr uint32_t HISTORY_FRAMES = 128;  // rt_smoke_light.hlsli
constexpr double HISTORY_OFFSET = 5.;
constexpr double SAMPLER_STEPS = 256.;  // a smooth read's place within a cell [Microsoft: d3d12.h D3D12_SUBTEXEL_FRACTIONAL_BIT_COUNT 8]
constexpr double BRIGHTEST = 1000.;  // the light x the sun's diffuse scale
constexpr uint32_t TURN_FRAMES = 639;
constexpr double TURN = 0.0025;  // radians a frame, about a cell
constexpr uint32_t FAST_FRAMES = 30;
constexpr double FAST_TURN = 0.05235987755982988;  // 3 degrees
constexpr uint32_t FAST_RUNS = 32;
constexpr float LIMIT_SCALE = 40.f;  // the limit at 25, below most puffs' light
constexpr bool SHARP = true;             // the pass reads its memory by Catmull-Rom
constexpr uint32_t PLACES = 1u << 20u;  // a puff, the processor's
// Part 14's lit box, the cells followed around it, and its frames.
constexpr Box LIT = {{118, 58, 80}, {4, 20, 20}};
constexpr Box REGION = {{96, 44, 66}, {48, 48, 48}};
constexpr uint32_t DRIFT_FRAMES = 30;
constexpr double SMALLEST = 1e-8;       // the least weight of a cell the processor follows
constexpr uint32_t WARM_FRAMES = 640;
constexpr uint32_t BATCH_FRAMES = 384;
constexpr uint32_t FIRST_FRAME = 1000;
constexpr size_t LISTED_ROOM = 32768;  // rt_scene.hlsli
constexpr uint32_t STARTS = (TORCH_GRID_CELLS * TORCH_GRID_CELLS) + 1;
constexpr uint32_t ENTRY_ROOM = bridge::RT_SMOKE_ENTRIES;
constexpr uint32_t RECORD_GROUND = 32;  // rt_scene.hlsli

int failures = 0;
void Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
}

double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
double Luminance(const Vector& colour) { return Dot(colour, {0.2126, 0.7152, 0.0722}); }

std::string Text(const std::string& path) {
  std::ifstream stream(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(stream)), {});
  std::erase(text, '\r');
  if (text.empty()) gpu::Fail("no " + path);
  return text;
}

struct Camera {
  Vector eye = {};
  Vector forward = {};
  Vector right = {};
  Vector up = {};
  Camera() = default;
  Camera(const Vector& eye, double yaw, double pitch)
      : eye(eye),
        forward{std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)},
        right{std::cos(yaw), 0., -std::sin(yaw)},
        up{-std::sin(yaw) * std::sin(pitch), std::cos(pitch), -std::cos(yaw) * std::sin(pitch)} {}
  static constexpr double ScaleY() { return 1. / TAN_HALF_HEIGHT; }
  static constexpr double ScaleX() { return ScaleY() * HEIGHT / WIDTH; }
  // The registers a game sends: clip = (dot((place, 1), row 0), ...), for places as seen from `from`.
  Rows Registers(const Vector& from) const {
    const Vector offset = {from[0] - eye[0], from[1] - eye[1], from[2] - eye[2]};
    const double depth_scale = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    Rows rows = {};
    const auto row = [&](size_t index, const Vector& axis, double scale, double constant) {
      for (size_t column = 0; column < 3; ++column) rows[(index * 4) + column] = static_cast<float>(axis[column] * scale);
      rows[(index * 4) + 3] = static_cast<float>((Dot(axis, offset) * scale) + constant);
    };
    row(0, right, ScaleX(), 0.);
    row(1, up, ScaleY(), 0.);
    row(2, forward, depth_scale, -NEAR_PLANE * depth_scale);
    row(3, forward, 1., 0.);
    return rows;
  }
  // Across the picture, down it, and the view depth.
  Vector Seen(const Vector& place) const {
    const Vector way = {place[0] - eye[0], place[1] - eye[1], place[2] - eye[2]};
    const double depth = Dot(way, forward);
    return {(Dot(way, right) * ScaleX() / depth * 0.5) + 0.5, 0.5 - (Dot(way, up) * ScaleY() / depth * 0.5), depth};
  }
  Vector Place(double across, double down, double depth) const {
    const double to_right = ((across * 2.) - 1.) * depth / ScaleX();
    const double to_top = (1. - (down * 2.)) * depth / ScaleY();
    Vector place = {};
    for (size_t axis = 0; axis < 3; ++axis) place[axis] = eye[axis] + (forward[axis] * depth) + (right[axis] * to_right) + (up[axis] * to_top);
    return place;
  }
};

struct Torch {
  Vector place = {};
  double reach = 0.;
  Vector colour = {};
  bool linear = false;
};

struct Triangle {
  std::array<Vector, 3> corners;
  bool ground = false;
};

struct Town {
  std::vector<Torch> torches;
  double wall = 0.;     // the plane x = wall
  bool ground = false;  // instead of it the ground, the plane y = 0
  Vector eye = {};      // where the camera comes to stand
  double pitch = -0.02;
  Vector back = {0., 0.004, -0.03};  // where it was a frame before, metres
  // The camera `before` frames before it stands: it turns, walks beside the wall and sinks.
  Camera CameraAt(double before, double turn = TURN) const { return {{eye[0] + (before * back[0]), eye[1] + (before * back[1]), eye[2] + (before * back[2])}, 0.12 - (before * turn), pitch}; }
  std::vector<Vector> puffs;
  std::vector<Vector> shaded;  // part 10b's
  // Part 15's: the way to the sun, its disk's radius (tan), all that stands in its way (none: no such part) and the ground's height at a z.
  Vector sun = {};
  double softness = 0.;
  std::vector<Triangle> solids;
  std::function<double(double)> height_at;

  // How many `way`s ahead of `from` the nearest triangle is [Moeller and Trumbore 1997]; 1e30: none.
  double Meets(const Vector& from, const Vector& way) const {
    const auto cross = [](const Vector& a, const Vector& b) { return Vector{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; };
    const auto less = [](const Vector& a, const Vector& b) { return Vector{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
    double nearest = 1e30;
    for (const Triangle& triangle : solids) {
      const Vector one = less(triangle.corners[1], triangle.corners[0]);
      const Vector two = less(triangle.corners[2], triangle.corners[0]);
      const Vector across = cross(way, two);
      const double turn = Dot(one, across);
      if (std::abs(turn) < 1e-12) continue;
      const Vector off = less(from, triangle.corners[0]);
      const double u = Dot(off, across) / turn;
      if (u < 0. || u > 1.) continue;
      const Vector down = cross(off, one);
      const double v = Dot(way, down) / turn;
      if (v < 0. || u + v > 1.) continue;
      const double along = Dot(two, down) / turn;
      if (along > 1e-9) nearest = std::min(nearest, along);
    }
    return nearest;
  }
  // 1 in the sun, 0 in shadow (three times, so that its brightness is itself); w 1 for a sample, 0 under the ground.
  std::array<double, 4> Sunlit(const Vector& at) const {
    if (at[1] < height_at(at[2])) return {};
    Vector way = sun;
    if (softness > 0.) {
      // A point of the disk by the place's own bits.
      std::mt19937_64 random(std::bit_cast<uint64_t>(at[0]) ^ (std::bit_cast<uint64_t>(at[1]) << 1u) ^ (std::bit_cast<uint64_t>(at[2]) << 2u));
      const auto even = [&] { return static_cast<double>(random() >> 11u) * 0x1p-53; };
      const double radius = softness * std::sqrt(even());
      const double angle = 6.283185307179586 * even();
      // The sun stands in the plane x-y or y-z here: the axis across it, and the one square to both.
      const Vector side = (sun[2] == 0.) ? Vector{0., 0., 1.} : Vector{1., 0., 0.};
      const Vector up = {(side[1] * sun[2]) - (side[2] * sun[1]), (side[2] * sun[0]) - (side[0] * sun[2]), (side[0] * sun[1]) - (side[1] * sun[0])};
      for (size_t axis = 0; axis < 3; ++axis) way[axis] += radius * ((side[axis] * std::cos(angle)) + (up[axis] * std::sin(angle)));
    }
    const double lit = (Meets(at, way) < 1e30) ? 0. : 1.;
    return {lit, lit, lit, 1.};
  }

  // One torch's light at a place, with `shadowed` dark where the wall stands between.
  double Arriving(const Torch& torch, const Vector& at, bool shadowed) const {
    if (shadowed && !ground && (torch.place[0] < wall) != (at[0] < wall)) return 0.;
    const Vector way = {torch.place[0] - at[0], torch.place[1] - at[1], torch.place[2] - at[2]};
    if (Dot(way, way) >= torch.reach * torch.reach) return 0.;
    const double left = 1. - (std::sqrt(Dot(way, way)) / torch.reach);
    return torch.linear ? left : (left * left);
  }
  Vector Light(const Vector& at, size_t first = 0, size_t last = SIZE_MAX, bool shadowed = true) const {
    Vector light = {};
    for (size_t index = first; index < std::min(last, torches.size()); ++index) {
      const double share = Arriving(torches[index], at, shadowed);
      for (size_t axis = 0; axis < 3; ++axis) light[axis] += torches[index].colour[axis] * share;
    }
    return light;
  }
};

// `file`: a town's torches, 8 floats each (place, reach, colour, falloff); without it 300 of our own.
std::vector<Torch> Torches(const std::string& file) {
  std::vector<Torch> torches;
  if (!file.empty()) {
    const std::string bytes = [&] {
      std::ifstream stream(file, std::ios::binary);
      return std::string((std::istreambuf_iterator<char>(stream)), {});
    }();
    std::vector<std::array<float, 8>> rows(bytes.size() / 32);
    std::memcpy(rows.data(), bytes.data(), rows.size() * 32);
    for (const auto& row : rows) torches.push_back({{row[0], row[1], row[2]}, row[3], {row[4], row[5], row[6]}, row[7] != 0.f});
  } else {
    std::mt19937 random(1);
    std::uniform_real_distribution<double> even(0., 1.);
    for (int index = 0; index < 300; ++index) {
      const double kind = even(random);
      const double reach = (kind < 0.6) ? 10.8 : (kind < 0.9) ? 4.1 : 80.;
      const double level = (reach == 10.8) ? 574. : (reach < 6.) ? 4000. : 800.;
      const double x = 400. + (240. * even(random));
      const double y = 30. + (6. * even(random));
      const double z = -700. + (300. * even(random));
      torches.push_back({{x, y, z}, reach, {level, level * (0.5 + (0.3 * even(random))), level * (0.1 + (0.3 * even(random)))}, index % 5 == 0});
    }
  }
  if (torches.size() < 100) gpu::Fail("too few torches");
  return torches;
}

// 64 places in the picture of the standing camera, `from` to `to` metres deep and evenly over it, away from the picture's edges, each as
// `near_torch` puts it beside a torch (none: not there).
template <typename Place>
std::vector<Vector> Puffs(const Town& town, double from, double to, uint32_t seed, const Place& near_torch) {
  const Camera camera = town.CameraAt(0.);
  const Cells cells = bridge::VolumeCells(bridge::RT_VOLUME_HIGH, WIDTH, HEIGHT);
  const Vector margin = {16. / cells[0], 16. / cells[1], 0.};
  std::mt19937 random(seed);
  std::vector<Vector> puffs;
  for (size_t puff = 0; puff < PUFFS; ++puff) {
    for (int attempt = 0;; ++attempt) {
      if (attempt == 2000000) gpu::Fail("no place for a puff");
      const bool banded = attempt < 200000;
      const std::optional<Vector> place = near_torch(town.torches[random() % town.torches.size()], &random);
      if (!place) continue;
      const Vector seen = camera.Seen(*place);
      if (seen[2] < (banded ? from * std::pow(to / from, static_cast<double>(puff) / PUFFS) : from)) continue;
      if (seen[2] >= (banded ? from * std::pow(to / from, static_cast<double>(puff + 1) / PUFFS) : to)) continue;
      if (seen[0] < margin[0] || seen[0] > 1. - margin[0] || seen[1] < margin[1] || seen[1] > 1. - margin[1]) continue;
      puffs.push_back(*place);
      break;
    }
  }
  return puffs;
}

Town MakeTown(const std::string& file) {
  Town town = {.torches = Torches(file)};
  std::vector<double> heights;
  for (const Torch& torch : town.torches) heights.push_back(torch.place[1]);
  std::ranges::nth_element(heights, heights.begin() + (heights.size() / 2));
  // In the widest gap between the middle torches: a ray ends just before its torch, so one that hangs on the wall's far side shines
  // through it.
  std::vector<double> across;
  for (const Torch& torch : town.torches) across.push_back(torch.place[0]);
  std::ranges::sort(across);
  double gap = 0.;
  for (size_t index = across.size() * 2 / 5; index < across.size() * 3 / 5; ++index) {
    if (across[index + 1] - across[index] <= gap) continue;
    gap = across[index + 1] - across[index];
    town.wall = across[index] + (gap / 2.);
  }
  if (gap < 0.2) gpu::Fail("no gap for the wall");
  double first = 1e9;
  for (const Torch& torch : town.torches) first = std::min(first, torch.place[2]);
  town.eye = {town.wall + 25., heights[heights.size() / 2] + 4., first - 25.};
  const Camera camera = town.CameraAt(0.);
  // Puffs near torches on the camera's side, evenly over the depths, away from the picture's edges and the wall; the first 32 torches
  // give each less than half of its light.
  std::mt19937 random(2);
  std::uniform_real_distribution<double> even(0., 1.);
  const Cells cells = bridge::VolumeCells(bridge::RT_VOLUME_HIGH, WIDTH, HEIGHT);
  const Vector margin = {16. / cells[0], 16. / cells[1], 0.};
  for (size_t puff = 0; puff < PUFFS; ++puff) {
    for (int attempt = 0;; ++attempt) {
      if (attempt == 2000000) gpu::Fail("no place for a puff");
      const double from = (attempt < 1000000) ? 20. * std::pow(25., static_cast<double>(puff) / PUFFS) : 20.;
      const double to = (attempt < 1000000) ? 20. * std::pow(25., static_cast<double>(puff + 1) / PUFFS) : 500.;
      const Torch& torch = town.torches[random() % town.torches.size()];
      Vector place = torch.place;
      const double off = torch.reach * 0.6;
      for (double& axis : place) axis += off * ((2. * even(random)) - 1.);
      const Vector seen = camera.Seen(place);
      if (place[0] < town.wall + 0.5 || seen[2] < from || seen[2] >= to) continue;
      if (seen[0] < margin[0] || seen[0] > 1. - margin[0] || seen[1] < margin[1] || seen[1] > 1. - margin[1]) continue;
      const double light = Luminance(town.Light(place));
      if (light < 5. || Luminance(town.Light(place, 0, 32)) >= 0.5 * light) continue;
      town.puffs.push_back(place);
      break;
    }
  }
  town.shaded = Puffs(town, 20., 500., 5, [&](const Torch& torch, std::mt19937* draws) -> std::optional<Vector> {
    const double off = torch.reach * 0.6;
    const Vector place = {town.wall + 1. + (6. * even(*draws)), torch.place[1] + (off * ((2. * even(*draws)) - 1.)), torch.place[2] + (off * ((2. * even(*draws)) - 1.))};
    const double light = Luminance(town.Light(place, 0, SIZE_MAX, false));
    if (light < 5. || Luminance(town.Light(place)) > 0.7 * light) return std::nullopt;
    return place;
  });
  return town;
}

// Part 11: the torches over a flat ground, the camera 60 m above it, 21 degrees down.
Town MakeGround(const Town& town) {
  Town ground = {.torches = town.torches, .ground = true, .pitch = -0.36651914291880922, .back = {0., 0., -0.03}};
  double left = std::numeric_limits<double>::max();
  double right = std::numeric_limits<double>::lowest();
  double first = std::numeric_limits<double>::max();
  for (size_t index = 0; index < ground.torches.size(); ++index) {
    Vector& place = ground.torches[index].place;
    place[1] = 2.5 + (0.5 * static_cast<double>(index % 4));
    left = std::min(left, place[0]);
    right = std::max(right, place[0]);
    first = std::min(first, place[2]);
  }
  ground.eye = {(left + right) / 2., 60., first - 60.};
  std::uniform_real_distribution<double> even(0., 1.);
  ground.puffs = Puffs(ground, 60., 350., 6, [&](const Torch& torch, std::mt19937* draws) -> std::optional<Vector> {
    const double off = torch.reach * 0.6;
    const Vector place = {torch.place[0] + (off * ((2. * even(*draws)) - 1.)), 0.3 + (2.7 * even(*draws)), torch.place[2] + (off * ((2. * even(*draws)) - 1.))};
    if (Luminance(ground.Light(place)) < 5.) return std::nullopt;
    return place;
  });
  return ground;
}

// How the processor follows the store's average.
struct Walk {
  uint32_t moving = 0;     // frames the camera turned before it stood (Town::CameraAt); the store began with the turn
  double turn = TURN;      // radians in each of them
  double limit = 1e30;     // a point whose torches together, shadowed or not, are brighter has its light scaled down to it
  bool moved_read = true;  // the store's light as RTX Remix reads it, moved by up to 2.5 cells; false: the smoke's own read
  bool sharp = SHARP;      // how the pass reads its memory
  bool as_card = false;    // each cell its own age and the sampler's steps; false: every cell the place's age, exact shares
  bool loads = false;      // with it: the light read without the sampler's steps
};

// The new light's part in the average of a cell of this age.
double NewPart(double age) { return (age > 1.) ? 1. / (age + HISTORY_OFFSET) : 1.; }

struct Mixed {
  std::vector<Vector> light;   // as the smoke is lit by it
  std::vector<double> whole;   // the brightness without shadows, as stored
  std::vector<double> errors;  // the light's standard error, at most
  double Arrives(size_t puff) const { return Luminance(light[puff]) / (GLOW * SMOKE_TORCH_LEVEL); }
};

// The store's cells as the cameras of a walk saw them.
struct Views {
  std::vector<Camera> cameras;  // 0: the last frame's
  Vector cells = {};
  uint32_t moving = 0;
  Views(const Town& town, const Cells& count, const Walk& walk) : cells{static_cast<double>(count[0]), static_cast<double>(count[1]), static_cast<double>(count[2])}, moving(walk.moving) {
    for (uint32_t before = 0; before <= moving; ++before) cameras.push_back(town.CameraAt(before, walk.turn));
  }
  // A place in cells as the camera of `before` has it (the middle of the first cell is 0.5), and back.
  Vector SeenBy(uint32_t before, const Vector& place) const {
    const Vector seen = cameras[std::min(before, moving)].Seen(place);
    return {seen[0] * cells[0], seen[1] * cells[1], std::sqrt(std::clamp((seen[2] - NEAR_PLANE) / bridge::RT_VOLUME_RANGE, 0., 1.)) * cells[2]};
  }
  Vector PlaceOf(uint32_t before, const Vector& at) const {
    const double share = at[2] / cells[2];
    return cameras[std::min(before, moving)].Place(at[0] / cells[0], at[1] / cells[1], NEAR_PLANE + (share * share * bridge::RT_VOLUME_RANGE));
  }
  bool Inside(const Vector& at) const { return at[0] > 0. && at[1] > 0. && at[2] > 0. && at[0] < cells[0] && at[1] < cells[1] && at[2] < cells[2]; }
  // Where the middle of `cell` was a frame before.
  Vector Last(uint32_t before, const Vector& cell) const { return SeenBy(before + 1, PlaceOf(before, {cell[0] + 0.5, cell[1] + 0.5, cell[2] + 0.5})); }
  // Each frame's own weight in the average, from the last one back to the one in which `place` came into the picture.
  std::vector<double> Weights(const Vector& place) const {
    const uint32_t frames = (moving != 0) ? moving + 1 : UINT32_MAX;
    uint32_t born = 0;
    while (born + 1 < frames && born < 4 * TURN_FRAMES && Inside(SeenBy(born + 1, place))) ++born;
    std::vector<double> weights;
    for (uint32_t before = 0; before <= born; ++before) weights.push_back(NewPart(std::min(born - before, HISTORY_FRAMES)));
    return weights;
  }
  // The torches that reach the cells about `place`. A slice is 2 sqrt(range x distance) / slices thick: within 7 of them, which 6 square
  // roots of the distance were at 64 slices.
  Town Close(const Town& town, const Vector& place) const {
    const double distance = cameras[0].Seen(place)[2];
    const double about = (384. / cells[2]) * std::sqrt(distance);
    Town close = town;
    std::erase_if(close.torches, [&](const Torch& torch) {
      return std::hypot(torch.place[0] - place[0], torch.place[1] - place[1], torch.place[2] - place[2]) > torch.reach + about + (0.15 * distance);
    });
    return close;
  }
};

// The age in frames which the pass gives each cell about `place` in every frame of a walk (rt_smoke_light.hlsli SmokeAgeOf): forward from the first
// one, in a box of cells that goes with the place; before the place is in the picture the box waits where it comes in. A cell whose middle lay in the
// picture's outermost half cell takes on the edge's light and age [NV: RTX Remix volume_integrator.slangh:103, :125-129, the same].
struct Ages {
  static constexpr std::array<int, 3> SIZE = {24, 16, 16};
  struct Frame {
    std::array<int, 3> first = {};
    std::vector<float> ages;
  };
  std::vector<Frame> frames;  // 0: the last one
  Ages(const Views& views, const Vector& place, uint32_t born) : frames(size_t{views.moving} + 1) {
    for (uint32_t before = views.moving + 1; before-- > 0;) {
      Frame& frame = frames[before];
      const Vector seen = views.SeenBy(std::min(before, born), place);
      for (size_t axis = 0; axis < 3; ++axis) frame.first[axis] = std::clamp(static_cast<int>(seen[axis]) - (SIZE[axis] / 2), 0, static_cast<int>(views.cells[axis]) - SIZE[axis]);
      frame.ages.resize(static_cast<size_t>(SIZE[0]) * SIZE[1] * SIZE[2]);
      if (before == views.moving) continue;  // a new store
      size_t index = 0;
      for (int z = 0; z < SIZE[2]; ++z) {
        for (int y = 0; y < SIZE[1]; ++y) {
          for (int x = 0; x < SIZE[0]; ++x) {
            const Vector last = views.Last(before, {static_cast<double>(frame.first[0] + x), static_cast<double>(frame.first[1] + y), static_cast<double>(frame.first[2] + z)});
            if (views.Inside(last)) frame.ages[index] = static_cast<float>(std::min(Read(before + 1, last) + 1., static_cast<double>(HISTORY_FRAMES)));
            ++index;
          }
        }
      }
    }
  }
  double Of(uint32_t before, const std::array<int, 3>& cell) const {
    const Frame& frame = frames[before];
    std::array<size_t, 3> at = {};
    for (size_t axis = 0; axis < 3; ++axis) at[axis] = static_cast<size_t>(std::clamp(cell[axis] - frame.first[axis], 0, SIZE[axis] - 1));
    return frame.ages[(((at[2] * SIZE[1]) + at[1]) * SIZE[0]) + at[0]];
  }
  // Between the eight cells about a place in cells.
  double Read(uint32_t before, const Vector& at) const {
    std::array<int, 3> lower = {};
    Vector part = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      const double middle = std::floor(at[axis] - 0.5);
      lower[axis] = static_cast<int>(middle);
      part[axis] = at[axis] - 0.5 - middle;
      if (axis < 2) part[axis] = std::round(part[axis] * SAMPLER_STEPS) / SAMPLER_STEPS;
    }
    double age = 0.;
    for (int corner = 0; corner < 8; ++corner) {
      std::array<int, 3> cell = lower;
      double share = 1.;
      for (size_t axis = 0; axis < 3; ++axis) {
        const bool upper = ((corner >> axis) & 1) != 0;
        if (upper) ++cell[axis];
        share *= upper ? part[axis] : (1. - part[axis]);
      }
      age += share * Of(before, cell);
    }
    return age;
  }
};

// The light of all torches at `at`, w without their shadows (its brightness); in part 15's towns the sun's share and its samples.
std::array<double, 4> LitBy(const Town& town, const Vector& at, double limit) {
  if (!town.solids.empty()) return town.Sunlit(at);
  std::array<double, 4> light = {};
  for (const Torch& torch : town.torches) {
    const double share = town.Arriving(torch, at, false);
    if (share <= 0.) continue;
    light[3] += Luminance(torch.colour) * share;
    if (town.Arriving(torch, at, true) <= 0.) continue;
    for (size_t axis = 0; axis < 3; ++axis) light[axis] += torch.colour[axis] * share;
  }
  if (light[3] > limit) {
    const double held = limit / light[3];
    for (double& value : light) value *= held;
  }
  return light;
}

// `one(index)` for every index below `count`, on 16 threads.
template <typename One>
void ForEach(size_t count, const One& one) {
  std::vector<std::jthread> threads;
  for (size_t first = 0; first < 16; ++first) {
    threads.emplace_back([&, first] {
      for (size_t index = first; index < count; index += 16) one(index);
    });
  }
}

// The shares of the four cells about a place `f` past the second one's middle: the smooth sampler's, or Catmull-Rom's.
std::array<double, 4> ReadShares(double f, bool sharp) {
  if (!sharp) return {0., 1. - f, f, 0.};
  const double square = f * f;
  const double cube = square * f;
  const double w0 = square - (0.5 * (cube + f));
  const double w1 = (1.5 * cube) - (2.5 * square) + 1.;
  const double w3 = 0.5 * (cube - square);
  return {w0, w1, 1. - w0 - w1 - w3, w3};
}

// What the store must hold at `places` in the mean over many runs, followed back in time cell by cell: a cell gives its frame's weight times
// its own to that frame's points (evenly in the cell), the rest onto the cells its read of the frame before mixes, by their shares. A
// share of the sharp read may be negative, so points are picked by the weights' size and counted with their sign.
Mixed Expected(const Town& town, const Cells& count, const std::vector<Vector>& places, const Walk& walk = {}) {
  const Views views(town, count, walk);
  Mixed mixed = {std::vector<Vector>(places.size()), std::vector<double>(places.size()), std::vector<double>(places.size())};
  std::vector<double> lost(places.size());
  std::vector<uint32_t> ages(places.size());
  ForEach(places.size(), [&](size_t puff) {
    struct Held {
      std::array<int, 3> cell;
      double weight;
    };
    struct Left {
      Vector at;
      double weight;
    };
    std::vector<Held> held;
    std::vector<Left> left;
    std::vector<double> box;
    // `left` onto the cells: into `held`.
    const auto spread = [&](bool sharp) {
      std::array<int, 3> low = {INT_MAX, INT_MAX, INT_MAX};
      std::array<int, 3> high = {INT_MIN, INT_MIN, INT_MIN};
      const auto cell_of = [&](size_t axis, int cell) { return std::clamp(cell, 0, static_cast<int>(count[axis]) - 1); };
      for (const Left& part : left) {
        for (size_t axis = 0; axis < 3; ++axis) {
          const int first = static_cast<int>(std::floor(part.at[axis] - 0.5)) - 1;
          low[axis] = std::min(low[axis], cell_of(axis, first));
          high[axis] = std::max(high[axis], cell_of(axis, first + 3));
        }
      }
      const std::array<size_t, 3> size = {static_cast<size_t>(high[0] - low[0]) + 1, static_cast<size_t>(high[1] - low[1]) + 1, static_cast<size_t>(high[2] - low[2]) + 1};
      box.assign(size[0] * size[1] * size[2], 0.);
      for (const Left& part : left) {
        std::array<std::array<double, 4>, 3> shares;
        std::array<std::array<size_t, 4>, 3> cells;
        for (size_t axis = 0; axis < 3; ++axis) {
          const double middle = std::floor(part.at[axis] - 0.5);
          shares[axis] = ReadShares(part.at[axis] - 0.5 - middle, sharp);
          if (walk.as_card && !walk.loads && sharp && axis < 2) {
            // The two middle cells across come out of one smooth read.
            const double pair = shares[axis][1] + shares[axis][2];
            shares[axis][2] = pair * std::round(shares[axis][2] / pair * SAMPLER_STEPS) / SAMPLER_STEPS;
            shares[axis][1] = pair - shares[axis][2];
          }
          for (int step = 0; step < 4; ++step) cells[axis][step] = static_cast<size_t>(cell_of(axis, static_cast<int>(middle) - 1 + step) - low[axis]);
        }
        for (size_t z = 0; z < 4; ++z) {
          for (size_t y = 0; y < 4; ++y) {
            const double row = part.weight * shares[2][z] * shares[1][y];
            for (size_t x = 0; x < 4; ++x) box[(((cells[2][z] * size[1]) + cells[1][y]) * size[0]) + cells[0][x]] += row * shares[0][x];
          }
        }
      }
      held.clear();
      for (size_t index = 0; index < box.size(); ++index) {
        if (std::abs(box[index]) < SMALLEST) continue;
        held.push_back({{low[0] + static_cast<int>(index % size[0]), low[1] + static_cast<int>(index / size[0] % size[1]), low[2] + static_cast<int>(index / size[0] / size[1])}, box[index]});
      }
    };
    const Vector& stands = places[puff];
    const std::vector<double> weights = views.Weights(stands);
    ages[puff] = static_cast<uint32_t>(weights.size()) - 1;
    std::optional<Ages> cell_ages;
    if (walk.as_card) cell_ages.emplace(views, stands, ages[puff]);
    // The picture's edge goes on with its own light from before the puff came in: other torches', and to the walk's first frame.
    const Town close = walk.as_card ? town : views.Close(town, stands);
    const size_t frames = walk.as_card ? cell_ages->frames.size() : weights.size();
    const Vector seen = views.SeenBy(0, stands);
    if (walk.moved_read) {
      constexpr int STEPS = 100;  // each way over the move of 5 cells
      for (int step = 0; step < STEPS * STEPS; ++step) {
        const auto moved = [&](size_t axis, int index) { return std::clamp(seen[axis] + ((((index + 0.5) / STEPS) - 0.5) * 5.), 0., views.cells[axis]); };
        left.push_back({{moved(0, step % STEPS), moved(1, step / STEPS), seen[2]}, 1. / (STEPS * STEPS)});
      }
    } else {
      left.push_back({seen, 1.});
    }
    spread(false);
    std::mt19937_64 random(puff + 3);
    const auto even = [&] { return static_cast<double>(random() >> 11u) * 0x1p-53; };
    std::array<double, 4> sum = {};
    double squares = 0.;
    double all = 0.;
    for (uint32_t before = 0; before < frames && !held.empty(); ++before) {
      left.clear();
      for (const Held& from : held) {
        const Vector cell = {static_cast<double>(from.cell[0]), static_cast<double>(from.cell[1]), static_cast<double>(from.cell[2])};
        double own = from.weight;
        if (before + 1 < frames) {
          const Vector last = views.Last(before, cell);
          if (views.Inside(last)) {
            own *= cell_ages ? NewPart(cell_ages->Of(before, from.cell)) : weights[before];
            if (own != from.weight) left.push_back({last, from.weight - own});
          }
        }
        all += own;
        const double sign = (own < 0.) ? -1. : 1.;
        for (auto points = static_cast<uint32_t>((std::abs(own) * PLACES) + even()); points > 0; --points) {
          const std::array<double, 4> light = LitBy(close, views.PlaceOf(before, {cell[0] + even(), cell[1] + even(), cell[2] + even()}), walk.limit);
          for (size_t index = 0; index < 4; ++index) sum[index] += sign * light[index] / PLACES;
          const double bright = Luminance({light[0], light[1], light[2]}) / PLACES;
          squares += bright * bright;
        }
      }
      spread(walk.sharp);
    }
    for (size_t axis = 0; axis < 3; ++axis) mixed.light[puff][axis] = sum[axis] * GLOW * SMOKE_TORCH_LEVEL;
    mixed.whole[puff] = sum[3];
    mixed.errors[puff] = std::sqrt(squares) / std::max(Luminance({sum[0], sum[1], sum[2]}), 1e-30);  // a dark place: 0
    lost[puff] = std::abs(all - 1.);
  });
  std::printf("INFO the processor's own numbers, %s: standard error up to %.2f %%, weights off 1 by up to %.4f %%", (walk.moving != 0) ? "a turn" : "a standing camera",
              *std::ranges::max_element(mixed.errors) * 100., *std::ranges::max_element(lost) * 100.);
  if (walk.moving != 0) std::printf(", places in the picture for %u to %u frames", *std::ranges::min_element(ages), *std::ranges::max_element(ages));
  std::printf("\n");
  if (*std::ranges::max_element(lost) > 0.002) gpu::Fail("the processor lost some of the weights");
  return mixed;
}

// The same for the smooth read by single walks: from a cell either to the frame's own point or, by the shares of the smooth read, to a cell of the
// frame before. A second way to Expected's numbers.
Mixed Walked(const Town& town, const Cells& count, const std::vector<Vector>& places, const Walk& walk) {
  const Views views(town, count, walk);
  Mixed mixed = {std::vector<Vector>(places.size()), std::vector<double>(places.size()), std::vector<double>(places.size())};
  constexpr uint32_t WALKS = 1u << 18u;
  ForEach(places.size(), [&](size_t puff) {
    const Vector& stands = places[puff];
    const Town close = views.Close(town, stands);
    const std::vector<double> weights = views.Weights(stands);
    std::mt19937_64 random(puff + 1003);
    const auto even = [&] { return static_cast<double>(random() >> 11u) * 0x1p-53; };
    // One of the cells a smooth read at `at` mixes, by its share.
    const auto pick = [&](const Vector& at) {
      Vector cell = {};
      for (size_t axis = 0; axis < 3; ++axis) cell[axis] = std::clamp(std::floor(at[axis] - 0.5 + even()), 0., views.cells[axis] - 1.);
      return cell;
    };
    std::array<double, 4> sum = {};
    double squares = 0.;
    for (uint32_t sample = 0; sample < WALKS; ++sample) {
      Vector at = views.SeenBy(0, stands);
      if (walk.moved_read) {
        for (size_t axis = 0; axis < 2; ++axis) at[axis] = std::clamp(at[axis] + ((even() - 0.5) * 5.), 0., views.cells[axis]);
      }
      Vector cell = pick(at);
      uint32_t before = 0;
      while (before + 1 < weights.size() && even() >= weights[before]) {
        const Vector last = views.Last(before, cell);
        if (!views.Inside(last)) break;
        cell = pick(last);
        ++before;
      }
      const std::array<double, 4> light = LitBy(close, views.PlaceOf(before, {cell[0] + even(), cell[1] + even(), cell[2] + even()}), walk.limit);
      for (size_t index = 0; index < 4; ++index) sum[index] += light[index] / WALKS;
      const double bright = Luminance({light[0], light[1], light[2]});
      squares += bright * bright / WALKS;
    }
    for (size_t axis = 0; axis < 3; ++axis) mixed.light[puff][axis] = sum[axis] * GLOW * SMOKE_TORCH_LEVEL;
    mixed.whole[puff] = sum[3];
    const double mean = Luminance({sum[0], sum[1], sum[2]});
    mixed.errors[puff] = std::sqrt(((squares / (mean * mean)) - 1.) / WALKS);
  });
  return mixed;
}

// LIT in a dark store of full age after `frames` frames, as the pass keeps it, in REGION's cells and with the fading taken out: each frame
// the sharp read where the cell's middle was, then its bound (`bound` false: cut at 0 alone).
std::vector<double> Drifted(const Town& town, const Cells& count, uint32_t frames, bool bound) {
  const Views views(town, count, {.moving = frames, .turn = 0.});
  const std::array<int, 3> size = {static_cast<int>(REGION.size[0]), static_cast<int>(REGION.size[1]), static_cast<int>(REGION.size[2])};
  const auto index_of = [&](int x, int y, int z) { return (((static_cast<size_t>(z) * size[1]) + y) * size[0]) + x; };
  std::vector<double> now(index_of(0, 0, size[2]));
  for (uint32_t z = 0; z < LIT.size[2]; ++z) {
    for (uint32_t y = 0; y < LIT.size[1]; ++y) {
      for (uint32_t x = 0; x < LIT.size[0]; ++x) {
        now[index_of(static_cast<int>(LIT.first[0] + x - REGION.first[0]), static_cast<int>(LIT.first[1] + y - REGION.first[1]), static_cast<int>(LIT.first[2] + z - REGION.first[2]))] = 1.;
      }
    }
  }
  for (uint32_t before = frames; before-- > 0;) {
    const std::vector<double> old = now;
    const auto held = [&](int x, int y, int z) { return (x < 0 || y < 0 || z < 0 || x >= size[0] || y >= size[1] || z >= size[2]) ? 0. : old[index_of(x, y, z)]; };
    ForEach(REGION.size[2], [&](size_t slice) {
      const int z = static_cast<int>(slice);
      for (int y = 0; y < size[1]; ++y) {
        for (int x = 0; x < size[0]; ++x) {
          const Vector last = views.Last(before, {static_cast<double>(REGION.first[0]) + x, static_cast<double>(REGION.first[1]) + y, static_cast<double>(REGION.first[2]) + z});
          std::array<int, 3> lower = {};
          std::array<std::array<double, 4>, 3> shares = {};
          for (size_t axis = 0; axis < 3; ++axis) {
            const double middle = std::floor(last[axis] - 0.5);
            lower[axis] = static_cast<int>(middle) - static_cast<int>(REGION.first[axis]);
            shares[axis] = ReadShares(last[axis] - 0.5 - middle, true);
          }
          double value = 0.;
          double least = std::numeric_limits<double>::max();
          double most = 0.;
          for (int down = 0; down < 64; ++down) {
            const std::array<int, 3> step = {down & 3, (down >> 2) & 3, down >> 4};
            const double cell = held(lower[0] - 1 + step[0], lower[1] - 1 + step[1], lower[2] - 1 + step[2]);
            value += shares[0][step[0]] * shares[1][step[1]] * shares[2][step[2]] * cell;
            if (std::ranges::any_of(step, [](int at) { return at == 0 || at == 3; })) continue;
            least = std::min(least, cell);
            most = std::max(most, cell);
          }
          now[index_of(x, y, z)] = bound ? std::clamp(value, least, most) : std::max(value, 0.);
        }
      }
    });
  }
  return now;
}

struct Paths {
  std::string repository;
  std::string scratch;
  std::string rtxdi;
  std::string Source(const std::string& file) const { return repository + "\\src\\games\\twattila\\" + file; }
  // A copy of a source file with these places of it changed, each from its first text to its second.
  std::string Faulty(const std::string& file, const std::string& name, const std::vector<std::pair<std::string, std::string>>& changes) const {
    std::string text = Text(Source(file));
    for (const auto& [from, to] : changes) {
      const size_t at = text.find(from);
      if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail(std::format("fault {}: its text is not once in {}", name, file));
      text.replace(at, from.size(), to);
    }
    std::string folder = Source(file.substr(0, file.find_last_of('\\') + 1));
    std::ranges::replace(folder, '\\', '/');
    const std::string mark = "#include \"./";
    for (size_t include = text.find(mark); include != std::string::npos; include = text.find(mark, include + folder.size())) text.replace(include + 10, 2, folder);
    std::string path = scratch + "\\" + name + file.substr(file.find_last_of('.'));
    std::ofstream(path, std::ios::binary) << text;
    std::ranges::replace(path, '\\', '/');
    return path;
  }
};

// Part 1.
void Grid(const Town& town) {
  const Vector corner = {twattila::dlaa_helper::TorchGridCorner(static_cast<float>(town.eye[0])), 0., twattila::dlaa_helper::TorchGridCorner(static_cast<float>(town.eye[2]))};
  std::vector<GridTorch> torches;
  for (uint32_t index = 0; index < town.torches.size(); ++index) {
    const Torch& torch = town.torches[index];
    torches.push_back({static_cast<float>(torch.place[0] - corner[0]), static_cast<float>(torch.place[2] - corner[2]), static_cast<float>(torch.reach), index});
  }
  std::vector<uint32_t> starts;
  std::vector<uint32_t> entries;
  if (!twattila::dlaa_helper::MakeTorchGrid(torches, ENTRY_ROOM, &starts, &entries)) gpu::Fail("the grid has no room");
  size_t wrong = 0;
  size_t most = 0;
  for (uint32_t row = 0; row < TORCH_GRID_CELLS; ++row) {
    for (uint32_t column = 0; column < TORCH_GRID_CELLS; ++column) {
      const size_t cell = (size_t{row} * TORCH_GRID_CELLS) + column;
      std::vector<uint32_t> meets;
      bool close = false;  // a circle that ends at the cell's edge within rounding
      for (const GridTorch& torch : torches) {
        const double x = torch.x - std::clamp<double>(torch.x, column * TORCH_GRID_CELL, (column + 1.) * TORCH_GRID_CELL);
        const double z = torch.z - std::clamp<double>(torch.z, row * TORCH_GRID_CELL, (row + 1.) * TORCH_GRID_CELL);
        if (std::hypot(x, z) <= torch.reach) meets.push_back(torch.number);
        close = close || std::abs(std::hypot(x, z) - torch.reach) < 1e-4;
      }
      const std::vector<uint32_t> held(entries.begin() + starts[cell], entries.begin() + starts[cell + 1]);
      if (held != meets && !close) ++wrong;
      most = std::max(most, held.size());
    }
  }
  Report(wrong == 0, std::format("1 the grid: {} places for {} torches, at most {} a cell; {} cells differ from the test's own", entries.size(), torches.size(), most, wrong));
  std::mt19937 random(4);
  std::uniform_real_distribution<double> even(0., 1.);
  size_t lacking = 0;
  size_t reached = 0;
  for (int sample = 0; sample < 200000; ++sample) {
    const GridTorch& near_torch = torches[random() % torches.size()];
    const double x = near_torch.x + (near_torch.reach * ((2. * even(random)) - 1.));
    const double z = near_torch.z + (near_torch.reach * ((2. * even(random)) - 1.));
    if (x < 0. || z < 0. || x >= TORCH_GRID_CELLS * TORCH_GRID_CELL || z >= TORCH_GRID_CELLS * TORCH_GRID_CELL) continue;
    const size_t cell = (static_cast<size_t>(z / TORCH_GRID_CELL) * TORCH_GRID_CELLS) + static_cast<size_t>(x / TORCH_GRID_CELL);
    for (const GridTorch& torch : torches) {
      if (std::hypot(torch.x - x, torch.z - z) >= torch.reach) continue;
      ++reached;
      if (std::find(entries.begin() + starts[cell], entries.begin() + starts[cell + 1], torch.number) == entries.begin() + starts[cell + 1]) ++lacking;
    }
  }
  Report(lacking == 0 && reached > 100000, std::format("1 of {} torches in reach of 200000 places {} are not in the place's cell", reached, lacking));
}

struct Asked {
  std::string pass_file;             // the pass, or a copy with a fault
  size_t grid_torches = SIZE_MAX;    // how many of the first go into the grid
  uint32_t moving = 0;               // frames the camera turns before it stands at the town's
  double turn = TURN;                // radians in each of them
  bool last_camera = true;           // false: last frame's rows are this frame's (a fault)
  uint32_t frames = WARM_FRAMES;     // before the first read
  uint32_t batches = 0;
  uint32_t pass_bits = 4;              // rt_smoke_light.hlsl SMOKE_PASS_*: the torches alone
  uint32_t first_frame = FIRST_FRAME;  // other random numbers
  uint32_t reader_slices = 0;          // a second reader that is told this count of slices
  bool ages = false;                                  // read the ages too
  bool shares = false;                                // the shaded puffs' two averages in each frame read
  bool lit = false;                                   // the store begins dark, at full age, with LIT's cells lit, by the camera of a frame before
  uint32_t reset_step = UINT32_MAX;  // the frame with RT_DI_RESET, as rt_d3d12.hpp takes it: the other set is not last frame's
  float diffuse_scale = DIFFUSE_SCALE;  // the sun texture's
  bool sun_there = true;                // part 15's
  uint32_t broken_step = UINT32_MAX;    // the frame in which every second torch is infinite
  uint32_t wall_mask = 0x01;            // the wall's instance mask (rt_scene.hlsli)
  uint32_t settings_last = 0;           // b0's last word: the instances the torches' rays meet, in its top byte
};

struct Got {
  std::vector<std::vector<Vector>> real;   // each batch's mean a puff
  std::vector<std::vector<Vector>> faulty;
  std::vector<std::vector<Vector>> shares;  // each batch's sums over its frames at the shaded puffs: what arrives, the whole, the reader's most off
  std::array<uint32_t, 3> bytes = {};       // the light's two, the light's without shadows
  uint32_t sun_bytes = 0;                   // the sun's share and its samples
  double age = 0.;  // the last frame's mean over the cells, as stored
};

// How the smoke's own reader is asked (Store::Smoke).
struct Look {
  std::string reader_fault;  // a changed reader
  bool whole_table = true;   // its header's word
  bool store = true;         // false: none this frame
  std::string entry = "Smoke";
  bool other_set = false;  // the one the last run did not write last (a fault)
};

// What the paths' smoke reads at a place (Store::PathSmoke).
struct PathLit {
  double torches_share = 0.;
  double sun_share = 0.;
  double near_plane = 0.;
  Vector light = {};  // every torch's in reach, without shadows
};

class Store {
 public:
  // `format`: the light's; with 32-bit floats the pass stores its average as it is; of two channels: the sun's alone. `age_format`: its age's.
  Store(gpu::Device* device, const Town& town, const Paths& paths, DXGI_FORMAT format = DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT age_format = DXGI_FORMAT_R8_UNORM,
        uint32_t quality = bridge::RT_VOLUME_HIGH)
      : gpu_(device), town_(town), paths_(paths), format_(format), age_format_(age_format), cells_(bridge::VolumeCells(quality, WIDTH, HEIGHT)), camera_(town.CameraAt(0.)) {
    all_format_ = (format_ == DXGI_FORMAT_R32G32B32A32_FLOAT) ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R16G16_FLOAT;
    const auto slices = static_cast<uint16_t>(cells_[2]);
    for (int set = 0; set < 2; ++set) {
      light_[set] = gpu_->Texture(cells_[0], cells_[1], format_, slices);
      age_[set] = gpu_->Texture(cells_[0], cells_[1], age_format_, slices);
      all_[set] = gpu_->Texture(cells_[0], cells_[1], all_format_, slices);
    }
    table_ = gpu_->Texture(bridge::RT_SMOKE_TABLE_WIDTH, bridge::RT_SMOKE_TABLE_HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
    sun_ = gpu_->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    list_ = gpu_->Buffer(LISTED_ROOM * 2 * sizeof(bridge::RtLight));
    starts_ = gpu_->Buffer(uint64_t{STARTS} * 4);
    entries_ = gpu_->Buffer(uint64_t{ENTRY_ROOM} * 4);
    puffs_ = Places(town_.puffs);
    if (!town_.shaded.empty()) shaded_ = Places(town_.shaded);
    const std::array<uint32_t, 8> record = {0, 0, town_.ground ? RECORD_GROUND << 16u : 0u, 0};  // the second: what stands on it
    records_ = gpu_->Upload(record.data(), sizeof(record));
    MakeSurface();
    SetTorches(camera_, SIZE_MAX);
    gpu_->Finish();
  }
  ~Store() { gpu_->Finish(); }
  Store(const Store&) = delete;
  Store& operator=(const Store&) = delete;

  Got Run(const Asked& asked) {
    std::vector<std::string> flags = {"-D", "PATH_REGIR", "-I", paths_.rtxdi};
    if (format_ == DXGI_FORMAT_R32G32B32A32_FLOAT) flags.insert(flags.end(), {"-D", "CONTROL_F16_STORE_RAW"});
    gpu::Pass pass = gpu_->Compile(asked.pass_file.empty() ? paths_.Source("dlaa_helper\\rt_smoke_light.hlsl") : asked.pass_file, "main", flags);
    const bool sun_alone = (asked.pass_bits & 16u) != 0u;
    state_ = (((asked.pass_bits & 4u) != 0u) ? 2u : 0u) | (((asked.pass_bits & 8u) != 0u) ? 4u : 0u) | (sun_alone ? 8u : 0u);
    gpu_->Bind(&pass, PassViews(sun_alone), scenes_.at(asked.wall_mask));
    Reader real = MakeReader("Puffs", {});
    Reader bytes = MakeReader("Bytes", {});
    Reader ages = asked.ages ? MakeReader("Ages", {}) : Reader{};
    Reader shares = asked.shares ? MakeReader(((asked.pass_bits & 8u) != 0u) ? "SunShares" : "Shares", {}, true, shaded_.Get()) : Reader{};
    const bool second_reader = asked.reader_slices != 0;
    Reader faulty = second_reader ? MakeReader("Puffs", {}) : Reader{};
    faulty.slices = asked.reader_slices;

    std::vector<std::array<float, 4>> sun(16);
    if (asked.sun_there) sun[0] = {static_cast<float>(town_.sun[0]), static_cast<float>(town_.sun[1]), static_cast<float>(town_.sun[2]), town_.solids.empty() ? 0.f : 1.f};
    sun[2] = {1.f, 1.f, 1.f, asked.diffuse_scale};
    gpu_->WriteTexture(sun_.Get(), sun.data(), 16);
    gpu_->Execute();

    Got got;
    Camera last = {};
    if (asked.lit) {
      Fill(1u - (asked.first_frame & 1u));
      last = town_.CameraAt(asked.moving + 1., asked.turn);
    }
    const uint32_t all = asked.frames + (asked.batches * BATCH_FRAMES);
    for (uint32_t step = 0; step < all; ++step) {
      const uint32_t frame = asked.first_frame + step;
      const uint32_t set = frame & 1u;
      const double before = asked.moving - std::min<double>(step, asked.moving);
      const Camera camera = town_.CameraAt(before, asked.turn);
      if (step == 0 || before > 0. || step == asked.moving) SetTorches(camera, asked.grid_torches);
      if (step == asked.broken_step || step == asked.broken_step + 1) SetTorches(camera, asked.grid_torches, step == asked.broken_step);
      const Rows rows = camera.Registers(camera.eye);
      const Rows world = camera.Registers({});
      const Rows last_rows = (asked.last_camera ? last : camera).Registers(camera.eye);
      std::array<float, 12> last_three = {};
      std::copy_n(last_rows.begin(), 8, last_three.begin());
      std::copy_n(last_rows.begin() + 12, 4, last_three.begin() + 8);
      const float near_plane = bridge::VolumeNear(world.data());
      near_ = std::max(near_, std::abs(near_plane - NEAR_PLANE));
      camera_ = camera;
      frame_ = frame;
      gpu::Device::Set(&pass, "Settings", "frame", frame);
      gpu::Device::Set(&pass, "Settings", "sun_cone", static_cast<float>(town_.softness));
      gpu::Device::Set(&pass, "Settings", "settings_last", asked.settings_last);
      gpu::Device::Set(&pass, "Paths", "view_projection", rows);
      gpu::Device::Set(&pass, "SmokeLightPass", "smoke_cells", cells_);
      gpu::Device::Set(&pass, "SmokeLightPass", "torch_grid_eye", grid_eye_);
      gpu::Device::Set(&pass, "SmokeLightPass", "smoke_pass", set | asked.pass_bits | (((step != 0 || asked.lit) && step != asked.reset_step) ? 2u : 0u));
      gpu::Device::Set(&pass, "SmokeLightPass", "smoke_near", near_plane);
      gpu::Device::Set(&pass, "SmokeLightPass", "smoke_range", static_cast<float>(bridge::RT_VOLUME_RANGE));
      gpu::Device::Set(&pass, "SmokeLightLast", "smoke_last_rows", last_three);
      gpu::Device::Set(&pass, "SmokeLightLast", "smoke_last_near", near_plane);
      gpu_->Dispatch(&pass, (cells_[0] + 15) / 16, (cells_[1] + 7) / 8, cells_[2]);
      gpu_->Execute();
      last = camera;
      if (step >= asked.frames) {
        Read(&real, set, frame, world, near_plane);
        if (second_reader) Read(&faulty, set, frame, world, near_plane);
        if (asked.shares) Read(&shares, set, frame, world, near_plane);
        gpu_->Execute();
        if ((step + 1 - asked.frames) % BATCH_FRAMES == 0) {
          if (asked.shares) got.shares.push_back(Sums(&shares));
          got.real.push_back(Means(&real));
          if (second_reader) got.faulty.push_back(Means(&faulty));
        }
      }
      if (step + 1 == all) {
        if (asked.batches == 0) {
          // One picture of the store: many draws of the same frame.
          for (uint32_t draw = 0; draw < 64; ++draw) Read(&real, set, frame + draw, world, near_plane);
          got.real.push_back(Means(&real));
          if (asked.shares) {
            Read(&shares, set, frame, world, near_plane);
            got.shares.push_back(Sums(&shares));
          }
        }
        SetView(&bytes.pass[set], frame, world, near_plane, cells_[2]);
        gpu_->Dispatch(&bytes.pass[set], (cells_[0] + 7) / 8, (cells_[1] + 7) / 8, cells_[2]);
        gpu_->Execute();
        const auto sums = gpu_->Read<uint32_t>(bytes.results.Get(), 4);
        got.bytes = {sums[0], sums[1], sums[2]};
        got.sun_bytes = sums[3];
        if (asked.ages) {
          SetView(&ages.pass[set], frame, world, near_plane, cells_[2]);
          gpu_->Dispatch(&ages.pass[set], (cells_[0] + 7) / 8, (cells_[1] + 7) / 8, cells_[2]);
          gpu_->Execute();
          for (const uint32_t sum : gpu_->Read<uint32_t>(ages.results.Get(), cells_[2])) got.age += sum / (32640. * cells_[0] * cells_[1] * cells_[2]);
        }
      }
    }
    return got;
  }

  // The smoke's own reader at `places`, with the store, the torches and the camera the last run left (before any: an empty store, the
  // town's standing camera): the light and the share it took.
  std::vector<Four> Smoke(const std::vector<Vector>& places, const Look& look = {}) {
    WriteTable(look.whole_table);
    std::vector<std::string> flags;
    if (!look.reader_fault.empty()) flags = {"-D", "READER_FILE=\"" + look.reader_fault + "\""};
    const gpu::ComPtr<ID3D12Resource> at = Places(places);
    Reader reader = MakeReader(look.entry, flags, look.store, at.Get(), places.size());
    const uint32_t set = (frame_ & 1u) ^ (look.other_set ? 1u : 0u);
    const Rows world = camera_.Registers({});
    SetView(&reader.pass[set], frame_, world, bridge::VolumeNear(world.data()), cells_[2]);
    if (!look.store) gpu::Device::Set(&reader.pass[set], "rt_fog_view", "rt_fog_state", std::array<uint32_t, 4>{0, 0, 0, frame_});
    // b9: the listed lights with the glow.
    std::array<Four, 128> positions = {};
    std::array<Four, 128> colours = {};
    const std::vector<size_t> listed = ListedTorches();
    for (size_t index = 0; index < listed.size(); ++index) {
      const Torch& torch = town_.torches[listed[index]];
      positions[index] = {static_cast<float>(torch.place[0]), static_cast<float>(torch.place[1]), static_cast<float>(torch.place[2]), static_cast<float>(torch.reach)};
      colours[index] = {static_cast<float>(torch.colour[0]), static_cast<float>(torch.colour[1]), static_cast<float>(torch.colour[2]), torch.linear ? 1.f : 0.f};
    }
    gpu::Device::Set(&reader.pass[set], "rt_local_lights", "rt_light_positions", positions);
    gpu::Device::Set(&reader.pass[set], "rt_local_lights", "rt_light_colours", colours);
    gpu::Device::Set(&reader.pass[set], "rt_local_lights", "rt_light_count", std::array<uint32_t, 4>{static_cast<uint32_t>(listed.size()), std::bit_cast<uint32_t>(GLOW), 0, 0});
    gpu_->Dispatch(&reader.pass[set], static_cast<uint32_t>(places.size()), 1, 1);
    gpu_->Execute();
    return gpu_->Read<Four>(reader.results.Get(), places.size());
  }

  // The listed lights' light at `at`, as the smoke is lit by it: they cast no shadow on smoke.
  double ListedLight(const Vector& at) const {
    double light = 0.;
    for (const size_t torch : ListedTorches()) light += Luminance(town_.torches[torch].colour) * town_.Arriving(town_.torches[torch], at, false);
    return light * GLOW * SMOKE_TORCH_LEVEL;
  }

  // Set `set` full of a ramp: the torches' light at a cell `scale` x its view depth in metres (all of it: 1,000), a quarter of the sun's `samples`
  // lit; `alone`: a store of the sun's alone.
  void Ramp(uint32_t set, float scale, float samples, bool alone = false) {
    gpu::Pass pass = PathProbe("Fill");
    gpu_->Bind(&pass, {{"filled_light", {light_[set].Get(), format_}}, {"filled_all", {alone ? nullptr : all_[set].Get(), all_format_}}});
    const Rows world = camera_.Registers({});
    gpu::Device::Set(&pass, "Ramp", "ramp_near", bridge::VolumeNear(world.data()));
    gpu::Device::Set(&pass, "Ramp", "ramp_scale", scale);
    gpu::Device::Set(&pass, "Ramp", "ramp_samples", samples);
    gpu::Device::Set(&pass, "Ramp", "ramp_alone", alone ? 1u : 0u);
    gpu_->Dispatch(&pass, (cells_[0] + 15) / 16, (cells_[1] + 7) / 8, cells_[2]);
    gpu_->Finish();
  }

  // The paths' smoke at `places` with `word` for its store (rt_camera.hlsli smoke_store), written where rt_d3d12.hpp's PathConstants have it,
  // the camera's registers or `rows`; `faults` planted.
  std::vector<PathLit> PathSmoke(const std::vector<Vector>& places, uint32_t word, size_t word_at = 63, const Rows* rows = nullptr, std::span<const tw_test::Planted> faults = {}) {
    tw_test::PlantedIncludes includes(faults);
    gpu::Pass pass = PathProbe("Light", &includes);
    for (size_t fault = 0; fault < faults.size(); ++fault) {
      if (!includes.Applied(fault)) gpu::Fail("not read: " + std::string(faults[fault].file));
    }
    std::vector<Four> from_eye;
    for (const Vector& place : places) {
      from_eye.push_back({static_cast<float>(place[0] - camera_.eye[0]), static_cast<float>(place[1] - camera_.eye[1]), static_cast<float>(place[2] - camera_.eye[2]), 1.f});
    }
    const auto at = gpu_->Upload(from_eye.data(), from_eye.size() * sizeof(Four));
    const auto results = gpu_->Buffer(places.size() * 2 * sizeof(Four));
    gpu::Views views = PathViews(word);
    views["places"] = {at.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(places.size()), 16};
    views["results"] = {results.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(places.size() * 2), 16};
    gpu_->Bind(&pass, views);
    SetPaths(&pass, word, word_at, rows);
    gpu_->Dispatch(&pass, static_cast<uint32_t>(places.size()), 1, 1);
    gpu_->Execute();  // a list holds one use of a buffer: a copy in this one starts before the pass has written
    const std::vector<Four> got = gpu_->Read<Four>(results.Get(), places.size() * 2);
    std::vector<PathLit> lit;
    for (size_t place = 0; place < places.size(); ++place) {
      const Four& light = got[(place * 2) + 1];
      lit.push_back({got[place * 2][0], got[place * 2][1], got[place * 2][2], {light[0], light[1], light[2]}});
    }
    return lit;
  }

  // What rays from the camera along `ways` meet of `smoke`'s `cards` cards (lit_probe.hlsl Cards), `picture` their hit texture 1; `faults` planted.
  std::vector<Four> Cards(const std::vector<Four>& ways, const tw_test::SmokeScene& smoke, uint32_t cards, ID3D12Resource* picture, ID3D12Resource* sun, uint32_t word,
                          std::span<const tw_test::Planted> faults = {}) {
    // The helper's table of pictures has no end, which gpu.hpp's one table of views cannot hold.
    std::vector<tw_test::Planted> changes = {{"rt_hit_textures.hlsli", "hit_texture_views[] :", "hit_texture_views[2] :"}};
    changes.insert(changes.end(), faults.begin(), faults.end());
    tw_test::PlantedIncludes includes(changes);
    gpu::Pass pass = PathProbe("Cards", &includes);
    for (size_t change = 0; change < changes.size(); ++change) {
      if (!includes.Applied(change)) gpu::Fail("not read: " + changes[change].file);
    }
    const auto ways_buffer = gpu_->Upload(ways.data(), ways.size() * sizeof(Four));
    const auto results = gpu_->Buffer(ways.size() * sizeof(Four));
    const std::array<HitTextureEntry, 2> table = {{{}, {.descriptor = 0, .first_mip = 0, .mips = 1, .size = 1}}};
    const auto table_buffer = gpu_->Upload(table.data(), sizeof(table));
    gpu::Views views = PathViews(word);
    views["places"] = {ways_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(ways.size()), 16};
    views["results"] = {results.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(ways.size()), 16};
    views["records"] = {smoke.records.Get(), DXGI_FORMAT_R32G32B32A32_UINT, 2};
    views["uv_pool"] = {smoke.uv_pool.Get(), DXGI_FORMAT_R32_UINT, cards * 6};
    views["position_pool"] = {smoke.position_pool.Get(), DXGI_FORMAT_UNKNOWN, cards * 6 * 3};
    views["sun"] = {sun, DXGI_FORMAT_R32G32B32A32_FLOAT};
    views["hit_texture_table"] = {table_buffer.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(table.size()), sizeof(table[0])};
    views["hit_texture_views[0]"] = {picture, DXGI_FORMAT_R32G32B32A32_FLOAT};
    gpu_->Bind(&pass, views, smoke.tlas->GetGPUVirtualAddress());
    SetPaths(&pass, word);
    gpu_->Dispatch(&pass, static_cast<uint32_t>((ways.size() + 63) / 64), 1, 1);
    gpu_->Execute();  // as in PathSmoke
    return gpu_->Read<Four>(results.Get(), ways.size());
  }

  // REGION's cells of the set the last run wrote last, w the light without shadows.
  std::vector<Four> Region() {
    const size_t count = size_t{REGION.size[0]} * REGION.size[1] * REGION.size[2];
    Reader reader = MakeReader("Region", {}, true, nullptr, count);
    gpu::Pass* const pass = &reader.pass[frame_ & 1u];
    gpu::Device::Set(pass, "Box", "box_first", REGION.first);
    gpu::Device::Set(pass, "Box", "box_size", REGION.size);
    gpu_->Dispatch(pass, static_cast<uint32_t>((count + 63) / 64), 1, 1);
    gpu_->Execute();
    return gpu_->Read<Four>(reader.results.Get(), count);
  }

  // Part 9: how many of the table's starts the reader finds elsewhere than MakeTorchGrid put them.
  size_t WrongStarts() {
    WriteTable(true);
    Reader reader = MakeReader("Starts", {}, true, nullptr, (STARTS + 3) / 4);
    gpu_->Dispatch(&reader.pass[0], (STARTS + 63) / 64, 1, 1);
    gpu_->Execute();
    const auto starts = gpu_->Read<uint32_t>(reader.results.Get(), STARTS);
    size_t wrong = 0;
    for (size_t cell = 0; cell < STARTS; ++cell) wrong += (starts[cell] != starts_data_[cell]) ? 1 : 0;
    return wrong;
  }

  double NearOff() const { return near_; }

 protected:
  struct Reader {
    std::array<gpu::Pass, 2> pass;  // reads set 0, set 1
    gpu::ComPtr<ID3D12Resource> results;
    uint32_t slices = 0;  // the count it is told; 0: the store's
  };

  gpu::ComPtr<ID3D12Resource> Places(const std::vector<Vector>& places) {
    std::vector<Four> rows;
    rows.reserve(std::max(places.size(), PUFFS));
    for (const Vector& place : places) rows.push_back({static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2]), 0.f});
    if (rows.size() < PUFFS) rows.resize(PUFFS);  // a view of PUFFS rows stays inside
    return gpu_->Upload(rows.data(), rows.size() * sizeof(Four));
  }

  // The torches b9 lists: puff for puff the brightest one not listed yet.
  std::vector<size_t> ListedTorches() const {
    std::vector<size_t> listed;
    if (town_.puffs.empty()) return listed;
    for (size_t puff = 0; listed.size() < std::min<size_t>(32, town_.torches.size()); puff = (puff + 1) % town_.puffs.size()) {
      size_t brightest = SIZE_MAX;
      double most = -1.;
      for (size_t torch = 0; torch < town_.torches.size(); ++torch) {
        const double light = town_.Arriving(town_.torches[torch], town_.puffs[puff], false) * Luminance(town_.torches[torch].colour);
        if (light <= most || std::ranges::find(listed, torch) != listed.end()) continue;
        most = light;
        brightest = torch;
      }
      listed.push_back(brightest);
    }
    return listed;
  }

  // `at`: the places read (none: the town's puffs), `places` of them.
  Reader MakeReader(const std::string& entry, const std::vector<std::string>& flags, bool store = true, ID3D12Resource* at = nullptr, size_t places = PUFFS) {
    Reader reader;
    const auto rows = static_cast<UINT>(places);
    const UINT words = std::max(rows * 4, cells_[2]);  // the words of `bytes` and `ages`
    reader.results = gpu_->Buffer(uint64_t{words} * 4);
    for (int set = 0; set < 2; ++set) {
      reader.pass[set] = gpu_->Compile(paths_.repository + "\\test\\tw_smoke_light\\probe.hlsl", entry, flags);
      gpu::Views views = {{"puffs", {(at != nullptr) ? at : puffs_.Get(), DXGI_FORMAT_UNKNOWN, rows, 16}},
                          {"results", {reader.results.Get(), DXGI_FORMAT_UNKNOWN, rows, 16}},
                          {"bytes", {reader.results.Get(), DXGI_FORMAT_UNKNOWN, words, 4}},
                          {"ages", {reader.results.Get(), DXGI_FORMAT_UNKNOWN, words, 4}},
                          {"stored_ages", {age_[set].Get(), age_format_}}};
      if (store) {
        views["t_rt_volume_light"] = {light_[set].Get(), format_};
        if ((state_ & 8u) == 0u) views["t_rt_volume_all"] = {all_[set].Get(), all_format_};
        views["t_rt_smoke_torches"] = {table_.Get(), DXGI_FORMAT_R32G32B32A32_UINT};
      }
      gpu_->Bind(&reader.pass[set], views);
    }
    Clear(&reader);
    return reader;
  }

  // What the pass itself has.
  gpu::Views PassViews(bool sun_alone) const {
    gpu::Views views = {{"records", {records_.Get(), DXGI_FORMAT_R32G32B32A32_UINT, 2}},
                        {"torch_grid_starts", {starts_.Get(), DXGI_FORMAT_R32_UINT, STARTS}},
                        {"torch_grid_torches", {entries_.Get(), DXGI_FORMAT_R32_UINT, ENTRY_ROOM}},
                        {"lights_all", {list_.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(LISTED_ROOM * 2), sizeof(bridge::RtLight)}},
                        {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}}};
    for (int set = 0; set < 2; ++set) {
      for (const char* const read : {"", "_read"}) {
        views[std::format("smoke_light{}[{}]", read, set)] = {light_[set].Get(), format_};
        views[std::format("smoke_age{}[{}]", read, set)] = {age_[set].Get(), age_format_};
        views[std::format("smoke_all{}[{}]", read, set)] = {sun_alone ? nullptr : all_[set].Get(), all_format_};
      }
    }
    return views;
  }

  gpu::Pass PathProbe(const std::string& entry, IDxcIncludeHandler* includes = nullptr) {
    return gpu_->Compile(paths_.repository + "\\test\\tw_smoke_light\\lit_probe.hlsl", entry, {"-D", "PATH_REGIR", "-I", paths_.rtxdi}, includes);
  }
  // The store and the torches' grid as the paths have them.
  gpu::Views PathViews(uint32_t word) const {
    const bool alone = (word & 16u) != 0u;
    return {{"smoke_light_read[0]", {light_[0].Get(), format_}},
            {"smoke_light_read[1]", {light_[1].Get(), format_}},
            {"smoke_all_read[0]", {alone ? nullptr : all_[0].Get(), all_format_}},
            {"smoke_all_read[1]", {alone ? nullptr : all_[1].Get(), all_format_}},
            {"torch_grid_starts", {starts_.Get(), DXGI_FORMAT_R32_UINT, STARTS}},
            {"torch_grid_torches", {entries_.Get(), DXGI_FORMAT_R32_UINT, ENTRY_ROOM}},
            {"lights_all", {list_.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(LISTED_ROOM * 2), sizeof(bridge::RtLight)}}};
  }
  void SetPaths(gpu::Pass* pass, uint32_t word, size_t word_at = 63, const Rows* rows = nullptr) const {
    gpu::Device::Set(pass, "Settings", "frame", FIRST_FRAME);
    gpu::Device::Set(pass, "Paths", "view_projection", (rows != nullptr) ? *rows : camera_.Registers(camera_.eye));
    gpu::Device::Set(pass, "Paths", "eye", Four{static_cast<float>(camera_.eye[0]), static_cast<float>(camera_.eye[1]), static_cast<float>(camera_.eye[2]), 1.f});
    std::memcpy(pass->constants.at("Paths").data() + (word_at * 4), &word, 4);
  }

  void Fill(uint32_t set) {
    gpu::Pass pass = gpu_->Compile(paths_.repository + "\\test\\tw_smoke_light\\probe.hlsl", "Fill", {});
    gpu_->Bind(&pass, {{"filled_light", {light_[set].Get(), format_}}, {"filled_all", {all_[set].Get(), all_format_}}, {"filled_age", {age_[set].Get(), age_format_}}});
    gpu::Device::Set(&pass, "Box", "box_first", LIT.first);
    gpu::Device::Set(&pass, "Box", "box_size", LIT.size);
    gpu_->Dispatch(&pass, (cells_[0] + 15) / 16, (cells_[1] + 7) / 8, cells_[2]);
    gpu_->Finish();  // before the pass's own memory goes
  }

  void Clear(Reader* reader) {
    const std::vector<uint8_t> zeros(reader->results->GetDesc().Width);
    gpu_->Write(reader->results.Get(), zeros.data(), zeros.size());
    gpu_->Execute();
  }

  // b9's glow and b10 as the add-on fills them.
  void SetView(gpu::Pass* pass, uint32_t frame, const Rows& world, float near_plane, uint32_t slices) const {
    std::array<float, 12> three = {};
    std::copy_n(world.begin(), 8, three.begin());
    std::copy_n(world.begin() + 12, 4, three.begin() + 8);
    gpu::Device::Set(pass, "rt_local_lights", "rt_light_count", std::array<uint32_t, 4>{0, std::bit_cast<uint32_t>(GLOW), 0, 0});
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_state", std::array<uint32_t, 4>{state_, 0, 0, frame});
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_grid", std::array<float, 4>{near_plane, static_cast<float>(bridge::RT_VOLUME_RANGE), static_cast<float>(slices), 1.f / static_cast<float>(slices)});
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_rows", three);
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_cells", std::array<uint32_t, 4>{cells_[0], cells_[1], slices, 0});
  }

  void Read(Reader* reader, uint32_t set, uint32_t frame, const Rows& world, float near_plane) {
    SetView(&reader->pass[set], frame, world, near_plane, (reader->slices != 0) ? reader->slices : cells_[2]);
    gpu_->Dispatch(&reader->pass[set], PUFFS, 1, 1);
  }

  // The means since the last time, and starts again.
  std::vector<Vector> Means(Reader* reader) {
    gpu_->Execute();
    const auto sums = gpu_->Read<std::array<float, 4>>(reader->results.Get(), PUFFS);
    Clear(reader);
    std::vector<Vector> means;
    for (const auto& sum : sums) means.push_back({sum[0] / sum[3], sum[1] / sum[3], sum[2] / sum[3]});
    return means;
  }
  // The same for the entry Shares: its sums as they are.
  std::vector<Vector> Sums(Reader* reader) {
    gpu_->Execute();
    const auto rows = gpu_->Read<Four>(reader->results.Get(), PUFFS);
    Clear(reader);
    std::vector<Vector> sums;
    for (const Four& row : rows) sums.push_back({row[0], row[1], row[2]});
    return sums;
  }

  // The frame's list from this eye and its grid, as rt_d3d12.hpp makes them.
  void SetTorches(const Camera& camera, size_t grid_torches, bool broken = false) {
    const std::array<float, 3> eye = {static_cast<float>(camera.eye[0]), static_cast<float>(camera.eye[1]), static_cast<float>(camera.eye[2])};
    const std::array<double, 2> corner = {twattila::dlaa_helper::TorchGridCorner(eye[0]), twattila::dlaa_helper::TorchGridCorner(eye[2])};
    list_data_.clear();
    std::vector<GridTorch> grid;
    for (uint32_t index = 0; index < town_.torches.size(); ++index) {
      const Torch& torch = town_.torches[index];
      bridge::RtLight light = {.reach = static_cast<float>(torch.reach), .kind = torch.linear ? bridge::RT_LIGHT_LINEAR : bridge::RT_LIGHT_SMOOTH};
      for (size_t axis = 0; axis < 3; ++axis) {
        light.place[axis] = static_cast<float>(torch.place[axis] - camera.eye[axis]);
        light.colour[axis] = (broken && index % 2 == 1) ? std::numeric_limits<float>::infinity() : static_cast<float>(torch.colour[axis]);
      }
      list_data_.push_back(light);
      if (index < grid_torches) grid.push_back({static_cast<float>(torch.place[0] - corner[0]), static_cast<float>(torch.place[2] - corner[1]), light.reach, index});
    }
    if (!twattila::dlaa_helper::MakeTorchGrid(grid, ENTRY_ROOM, &starts_data_, &entries_data_)) gpu::Fail("the grid has no room");
    gpu_->Write(list_.Get(), list_data_.data(), list_data_.size() * sizeof(list_data_[0]));
    gpu_->Write(starts_.Get(), starts_data_.data(), starts_data_.size() * 4);
    gpu_->Write(entries_.Get(), entries_data_.data(), entries_data_.size() * 4);
    gpu_->Execute();
    corner_ = {static_cast<float>(corner[0]), static_cast<float>(corner[1])};
    grid_eye_ = {static_cast<float>(camera.eye[0] - corner[0]), static_cast<float>(camera.eye[2] - corner[1])};
  }

  // The table for the smoke's reader (dlaa_bridge.h RT_SMOKE_*), from what SetTorches last made.
  void WriteTable(bool whole) {
    std::vector<uint32_t> table(size_t{bridge::RT_SMOKE_TABLE_HEIGHT} * bridge::RT_SMOKE_ROW_WORDS);
    const auto fill = [&](uint32_t row, const auto& data) {
      if (!data.empty()) std::memcpy(table.data() + (size_t{row} * bridge::RT_SMOKE_ROW_WORDS), data.data(), data.size() * sizeof(data[0]));
    };
    const auto word = [](double value) { return std::bit_cast<uint32_t>(static_cast<float>(value)); };
    fill(0, std::array<uint32_t, 12>{frame_, static_cast<uint32_t>(entries_data_.size()), static_cast<uint32_t>(list_data_.size()), whole ? 1u : 0u,
                                     word(camera_.eye[0]), word(camera_.eye[1]), word(camera_.eye[2]), 0u, word(corner_[0]), word(corner_[1]), 0u, 0u});
    fill(bridge::RT_SMOKE_START_ROW, starts_data_);
    fill(bridge::RT_SMOKE_TORCH_ROW, list_data_);
    fill(bridge::RT_SMOKE_ENTRY_ROW, entries_data_);
    gpu_->Execute();
    gpu_->WriteTexture(table_.Get(), table.data(), 16);
    gpu_->Execute();
  }

  // The wall from the eye: endless up and along, so it is the same from every place of a camera that keeps its x. Or the ground, from a camera
  // that keeps its height: its front (clockwise [Microsoft: DirectX Raytracing specification, triangle front face]) looks down.
  void MakeSurface() {
    constexpr float FAR_AWAY = 5000.f;
    const float x = static_cast<float>(town_.wall - town_.eye[0]);
    const float y = static_cast<float>(-town_.eye[1]);
    std::array<std::array<float, 3>, 6> vertices = {{{x, -FAR_AWAY, -FAR_AWAY}, {x, FAR_AWAY, -FAR_AWAY}, {x, FAR_AWAY, FAR_AWAY}, {x, -FAR_AWAY, -FAR_AWAY}, {x, FAR_AWAY, FAR_AWAY}, {x, -FAR_AWAY, FAR_AWAY}}};
    if (town_.ground) {
      vertices = {{{-FAR_AWAY, y, -FAR_AWAY}, {FAR_AWAY, y, -FAR_AWAY}, {FAR_AWAY, y, FAR_AWAY}, {-FAR_AWAY, y, -FAR_AWAY}, {FAR_AWAY, y, FAR_AWAY}, {-FAR_AWAY, y, FAR_AWAY}}};
    }
    // The ground or the wall, and in part 15 what stands on the ground: a record each. Part 15's camera only turns.
    std::array<std::vector<std::array<float, 3>>, 2> parts;
    if (town_.solids.empty()) parts[0].assign(vertices.begin(), vertices.end());
    for (const Triangle& triangle : town_.solids) {
      for (const Vector& corner : triangle.corners) {
        parts[triangle.ground ? 0 : 1].push_back({static_cast<float>(corner[0] - town_.eye[0]), static_cast<float>(corner[1] - town_.eye[1]), static_cast<float>(corner[2] - town_.eye[2])});
      }
    }
    std::vector<gpu::ComPtr<ID3D12Resource>> vertex_buffers;
    std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries;
    for (const auto& part : parts) {
      if (part.empty()) continue;
      vertex_buffers.push_back(gpu_->Upload(part.data(), part.size() * sizeof(part[0])));
      geometries.push_back({.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                            .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
                            .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = static_cast<UINT>(part.size()), .VertexBuffer = {.StartAddress = vertex_buffers.back()->GetGPUVirtualAddress(), .StrideInBytes = 12}}});
    }
    const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
      gpu_->device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = sizes.ResultDataMaxSizeInBytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
      gpu::ComPtr<ID3D12Resource> structure;
      if (FAILED(gpu_->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&structure)))) gpu::Fail("the wall");
      const gpu::ComPtr<ID3D12Resource> scratch = gpu_->Buffer(sizes.ScratchDataSizeInBytes);
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build_desc = {.DestAccelerationStructureData = structure->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
      gpu_->list->BuildRaytracingAccelerationStructure(&build_desc, 0, nullptr);
      gpu_->Finish();
      wall_.push_back(structure);
      return structure->GetGPUVirtualAddress();
    };
    D3D12_RAYTRACING_INSTANCE_DESC instance = {};
    instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
    instance.AccelerationStructure = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = static_cast<UINT>(geometries.size()), .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = geometries.data()});
    for (const uint32_t mask : {0x01u, 0x08u, 0x10u, 0x20u}) {
      instance.InstanceMask = mask;
      const gpu::ComPtr<ID3D12Resource> instances = gpu_->Upload(&instance, sizeof(instance));
      scenes_[mask] = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = instances->GetGPUVirtualAddress()});
    }
  }

  gpu::Device* gpu_;
  const Town& town_;
  const Paths& paths_;
  DXGI_FORMAT format_;
  DXGI_FORMAT age_format_;
  DXGI_FORMAT all_format_ = DXGI_FORMAT_R16G16_FLOAT;
  Cells cells_ = {};
  std::array<gpu::ComPtr<ID3D12Resource>, 2> light_;
  std::array<gpu::ComPtr<ID3D12Resource>, 2> age_;
  gpu::ComPtr<ID3D12Resource> sun_;
  gpu::ComPtr<ID3D12Resource> list_;
  gpu::ComPtr<ID3D12Resource> starts_;
  gpu::ComPtr<ID3D12Resource> entries_;
  gpu::ComPtr<ID3D12Resource> puffs_;
  gpu::ComPtr<ID3D12Resource> shaded_;
  gpu::ComPtr<ID3D12Resource> records_;
  std::array<gpu::ComPtr<ID3D12Resource>, 2> all_;
  gpu::ComPtr<ID3D12Resource> table_;
  // What SetTorches made, and the last run's camera and frame.
  std::vector<bridge::RtLight> list_data_;
  std::vector<uint32_t> starts_data_;
  std::vector<uint32_t> entries_data_;
  std::array<float, 2> corner_ = {};
  std::array<float, 2> grid_eye_ = {};
  Camera camera_;
  uint32_t frame_ = 0;
  uint32_t state_ = 2;  // rt_fog_state's x for what it asked
  std::vector<gpu::ComPtr<ID3D12Resource>> wall_;
  std::map<uint32_t, D3D12_GPU_VIRTUAL_ADDRESS> scenes_;  // by the wall's instance mask
  double near_ = 0.;  // the most VolumeNear was off
};

struct Judged {
  size_t outside = 0;   // puffs past 3 standard errors + 1 %
  double worst = 0.;    // the most a puff is off
  double middle = 0.;   // half of the puffs are off by less
  double together = 0.;
  double error = 0.;    // the largest standard error
  std::vector<std::string> lines;  // a line for each puff outside
  bool Right() const { return outside == 0 && std::abs(together) <= 0.01; }
  // A planted fault with 2 or 3 runs: their own spread puts up to 10 puffs of a sound pass outside; half of all puffs is far past that.
  bool Faulty() const { return outside >= PUFFS / 2; }
  std::string Words() const { return std::format("{} of 64 puffs outside, half within {:.2f} %, at most {:.2f} % off (standard error up to {:.2f} %), all together {:+.3f} %", outside, middle * 100., worst * 100., error * 100., together * 100.); }
};

// Each colour on its own; together: the means of the 64 relative differences.
Judged Judge(const std::vector<std::vector<Vector>>& batches, const std::vector<Vector>& expected) {
  Judged judged;
  std::vector<double> all;
  for (size_t puff = 0; puff < expected.size(); ++puff) {
    double most = 0.;
    bool out = false;
    std::string line = std::format("puff {}:", puff);
    for (size_t axis = 0; axis < 3; ++axis) {
      double sum = 0.;
      double squares = 0.;
      for (const auto& batch : batches) {
        const double relative = (batch[puff][axis] / expected[puff][axis]) - 1.;
        sum += relative;
        squares += relative * relative;
      }
      const double count = static_cast<double>(batches.size());
      const double mean = sum / count;
      const double error = (count > 1.) ? std::sqrt(std::max((squares / count) - (mean * mean), 0.) / (count - 1.)) : 0.;
      out = out || !(std::abs(mean) <= (3. * error) + 0.01);
      most = std::max(most, std::abs(mean));
      line += std::format(" {:+.2f} % (standard error {:.2f} %)", mean * 100., error * 100.);
      judged.error = std::max(judged.error, error);
      judged.together += mean / (3. * static_cast<double>(expected.size()));
    }
    if (out) judged.lines.push_back(line);
    if (out) ++judged.outside;
    all.push_back(most);
  }
  std::ranges::sort(all);
  judged.worst = all.back();
  judged.middle = all[all.size() / 2];
  return judged;
}

// The shaded puffs' share, sum over sum, against the processor's walk: off by so much of all light; the bars are Judged's. `rounded`: how much less
// it may be where the walk is over .9 (part 15's half floats).
Judged JudgeShares(const std::vector<std::vector<Vector>>& batches, const Mixed& expected, double rounded = 0.) {
  Judged judged;
  std::vector<double> all;
  const double count = static_cast<double>(batches.size());
  for (size_t puff = 0; puff < expected.whole.size(); ++puff) {
    double arrives = 0.;
    double whole = 0.;
    for (const auto& batch : batches) {
      arrives += batch[puff][0];
      whole += batch[puff][1];
    }
    const double share = arrives / whole;
    double squares = 0.;
    for (const auto& batch : batches) squares += (batch[puff][0] - (share * batch[puff][1])) * (batch[puff][0] - (share * batch[puff][1]));
    const double error = std::sqrt(squares / (count * (count - 1.))) / (whole / count);
    const double walked = expected.Arrives(puff) / expected.whole[puff];
    const double off = share - walked;
    if (!(std::abs(off) <= (3. * error) + 0.01 + ((off < 0. && walked > 0.9) ? rounded : 0.))) {
      ++judged.outside;
      judged.lines.push_back(std::format("puff {}: share {:.3f}, {:+.2f} % of all light off (standard error {:.2f} %)", puff, share, off * 100., error * 100.));
    }
    judged.error = std::max(judged.error, error);
    judged.together += off / static_cast<double>(expected.whole.size());
    all.push_back(std::abs(off));
  }
  std::ranges::sort(all);
  judged.worst = all.back();
  judged.middle = all[all.size() / 2];
  return judged;
}

// How far puffs are off the light that arrives at their very place, over all of that light.
struct Placed {
  double wrong = 0.;
  double all = 0.;
  std::string Words() const { return std::format("wrong place {:.1f} %, all light {:.1f} %", wrong * 100., all * 100.); }
};
Placed AtPlace(const Town& town, const std::vector<Vector>& places, const std::vector<Vector>& got) {
  Placed placed;
  double arrives = 0.;
  for (size_t puff = 0; puff < places.size(); ++puff) {
    const double wanted = Luminance(town.Light(places[puff])) * GLOW * SMOKE_TORCH_LEVEL;
    placed.wrong += std::abs(Luminance(got[puff]) - wanted);
    placed.all += Luminance(got[puff]);
    arrives += wanted;
  }
  return {placed.wrong / arrives, placed.all / arrives};
}
Placed AtPlace(const Town& town, const std::vector<Vector>& places, const std::vector<Four>& got) {
  std::vector<Vector> light;
  for (const Four& row : got) light.push_back({row[0], row[1], row[2]});
  return AtPlace(town, places, light);
}
// The mean over runs.
struct Runs {
  Placed sum;
  double count = 0.;
  void Add(const Placed& placed) {
    sum.wrong += placed.wrong;
    sum.all += placed.all;
    count += 1.;
  }
  Placed Mean() const { return {sum.wrong / count, sum.all / count}; }
};

double LeastShare(const std::vector<Four>& got) {
  double least = 1e9;
  for (const Four& row : got) least = std::min<double>(least, row[3]);
  return least;
}

// Part 15, the sun (its own run): the place `ground` rises to at z, a ridge along x, or flat (`half` 0).
struct Ridge {
  double middle = 0.;
  double half = 0.;
  double height = 0.;
};

// A town without torches: the ground (y = 0, or a ridge on it), its front down as the game winds it, and `houses`, boxes from corner to corner.
Town MakeSunny(const Vector& eye, double pitch, const Vector& sun, const Ridge& ridge, const std::vector<std::array<Vector, 2>>& houses) {
  constexpr double FAR_AWAY = 5000.;
  Town town = {.ground = true, .eye = eye, .pitch = pitch, .back = {}, .sun = sun};
  const auto strip = [&](double from, double from_height, double to, double to_height) {
    town.solids.push_back({{{{-FAR_AWAY, from_height, from}, {FAR_AWAY, from_height, from}, {FAR_AWAY, to_height, to}}}, true});
    town.solids.push_back({{{{-FAR_AWAY, from_height, from}, {FAR_AWAY, to_height, to}, {-FAR_AWAY, to_height, to}}}, true});
  };
  if (ridge.half > 0.) {
    strip(-FAR_AWAY, 0., ridge.middle - ridge.half, 0.);
    strip(ridge.middle - ridge.half, 0., ridge.middle, ridge.height);
    strip(ridge.middle, ridge.height, ridge.middle + ridge.half, 0.);
    strip(ridge.middle + ridge.half, 0., FAR_AWAY, 0.);
  } else {
    strip(-FAR_AWAY, 0., FAR_AWAY, 0.);
  }
  town.height_at = [ridge](double z) { return (ridge.half > 0.) ? std::max(0., ridge.height * (1. - (std::abs(z - ridge.middle) / ridge.half))) : 0.; };
  for (const auto& [low, high] : houses) {
    for (size_t axis = 0; axis < 3; ++axis) {
      for (const Vector& side : {low, high}) {
        const auto corner = [&](double u, double v) {
          Vector at = {};
          at[axis] = side[axis];
          at[(axis + 1) % 3] = (u == 0.) ? low[(axis + 1) % 3] : high[(axis + 1) % 3];
          at[(axis + 2) % 3] = (v == 0.) ? low[(axis + 2) % 3] : high[(axis + 2) % 3];
          return at;
        };
        town.solids.push_back({{corner(0., 0.), corner(1., 0.), corner(1., 1.)}, false});
        town.solids.push_back({{corner(0., 0.), corner(1., 1.), corner(0., 1.)}, false});
      }
    }
  }
  return town;
}

// 15 the sun's share: S1 the pair (32 puffs in the sun before a wall's shaded side: at least .95; 32 in the wall's shadow before sunlit ground: at
// most .05; each two cells from the shadow's edge), standing. S2 64 puffs anywhere: the share is the processor's walk's within 3 standard errors
// + 1 %, for a standing camera and in the frame a fast turn ends (a copy whose sharp read is not cut); in half floats another 3.5 % less where the
// walk is over .9, for an average there comes back to 1 only up to .968. S3 flat ground, puffs .3 to 3 m over it: at least .99, though their cells
// reach under it; a house's shadow, .3 to 1 m over the ground: at most .05; a ridge steeper than the sun is high, .3 to 3 m over its shaded side:
// each puff the processor's walk's by S2's bars, for its cells reach past the shadow's edge near the crest (on paper up to .4 of the sun there); at
// most .01 where none of them does. S4 the torches' light, its age and its whole are the same bits with the sun asked or not. S5 the sun without the torches' grid: the
// same bits of it; no sun sent: 1. S6 a store of the sun alone holds the same bits, after two frames and after 200. S7 a sun of .02: the walk again;
// two runs the same bits; a reset. S8 past a side and past 800 m the edge's share to .001, before the near plane 1; no share this frame: the
// surface's shadow as handed in. S9 a sun 10 degrees high behind a hill more than 1,000 m from the puffs: at most .01; the same ground without the
// hill: at least .99 (NVIDIA's rooms have no such distance: 1,000 m was a number of ours). All bars from before the first run (N\smsh\brief.md, the
// ground's by its ruling of 12-25; S9's are S3's).
void Sun(gpu::Device* gpu, const Paths& paths) {
  const Cells cells = bridge::VolumeCells(bridge::RT_VOLUME_HIGH, WIDTH, HEIGHT);
  const double degree = 0.017453292519943295;
  const double low_side = std::cos(40. * degree);
  const double high_side = std::sin(40. * degree);
  const auto reader_copy = [&](const std::string& name, const std::string& from, const std::string& to) { return paths.Faulty("rt_smoke_light.hlsli", name, {{from, to}}); };
  constexpr uint32_t SUN = 8;
  constexpr uint32_t TORCHES = 4;
  constexpr uint32_t ALONE = 16;
  const auto of_x = [](const std::vector<Four>& got, size_t first, size_t count) {
    std::array<double, 2> ends = {1e9, -1e9};
    for (size_t index = first; index < first + count; ++index) ends = {std::min<double>(ends[0], got[index][0]), std::max<double>(ends[1], got[index][0])};
    return ends;
  };

  // A wall along the way ahead, the sun behind it: its shadow falls to the left.
  Town walled = MakeSunny({-15., 30., 0.}, -0.12, {low_side, high_side, 0.}, {}, {{{{10., 0., 60.}, {14., 20., 260.}}}});
  const Camera camera = walled.CameraAt(0.);
  std::mt19937 random(11);
  const auto between = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(random); };
  const auto in_picture = [&](const Vector& place) {
    const Vector seen = camera.Seen(place);
    return seen[2] > 20. && seen[0] > 0.05 && seen[0] < 0.95 && seen[1] > 0.05 && seen[1] < 0.95;
  };
  std::vector<Vector> pair;
  std::vector<Vector> surfaces;  // what each puff's pixel shows behind it
  const Views views(walled, cells, {});
  for (int attempt = 0; pair.size() < 64; ++attempt) {
    if (attempt == 20000000) gpu::Fail("no place for the pair's puffs");
    const bool sunny = pair.size() < 32;
    const Vector place = {between(-40., 9.), between(0.5, 19.), between(60., 255.)};
    if (!in_picture(place)) continue;
    const Vector way = {place[0] - camera.eye[0], place[1] - camera.eye[1], place[2] - camera.eye[2]};
    const double hit = walled.Meets(place, way);
    if (hit > 100.) continue;
    // A finger's breadth before the surface.
    const double end = hit - (0.01 / std::sqrt(Dot(way, way)));
    const Vector surface = {place[0] + (way[0] * end), place[1] + (way[1] * end), place[2] + (way[2] * end)};
    if (walled.Sunlit(place)[0] != (sunny ? 1. : 0.) || walled.Sunlit(surface)[0] != (sunny ? 0. : 1.)) continue;
    const Vector at = views.SeenBy(0, place);
    bool clear = true;
    size_t samples = 0;
    for (int step = 0; clear && step < 125; ++step) {
      const std::array<double, 4> lit = walled.Sunlit(views.PlaceOf(0, {at[0] + (step % 5) - 2., at[1] + (step / 5 % 5) - 2., at[2] + (step / 25) - 2.}));
      if (lit[3] == 0.) continue;
      ++samples;
      clear = lit[0] == (sunny ? 1. : 0.);
    }
    if (!clear || samples < 25) continue;
    pair.push_back(place);
    surfaces.push_back(surface);
  }
  Store store(gpu, walled, paths);
  const auto pair_words = [](const std::array<double, 2>& sunny, const std::array<double, 2>& dark) {
    return std::format("in the sun before the wall's shaded side at least {:.4f}, in its shadow before sunlit ground at most {:.4f}", sunny[0], dark[1]);
  };
  const auto pair_right = [&](const std::vector<Four>& got) { return of_x(got, 0, 32)[0] >= 0.95 && of_x(got, 32, 32)[1] <= 0.05; };
  const auto say_pair = [&](const std::vector<Four>& got) { return pair_words(of_x(got, 0, 32), of_x(got, 32, 32)); };
  store.Run({.pass_bits = SUN | TORCHES});
  const std::vector<Four> stands = store.Smoke(pair, {.entry = "Sun"});
  Report(pair_right(stands), "15 S1 the pair: " + say_pair(stands));
  const std::vector<Four> at_surface = store.Smoke(surfaces, {.entry = "Sun"});
  Report(!pair_right(at_surface), "fault, the share taken at the surface behind the puff: " + say_pair(at_surface));
  const std::vector<Four> always = store.Smoke(pair, {.reader_fault = reader_copy("sun_always", "return (sun.y > 1e-3f) ? saturate(sun.x / sun.y) : 1.f;", "return 1.f;"), .entry = "Sun"});
  Report(!pair_right(always), "fault, the share left at 1: " + say_pair(always));
  const std::vector<Four> not_there = store.Smoke(pair, {.store = false, .entry = "Sun"});
  Report(of_x(not_there, 0, 64) == std::array<double, 2>{0.25, 0.25}, "15 S8 no share this frame: the surface's shadow as handed in");
  {
    // S8, the ends.
    std::vector<Vector> places;  // past a side or the end, then on it
    for (const double depth : {60., 150., 240., 500.}) {
      const std::array<std::array<double, 4>, 4> sides = {{{-0.3, 0.6, 0., 0.6}, {1.2, 0.6, 1., 0.6}, {0.5, 1.3, 0.5, 1.}, {0.6, 1.4, 0.6, 1.}}};
      for (const auto& side : sides) {
        places.push_back(camera.Place(side[0], side[1], depth));
        places.push_back(camera.Place(side[2], side[3], depth));
      }
    }
    for (const double across : {0.2, 0.5, 0.8}) {
      places.push_back(camera.Place(across, 0.4, 1200.));
      places.push_back(camera.Place(across, 0.4, bridge::RT_VOLUME_RANGE + NEAR_PLANE));
    }
    const std::vector<Four> ends = store.Smoke(places, {.entry = "Sun"});
    double most = 0.;
    for (size_t index = 0; index < ends.size(); index += 2) most = std::max<double>(most, std::abs(ends[index][0] - ends[index + 1][0]));
    const std::vector<Four> behind = store.Smoke({camera.Place(0.5, 0.5, 0.1), camera.Place(0.5, 0.5, -5.), camera.Place(0.3, 0.7, -40.)}, {.entry = "Sun"});
    Report(most <= 1e-3 && of_x(behind, 0, behind.size()) == std::array<double, 2>{1., 1.}, std::format("15 S8 past the ends the edge's share: at most {:.5f} off; before the near plane 1", most));
  }

  // S6 and S5 and S4: the bits.
  {
    Store alone(gpu, walled, paths, DXGI_FORMAT_R16G16_FLOAT);
    for (const uint32_t frames : {2u, 200u}) {
      const Got both = store.Run({.frames = frames, .pass_bits = SUN | TORCHES, .ages = true});
      const Got sun_alone = alone.Run({.frames = frames, .pass_bits = SUN | ALONE, .ages = true});
      Report(both.sun_bytes == sun_alone.sun_bytes && both.sun_bytes != 0 && both.age == sun_alone.age,
             std::format("15 S6 the sun alone, {} frames: {:08X}, beside the torches {:08X}", frames, sun_alone.sun_bytes, both.sun_bytes));
    }
    const std::vector<Four> of_alone = alone.Smoke(pair, {.entry = "Sun"});
    Report(pair_right(of_alone), "15 S6 the pair out of the sun's own store: " + say_pair(of_alone));
    const std::vector<Four> fourth = alone.Smoke(pair, {.reader_fault = reader_copy("sun_fourth", "((rt_fog_state.x & 8u) != 0u) ? light.xy", "false ? light.xy"), .entry = "Sun"});
    Report(!pair_right(fourth), "fault, the share read as a fourth channel the sun's own store does not have: " + say_pair(fourth));
    const Got with = store.Run({.frames = 200, .pass_bits = SUN | TORCHES});
    const Got without_grid = store.Run({.frames = 200, .pass_bits = SUN});
    Report(with.sun_bytes == without_grid.sun_bytes, std::format("15 S5 the sun without the torches' grid: {:08X}, with it {:08X}", without_grid.sun_bytes, with.sun_bytes));
    Report(store.Run({.frames = 200, .pass_bits = SUN | TORCHES}).sun_bytes == with.sun_bytes, "15 S7 two runs the same bits");
    Report(store.Run({.frames = 201, .pass_bits = SUN | TORCHES}).sun_bytes != with.sun_bytes, "fault, a frame more: other bits");
    const Got reset = store.Run({.frames = 200, .pass_bits = SUN | TORCHES, .reset_step = 40});
    const Got began = store.Run({.frames = 160, .pass_bits = SUN | TORCHES, .first_frame = FIRST_FRAME + 40});
    Report(reset.sun_bytes == began.sun_bytes && reset.sun_bytes != with.sun_bytes, "15 S7 a reset: the bits of a store that began there");
    store.Run({.frames = 200, .pass_bits = SUN | TORCHES, .sun_there = false});
    Report(of_x(store.Smoke(pair, {.entry = "Sun"}), 0, 64) == std::array<double, 2>{1., 1.}, "15 S5 no sun sent: every share 1");
  }

  // S2 and S7: against the processor's walk, on a store without its roundings; the shipped one for a standing camera.
  std::vector<Vector> anywhere;
  while (anywhere.size() < PUFFS) {
    const Vector place = {between(-60., 60.), between(0.3, 25.), between(60., 350.)};
    if (!in_picture(place) || (place[0] > 9.5 && place[0] < 14.5 && place[1] < 20.5 && place[2] > 59.5 && place[2] < 260.5)) continue;
    anywhere.push_back(place);
  }
  walled.puffs = anywhere;
  walled.shaded = anywhere;
  const std::string cut_samples = "samples = clamp(samples, fewest_samples, most_samples);";
  const std::string uncut = paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", "sun_uncut",
                                         {{"\"./rt_smoke_light.hlsli\"", "\"" + paths.Faulty("dlaa_helper\\rt_smoke_light.hlsli", "sun_uncut_memory", {{cut_samples, ""}, {"return clamp(light, least, most);", "return light;"}}) + "\""}});
  const auto fast = [&](Store* of, const std::string& pass_file, bool last_camera = true) {
    std::vector<std::vector<Vector>> shares;
    for (uint32_t run = 0; run < FAST_RUNS; ++run) {
      shares.push_back(of->Run({.pass_file = pass_file, .moving = FAST_FRAMES, .turn = FAST_TURN, .last_camera = last_camera, .frames = FAST_FRAMES + 1, .pass_bits = SUN | TORCHES,
                                .first_frame = FIRST_FRAME * (run + 1), .shares = true}).shares[0]);
    }
    return shares;
  };
  {
    Store whole(gpu, walled, paths, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R16_UNORM);
    const Mixed walk = Expected(walled, cells, anywhere, {.moved_read = false});
    const auto say = [](const Judged& judged) {
      for (const std::string& line : judged.lines) std::printf("INFO 15 outside: %s\n", line.c_str());
    };
    const Judged still = JudgeShares(whole.Run({.batches = 8, .pass_bits = SUN | TORCHES, .shares = true}).shares, walk);
    Report(still.Right(), "15 S2 a standing camera, a store without its roundings: " + still.Words());
    say(still);
    Store shipped(gpu, walled, paths);
    const Judged halves = JudgeShares(shipped.Run({.batches = 8, .pass_bits = SUN | TORCHES, .shares = true}).shares, walk, 0.035);
    Report(halves.outside == 0, "15 S2 the shipped formats: " + halves.Words());
    say(halves);
    const Mixed walk_fast = Expected(walled, cells, anywhere, {.moving = FAST_FRAMES, .turn = FAST_TURN, .moved_read = false});
    const Judged turned = JudgeShares(fast(&whole, uncut), walk_fast);
    Report(turned.Right(), "15 S2 in the frame a fast turn ends: " + turned.Words());
    say(turned);
    const Judged stuck = JudgeShares(fast(&whole, uncut, false), walk_fast);
    Report(!stuck.Right(), "fault, last frame's camera left out: " + stuck.Words());
    // The set of the frame before, read with this frame's rows: against the light at the very place, beside the right one's.
    whole.Run({.moving = FAST_FRAMES, .turn = FAST_TURN, .frames = FAST_FRAMES + 1, .pass_bits = SUN | TORCHES});
    const auto off_place = [&](const std::vector<Four>& got) {
      double off = 0.;
      for (size_t puff = 0; puff < PUFFS; ++puff) off += std::abs(got[puff][0] - walled.Sunlit(anywhere[puff])[0]) / PUFFS;
      return off;
    };
    const double right_set = off_place(whole.Smoke(anywhere, {.entry = "Sun"}));
    const double other_set = off_place(whole.Smoke(anywhere, {.entry = "Sun", .other_set = true}));
    Report(other_set >= 1.25 * right_set && other_set > 0.05, std::format("fault, the other set in the turn: {:.3f} off the place's own share in the mean, this frame's set {:.3f}", other_set, right_set));
    walled.softness = 0.02;
    const Judged soft = JudgeShares(whole.Run({.batches = 8, .pass_bits = SUN | TORCHES, .shares = true}).shares, Expected(walled, cells, anywhere, {.moved_read = false}));
    Report(soft.Right(), "15 S7 a sun of .02: " + soft.Words());
    say(soft);
    walled.softness = 0.;
  }

  // S3: the ground.
  const Vector behind = {0., high_side, low_side};  // the sun ahead of the camera
  const auto over_ground = [&](const Town& town, const Vector& from, const Vector& to) {
    std::vector<Vector> places;
    for (int attempt = 0; places.size() < PUFFS; ++attempt) {
      if (attempt == 1000000) gpu::Fail("no place for the ground's puffs");
      const Vector place = {between(from[0], to[0]), between(from[1], to[1]), between(from[2], to[2])};
      const Vector seen = town.CameraAt(0.).Seen(place);
      if (seen[0] < 0.05 || seen[0] > 0.95 || seen[1] < 0.05 || seen[1] > 0.95) continue;
      places.push_back({place[0], place[1] + town.height_at(place[2]), place[2]});
    }
    return places;
  };
  const auto over = [&](const Town& town, const Vector& from, const Vector& to, uint32_t quality, const std::string& pass_file) {
    Store of(gpu, town, paths, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM, quality);
    of.Run({.pass_file = pass_file, .pass_bits = SUN | TORCHES});
    return of_x(of.Smoke(over_ground(town, from, to), {.entry = "Sun"}), 0, PUFFS);
  };
  const auto pass_copy = [&](const std::string& name, const std::vector<std::pair<std::string, std::string>>& changes) { return paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", name, changes); };
  const std::string no_sample = "? 0.f : float2(0.f, 1.f);";
  const Town flat = MakeSunny({0., 60., 0.}, -0.36651914291880922, behind, {}, {});
  const Town house = MakeSunny({0., 60., 0.}, -0.36651914291880922, behind, {}, {{{{-10., 0., 150.}, {10., 12., 170.}}}});
  Town hill = MakeSunny({0., 60., 0.}, -0.36651914291880922, behind, {180., 20., 30.}, {});
  hill.shaded = over_ground(hill, {-40., 0.3, 164.}, {40., 3., 174.});
  hill.puffs = hill.shaded;
  // The ridge's puffs: all of them against the walk; those whose cells hold none of the sun there, and the most the store gives one of them.
  struct Shaded {
    Judged judged;
    size_t dark = 0;
    double most = 0.;
    double reader = 0.;  // the most the smoke's own reader is off the two averages' quotient, all puffs
    [[nodiscard]] std::string Words() const {
      return std::format("at most {:.4f} at the {} puffs without the sun in their cells, the smoke's reader at most {:.6f} off; against the processor's walk: {}", most, dark, reader, judged.Words());
    }
  };
  const auto over_ridge = [&](uint32_t quality, const std::string& pass_file) {
    Store of(gpu, hill, paths, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM, quality);
    const std::vector<std::vector<Vector>> shares = of.Run({.pass_file = pass_file, .batches = 8, .pass_bits = SUN | TORCHES, .shares = true}).shares;
    const Mixed walk = Expected(hill, bridge::VolumeCells(quality, WIDTH, HEIGHT), hill.shaded, {.moved_read = false});
    Shaded shaded = {.judged = JudgeShares(shares, walk, 0.035)};
    for (size_t puff = 0; puff < PUFFS; ++puff) {
      for (const std::vector<Vector>& batch : shares) shaded.reader = std::max(shaded.reader, batch[puff][2]);
      if (walk.Arrives(puff) != 0.) continue;
      ++shaded.dark;
      for (const std::vector<Vector>& batch : shares) shaded.most = std::max(shaded.most, batch[puff][0] / batch[puff][1]);
    }
    return shaded;
  };
  for (const auto& [quality, name] : {std::pair{bridge::RT_VOLUME_MEDIUM, "Medium"}, std::pair{bridge::RT_VOLUME_HIGH, "High"}}) {
    const auto open = over(flat, {-60., 0.3, 70.}, {60., 3., 350.}, quality, "");
    Report(open[0] >= 0.99, std::format("15 S3 {} over flat ground: at least {:.4f}", name, open[0]));
    const auto dark = over(house, {-3., 0.3, 143.}, {3., 1., 144.}, quality, "");
    Report(dark[1] <= 0.05, std::format("15 S3 {} in a house's shadow, over the ground: at most {:.4f}", name, dark[1]));
    const Shaded shaded = over_ridge(quality, "");
    Report(shaded.most <= 0.01 && shaded.dark >= PUFFS / 4 && shaded.judged.outside == 0 && shaded.reader < 1e-3, std::format("15 S3 {} over a ridge's shaded side: {}", name, shaded.Words()));
    for (const std::string& line : shaded.judged.lines) std::printf("INFO 15 S3 outside: %s\n", line.c_str());
  }
  const auto counted = over(flat, {-60., 0.3, 70.}, {60., 3., 350.}, bridge::RT_VOLUME_MEDIUM, pass_copy("sun_counted", {{no_sample, "? float2(0.f, 1.f) : float2(0.f, 1.f);"}}));
  Report(!(counted[0] >= 0.99), std::format("fault, a point under the ground counted as dark, over flat ground: at least {:.4f}", counted[0]));
  const Shaded goes_on = over_ridge(bridge::RT_VOLUME_MEDIUM,
                                    pass_copy("sun_goes_on", {{no_sample, "? (OCCLUDED_KIND_A(at + ray.Direction * (sun_query.CommittedRayT() + SHADE_RAY_OFFSET), ray.Direction, AIR_SUN_RANGE, SUN_RAYS_GRASS_APART) ? float2(0.f, 1.f) : 1.f) : float2(0.f, 1.f);"}}));
  Report(goes_on.most > 0.01 && goes_on.judged.outside != 0, "fault, the ray goes on from where it leaves the ground, over a ridge's shaded side: " + goes_on.Words());

  // S9: a far hill.
  const Vector low_sun = {0., std::sin(10. * degree), std::cos(10. * degree)};
  const Town far_hill = MakeSunny({0., 60., 0.}, -0.36651914291880922, low_sun, {1700., 200., 500.}, {});
  const Town no_hill = MakeSunny({0., 60., 0.}, -0.36651914291880922, low_sun, {}, {});
  const double nearest = far_hill.Meets({0., 3., 350.}, low_sun);
  const double farthest = far_hill.Meets({0., 0.3, 70.}, low_sun);
  const auto behind_hill = over(far_hill, {-60., 0.3, 70.}, {60., 3., 350.}, bridge::RT_VOLUME_HIGH, "");
  Report(nearest > 1000. && farthest < 10000. && behind_hill[1] <= 0.01, std::format("15 S9 in the shadow of a hill {:.0f} to {:.0f} m away: at most {:.4f}", nearest, farthest, behind_hill[1]));
  const auto before_hill = over(no_hill, {-60., 0.3, 70.}, {60., 3., 350.}, bridge::RT_VOLUME_HIGH, "");
  Report(before_hill[0] >= 0.99, std::format("15 S9 the same ground without the hill: at least {:.4f}", before_hill[0]));
  const auto short_ray = over(far_hill, {-60., 0.3, 70.}, {60., 3., 350.}, bridge::RT_VOLUME_HIGH, pass_copy("sun_short", {{"ray.TMax = AIR_SUN_RANGE;", "ray.TMax = 1000.f;"}}));
  Report(!(short_ray[1] <= 0.01), std::format("fault, a ray of 1,000 m toward the sun, in the far hill's shadow: {:.4f} to {:.4f}", short_ray[0], short_ray[1]));

  // S4: with torches in the town, their light with the sun and without.
  const Town town = MakeTown("");
  Store lit(gpu, town, paths);
  const Got torches_alone = lit.Run({.frames = 160, .ages = true});
  const Got with_sun = lit.Run({.frames = 160, .pass_bits = SUN | TORCHES, .ages = true});
  Report(torches_alone.bytes == with_sun.bytes && torches_alone.age == with_sun.age && torches_alone.bytes[0] != 0, "15 S4 the torches' light, its whole and its age: the same bits with the sun asked");
}

// Part 16: the store and the torches' grid as the paths' and the reflections' smoke reads them (lit_probe.hlsl).
void PathSmoke(gpu::Device* gpu, const Paths& paths) {
  constexpr uint32_t SUN = 2;  // rt_smoke_lit.hlsli SMOKE_STORE_*
  constexpr uint32_t TORCHES = 4;
  constexpr uint32_t GRID = 8;
  constexpr uint32_t ALONE = 16;
  constexpr uint32_t SHARES = SUN | TORCHES | GRID;  // without the grid's bit they are real torches (part 21)
  constexpr size_t PLACES_READ = 1000;
  std::mt19937 random(1604);
  const auto between = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(random); };
  for (const Vector& eye : {Vector{0., 30., 0.}, Vector{-13.7, 30., 2049.3}}) {
    const std::string where = std::format("the eye at ({}, {})", eye[0], eye[2]);
    Town town;
    town.eye = eye;
    for (int torch = 0; torch < 300; ++torch) {
      town.torches.push_back({{eye[0] + between(-120., 120.), between(1., 8.), eye[2] + between(-120., 120.)}, between(5., 20.), {between(100., 900.), between(50., 500.), between(10., 200.)}, (torch % 3) == 0});
    }
    const Camera camera = town.CameraAt(0.);
    const double near_plane = NEAR_PLANE;
    std::vector<Vector> inside;
    for (size_t place = 0; place < PLACES_READ; ++place) inside.push_back(camera.Place(between(0.01, 0.99), between(0.01, 0.99), between(1., 790.)));
    const std::vector<Vector> outside = {camera.Place(0.5, 0.5, -20.), camera.Place(-0.01, 0.5, 100.), camera.Place(1.01, 0.5, 100.), camera.Place(0.5, -0.01, 100.), camera.Place(0.5, 1.01, 100.), camera.Place(0.5, 0.5, 805.)};

    Store store(gpu, town, paths);
    store.Ramp(0, 1.f, 1.f);
    store.Ramp(1, 0.5f, 1.f);
    // The most that the torches' share is off its ramp, in the half cells there; the sun's off a quarter.
    struct Off {
      double torches = 0.;
      double sun = 0.;
      [[nodiscard]] bool Right() const { return torches <= 1. && sun <= 1e-3; }
      [[nodiscard]] std::string Words() const { return std::format("the torches' share at most {:.2f} half cells off, the sun's {:.4f}", torches, sun); }
    };
    const auto off_ramp = [&](const std::vector<PathLit>& got, double scale) {
      Off off;
      const double slices = bridge::VolumeCells(bridge::RT_VOLUME_HIGH, WIDTH, HEIGHT)[2];
      for (size_t place = 0; place < inside.size(); ++place) {
        const double depth = camera.Seen(inside[place])[2];
        const double slice = std::sqrt((depth - near_plane) / bridge::RT_VOLUME_RANGE);
        // A slice's half depth and a half float's step.
        const double half = (bridge::RT_VOLUME_RANGE * ((slice / slices) + (0.25 / (slices * slices)))) + 0.5;
        off.torches = std::max(off.torches, std::abs((got[place].torches_share * 1000. / scale) - depth) / half);
        off.sun = std::max(off.sun, std::abs(got[place].sun_share - 0.25));
      }
      return off;
    };
    for (const uint32_t set : {0u, 1u}) {
      const double scale = (set == 0) ? 1. : 0.5;
      const Off off = off_ramp(store.PathSmoke(inside, set | SHARES), scale);
      Report(off.Right(), std::format("16 a ramp in set {}, {}: {}", set, where, off.Words()));
      const Off other = off_ramp(store.PathSmoke(inside, (set ^ 1u) | SHARES), scale);
      Report(!other.Right(), std::format("fault, the other set than {}: {}", set, other.Words()));
      const Off shifted = off_ramp(store.PathSmoke(inside, set | SHARES, 62), scale);
      Report(!shifted.Right(), std::format("fault, the word one place too early, set {}: {}", set, shifted.Words()));
      const std::array<tw_test::Planted, 1> three_colours = {{{"rt_smoke_lit.hlsli", "saturate(stored.r / samples.x)", "saturate(dot(stored.rgb, float3(0.2126f, 0.7152f, 0.0722f)) / samples.x)"}}};
      const Off coloured = off_ramp(store.PathSmoke(inside, set | SHARES, 63, nullptr, three_colours), scale);
      Report(!coloured.Right(), std::format("fault, the store taken for red, green and blue, set {}: {}", set, coloured.Words()));
    }
    const auto all_are = [](const std::vector<PathLit>& got, double torches, double sun) {
      return std::ranges::all_of(got, [&](const PathLit& each) { return std::abs(each.torches_share - torches) <= 1e-3 && std::abs(each.sun_share - sun) <= 1e-3; });
    };
    Report(all_are(store.PathSmoke(outside, SHARES), 0., 0.), "16 outside the store: neither light, " + where);
    Report(all_are(store.PathSmoke(outside, 0), 1., 1.) && all_are(store.PathSmoke(inside, 0), 1., 1.), "16 no store this frame: all of both, " + where);
    store.Ramp(0, 0.f, 0.f);
    Report(all_are(store.PathSmoke(inside, SHARES), 1., 1.), "16 a store that counted nothing: all of both, " + where);

    // The torches' light without shadows, near the ground where they stand, through the grid.
    std::vector<Vector> low;
    for (size_t place = 0; place < PLACES_READ; ++place) {
      const Torch& torch = town.torches[place % town.torches.size()];
      low.push_back({torch.place[0] + between(-0.6, 0.6) * torch.reach, torch.place[1] + between(-0.3, 0.3) * torch.reach, torch.place[2] + between(-0.6, 0.6) * torch.reach});
    }
    const std::vector<PathLit> lit = store.PathSmoke(low, GRID);
    double most = 0.;
    for (size_t place = 0; place < low.size(); ++place) {
      const Vector right = town.Light(low[place], 0, SIZE_MAX, false);
      for (size_t channel = 0; channel < 3; ++channel) most = std::max(most, std::abs(lit[place].light[channel] - right[channel]) / std::max(right[channel], 1.));
    }
    Report(most <= 1e-3, std::format("16 every torch in reach of {} places, {}: at most {:.5f} % off", low.size(), where, most * 100.));
    Report(std::ranges::all_of(store.PathSmoke(low, 0), [](const PathLit& each) { return each.light == Vector{}; }), "16 without a grid no torch, " + where);

    Store alone(gpu, town, paths, DXGI_FORMAT_R16G16_FLOAT);
    alone.Ramp(0, 1.f, 1.f, true);
    Report(all_are(alone.PathSmoke(inside, SUN | ALONE), 1., 0.25), "16 a store of the sun alone: its share, all of the torches' light, " + where);
  }
  // The near plane, which the store's cells begin at, out of the battle's registers and the campaign map's.
  Town plain;
  plain.torches.push_back({{0., 5., 20.}, 10., {1., 1., 1.}});
  Store store(gpu, plain, paths);
  const Camera camera(Vector{0., 30., 0.}, 0.3, -0.5);
  for (const auto& [name, near_plane, far_plane] : {std::tuple{"a battle", 0.3, 6000.}, std::tuple{"the campaign map", 1.7, 1500.}}) {
    Rows rows = camera.Registers(camera.eye);
    const double scale = far_plane / (far_plane - near_plane);
    for (size_t column = 0; column < 3; ++column) rows[8 + column] = static_cast<float>(camera.forward[column] * scale);
    rows[11] = static_cast<float>(-near_plane * scale);
    const double got = store.PathSmoke({{0., 30., 10.}}, 0, 63, &rows)[0].near_plane;
    const double sent = bridge::VolumeNear(rows.data());
    Report(std::abs(got - sent) <= 1e-4 && std::abs(got - near_plane) <= 1e-3, std::format("16 the near plane of {}: {:.5f}, the helper's {:.5f}", name, got, sent));
  }
}

// Part 17: five cards on rays from the camera against the game's own pixel shader (`shaders`: its files' folder), under the sky, the sun and
// one torch, the store giving a quarter of the sun.
void CardLight(gpu::Device* gpu, const Paths& paths, const std::string& shaders) {
  constexpr uint32_t ACROSS = 384;
  constexpr uint32_t DOWN = 216;
  constexpr uint32_t PICTURE = 64;  // 2 x 2 cells: smoke, smoke, flame, smoke
  constexpr float RAMP = 10.f;      // the torches' share: metres / 100
  constexpr float LEVEL = 1.5f;
  constexpr float AMBIENT_SCALE = 1.44f;  // the game's, with its picture in high range (360 x .004)
  Town town;
  town.eye = {0., 30., 0.};
  const Camera camera = town.CameraAt(0.);
  town.torches.push_back({camera.Place(0.55, 0.35, 25.), 120., {900., 500., 200.}, true});

  std::vector<Four> picture;
  for (uint32_t row = 0; row < PICTURE; ++row) {
    for (uint32_t column = 0; column < PICTURE; ++column) {
      const bool flame = row >= PICTURE / 2 && column < PICTURE / 2;
      const float opacity = 0.6f + (0.25f * std::sin(static_cast<float>(column) * 0.45f) * std::cos(static_cast<float>(row) * 0.3f));
      const float grey = opacity * (0.7f + (0.25f * std::cos(static_cast<float>(row + column) * 0.2f)));
      picture.push_back(flame ? Four{opacity + 0.5f, opacity + 0.2f, opacity * 0.5f, opacity} : Four{grey, grey, grey, opacity});
    }
  }
  // Not in the order of their distance.
  struct Placed {
    const char* name;
    tw_test::SmokeCard card;
    bool sky_alone = false;  // outside the store
  };
  // `middle` from the camera; turned to it, but for `tilt` round its own height and `roll` in its plane.
  const auto stand = [&](const Vector& place, double half, double tilt, double roll, tw_test::SmokeCard card) {
    const Vector way = {place[0] - camera.eye[0], place[1] - camera.eye[1], place[2] - camera.eye[2]};
    const Camera facing({}, std::atan2(way[0], way[2]) + tilt, std::asin(way[1] / std::sqrt(Dot(way, way))));
    for (size_t axis = 0; axis < 3; ++axis) {
      card.middle[axis] = static_cast<float>(way[axis]);
      card.side[axis] = static_cast<float>(half * ((std::cos(roll) * facing.right[axis]) + (std::sin(roll) * facing.up[axis])));
      card.up[axis] = static_cast<float>(half * ((std::cos(roll) * facing.up[axis]) - (std::sin(roll) * facing.right[axis])));
    }
    card.picture = 1u;
    return card;
  };
  constexpr std::array<float, 4> FIRST = {0.f, 0.f, 0.5f, 0.5f};
  constexpr std::array<float, 4> SECOND = {0.5f, 0.f, 0.5f, 0.5f};
  constexpr std::array<float, 4> FLAME = {0.f, 0.5f, 0.5f, 0.5f};
  constexpr std::array<float, 4> LAST = {0.5f, 0.5f, 0.5f, 0.5f};
  const std::vector<Placed> placed = {
      {"far smoke", stand(camera.Place(0.44, 0.6, 30.), 5., 0.2, 0.4, {.kind = 2, .opacity = 0.75f, .own_light = 0.f, .colour = {12.f / 15.f, 20.f / 31.f, 10.f / 31.f}, .cell = FIRST, .next_cell = {0.5f, 0.f}, .mix = 8.f / 31.f})},
      {"behind the camera", stand(camera.Place(0.5, 0.4, -25.), 4., -0.2, 0.3, {.kind = 2, .opacity = 0.875f, .own_light = 0.f, .colour = {1.f, 25.f / 31.f, 28.f / 31.f}, .cell = LAST, .next_cell = {0.5f, 0.5f}}), true},
      {"flame", stand(camera.Place(0.52, 0.45, 40.), 5., 0., -0.5, {.kind = 2, .opacity = 1.f, .own_light = 2.f, .glow = 2.f, .colour = {1.f, 24.f / 31.f, 15.f / 31.f}, .cell = FLAME, .next_cell = {0.f, 0.5f}})},
      {"past the store's side", stand(camera.Place(1.5625, 0.5, 30.), 6., 0.1, 0.2, {.kind = 2, .opacity = 0.75f, .own_light = 0.f, .colour = {9.f / 15.f, 1.f, 22.f / 31.f}, .cell = SECOND, .next_cell = {0.5f, 0.f}}), true},
      {"near smoke", stand(camera.Place(0.55, 0.62, 22.), 3., -0.15, 0., {.kind = 2, .opacity = 1.25f, .own_light = 0.f, .colour = {13.f / 15.f, 27.f / 31.f, 30.f / 31.f}, .cell = SECOND, .next_cell = {0.f, 0.f}, .mix = 20.f / 31.f})}};
  std::vector<tw_test::SmokeCard> cards;
  constexpr uint32_t SUN_STEP = 26;  // the words' nearest to 1 / (4 pi)
  for (const Placed& each : placed) {
    cards.push_back(each.card);
    cards.back().sun_step = SUN_STEP;
  }
  // The game's sun; the texture's (x 0.004, as rt_sun writes it) made up for the words' step.
  constexpr std::array<float, 3> SUN_COLOUR = {9000.f, 7000.f, 5000.f};
  const float sun_scale = DIFFUSE_SCALE * 0.0795774715f / std::exp2((static_cast<float>(SUN_STEP) - 63.f) / 10.f);

  // The sky's six colours, each face another; the sun's texture has them as rt_sun leaves them.
  const std::array<Four, 6> cube = {{{0.8f, 0.9f, 1.f, 0.f}, {1.1f, 0.9f, 0.7f, 0.f}, {0.6f, 0.9f, 1.4f, 0.f}, {0.9f, 0.7f, 0.5f, 0.f}, {1.f, 1.f, 1.f, 0.f}, {0.7f, 0.8f, 0.9f, 0.f}}};
  std::vector<Four> sun(64);
  sun[0] = {0.f, 1.f, 0.f, 1.f};
  sun[2] = {SUN_COLOUR[0] * sun_scale, SUN_COLOUR[1] * sun_scale, SUN_COLOUR[2] * sun_scale, DIFFUSE_SCALE};
  std::ranges::copy(cube, sun.begin() + 3);
  sun[3][3] = 1.f;
  sun[4][3] = AMBIENT_SCALE;
  sun[6][3] = 1.f;
  const auto sun_texture = gpu->Texture(static_cast<uint32_t>(sun.size()), 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const auto picture_texture = gpu->Texture(PICTURE, PICTURE, DXGI_FORMAT_R32G32B32A32_FLOAT);
  gpu->WriteTexture(sun_texture.Get(), sun.data(), sizeof(Four));
  gpu->WriteTexture(picture_texture.Get(), picture.data(), sizeof(Four));
  const auto buffer = [&](uint64_t bytes, bool structure) {
    if (!structure) return gpu->Buffer(bytes);
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    gpu::ComPtr<ID3D12Resource> made;
    if (FAILED(gpu->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&made)))) gpu::Fail("the cards' boxes");
    return made;
  };
  const tw_test::SmokeScene smoke = tw_test::MakeSmokeScene(gpu->device.Get(), gpu->list.Get(), {}, cards, {0.f, 1.f, 0.f}, [&](const void* data, size_t bytes) { return gpu->Upload(data, bytes); },
                                                            buffer, [&] { gpu->Finish(); });
  Store store(gpu, town, paths);
  store.Ramp(0, RAMP, 1.f);
  constexpr double SUN_SHARE = 0.25;  // Ramp's
  constexpr uint32_t ALL_OF_IT = 2u | 4u | 8u;  // rt_smoke_lit.hlsli SMOKE_STORE_SUN, _TORCHES, _GRID
  const uint32_t word = ALL_OF_IT | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(LEVEL)} << 16);

  // Three pictures from the camera's place: ahead, to the side card, back. The game's shader draws each card alone, once under the sky, once with 1 more
  // of light from all sides: the torch's part of a pixel is that difference x its light there; and once with the sun, its part x the store's share.
  const auto toward = [&](const tw_test::SmokeCard& card) {
    const Vector way = {card.middle[0], card.middle[1], card.middle[2]};
    return Camera(camera.eye, std::atan2(way[0], way[2]), std::asin(way[1] / std::sqrt(Dot(way, way))));
  };
  const std::array<Camera, 3> views = {camera, toward(cards[3]), toward(cards[1])};
  game_card::Shader shader(shaders + "\\0xACE33D5D.ps_5_0.cso", ACROSS, DOWN, picture, PICTURE);
  std::array<Four, 6> brighter = cube;
  for (Four& face : brighter) {
    for (size_t channel = 0; channel < 3; ++channel) face[channel] += 1.f / AMBIENT_SCALE;
  }
  // The game's sky on a side that faces `normal` (0xACE33D5D: its height four times over, each axis' colour by its square). The game takes one normal
  // a picture, against its camera's axis; on a ray the smoke has the mean over every side, as RTX Remix's particles (rt_smoke_lit.hlsli).
  const auto sky = [&](const Vector& normal) {
    const Vector high = {normal[0], normal[1] * 4., normal[2]};
    Vector light = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      const Four& face = cube[(axis * 2) + ((high[axis] < 0.) ? 1 : 0)];
      for (size_t channel = 0; channel < 3; ++channel) light[channel] += high[axis] * high[axis] / Dot(high, high) * face[channel] * AMBIENT_SCALE;
    }
    return light;
  };
  Vector even_sky = {};
  constexpr int HEIGHTS = 512;
  constexpr int TURNS = 64;
  for (int height = 0; height < HEIGHTS; ++height) {
    for (int turn = 0; turn < TURNS; ++turn) {
      const double up = 1. - (2. * (height + 0.5) / HEIGHTS);
      const double level = std::sqrt(1. - (up * up));
      const double angle = 6.283185307179586 * (turn + 0.5) / TURNS;
      const Vector light = sky({level * std::cos(angle), up, level * std::sin(angle)});
      for (size_t channel = 0; channel < 3; ++channel) even_sky[channel] += light[channel] / (HEIGHTS * TURNS);
    }
  }
  double sky_off = 0.;
  struct Layer {
    double distance = 0.;
    std::array<double, 4> colour = {};  // w: what it blocks
  };
  constexpr size_t PIXELS = size_t{ACROSS} * DOWN;
  std::vector<Four> ways;
  std::vector<std::vector<Layer>> layers(PIXELS * views.size());
  std::vector<std::array<bool, 5>> covered(layers.size());
  for (size_t view = 0; view < views.size(); ++view) {
    const Camera& from = views[view];
    std::vector<Vector> way(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const Vector place = from.Place((static_cast<double>(pixel % ACROSS) + 0.5) / ACROSS, (static_cast<double>(pixel / ACROSS) + 0.5) / DOWN, 1.);
      Vector to = {place[0] - from.eye[0], place[1] - from.eye[1], place[2] - from.eye[2]};
      const double length = std::sqrt(Dot(to, to));
      for (double& axis : to) axis /= length;
      way[pixel] = to;
      ways.push_back({static_cast<float>(to[0]), static_cast<float>(to[1]), static_cast<float>(to[2]), 0.f});
    }
    const Rows rows = from.Registers(from.eye);
    for (size_t index = 0; index < cards.size(); ++index) {
      const tw_test::SmokeCard& card = cards[index];
      const Vector middle = {card.middle[0], card.middle[1], card.middle[2]};
      const Vector normal = {(double{card.side[1]} * card.up[2]) - (double{card.side[2]} * card.up[1]), (double{card.side[2]} * card.up[0]) - (double{card.side[0]} * card.up[2]),
                             (double{card.side[0]} * card.up[1]) - (double{card.side[1]} * card.up[0])};
      const double middle_distance = std::sqrt(Dot(middle, middle));
      game_card::Card drawn = {.cell = card.cell, .next_cell = card.next_cell, .mix = card.mix, .colour = {card.colour[0], card.colour[1], card.colour[2], card.opacity}, .glow = card.glow, .own_light = card.own_light,
                               .away = {static_cast<float>(middle[0] / middle_distance), static_cast<float>(middle[1] / middle_distance), static_cast<float>(middle[2] / middle_distance)}};
      constexpr std::array<std::array<float, 2>, 4> CORNERS = {{{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}}};
      for (size_t corner = 0; corner < 4; ++corner) {
        Four at = {0.f, 0.f, 0.f, 1.f};
        for (size_t axis = 0; axis < 3; ++axis) at[axis] = card.middle[axis] + (card.side[axis] * CORNERS[corner][0]) + (card.up[axis] * CORNERS[corner][1]);
        for (size_t row = 0; row < 4; ++row) drawn.clip[corner][row] = (rows[row * 4] * at[0]) + (rows[(row * 4) + 1] * at[1]) + (rows[(row * 4) + 2] * at[2]) + rows[(row * 4) + 3];
        for (size_t axis = 0; axis < 3; ++axis) at[axis] += static_cast<float>(camera.eye[axis]);
        drawn.world[corner] = at;
      }
      const std::vector<Four> under_sky = shader.Draw(drawn, cube);
      const std::vector<Four> with_one = shader.Draw(drawn, brighter);
      const std::vector<Four> with_sun = shader.Draw(drawn, cube, SUN_COLOUR);
      const Vector drawn_sky = sky({-drawn.away[0], -drawn.away[1], -drawn.away[2]});
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (under_sky[pixel][3] <= 0.f) continue;
        const double distance = Dot(middle, normal) / Dot(way[pixel], normal);
        const Vector place = {camera.eye[0] + (way[pixel][0] * distance), camera.eye[1] + (way[pixel][1] * distance), camera.eye[2] + (way[pixel][2] * distance)};
        const Vector seen = camera.Seen(place);
        const bool stored = seen[2] > NEAR_PLANE && seen[0] > 0. && seen[0] < 1. && seen[1] > 0. && seen[1] < 1.;
        const double share = stored ? seen[2] * RAMP / 1000. : 0.;
        if (stored == placed[index].sky_alone) gpu::Fail(std::string(placed[index].name) + " stands wrong");
        const Vector torch = town.Light(place, 0, SIZE_MAX, false);
        Layer layer = {.distance = distance};
        for (size_t channel = 0; channel < 3; ++channel) {
          const double of_one = double{with_one[pixel][channel]} - under_sky[pixel][channel];
          if (card.own_light == 0.f) sky_off = std::max(sky_off, std::abs((of_one * drawn_sky[channel] / under_sky[pixel][channel]) - 1.));
          layer.colour[channel] = under_sky[pixel][channel] + of_one * (even_sky[channel] - drawn_sky[channel] + (torch[channel] * share * LEVEL * DIFFUSE_SCALE))
                                  + (double{with_sun[pixel][channel]} - under_sky[pixel][channel]) * (stored ? SUN_SHARE : 0.);
        }
        layer.colour[3] = std::min(under_sky[pixel][3], 1.f);
        layers[(view * PIXELS) + pixel].push_back(layer);
        covered[(view * PIXELS) + pixel][index] = true;
      }
    }
  }
  const size_t errors = shader.Errors();
  Report(errors == 0, std::format("17 the game's shader: {} errors of the debug layer", errors));
  Report(sky_off <= 1e-3, std::format("17 the processor's sky at the picture's axis is the game's: at most {:.4f} % off", sky_off * 100.));
  std::vector<std::array<double, 4>> wanted(layers.size(), {0., 0., 0., 1.});
  for (size_t pixel = 0; pixel < layers.size(); ++pixel) {
    std::ranges::sort(layers[pixel], {}, &Layer::distance);
    for (const Layer& layer : layers[pixel]) {
      for (size_t channel = 0; channel < 3; ++channel) wanted[pixel][channel] += layer.colour[channel] * wanted[pixel][3];
      wanted[pixel][3] *= 1. - layer.colour[3];
    }
  }

  // Each card's mean over its pixels: the most of its three colours and of what is let through that is off, of it. `times`: VFX Brightness, 1 or 4.
  const auto off_cards = [&](std::span<const tw_test::Planted> faults, double times = 1.) {
    const uint32_t bright = (times == 4.) ? 256u << 6 : 0u;  // 4's half lies 2,048 past 1's
    const std::vector<Four> got = store.Cards(ways, smoke, static_cast<uint32_t>(cards.size()), picture_texture.Get(), sun_texture.Get(), word | bright, faults);
    std::array<double, 5> off = {};
    for (size_t index = 0; index < cards.size(); ++index) {
      std::array<double, 4> right = {};
      std::array<double, 4> sum = {};
      size_t pixels = 0;
      for (size_t pixel = 0; pixel < covered.size(); ++pixel) {
        if (!covered[pixel][index]) continue;
        ++pixels;
        for (size_t channel = 0; channel < 4; ++channel) {
          right[channel] += wanted[pixel][channel] * ((channel < 3) ? times : 1.);
          sum[channel] += got[pixel][channel];
        }
      }
      if (pixels < 1000) gpu::Fail(std::format("{} has {} pixels", placed[index].name, pixels));
      for (size_t channel = 0; channel < 4; ++channel) off[index] = std::max(off[index], std::abs((sum[channel] / right[channel]) - 1.));
      if (faults.empty()) std::printf("INFO 17 %s, %zu pixels: %.4f %.4f %.4f, through %.4f; the game's %.4f %.4f %.4f, %.4f\n", placed[index].name, pixels, sum[0] / pixels, sum[1] / pixels, sum[2] / pixels, sum[3] / pixels, right[0] / pixels, right[1] / pixels, right[2] / pixels, right[3] / pixels);
    }
    return off;
  };
  const std::array<double, 5> off = off_cards({});
  for (size_t index = 0; index < cards.size(); ++index) Report(off[index] <= 0.03, std::format("17 {}: at most {:.2f} % off the game's shader", placed[index].name, off[index] * 100.));
  const std::array<double, 5> bright = off_cards({}, 4.);
  Report(std::ranges::all_of(bright, [](double each) { return each <= 0.03; }), std::format("17 VFX Brightness 4: at most {:.2f} % off four times the game's light", std::ranges::max(bright) * 100.));
  const std::array<tw_test::Planted, 1> unread = {{{"rt_smoke_lit.hlsli", "+ glowing) * brightness;", "+ glowing);"}}};
  const std::array<double, 5> dull = off_cards(unread, 4.);
  Report(std::ranges::all_of(dull, [](double each) { return each > 0.03; }), std::format("fault, VFX Brightness left out: at least {:.1f} % off", std::ranges::min(dull) * 100.));
  // The sun: the two cards outside the store have none, the flame has its own light alone; the smoke has a quarter of its even share.
  const auto smoke_caught = [&](const char* what, const char* from, const char* to) {
    const std::array<double, 5> each = off_cards(std::array<tw_test::Planted, 1>{{{"rt_smoke_lit.hlsli", from, to}}});
    Report(each[0] > 0.03 && each[4] > 0.03, std::format("fault, {}: the smoke {:.1f} and {:.1f} % off", what, each[0] * 100., each[4] * 100.));
  };
  smoke_caught("the sun's light 4 pi times as strong", "(smoke.sun * shares.y)", "(smoke.sun * shares.y * 12.5663706f)");
  smoke_caught("the sun in full on smoke in the shade", "(smoke.sun * shares.y)", "smoke.sun");
  // The smoke's cards are all over the bar, the flame's own light at least a little less.
  const std::array<tw_test::Planted, 1> twice = {{{"rt_smoke_rays.hlsli", "smoke.colour * (smoke.opacity * shown);", "smoke.colour * density;"}}};
  const std::array<double, 5> weighed = off_cards(twice);
  Report(std::ranges::all_of(weighed, [](double each) { return each > 0.03; }), std::format("fault, a card's colour weighed by its picture's opacity too: {:.1f}, {:.1f}, {:.1f}, {:.1f}, {:.1f} % off", weighed[0] * 100., weighed[1] * 100., weighed[2] * 100., weighed[3] * 100., weighed[4] * 100.));
  const std::array<tw_test::Planted, 1> everywhere = {{{"rt_smoke_lit.hlsli", "return float2(torches_stored ? 0.f : 1.f,", "return float2(1.f,"}}};
  const std::array<double, 5> outside = off_cards(everywhere);
  bool caught = true;
  for (size_t index = 0; index < cards.size(); ++index) caught = caught && (outside[index] > 0.03) == placed[index].sky_alone;
  Report(caught, std::format("fault, the torch's whole light outside the store: {:.1f} % off past its side, {:.1f} % behind the camera", outside[3] * 100., outside[1] * 100.));
  // The two cards outside the store have the sky alone.
  const auto sky_caught = [&](const char* what, const char* to) {
    const std::array<double, 5> each = off_cards(std::array<tw_test::Planted, 1>{{{"rt_smoke_lit.hlsli", "OpenSkyMean()", to}}});
    Report(each[1] > 0.03 && each[3] > 0.03, std::format("fault, {}: {:.1f} % off past the store's side, {:.1f} % behind the camera", what, each[3] * 100., each[1] * 100.));
  };
  sky_caught("the sky at each ray's own axis", "OpenSky(-direction)");
  sky_caught("the sky from above alone", "OpenSky(float3(0.f, 1.f, 0.f))");
}

// Part 20, the processor's side: the store that fog_probe.hlsl's Fill makes, and the walk to a puff after RTX Remix's text (volume_composite_helpers
// .slangh:115-202), in doubles.
struct FogStore {
  Cells cells = {};
  double near_plane = 0.;
  double waves = 1.;

  static double Wave(double at) {
    const double part = at - std::floor(at);
    return 16. * part * part * (1. - part) * (1. - part);
  }
  // The torches' brightness, Co and Cg, the sun's lit samples, all of them and the age, smooth between the cells as the sampler reads them; `slice`:
  // a slice's middle at its number.
  std::array<double, 6> Read(double across, double down, double slice) const {
    const Vector at = {(across * cells[0]) - 0.5, (down * cells[1]) - 0.5, slice};
    std::array<double, 6> sum = {};
    for (uint32_t corner = 0; corner < 8; ++corner) {
      double weight = 1.;
      Vector cell = {};
      for (size_t axis = 0; axis < 3; ++axis) {
        const double low = std::floor(at[axis]);
        const bool next = ((corner >> axis) & 1u) != 0u;
        weight *= next ? (at[axis] - low) : (1. - (at[axis] - low));
        cell[axis] = (std::clamp(low + (next ? 1. : 0.), 0., cells[axis] - 1.) + 0.5) / cells[axis];
      }
      if (weight == 0.) continue;
      const auto& [x, y, z] = cell;
      const double samples = 2. + (2. * Wave(x + z));
      const double bright = 4. + (16. * Wave((waves * (x - (2. * y) + (3. * z))) + 0.25));
      const std::array<double, 6> stored = {bright, 0.3 * bright * ((2. * Wave(x + (2. * z))) - 1.), 0.15 * bright * ((2. * Wave(y + z + 0.5)) - 1.),
                                            (0.05 + (0.9 * Wave(waves * ((2. * x) + y + (2. * z))))) * samples, samples, std::round(Wave(x + y + (1.5 * z)) * 255.) / 255.};
      for (size_t value = 0; value < stored.size(); ++value) sum[value] += weight * stored[value];
    }
    return sum;
  }
};

struct FogWalk {
  std::array<double, 4> before = {0., 0., 0., 1.};  // the torches' light in the fog, the share of its sun
  double opacity = 0.;
  double weights = 0.;
};

// `random(point)`: its three numbers. `points`: 12, NVIDIA's.
template <typename Random>
FogWalk FogTo(const FogStore& store, const tw_haze::Fog& fog, const Camera& camera, const Vector& puff, bool sun_stored, bool torches_stored, const Random& random, uint32_t points = 12) {
  const Vector way = {puff[0] - camera.eye[0], puff[1] - camera.eye[1], puff[2] - camera.eye[2]};
  const double whole = std::sqrt(Dot(way, way));
  const double level = std::hypot(way[0], way[2]);
  // Fog Strength on the fog's density: what the fog lets through takes it as its power, and lets at least .001 through (rt_battle_fog.hlsli FogOfStrength).
  const auto fog_at = [&](double share) {
    const double opacity = tw_haze::Opacity(fog, whole * share, level * share, camera.eye[1] + (way[1] * share));
    return (fog[2][2] == 1.f) ? opacity : 1. - std::pow(std::max(1. - opacity, 0.001), double{fog[2][2]});
  };
  FogWalk walk = {.opacity = fog_at(1.)};
  if (walk.opacity < 1. / 1024.) return walk;
  const Vector seen = camera.Seen(puff);
  constexpr double RANGE = bridge::RT_VOLUME_RANGE;
  const double reach = std::clamp(whole - (RANGE / store.cells[2] / 2.), 0., RANGE);
  double last = 0.;
  double sun = 0.;
  Vector light = {};
  for (uint32_t point = 0; point < points; ++point) {
    const Vector draw = random(point);
    const double t = (point + 1. + draw[0]) / (points + 1.);
    const double share = t * t * reach / whole;
    const double fog_here = std::max(fog_at(share), last);
    const double weight = fog_here - last + 1e-6;
    last = fog_here;
    const double depth = std::max(seen[2] * share, store.near_plane);
    const double slice = std::clamp((std::sqrt((depth - store.near_plane) / RANGE) * store.cells[2]) - 0.5, 0., store.cells[2] - 1.);
    const double spread = std::lerp(1.5, 15., std::clamp(1. - store.Read(seen[0], seen[1], slice)[5], 0., 1.));
    const std::array<double, 6> stored = store.Read(std::clamp(seen[0] + ((draw[1] - 0.5) * spread / store.cells[0]), 0., 1.), std::clamp(seen[1] + ((draw[2] - 0.5) * spread / store.cells[1]), 0., 1.), slice);
    sun += weight * (sun_stored ? std::clamp(stored[3] / stored[4], 0., 1.) : 1.);
    if (torches_stored) {
      // [Rec. 709] red, green and blue with that brightness: red - blue = 2 Co, green - (red + blue) / 2 = 2 Cg.
      const double middle = stored[0] - (0.7152 * 2. * stored[2]) - ((0.2126 - 0.0722) * stored[1]);
      const Vector colour = {middle + stored[1], middle + (2. * stored[2]), middle - stored[1]};
      for (size_t channel = 0; channel < 3; ++channel) light[channel] += weight * colour[channel];
    }
    walk.weights += weight;
  }
  const double beyond = std::clamp((walk.opacity - fog_at(std::min(RANGE / whole, 1.))) / walk.opacity, 0., 1.);
  for (size_t channel = 0; channel < 3; ++channel) walk.before[channel] = light[channel] / walk.weights * (1. - beyond) * GLOW;
  walk.before[3] = std::lerp(sun / walk.weights, 1., beyond);
  return walk;
}

// pcg3d [Jarzynski and Olano 2020] and three numbers from 0 to 1 out of it, 24 bits each.
Vector WhiteNoise(std::array<uint32_t, 3> value) {
  for (uint32_t& word : value) word = (word * 1664525u) + 1013904223u;
  const auto mix = [&] {
    value[0] += value[1] * value[2];
    value[1] += value[2] * value[0];
    value[2] += value[0] * value[1];
  };
  mix();
  for (uint32_t& word : value) word ^= word >> 16u;
  mix();
  return {(value[0] >> 8u) * 0x1p-24, (value[1] >> 8u) * 0x1p-24, (value[2] >> 8u) * 0x1p-24};
}

// Part 20. All bars from before the first run (N\smkw\brief.md W3, W4).
void FogBefore(gpu::Device* gpu, const Paths& paths) {
  constexpr uint32_t PLACES_WALKED = 4096;
  constexpr uint32_t WEATHERS = 16;
  constexpr uint32_t FRAMES = 16;
  constexpr uint32_t MARCH = 1;  // rt_smoke_light.hlsli rt_fog_state.x
  constexpr uint32_t TORCHES = 2;
  constexpr uint32_t SUN = 4;
  constexpr uint32_t ALONE = 8;
  constexpr uint32_t BEFORE = 16;
  constexpr double BAR = 1. / 510.;       // half a step of an 8-bit picture
  constexpr double THIN_BAR = 1. / 50.;   // where the walk's weights add up to less than 1 / 1000: a float's last bits are a part of them
  // With a Fog Strength less than 1 / 250: a card's log2 may be off by 2^-21, and so may its exp2, as a share [Microsoft: D3D11.3 functional spec 22.10.8
  // and 22.10.6]. In the power of 2 log2 makes 2 x ln 2 x 2^-21 at each of the 12 points, together 8e-6 of the weights: BAR of 1 / 250. With exp2's it
  // is 1.4e-5, BAR of 1 / 143, if all pull one way; between the two a light as smooth as this store's stays under BAR (calculated: N\z598\thin.py).
  constexpr std::array<double, 2> THIN = {1. / 1000., 1. / 250.};
  constexpr double FULL_LIGHT = 20. * GLOW;  // the store's brightest, with the glow
  const Camera camera(Vector{37.5, 60., -512.25}, 0.7, -0.1);
  const Rows world = camera.Registers({});
  const float near_plane = bridge::VolumeNear(world.data());
  std::mt19937 random(2004);
  const auto between = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(random); };

  struct Weather {
    float start, strength, scale, bottom, top, height, clear, fog_strength;
    [[nodiscard]] tw_haze::Fog Numbers() const {
      return {{{0.f, 0.f, 0.f, top - bottom}, {height, 1.f / std::max(1000.f * (1.f - strength), 1e-6f), ((1.f - start) * 8.f) - 4.f, scale}, {1.f / std::max(0.001f, clear), 0.f, fog_strength, tw_haze::FOG_MARK}}};
    }
  };
  std::vector<Weather> weathers;
  for (uint32_t index = 0; index < WEATHERS; ++index) {
    const auto bottom = static_cast<float>(between(-20., 40.));
    weathers.push_back({.start = static_cast<float>(between(0., 1.)),
                        .strength = static_cast<float>((index % 2 == 0) ? between(0., 0.5) : between(0.5, 0.98)),
                        .scale = static_cast<float>(between(0.2, 1.)),
                        .bottom = bottom,
                        .top = bottom + static_cast<float>(between(20., 200.)),
                        .height = static_cast<float>((index % 4 == 0) ? 0. : between(0., 1.)),
                        .clear = static_cast<float>((index % 5 == 0) ? 0. : between(0., 300.)),
                        .fog_strength = std::array{1.f, 0.5f, 2.f}[(index / 2) % 3]});
  }
  weathers.back().strength = 1.f;  // the game divides by 0 there
  // Puffs 5 to 1,200 m away over the whole picture.
  const auto puff_at = [&](double distance) {
    const Vector place = camera.Place(between(0.01, 0.99), between(0.01, 0.99), 1.);
    const Vector way = {place[0] - camera.eye[0], place[1] - camera.eye[1], place[2] - camera.eye[2]};
    const double length = std::sqrt(Dot(way, way));
    Vector puff = {};
    for (size_t axis = 0; axis < 3; ++axis) puff[axis] = static_cast<float>(camera.eye[axis] + (way[axis] * distance / length));
    return puff;
  };
  std::vector<Vector> puffs;
  for (uint32_t puff = 0; puff < PLACES_WALKED; ++puff) puffs.push_back(puff_at(5. * std::pow(240., between(0., 1.))));

  const gpu::ComPtr<ID3D12Resource> results = gpu->Buffer(uint64_t{PLACES_WALKED} * FRAMES * sizeof(Four));
  const gpu::ComPtr<ID3D12Resource> squares = gpu->Buffer(uint64_t{PLACES_WALKED} * sizeof(Four));
  const gpu::ComPtr<ID3D12Resource> wholes = gpu->Buffer(uint64_t{PLACES_WALKED} * sizeof(uint32_t));
  const auto upload = [&](const std::vector<Vector>& places) {
    std::vector<Four> rows;
    for (const Vector& place : places) rows.push_back({static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2]), 0.f});
    return gpu->Upload(rows.data(), rows.size() * sizeof(Four));
  };
  struct Filled {
    FogStore store;
    gpu::ComPtr<ID3D12Resource> light;
    gpu::ComPtr<ID3D12Resource> all;
    gpu::ComPtr<ID3D12Resource> age;
  };
  const auto compile = [&](const std::string& entry, std::span<const tw_test::Planted> faults = {}) {
    tw_test::PlantedIncludes includes(faults);
    gpu::Pass pass = gpu->Compile(paths.repository + "\\test\\tw_smoke_light\\fog_probe.hlsl", entry, {}, &includes);
    for (size_t fault = 0; fault < faults.size(); ++fault) {
      if (!includes.Applied(fault)) gpu::Fail("not read: " + faults[fault].file);
    }
    return pass;
  };
  // A store in the shipped formats.
  const auto fill = [&](uint32_t quality, bool alone, float waves) {
    Filled filled = {.store = {.cells = bridge::VolumeCells(quality, WIDTH, HEIGHT), .near_plane = near_plane, .waves = waves}};
    const Cells& cells = filled.store.cells;
    const auto slices = static_cast<uint16_t>(cells[2]);
    filled.light = gpu->Texture(cells[0], cells[1], DXGI_FORMAT_R16G16B16A16_FLOAT, slices);
    filled.all = gpu->Texture(cells[0], cells[1], DXGI_FORMAT_R16G16_FLOAT, slices);
    filled.age = gpu->Texture(cells[0], cells[1], DXGI_FORMAT_R8_UNORM, slices);
    gpu::Pass pass = compile("Fill");
    gpu->Bind(&pass, {{"filled_light", {filled.light.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}}, {"filled_all", {filled.all.Get(), DXGI_FORMAT_R16G16_FLOAT}}, {"filled_age", {filled.age.Get(), DXGI_FORMAT_R8_UNORM}}});
    gpu::Device::Set(&pass, "Run", "run_alone", alone ? 1u : 0u);
    gpu::Device::Set(&pass, "Run", "run_waves", waves);
    gpu->Dispatch(&pass, (cells[0] + 15) / 16, (cells[1] + 7) / 8, cells[2]);
    gpu->Finish();
    return filled;
  };
  const auto bind = [&](gpu::Pass* pass, const Filled& filled, ID3D12Resource* places, uint32_t count) {
    gpu->Bind(pass, {{"t_rt_volume_light", {filled.light.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
                     {"t_rt_volume_all", {filled.all.Get(), DXGI_FORMAT_R16G16_FLOAT}},
                     {"t_rt_volume_age", {filled.age.Get(), DXGI_FORMAT_R8_UNORM}},
                     {"puffs", {places, DXGI_FORMAT_UNKNOWN, count, sizeof(Four)}},
                     {"results", {results.Get(), DXGI_FORMAT_UNKNOWN, PLACES_WALKED * FRAMES, sizeof(Four)}},
                     {"squares", {squares.Get(), DXGI_FORMAT_UNKNOWN, PLACES_WALKED, sizeof(Four)}},
                     {"wholes", {wholes.Get(), DXGI_FORMAT_UNKNOWN, PLACES_WALKED, sizeof(uint32_t)}}});
  };
  // b9's glow, b10 as the add-on fills it, and the draw's own fog.
  const auto view = [&](gpu::Pass* pass, const Filled& filled, const Weather& weather, uint32_t state, uint32_t frame) {
    std::array<float, 12> three = {};
    std::copy_n(world.begin(), 8, three.begin());
    std::copy_n(world.begin() + 12, 4, three.begin() + 8);
    const Cells& cells = filled.store.cells;
    const auto slices = static_cast<float>(cells[2]);
    gpu::Device::Set(pass, "rt_local_lights", "rt_light_count", std::array<uint32_t, 4>{0, std::bit_cast<uint32_t>(GLOW), 0, 0});
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_state", std::array<uint32_t, 4>{state, 0, 0, frame});
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_grid", std::array<float, 4>{near_plane, static_cast<float>(bridge::RT_VOLUME_RANGE), slices, 1.f / slices});
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_rows", three);
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_cells", std::array<uint32_t, 4>{cells[0], cells[1], cells[2], 0});
    gpu::Device::Set(pass, "Weather", "camera_position", std::array<float, 3>{static_cast<float>(camera.eye[0]), static_cast<float>(camera.eye[1]), static_cast<float>(camera.eye[2])});
    for (const auto& [name, value] : {std::pair{"g_fog_distance_start", weather.start}, std::pair{"g_fog_distance_strength", weather.strength}, std::pair{"g_fog_distance_scale", weather.scale},
                                      std::pair{"g_fog_height_bottom", weather.bottom}, std::pair{"g_fog_height_top", weather.top}, std::pair{"g_fog_height_strength", weather.height},
                                      std::pair{"g_fog_colour_blend", 0.5f}, std::pair{"g_fog_clear_distance", weather.clear}, std::pair{"probe_fog_strength", weather.fog_strength}}) {
      gpu::Device::Set(pass, "Weather", name, value);
    }
  };

  // W3: every puff in every weather and frame against the processor's walk with the shader's own random numbers.
  const gpu::ComPtr<ID3D12Resource> places = upload(puffs);
  struct Walked {
    size_t judged = 0;
    size_t over = 0;
    size_t thin = 0;   // of the judged ones, with the thin fog's bar
    size_t clear = 0;  // not judged: at the least fog itself, one side or the other by a float's last bit
    size_t other_bits = 0;
    double worst = 0.;       // of BAR
    double worst_thin = 0.;  // of THIN_BAR
    [[nodiscard]] double Share() const { return static_cast<double>(over) / static_cast<double>(std::max<size_t>(judged, 1)); }
  };
  const auto walk = [&](const Filled& filled, uint32_t state, uint32_t frames, std::span<const tw_test::Planted> faults = {}, double from = 0.) {
    gpu::Pass pass = compile("Walk", faults);
    bind(&pass, filled, places.Get(), PLACES_WALKED);
    Walked walked;
    for (const Weather& weather : weathers) {
      const tw_haze::Fog fog = weather.Numbers();
      for (uint32_t frame = 0; frame < frames; ++frame) {
        view(&pass, filled, weather, state, FIRST_FRAME + (37 * frame));
        gpu::Device::Set(&pass, "Run", "run_first", frame * PLACES_WALKED);
        gpu->Dispatch(&pass, (PLACES_WALKED + 63) / 64, 1, 1);
      }
      gpu->Execute();
      const std::vector<Four> got = gpu->Read<Four>(results.Get(), size_t{PLACES_WALKED} * frames);
      const std::vector<uint32_t> bits = gpu->Read<uint32_t>(wholes.Get(), PLACES_WALKED);
      enum class Kind : uint8_t { JUDGED, THIN, CLEAR, OTHER_BITS, LEFT_OUT };
      std::vector<Kind> kinds(got.size());
      std::vector<double> off(got.size());
      ForEach(got.size(), [&](size_t index) {
        const size_t puff = index % PLACES_WALKED;
        const auto frame = static_cast<uint32_t>(FIRST_FRAME + (37 * (index / PLACES_WALKED)));
        const Vector& place = puffs[puff];
        const double whole = std::hypot(place[0] - camera.eye[0], place[1] - camera.eye[1], place[2] - camera.eye[2]);
        if (whole < from) {
          kinds[index] = Kind::LEFT_OUT;
          return;
        }
        if (std::abs((std::bit_cast<float>(bits[puff]) / whole) - 1.) > 1e-6) {
          kinds[index] = Kind::OTHER_BITS;
          return;
        }
        FogWalk right;
        if ((state & BEFORE) != 0u) {
          right = FogTo(filled.store, fog, camera, place, (state & SUN) != 0u, (state & TORCHES) != 0u, [&](uint32_t point) {
            return WhiteNoise({static_cast<uint32_t>(puff % 64) * 60u, static_cast<uint32_t>(puff / 64) * 33u, ((frame * 16u) + point) ^ bits[puff]});
          });
          if (std::abs((right.opacity * 1024.) - 1.) < 2e-3) {
            kinds[index] = Kind::CLEAR;
            return;
          }
          if (right.opacity >= 1. / 1024. && right.weights < THIN[(weather.fog_strength == 1.f) ? 0 : 1]) kinds[index] = Kind::THIN;
        }
        for (size_t channel = 0; channel < 4; ++channel) off[index] = std::max(off[index], std::abs(got[index][channel] - right.before[channel]) / ((channel < 3) ? FULL_LIGHT : 1.));
        off[index] /= (kinds[index] == Kind::THIN) ? THIN_BAR : BAR;
        if (!std::isfinite(got[index][0] + got[index][1] + got[index][2] + got[index][3])) off[index] = 1e30;
      });
      for (size_t index = 0; index < got.size(); ++index) {
        walked.clear += (kinds[index] == Kind::CLEAR) ? 1 : 0;
        walked.other_bits += (kinds[index] == Kind::OTHER_BITS) ? 1 : 0;
        if (kinds[index] != Kind::JUDGED && kinds[index] != Kind::THIN) continue;
        ++walked.judged;
        walked.over += (off[index] > 1.) ? 1 : 0;
        if (kinds[index] == Kind::THIN) {
          ++walked.thin;
          walked.worst_thin = std::max(walked.worst_thin, off[index]);
        } else {
          walked.worst = std::max(walked.worst, off[index]);
        }
      }
    }
    return walked;
  };
  const auto say = [](const std::string& what, const Walked& walked) {
    Report(walked.judged != 0 && walked.over == 0 && walked.other_bits == 0,
           std::format("20 {}: {} walks, {} over, the worst {:.3f} of the bar; {} of them in thin fog, the worst {:.3f} of theirs; {} at the least fog itself, {} distances unlike the processor's", what, walked.judged, walked.over, walked.worst, walked.thin, walked.worst_thin, walked.clear, walked.other_bits));
  };
  const Filled low = fill(bridge::RT_VOLUME_LOW, false, 1.f);
  const Filled high = fill(bridge::RT_VOLUME_HIGH, false, 1.f);
  say(std::format("{} slices", low.store.cells[2]), walk(low, BEFORE | MARCH | TORCHES | SUN, FRAMES));
  say(std::format("{} slices", high.store.cells[2]), walk(high, BEFORE | MARCH | TORCHES | SUN, FRAMES));
  say("a store with the torches alone", walk(high, BEFORE | TORCHES, 2));
  say("a store with the sun and no torches asked", walk(high, BEFORE | SUN, 2));
  say("switched off: the fog as the game has it", walk(high, MARCH | TORCHES | SUN, 1));
  {
    const Filled alone = fill(bridge::RT_VOLUME_HIGH, true, 1.f);
    say("a store of the sun alone", walk(alone, BEFORE | SUN | ALONE, 2));
  }
  // Planted: over the bar at one walk in a hundred or more, at the far ones for the last.
  const auto caught = [&](const char* what, const Filled& filled, const char* from, const char* to, double least_way = 0.) {
    const Walked walked = walk(filled, BEFORE | MARCH | TORCHES | SUN, 1, std::array<tw_test::Planted, 1>{{{"rt_smoke_fog.hlsli", from, to}}}, least_way);
    Report(walked.Share() >= 0.01, std::format("fault, {}: {:.1f} % of {} walks over the bar", what, walked.Share() * 100., walked.judged));
  };
  caught("the walk to the puff itself, not half a slice short", low, "rt_fog_grid.y * rt_fog_grid.w * 0.5f", "0.f");
  caught("the points evenly along the way", high, "const float share = t * t * reach / whole;", "const float share = t * reach / whole;");
  caught("every point with the same weight", high, "const float weight = fog - last + 1e-6f;", "const float weight = 1.f;");
  caught("the way in the place of the view depth", high, "max(depth * share, rt_fog_grid.x)", "max(whole * share, rt_fog_grid.x)");
  caught("the old cells moved far and the young ones little", high, "saturate(1.f - SmokeStoredAge(at))", "saturate(SmokeStoredAge(at))");
  caught("the walk without Fog Strength", high, "g_fog_clear_distance, SI.fog_strength, a, b, c);", "g_fog_clear_distance, 1.f, a, b, c);");
  caught("the fog past the store with the store's share", high, "lerp(sun / weights, 1.f, beyond)", "sun / weights", bridge::RT_VOLUME_RANGE);

  // W4: the mean of many frames against the processor's own walks with its own random numbers.
  constexpr uint32_t MANY = 4096;
  constexpr uint32_t WALKS = 16384;
  constexpr uint32_t PUFFS_WALKED = 64;
  constexpr uint32_t WEATHERS_WALKED = 4;
  struct Sums {
    std::array<double, 4> mean = {};
    std::array<double, 4> spread = {};  // a single walk's variance
  };
  const auto add_up = [&](const Filled& filled, ID3D12Resource* at, const Weather& weather, uint32_t frames, std::span<const tw_test::Planted> faults = {}) {
    gpu::Pass pass = compile("Mean", faults);
    bind(&pass, filled, at, PUFFS_WALKED);
    const std::vector<Four> zeros(PUFFS_WALKED);
    gpu->Write(results.Get(), zeros.data(), zeros.size() * sizeof(Four));
    gpu->Write(squares.Get(), zeros.data(), zeros.size() * sizeof(Four));
    gpu->Execute();
    for (uint32_t frame = 0; frame < frames; ++frame) {
      view(&pass, filled, weather, BEFORE | MARCH | TORCHES | SUN, FIRST_FRAME + frame);
      gpu->Dispatch(&pass, 1, 1, 1);
      if (frame % 64 == 63) gpu->Execute();
    }
    gpu->Execute();
    const std::vector<Four> sum = gpu->Read<Four>(results.Get(), PUFFS_WALKED);
    const std::vector<Four> square = gpu->Read<Four>(squares.Get(), PUFFS_WALKED);
    std::vector<Sums> sums(PUFFS_WALKED);
    for (size_t puff = 0; puff < PUFFS_WALKED; ++puff) {
      for (size_t channel = 0; channel < 4; ++channel) {
        sums[puff].mean[channel] = double{sum[puff][channel]} / frames;
        sums[puff].spread[channel] = std::max((double{square[puff][channel]} / frames) - (sums[puff].mean[channel] * sums[puff].mean[channel]), 0.);
      }
    }
    return sums;
  };
  struct MeanOff {
    double worst = 0.;  // of its bar
    size_t over = 0;
  };
  // 4 standard errors of the two together and a thousandth of full.
  const auto mean_off = [&](std::span<const tw_test::Planted> faults) {
    MeanOff off;
    for (uint32_t index = 0; index < WEATHERS_WALKED; ++index) {
      const Weather& weather = weathers[(index * 3) + 1];
      const tw_haze::Fog fog = weather.Numbers();
      std::vector<Vector> chosen;
      while (chosen.size() < PUFFS_WALKED) {
        const Vector puff = puff_at(between(20., 1000.));
        if (tw_haze::Opacity(fog, std::hypot(puff[0] - camera.eye[0], puff[1] - camera.eye[1], puff[2] - camera.eye[2]), std::hypot(puff[0] - camera.eye[0], puff[2] - camera.eye[2]), puff[1]) > 0.01) chosen.push_back(puff);
      }
      const gpu::ComPtr<ID3D12Resource> at = upload(chosen);
      const std::vector<Sums> got = add_up(high, at.Get(), weather, MANY, faults);
      std::vector<Sums> right(PUFFS_WALKED);
      ForEach(PUFFS_WALKED, [&](size_t puff) {
        std::mt19937_64 own((uint64_t{index} << 32u) + puff + 77u);
        const auto even = [&] { return static_cast<double>(own() >> 11u) * 0x1p-53; };
        std::array<double, 4> square = {};
        for (uint32_t one = 0; one < WALKS; ++one) {
          const FogWalk walked = FogTo(high.store, fog, camera, chosen[puff], true, true, [&](uint32_t) { return Vector{even(), even(), even()}; });
          for (size_t channel = 0; channel < 4; ++channel) {
            right[puff].mean[channel] += walked.before[channel] / WALKS;
            square[channel] += walked.before[channel] * walked.before[channel] / WALKS;
          }
        }
        for (size_t channel = 0; channel < 4; ++channel) right[puff].spread[channel] = std::max(square[channel] - (right[puff].mean[channel] * right[puff].mean[channel]), 0.);
      });
      for (size_t puff = 0; puff < PUFFS_WALKED; ++puff) {
        for (size_t channel = 0; channel < 4; ++channel) {
          const double bar = (4. * std::sqrt((got[puff].spread[channel] / MANY) + (right[puff].spread[channel] / WALKS))) + (0.001 * ((channel < 3) ? FULL_LIGHT : 1.));
          const double each = std::abs(got[puff].mean[channel] - right[puff].mean[channel]) / bar;
          off.worst = std::max(off.worst, each);
          off.over += (each > 1.) ? 1 : 0;
        }
      }
    }
    return off;
  };
  const MeanOff shipped = mean_off({});
  Report(shipped.over == 0, std::format("20 the mean of {} frames: {} of {} over, the worst {:.3f} of the bar", MANY, shipped.over, PUFFS_WALKED * WEATHERS_WALKED * 4, shipped.worst));
  const MeanOff same = mean_off(std::array<tw_test::Planted, 1>{{{"rt_smoke_fog.hlsli", "(rt_fog_state.w * 16u + index) ^ asuint(whole)", "index ^ asuint(whole)"}}});
  Report(same.over != 0, std::format("fault, the same random numbers in every frame: {} over, the worst {:.1f} of the bar", same.over, same.worst));

  // No bar: how much one frame's share jumps where shade and sun change six times as fast.
  const Filled busy = fill(bridge::RT_VOLUME_HIGH, false, 6.f);
  for (const double distance : {100., 200., 400., 700.}) {
    std::vector<Vector> ring;
    while (ring.size() < PUFFS_WALKED) ring.push_back(puff_at(distance));
    const gpu::ComPtr<ID3D12Resource> at = upload(ring);
    const auto jumps = [&](std::span<const tw_test::Planted> faults) {
      double sum = 0.;
      for (const Sums& each : add_up(busy, at.Get(), weathers[1], 1024, faults)) sum += each.spread[3] / PUFFS_WALKED;
      return std::sqrt(sum);
    };
    std::printf("INFO 20 %.0f m: one frame's share jumps by %.4f with 12 points, by %.4f with 64\n", distance, jumps({}),
                jumps(std::array<tw_test::Planted, 1>{{{"rt_smoke_fog.hlsli", "SMOKE_FOG_POINTS = 12u;", "SMOKE_FOG_POINTS = 64u;"}}}));
  }
}

// One frame's cells of the store with real torches, added up over a block of frames.
struct Added {
  Vector light = {};  // red, green and blue
  double samples = 0.;
  double sun = 0.;  // the sun's share, 1 without a sample
  double square = 0.;  // the brightness's
  [[nodiscard]] double Bright() const { return Luminance(light); }
};
using Blocks = std::vector<std::vector<Added>>;  // each block's cells, a frame's mean

Vector Coloured(const Four& stored) {
  // [Rec. 709] red - blue = 2 Co, green - (red + blue) / 2 = 2 Cg.
  const double middle = stored[0] - (0.7152 * 2. * stored[2]) - ((0.2126 - 0.0722) * stored[1]);
  return {middle + stored[1], middle + (2. * stored[2]), middle - stored[1]};
}

// The store's pass with real torches and the light cells' four before it, in rt_d3d12.hpp's order, for a camera that only turns.
class RealStore : public Store {
 public:
  struct Build {
    std::string pass_file;           // the store's pass, or a copy with a fault
    std::vector<std::string> flags;  // of all its passes
    bool cells = true;               // false: the light cells stay as SetPicks left them
  };
  struct Kernels {
    gpu::Pass store;
    std::vector<gpu::Pass> cells;
  };
  struct Moment {
    uint32_t frame = FIRST_FRAME;
    double turned = 0.;       // radians before the standing camera
    double turned_last = 0.;  // the frame before's
    bool first = false;       // nothing of a frame before
    bool history = false;     // the store's average
    bool torches = true;      // false: none in the list
    bool sun = false;
  };

  RealStore(gpu::Device* device, const Town& town, const Paths& paths, const tw_haze::Fog& fog, float radius, uint32_t quality, double depth, bool halves = false)
      : Store(device, town, paths, halves ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, halves ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_R16_UNORM, quality), radius_(radius) {
    const uint32_t step = 256u >> quality;  // rt_d3d12.hpp fog_cells
    fog_cells_ = {(WIDTH + step - 1) / step, (HEIGHT + step - 1) / step, 128};
    slices_ = std::min(static_cast<uint32_t>(std::sqrt(depth / bridge::RT_VOLUME_RANGE) * cells_[2]) + 1, cells_[2]);
    for (int set = 0; set < 2; ++set) {
      picks_[set] = gpu_->Buffer(uint64_t{FogCells()} * 16);
      keys_[set] = gpu_->Buffer(uint64_t{FogCells()} * 4);
    }
    std::vector<uint32_t> maps(LISTED_ROOM * 2);
    for (size_t index = 0; index < maps.size(); ++index) maps[index] = static_cast<uint32_t>(index % LISTED_ROOM);
    maps_ = gpu_->Upload(maps.data(), maps.size() * 4);
    std::vector<Four> sun(16);
    sun[0] = {static_cast<float>(town_.sun[0]), static_cast<float>(town_.sun[1]), static_cast<float>(town_.sun[2]), 1.f};
    sun[1] = {0.f, 0.f, 0.f, 1.f};
    sun[2] = {1.f, 1.f, 1.f, DIFFUSE_SCALE};
    std::ranges::copy(fog, sun.begin() + tw_haze::FOG_TEXEL);
    gpu_->WriteTexture(sun_.Get(), sun.data(), 16);
    gpu_->Finish();
    state_ = 2u | 32u;
  }

  const Cells& StoreCells() const { return cells_; }
  const Cells& LightCells() const { return fog_cells_; }
  uint32_t FogCells() const { return fog_cells_[0] * fog_cells_[1] * fog_cells_[2]; }

  // The final picks; nothing in the other set.
  void SetPicks(const std::vector<std::array<uint32_t, 4>>& picks) {
    const std::vector<std::array<uint32_t, 4>> none(picks.size(), {0x1FFFFu, 0u, 0u, 0u});
    gpu_->Write(picks_[1].Get(), picks.data(), picks.size() * 16);
    gpu_->Write(picks_[0].Get(), none.data(), none.size() * 16);
    gpu_->Finish();
  }
  // The cells that AddTo adds up, over at most `blocks` blocks.
  void Choose(const std::vector<Cells>& cells, uint32_t blocks) {
    std::vector<std::array<uint32_t, 4>> rows;
    for (const Cells& cell : cells) rows.push_back({cell[0], cell[1], cell[2], 0u});
    chosen_ = gpu_->Upload(rows.data(), rows.size() * 16);
    count_ = static_cast<uint32_t>(cells.size());
    blocks_ = blocks;
    sums_ = gpu_->Buffer(uint64_t{count_} * blocks_ * 2 * sizeof(Four));
    for (int set = 0; set < 2; ++set) add_[set] = Probe("Add", set, sums_.Get(), count_ * blocks_ * 2);
  }

  Kernels Make(const Build& build) {
    std::vector<std::string> flags = {"-D", "PATH_REGIR", "-I", paths_.rtxdi};
    if (format_ == DXGI_FORMAT_R32G32B32A32_FLOAT) flags.insert(flags.end(), {"-D", "CONTROL_F16_STORE_RAW"});
    for (const std::string& flag : build.flags) flags.insert(flags.end(), {"-D", flag});
    gpu::Views views = PassViews(false);
    for (int set = 0; set < 2; ++set) {
      views[std::format("fog_picks[{}]", set)] = {picks_[set].Get(), DXGI_FORMAT_R32G32B32A32_UINT, FogCells()};
      views[std::format("fog_keys[{}]", set)] = {keys_[set].Get(), DXGI_FORMAT_R32_UINT, FogCells()};
    }
    views["light_maps"] = {maps_.Get(), DXGI_FORMAT_R32_UINT, static_cast<UINT>(LISTED_ROOM * 2)};
    Kernels kernels;
    kernels.store = gpu_->Compile(build.pass_file.empty() ? paths_.Source("dlaa_helper\\rt_smoke_light.hlsl") : build.pass_file, "main", flags);
    gpu_->Bind(&kernels.store, views, scenes_.at(0x01));
    if (!build.cells) return kernels;
    for (const char* const pass : {"FOG_CELLS_PICK", "FOG_CELLS_WALK", "FOG_CELLS_LAST", "FOG_CELLS_NEIGHBOURS"}) {
      std::vector<std::string> with = flags;
      with.insert(with.end(), {"-D", pass});
      kernels.cells.push_back(gpu_->Compile(paths_.Source("dlaa_helper\\rt_fog_cells.hlsl"), "main", with));
      gpu_->Bind(&kernels.cells.back(), views, scenes_.at(0x01));
    }
    return kernels;
  }

  void Frame(Kernels* kernels, const Moment& at) {
    const Camera camera = town_.CameraAt(1., at.turned);
    const Rows rows = camera.Registers(camera.eye);
    const Rows last = town_.CameraAt(1., at.turned_last).Registers(camera.eye);
    std::array<float, 12> last_three = {};
    std::copy_n(last.begin(), 8, last_three.begin());
    std::copy_n(last.begin() + 12, 4, last_three.begin() + 8);
    const float near_plane = bridge::VolumeNear(camera.Registers({}).data());
    const uint32_t torches = at.torches ? static_cast<uint32_t>(town_.torches.size()) : 0u;
    const auto scene = [&](gpu::Pass* pass) {
      gpu::Device::Set(pass, "Settings", "frame", at.frame);
      gpu::Device::Set(pass, "Settings", "light_size", radius_);
      gpu::Device::Set(pass, "Settings", "sun_cone", static_cast<float>(town_.softness));
      gpu::Device::Set(pass, "Lights", "listed_lights", torches);
      gpu::Device::Set(pass, "Lights", "listed_lights_last", torches);
      gpu::Device::Set(pass, "Paths", "view_projection", rows);
      gpu::Device::Set(pass, "Paths", "eye", Four{static_cast<float>(camera.eye[0]), static_cast<float>(camera.eye[1]), static_cast<float>(camera.eye[2]), 1.f});
    };
    for (size_t pass = 0; pass < (at.first ? std::min<size_t>(kernels->cells.size(), 2) : kernels->cells.size()); ++pass) {
      gpu::Pass* const cells = &kernels->cells[pass];
      scene(cells);
      gpu::Device::Set(cells, "FogMarchPass", "march_bits", 6u | (at.first ? 0u : 8u));
      gpu::Device::Set(cells, "FogMarchPass", "units_per_metre", 1.f);
      gpu::Device::Set(cells, "FogMarchPass", "march_far", static_cast<float>(FAR_PLANE));
      gpu::Device::Set(cells, "FogMarchLast", "march_last_rows", last_three);
      gpu::Device::Set(cells, "FogMarchLast", "fog_cells", std::array<uint32_t, 2>{fog_cells_[0], fog_cells_[1]});
      gpu::Device::Set(cells, "FogMarchLast", "fog_cells_near", near_plane);
      gpu::Device::Set(cells, "FogMarchLast", "fog_cells_last_near", near_plane);
      gpu_->Dispatch(cells, (fog_cells_[0] + 7) / 8, (fog_cells_[1] + 7) / 8, fog_cells_[2] / 4);
    }
    if (at.first && !kernels->cells.empty()) {
      gpu_->Execute();
      gpu_->list->CopyResource(picks_[1].Get(), picks_[0].Get());
      gpu_->Execute();
    }
    gpu::Pass* const store = &kernels->store;
    scene(store);
    gpu::Device::Set(store, "SmokeLightPass", "smoke_cells", cells_);
    gpu::Device::Set(store, "SmokeLightPass", "smoke_pass", (at.frame & 1u) | 32u | (at.sun ? 8u : 0u) | ((at.history && !at.first) ? 2u : 0u));
    gpu::Device::Set(store, "SmokeLightPass", "smoke_near", near_plane);
    gpu::Device::Set(store, "SmokeLightPass", "smoke_range", static_cast<float>(bridge::RT_VOLUME_RANGE));
    gpu::Device::Set(store, "SmokeLightLast", "smoke_last_rows", last_three);
    gpu::Device::Set(store, "SmokeLightLast", "smoke_last_near", near_plane);
    gpu::Device::Set(store, "SmokeLightLast", "fog_cells", std::array<uint32_t, 2>{fog_cells_[0], fog_cells_[1]});
    gpu_->Dispatch(store, (cells_[0] + 15) / 16, (cells_[1] + 7) / 8, slices_);
    gpu_->Execute();
    camera_ = camera;
    frame_ = at.frame;
  }

  // `steps` frames, each as `moment(step)`, added to the block `block(step)` (none: UINT32_MAX): each block's cells.
  template <typename At, typename Block>
  Blocks Play(Kernels* kernels, uint32_t steps, const At& moment, const Block& block) {
    const std::vector<uint8_t> zeros(uint64_t{count_} * blocks_ * 2 * sizeof(Four));
    gpu_->Write(sums_.Get(), zeros.data(), zeros.size());
    gpu_->Execute();
    for (uint32_t step = 0; step < steps; ++step) {
      Frame(kernels, moment(step));
      const uint32_t to = block(step);
      if (to >= blocks_) continue;
      gpu::Pass* const add = &add_[frame_ & 1u];
      gpu::Device::Set(add, "Numbers", "number_block", to);
      gpu::Device::Set(add, "Numbers", "number_chosen", count_);
      gpu_->Dispatch(add, (count_ + 63) / 64, 1, 1);
    }
    gpu_->Execute();
    const std::vector<Four> rows = gpu_->Read<Four>(sums_.Get(), size_t{count_} * blocks_ * 2);
    Blocks blocks(blocks_);
    for (size_t row = 0; row < rows.size(); row += 2) {
      const double frames = std::max(rows[row + 1][3], 1.f);
      const Vector light = Coloured(rows[row]);
      const double sun_samples = rows[row + 1][1];
      blocks[row / 2 / count_].push_back({.light = {light[0] / frames, light[1] / frames, light[2] / frames},
                                          .samples = rows[row + 1][0] / frames,
                                          .sun = (sun_samples > 0.) ? rows[row][3] / sun_samples : 1.,
                                          .square = rows[row + 1][2] / frames});
    }
    return blocks;
  }

  // The set the last frame wrote: each cell's light, its w the samples.
  std::vector<std::array<double, 4>> Whole() {
    const uint32_t count = cells_[0] * cells_[1] * cells_[2];
    const auto rows = gpu_->Buffer(uint64_t{count} * 2 * sizeof(Four));
    gpu::Pass pass = Probe("Whole", frame_ & 1u, rows.Get(), count * 2);
    gpu_->Dispatch(&pass, (cells_[0] + 15) / 16, (cells_[1] + 7) / 8, cells_[2]);
    gpu_->Execute();
    const std::vector<Four> read = gpu_->Read<Four>(rows.Get(), size_t{count} * 2);
    std::vector<std::array<double, 4>> cells;
    for (size_t row = 0; row < read.size(); row += 2) {
      const Vector light = Coloured(read[row]);
      cells.push_back({light[0], light[1], light[2], read[row + 1][0]});
    }
    return cells;
  }

  // Both sets full of `base` + `slope` x the place in the store (across, down, slice), `samples` of them (0: another number in each cell).
  void FillWith(const Vector& base, const Vector& slope, float samples) {
    for (uint32_t set = 0; set < 2; ++set) {
      gpu::Pass pass = Probe("Fill", set, nullptr, 1);
      gpu::Device::Set(&pass, "Numbers", "fill_base", std::array<float, 3>{static_cast<float>(base[0]), static_cast<float>(base[1]), static_cast<float>(base[2])});
      gpu::Device::Set(&pass, "Numbers", "fill_slope", std::array<float, 3>{static_cast<float>(slope[0]), static_cast<float>(slope[1]), static_cast<float>(slope[2])});
      gpu::Device::Set(&pass, "Numbers", "fill_samples", samples);
      gpu_->Dispatch(&pass, (cells_[0] + 15) / 16, (cells_[1] + 7) / 8, cells_[2]);
      gpu_->Finish();
    }
  }

  // The light of a grey card without the sun and the sky at `places`, as a ray from the camera meets it (rt_smoke_lit.hlsli SmokeLit).
  std::vector<Four> OnRays(const std::vector<Vector>& places, uint32_t word, std::span<const tw_test::Planted> faults = {}) {
    tw_test::PlantedIncludes includes(faults);
    gpu::Pass pass = PathProbe("Lit", &includes);
    for (size_t fault = 0; fault < faults.size(); ++fault) {
      if (!includes.Applied(fault)) gpu::Fail("not read: " + faults[fault].file);
    }
    std::vector<Four> from_eye;
    for (const Vector& place : places) {
      from_eye.push_back({static_cast<float>(place[0] - camera_.eye[0]), static_cast<float>(place[1] - camera_.eye[1]), static_cast<float>(place[2] - camera_.eye[2]), 1.f});
    }
    const auto at = gpu_->Upload(from_eye.data(), from_eye.size() * sizeof(Four));
    const auto results = gpu_->Buffer(places.size() * sizeof(Four));
    gpu::Views views = PathViews(word);
    views["places"] = {at.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(places.size()), 16};
    views["results"] = {results.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(places.size()), 16};
    views["sun"] = {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT};
    gpu_->Bind(&pass, views);
    SetPaths(&pass, word);
    gpu_->Dispatch(&pass, static_cast<uint32_t>(places.size()), 1, 1);
    gpu_->Execute();
    return gpu_->Read<Four>(results.Get(), places.size());
  }

 private:
  gpu::Pass Probe(const std::string& entry, uint32_t set, ID3D12Resource* results, uint32_t rows) {
    gpu::Pass pass = gpu_->Compile(paths_.repository + "\\test\\tw_smoke_light\\real_probe.hlsl", entry, {});
    gpu_->Bind(&pass, {{"stored_light", {light_[set].Get(), format_}},
                       {"stored_all", {all_[set].Get(), all_format_}},
                       {"filled_light", {light_[set].Get(), format_}},
                       {"filled_all", {all_[set].Get(), all_format_}},
                       {"chosen", {chosen_.Get(), DXGI_FORMAT_UNKNOWN, std::max(count_, 1u), 16}},
                       {"results", {results, DXGI_FORMAT_UNKNOWN, rows, 16}}});
    gpu::Device::Set(&pass, "Numbers", "number_cells", cells_);
    return pass;
  }

  float radius_;
  Cells fog_cells_ = {};
  uint32_t slices_ = 0;  // as many as its frames light
  std::array<gpu::ComPtr<ID3D12Resource>, 2> picks_;
  std::array<gpu::ComPtr<ID3D12Resource>, 2> keys_;
  gpu::ComPtr<ID3D12Resource> maps_;
  gpu::ComPtr<ID3D12Resource> chosen_;
  gpu::ComPtr<ID3D12Resource> sums_;
  uint32_t count_ = 0;
  uint32_t blocks_ = 0;
  std::array<gpu::Pass, 2> add_;
};

struct RealJudged {
  size_t outside = 0;
  double worst = 0.;     // of its bar
  double together = 0.;  // the farthest of red, green and blue
  double error = 0.;     // the brightness's standard error in all cells together
  [[nodiscard]] bool Right() const { return outside == 0 && std::abs(together) <= 0.01; }
  [[nodiscard]] std::string Words() const {
    return std::format("{} of 64 cells outside, the worst {:.2f} of its bar, all together {:+.3f} % (standard error {:.3f} %)", outside, worst, together * 100., error * 100.);
  }
};

// The blocks' mean against each cell's light and samples: within 3 standard errors + 1 %, each colour of all cells together within 1 %.
RealJudged JudgeReal(const Blocks& blocks, const std::vector<std::array<double, 4>>& right) {
  RealJudged judged;
  const double count = static_cast<double>(blocks.size());
  Vector sum = {};
  Vector wanted = {};
  double errors = 0.;
  for (size_t cell = 0; cell < right.size(); ++cell) {
    double bright = 0.;
    double samples = 0.;
    double bright_square = 0.;
    double samples_square = 0.;
    for (const std::vector<Added>& block : blocks) {
      const Added& added = block[cell];
      bright += added.Bright() / count;
      bright_square += added.Bright() * added.Bright() / count;
      samples += added.samples / count;
      samples_square += added.samples * added.samples / count;
      for (size_t channel = 0; channel < 3; ++channel) sum[channel] += added.light[channel] / count;
    }
    const auto error = [&](double mean, double square) { return std::sqrt(std::max(square - (mean * mean), 0.) / (count - 1.)); };
    const double wanted_bright = Luminance({right[cell][0], right[cell][1], right[cell][2]});
    const double bright_error = error(bright, bright_square);
    errors += bright_error * bright_error;
    for (size_t channel = 0; channel < 3; ++channel) wanted[channel] += right[cell][channel];
    const double off = std::max(std::abs(bright - wanted_bright) / ((3. * bright_error) + (0.01 * wanted_bright) + 1e-3), std::abs(samples - right[cell][3]) / ((3. * error(samples, samples_square)) + 0.01));
    judged.worst = std::max(judged.worst, off);
    if (!(off <= 1.)) ++judged.outside;
  }
  judged.error = std::sqrt(errors) / Luminance(wanted);
  for (size_t channel = 0; channel < 3; ++channel) {
    const double off = (sum[channel] / wanted[channel]) - 1.;
    if (!(std::abs(off) <= std::abs(judged.together))) judged.together = off;
  }
  return judged;
}

double Distance(const Vector& a, const Vector& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

// Whether a box stands between two places.
bool Hidden(const std::vector<std::array<Vector, 2>>& houses, const Vector& from, const Vector& to) {
  return std::ranges::any_of(houses, [&](const std::array<Vector, 2>& house) {
    double enters = 0.;
    double leaves = 1.;
    for (size_t axis = 0; axis < 3 && enters <= leaves; ++axis) {
      const double way = to[axis] - from[axis];
      if (std::abs(way) < 1e-12) {
        if (from[axis] < house[0][axis] || from[axis] > house[1][axis]) leaves = -1.;
        continue;
      }
      const double first = (house[0][axis] - from[axis]) / way;
      const double second = (house[1][axis] - from[axis]) / way;
      enters = std::max(enters, std::min(first, second));
      leaves = std::min(leaves, std::max(first, second));
    }
    return enters <= leaves;
  });
}

// A real torch's light at `at`, without its fog and shadow.
Vector RealLight(const Torch& torch, const Vector& at) {
  const Vector way = {torch.place[0] - at[0], torch.place[1] - at[1], torch.place[2] - at[2]};
  const double falloff = (torch.linear ? cells_reference::FIT_LINEAR : cells_reference::FIT_SMOOTH) * torch.reach * torch.reach / std::max(Dot(way, way), 1e-6);
  return {torch.colour[0] * falloff, torch.colour[1] * falloff, torch.colour[2] * falloff};
}
// NVIDIA's limit in the walls' unit.
Vector RealHeld(const Vector& light) {
  const double held = std::min(1., 1000. / std::max(Luminance(light) * DIFFUSE_SCALE, 1e-30));
  return {light[0] * held, light[1] * held, light[2] * held};
}
double RealFogLeft(const tw_haze::Fog& fog, const Vector& lamp, const Vector& at) {
  const Vector way = {at[0] - lamp[0], at[1] - lamp[1], at[2] - lamp[2]};
  return 1. - tw_haze::Opacity(fog, std::sqrt(Dot(way, way)), std::hypot(way[0], way[2]), at[1]);
}

// The game's 490 battle weathers: nine of ten are thinner 400 m away.
constexpr tw_haze::Fog THICK = {{{0.f, 0.f, 0.f, 20.f}, {0.08f, 1.f / 70.f, 4.f, 0.81f}, {1.f / 300.f, 0.5f, 1.f, tw_haze::FOG_MARK}}};
constexpr tw_haze::Fog CLEAR = {};
constexpr uint32_t REAL_BLOCK = 64;  // frames

// The place of a store cell's point.
Vector CellPlace(const Camera& camera, const Cells& cells, const Vector& at) {
  const double slice = at[2] / cells[2];
  return camera.Place(at[0] / cells[0], at[1] / cells[1], NEAR_PLANE + (slice * slice * bridge::RT_VOLUME_RANGE));
}

// Part 21. All bars from before the first run (N\smrt\brief.md, section 7).
void RealTorches(gpu::Device* gpu, const Paths& paths) {
  const std::string pass = "dlaa_helper\\rt_smoke_light.hlsl";
  constexpr size_t CHOSEN = 64;
  // `frames` frames of the cells' mean, a block each 64.
  const auto average = [&](RealStore* store, const RealStore::Build& build, uint32_t frames, uint32_t warm) {
    RealStore::Kernels kernels = store->Make(build);
    Blocks blocks = store->Play(&kernels, warm + frames, [](uint32_t step) { return RealStore::Moment{.frame = FIRST_FRAME + step, .first = step == 0}; },
                                [&](uint32_t step) { return (step < warm) ? UINT32_MAX : (step - warm) / REAL_BLOCK; });
    blocks.resize(frames / REAL_BLOCK);
    return blocks;
  };

  // A1: the store alone on light cells that the processor filled, eight torches, a wall and the ground.
  {
    constexpr uint32_t FRAMES = 16384;
    constexpr uint32_t FAULT_FRAMES = 2048;
    constexpr uint32_t POINTS = 1u << 22u;
    constexpr double RADIUS = 0.25;
    const std::vector<std::array<Vector, 2>> wall = {{{{-60., 0., 90.}, {80., 8., 90.5}}}};
    Town town = MakeSunny({10., 12., -5.}, -0.06, {0., 1., 0.}, {}, wall);
    std::mt19937 random(2101);
    const auto between = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(random); };
    for (const double away : {40., 60., 75., 84., 95., 110., 140., 180.}) {
      town.torches.push_back({{town.eye[0] + (0.12 * away) + between(-20., 20.), between(3., 14.), away}, 80., {between(300., 900.), between(100., 700.), between(20., 500.)}, town.torches.size() % 3 == 0});
    }
    RealStore store(gpu, town, paths, THICK, static_cast<float>(RADIUS), bridge::RT_VOLUME_LOW, 300.);
    const Cells& cells = store.StoreCells();
    const Cells& light_cells = store.LightCells();
    const Camera camera = town.CameraAt(1., 0.);
    struct Picked {
      uint32_t torch = UINT32_MAX;
      std::array<double, 2> point = {};
      double weight = 0.;
    };
    std::vector<Picked> picks(store.FogCells());
    std::vector<std::array<uint32_t, 4>> words(picks.size());
    for (size_t index = 0; index < picks.size(); ++index) {
      words[index] = {0x1FFFFu, 0u, 0u, 0u};
      if (random() % 10 == 0) continue;
      const std::array<uint16_t, 2> halves = {DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(between(0., 1.))), DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(between(0., 1.)))};
      const auto weight = static_cast<float>(between(0.5, 8.));
      picks[index] = {static_cast<uint32_t>(random() % 8), {DirectX::PackedVector::XMConvertHalfToFloat(halves[0]), DirectX::PackedVector::XMConvertHalfToFloat(halves[1])}, weight};
      words[index] = {picks[index].torch | (1u << 16u) | 0x80000000u, halves[0] | (uint32_t{halves[1]} << 16u), std::bit_cast<uint32_t>(weight), std::bit_cast<uint32_t>(1.f)};
    }
    store.SetPicks(words);
    // Cells of the air and of the ground's edge, no lamp in one: 1 / d^2 has no spread there.
    std::vector<Cells> chosen;
    while (chosen.size() < CHOSEN) {
      const Cells cell = {4 + static_cast<uint32_t>(random() % (cells[0] - 8)), 4 + static_cast<uint32_t>(random() % (cells[1] - 8)), 6 + static_cast<uint32_t>(random() % 21)};
      const Vector middle = CellPlace(camera, cells, {cell[0] + 0.5, cell[1] + 0.5, cell[2] + 0.5});
      const double thick = 2. * (cell[2] + 0.5) / (cells[2] * cells[2]) * bridge::RT_VOLUME_RANGE;
      const double high = 2. * TAN_HALF_HEIGHT * camera.Seen(middle)[2] / cells[1];
      if ((chosen.size() % 4 == 0) ? (std::abs(middle[1]) > high * 0.3) : (middle[1] < high || middle[1] > 30.)) continue;
      if (std::ranges::any_of(town.torches, [&](const Torch& torch) { return Distance(torch.place, middle) < 3. + (thick / 2.); })) continue;
      chosen.push_back(cell);
    }
    store.Choose(chosen, FRAMES / REAL_BLOCK);
    std::vector<std::array<double, 4>> right(CHOSEN);
    ForEach(CHOSEN, [&](size_t index) {
      std::mt19937_64 own(index + 211);
      const auto even = [&] { return static_cast<double>(own() >> 11u) * 0x1p-53; };
      const Cells& cell = chosen[index];
      for (uint32_t point = 0; point < POINTS; ++point) {
        const Vector inside = {cell[0] + even(), cell[1] + even(), cell[2] + even()};
        const Vector at = CellPlace(camera, cells, inside);
        const double slice = inside[2] / cells[2];
        // The light cells' camera is wider by a tenth, their slices go 2,000 m.
        const Vector place = {((((inside[0] / cells[0]) - 0.5) / cells_reference::GUARD_BAND) + 0.5) * light_cells[0], ((((inside[1] / cells[1]) - 0.5) / cells_reference::GUARD_BAND) + 0.5) * light_cells[1],
                              std::sqrt(slice * slice * bridge::RT_VOLUME_RANGE / cells_reference::REACH) * light_cells[2]};
        std::array<size_t, 3> beside = {};
        for (size_t axis = 0; axis < 3; ++axis) beside[axis] = static_cast<size_t>(std::clamp(std::floor(place[axis] + (2. * even()) - 1.), 0., light_cells[axis] - 1.));
        const Picked& pick = picks[(((beside[2] * light_cells[1]) + beside[1]) * light_cells[0]) + beside[0]];
        if (pick.torch == UINT32_MAX) {
          right[index][3] += 1. / POINTS;
          continue;
        }
        const Torch& torch = town.torches[pick.torch];
        const Vector lamp = cells_reference::Passes::Lamp(at, {.place = torch.place, .radius = RADIUS}, pick.point);
        // From under the ground every way to a lamp meets it first: no sample.
        if (at[1] < 0.) continue;
        right[index][3] += 1. / POINTS;
        if (Hidden(wall, at, lamp)) continue;
        Vector light = RealLight(torch, at);
        const double left = RealFogLeft(THICK, lamp, at) * pick.weight;
        for (double& channel : light) channel *= left;
        light = RealHeld(light);
        for (size_t channel = 0; channel < 3; ++channel) right[index][channel] += light[channel] / POINTS;
      }
    });
    size_t buried = 0;
    for (const auto& each : right) buried += (each[3] > 0.05 && each[3] < 0.95) ? 1 : 0;
    const RealJudged judged = JudgeReal(average(&store, {.cells = false}, FRAMES, 0), right);
    Report(judged.Right() && buried >= 8, std::format("21 A1 the store on light cells of our own, {} cells partly under the ground: ", buried) + judged.Words());
    store.Choose(chosen, FAULT_FRAMES / REAL_BLOCK);
    const auto fault = [&](const std::string& name, const std::string& from, const std::string& to, const std::string& what) {
      const RealJudged off = JudgeReal(average(&store, {.pass_file = paths.Faulty(pass, name, {{from, to}}), .cells = false}, FAULT_FRAMES, 0), right);
      Report(!off.Right(), "fault, A1 " + what + ": " + off.Words());
    };
    fault("picks_before_neighbours", "UnpackFogPick(fog_picks[1][", "UnpackFogPick(fog_picks[0][", "the picks from before the neighbours joined");
    fault("no_guard_band", "FogCellRows(view_projection[0], view_projection[1], view_projection[3], right, up);", "right = view_projection[0];\n    up = view_projection[1];", "the light cell by the picture's own camera");
    fault("own_cell_alone", "exp2(-24.f) * 2.f - 1.f;", "exp2(-24.f) * 0.f;", "the point's own light cell alone");
    fault("light_at_the_cells_middle", "float3 colour = FogLightOn(torch, at, pick.uv)",
          "float3 colour = FogLightOn(torch, SmokeCellPlace((clamp(found, 0.f, size - 1.f) + 0.5f) / size, camera, right, up, view_projection[3], smoke_near, FOG_CELL_RANGE), pick.uv)", "the light at the light cell's middle");
    fault("no_fog", "float3 colour = FogLightOn(torch, at, pick.uv)", "float3 colour = FogTorchPower(torch) / max(dot(torch.place.xyz - at, torch.place.xyz - at), 1e-6f)", "no fog between the lamp and the smoke");
    fault("no_weight", "FogLightOn(torch, at, pick.uv) * pick.weight;", "FogLightOn(torch, at, pick.uv);", "the pick's weight left out");
    fault("no_wall", "        seen = query.CommittedStatus() == COMMITTED_NOTHING;", "        seen = true;", "no wall in the way");
    fault("buried_is_dark", "query.CommittedTriangleFrontFace())) whole = 0.f;", "query.CommittedTriangleFrontFace())) whole = 1.f;", "a place under the ground counted as dark");
  }

  // A2: the four passes of the light cells and the store, 300 torches, no wall, no limit: in the mean every torch. (Behind walls NVIDIA's cells
  // are not right in the mean: part 21's report.)
  {
    constexpr uint32_t FRAMES = 16384;
    constexpr uint32_t WARM = 64;
    constexpr uint32_t POINTS = 1u << 14u;
    Town town = MakeTown("");
    town.back = {};
    town.solids = {{{{{0., -9000., 0.}, {1., -9000., 0.}, {0., -9000., 1.}}}, false}};
    RealStore store(gpu, town, paths, THICK, 0.04f, bridge::RT_VOLUME_LOW, 420.);
    const Cells& cells = store.StoreCells();
    const Camera camera = town.CameraAt(1., 0.);
    std::mt19937 random(2102);
    std::vector<Cells> chosen;
    for (int attempt = 0; chosen.size() < CHOSEN; ++attempt) {
      if (attempt == 1000000) gpu::Fail("no cells between the torches");
      const Cells cell = {4 + static_cast<uint32_t>(random() % (cells[0] - 8)), 4 + static_cast<uint32_t>(random() % (cells[1] - 8)), 9 + static_cast<uint32_t>(random() % 23)};
      const Vector middle = CellPlace(camera, cells, {cell[0] + 0.5, cell[1] + 0.5, cell[2] + 0.5});
      const double thick = 2. * (cell[2] + 0.5) / (cells[2] * cells[2]) * bridge::RT_VOLUME_RANGE;
      if (middle[1] < 0. || middle[1] > 80.) continue;
      if (std::ranges::any_of(town.torches, [&](const Torch& torch) { return Distance(torch.place, middle) < 3. + (thick / 2.); })) continue;
      chosen.push_back(cell);
    }
    store.Choose(chosen, FRAMES / REAL_BLOCK);
    std::vector<std::array<double, 4>> right(CHOSEN);
    ForEach(CHOSEN, [&](size_t index) {
      std::mt19937_64 own(index + 212);
      const auto even = [&] { return static_cast<double>(own() >> 11u) * 0x1p-53; };
      for (uint32_t point = 0; point < POINTS; ++point) {
        const Vector at = CellPlace(camera, cells, {chosen[index][0] + even(), chosen[index][1] + even(), chosen[index][2] + even()});
        for (const Torch& torch : town.torches) {
          const Vector light = RealLight(torch, at);
          const double left = RealFogLeft(THICK, torch.place, at) / POINTS;
          for (size_t channel = 0; channel < 3; ++channel) right[index][channel] += light[channel] * left;
        }
      }
      right[index][3] = 1.;
    });
    const RealJudged judged = JudgeReal(average(&store, {.flags = {"TORCH_SAMPLE_UNCUT"}}, FRAMES, WARM), right);
    Report(judged.Right(), "21 A2 light cells and store, 300 torches without a wall: " + judged.Words());
    const RealJudged unweighted = JudgeReal(average(&store, {.pass_file = paths.Faulty(pass, "no_weight_of_many", {{"FogLightOn(torch, at, pick.uv) * pick.weight;", "FogLightOn(torch, at, pick.uv);"}}), .flags = {"TORCH_SAMPLE_UNCUT"}}, 2048, WARM), right);
    Report(!unweighted.Right(), "fault, A2 the pick's weight left out: " + unweighted.Words());
  }

  // A3: right at a lamp, in the shipped half floats: every cell's one sample against the processor's at the same point.
  {
    constexpr Vector ORANGE = {5000., 3500., 1200.};
    constexpr Vector BLUE = {0., 0., 5000.};
    struct Held {
      size_t wrong = 0;
      size_t infinite = 0;
      size_t limited = 0;  // by NVIDIA's 1000
      size_t past = 0;     // a half float's end in the game's unit
      size_t beyond = 0;   // cells over the ground whose light cell is past the last one: none, as in RTX Remix
      double worst = 0.;
      [[nodiscard]] bool Right() const { return wrong == 0 && infinite == 0; }
      [[nodiscard]] std::string Words() const { return std::format("{} cells off, {} not a number or without an end, the worst {:.3f} % of its brightest colour; {} past 65,504 in the game's unit, {} under NVIDIA's limit, {} past the last light cell", wrong, infinite, worst * 100., past, limited, beyond); }
    };
    const auto near_lamp = [&](const Vector& colour, const std::string& pass_file) {
      Town town = MakeSunny({10., 12., -5.}, -0.06, {0., 1., 0.}, {}, {});
      const Camera camera = town.CameraAt(1., 0.);
      town.torches.push_back({camera.Place(0.5, 0.5, 0.95), 60., colour});
      RealStore store(gpu, town, paths, CLEAR, 0.f, bridge::RT_VOLUME_LOW, 800., true);
      const Cells& cells = store.StoreCells();
      const Cells& light_cells = store.LightCells();
      store.SetPicks(std::vector<std::array<uint32_t, 4>>(store.FogCells(), {0x80010000u, 0u, std::bit_cast<uint32_t>(1.f), std::bit_cast<uint32_t>(1.f)}));
      RealStore::Kernels kernels = store.Make({.pass_file = pass_file, .cells = false});
      store.Frame(&kernels, {.first = true});
      const std::vector<std::array<double, 4>> got = store.Whole();
      Held held;
      for (size_t index = 0; index < got.size(); ++index) {
        const std::array<uint32_t, 3> cell = {static_cast<uint32_t>(index % cells[0]), static_cast<uint32_t>(index / cells[0] % cells[1]), static_cast<uint32_t>(index / cells[0] / cells[1])};
        const std::array<double, 4>& each = got[index];
        if (!std::isfinite(each[0] + each[1] + each[2] + each[3])) {
          ++held.infinite;
          continue;
        }
        const auto draw = cells_reference::Pcg4d({cell[0], cell[1] + (cell[2] * cells[1]), FIRST_FRAME, 51u << 12u});
        const Vector inside = {cell[0] + ((draw[0] >> 8u) * 0x1p-24), cell[1] + ((draw[1] >> 8u) * 0x1p-24), cell[2] + ((draw[2] >> 8u) * 0x1p-24)};
        const Vector at = CellPlace(camera, cells, inside);
        // Its light cell: a random step of up to one from the place in the light cells' camera, as in A1.
        const auto step = cells_reference::Pcg4d({cell[0], cell[1] + (cell[2] * cells[1]), FIRST_FRAME, 52u << 12u});
        const Vector place = {((((inside[0] / cells[0]) - 0.5) / cells_reference::GUARD_BAND) + 0.5) * light_cells[0], ((((inside[1] / cells[1]) - 0.5) / cells_reference::GUARD_BAND) + 0.5) * light_cells[1],
                              std::sqrt(bridge::RT_VOLUME_RANGE / cells_reference::REACH) * inside[2] / cells[2] * light_cells[2]};
        bool beyond = false;
        for (size_t axis = 0; axis < 3; ++axis) beyond = beyond || place[axis] + ((step[axis] >> 8u) * 0x1p-23) - 1. >= light_cells[axis];
        held.beyond += (beyond && at[1] >= 0.) ? 1 : 0;
        const Vector way = {town.torches[0].place[0] - at[0], town.torches[0].place[1] - at[1], town.torches[0].place[2] - at[2]};
        if (Dot(way, way) < 1e-4) continue;  // a centimetre: the places' own rounding shows
        const Vector whole = (at[1] < 0. || beyond) ? Vector{} : RealLight(town.torches[0], at);
        const Vector light = RealHeld(whole);
        const double most = std::ranges::max(light);
        held.limited += (Luminance(whole) * DIFFUSE_SCALE > 1000.) ? 1 : 0;
        held.past += (most > 65504.) ? 1 : 0;
        double off = 0.;
        for (size_t channel = 0; channel < 3; ++channel) off = std::max(off, std::abs(each[channel] - light[channel]) / std::max(most, 1e-3));
        held.worst = std::max(held.worst, off);
        if (off > 0.01) ++held.wrong;
      }
      return held;
    };
    const Held orange = near_lamp(ORANGE, "");
    Report(orange.Right() && orange.past > 100 && orange.limited > 100 && orange.beyond > 10, "21 A3 at a lamp of 5,000: " + orange.Words());
    const Held blue = near_lamp(BLUE, "");
    Report(blue.Right() && blue.past > 100 && blue.limited > 100, "21 A3 at a blue one: " + blue.Words());
    const std::string limit = "TorchSampleShare(colour * ((wall_scale > 0.f) ? wall_scale : 1.f)) * SMOKE_REAL_UNIT;";
    const Held no_limit = near_lamp(BLUE, paths.Faulty(pass, "no_limit", {{limit, "SMOKE_REAL_UNIT;"}}));
    Report(!no_limit.Right(), "fault, A3 without NVIDIA's limit, a blue lamp: " + no_limit.Words());
    // As stored in the game's unit: past 65,504 the store cuts each channel.
    const Held game_unit = near_lamp(ORANGE, paths.Faulty(pass, "held_by_the_store", {{limit, "TorchSampleShare(colour * ((wall_scale > 0.f) ? wall_scale : 1.f));\n      colour = min(colour, 65504.f) * SMOKE_REAL_UNIT;"}}));
    Report(!game_unit.Right(), "fault, A3 cut at a half float's end in the game's unit: " + game_unit.Words());
    const Held no_unit = near_lamp(ORANGE, paths.Faulty(pass, "limit_without_the_unit", {{"TorchSampleShare(colour * ((wall_scale > 0.f) ? wall_scale : 1.f))", "TorchSampleShare(colour)"}}));
    Report(!no_unit.Right(), "fault, A3 NVIDIA's limit on the light without the walls' unit: " + no_unit.Words());
    const Held last_cell = near_lamp(ORANGE, paths.Faulty(pass, "last_light_cell_held", {{"all(found < size) && ", ""}}));
    Report(!last_cell.Right(), "fault, A3 past the last light cell the last one's torch: " + last_cell.Words());
  }

  // A7: the lamp of A3 is out: no torch in the list, its picks still in the light cells and its row still in the list's buffer. How many cells have light.
  {
    const auto lit_cells = [&](bool torches, const std::string& pass_file) {
      Town town = MakeSunny({10., 12., -5.}, -0.06, {0., 1., 0.}, {}, {});
      town.torches.push_back({town.CameraAt(1., 0.).Place(0.5, 0.5, 0.95), 60., {5000., 3500., 1200.}});
      RealStore store(gpu, town, paths, CLEAR, 0.f, bridge::RT_VOLUME_LOW, 800., true);
      store.SetPicks(std::vector<std::array<uint32_t, 4>>(store.FogCells(), {0x80010000u, 0u, std::bit_cast<uint32_t>(1.f), std::bit_cast<uint32_t>(1.f)}));
      RealStore::Kernels kernels = store.Make({.pass_file = pass_file, .cells = false});
      store.Frame(&kernels, {.first = true, .torches = torches});
      return std::ranges::count_if(store.Whole(), [](const std::array<double, 4>& cell) { return !(cell[0] == 0. && cell[1] == 0. && cell[2] == 0.); });
    };
    const auto burning = lit_cells(true, "");
    const auto out = lit_cells(false, "");
    Report(burning > 1000 && out == 0, std::format("21 A7 a torch that is out: {} cells with its light, {} while it burned", out, burning));
    const auto kept = lit_cells(false, paths.Faulty(pass, "out_still_lights", {{"pick.torch < listed_lights && ", ""}}));
    Report(kept > 1000, std::format("fault, A7 a torch that is out still lights smoke: {} cells with its light", kept));
  }

  // A4: the two readers on a store of known values.
  {
    constexpr uint32_t TORCHES = 4;  // rt_smoke_lit.hlsli SMOKE_STORE_*
    constexpr float LEVEL = 1.5f;
    constexpr Vector BASE = {900., 500., 200.};
    constexpr Vector SLOPE = {600., 700., 800.};
    std::mt19937 random(2104);
    const auto between = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(random); };
    Town town = MakeSunny({10., 30., -5.}, -0.06, {0., 1., 0.}, {}, {});
    const Camera camera = town.CameraAt(1., 0.);
    for (int torch = 0; torch < 40; ++torch) town.torches.push_back({camera.Place(between(0., 1.), between(0., 1.), between(-15., 60.)), between(10., 40.), {between(100., 900.), between(50., 500.), between(10., 200.)}, torch % 3 == 0});
    std::vector<Vector> inside;
    for (int place = 0; place < 1000; ++place) inside.push_back(camera.Place(between(0.03, 0.97), between(0.03, 0.97), between(1., 780.)));
    std::vector<Vector> before;
    for (int place = 0; place < 64; ++place) before.push_back(camera.Place(between(0.1, 0.9), between(0.1, 0.9), (place % 2 == 0) ? between(-20., -1.) : between(0.02, 0.28)));
    std::vector<Vector> beside;
    for (int place = 0; place < 64; ++place) beside.push_back((place % 2 == 0) ? camera.Place((place % 4 == 0) ? -0.2 : 1.3, between(0.1, 0.9), between(10., 500.)) : camera.Place(between(0.1, 0.9), (place % 4 == 1) ? -0.2 : 1.3, between(10., 500.)));
    std::vector<Vector> past;
    for (int place = 0; place < 64; ++place) past.push_back(camera.Place(between(0.1, 0.9), between(0.1, 0.9), between(801., 3000.)));
    town.puffs = inside;
    RealStore store(gpu, town, paths, THICK, 0.f, bridge::RT_VOLUME_HIGH, 800.);
    const Cells& cells = store.StoreCells();
    const auto stored = [&](const Vector& place, const Vector& slope) {
      const Vector seen = camera.Seen(place);
      const Vector at = {std::clamp(seen[0], 0.5 / cells[0], 1. - (0.5 / cells[0])), std::clamp(seen[1], 0.5 / cells[1], 1. - (0.5 / cells[1])),
                         std::clamp(std::sqrt(std::max(seen[2] - NEAR_PLANE, 0.) / bridge::RT_VOLUME_RANGE), 0.5 / cells[2], 1. - (0.5 / cells[2]))};
      return Vector{BASE[0] + (slope[0] * at[0]), BASE[1] + (slope[1] * at[1]), BASE[2] + (slope[2] * at[2])};
    };
    // The most a colour is off `wanted` x `scale`, of it.
    const auto off = [&](const std::vector<Four>& got, const std::vector<Vector>& places, const Vector& slope, double scale) {
      double most = 0.;
      for (size_t place = 0; place < places.size(); ++place) {
        const Vector wanted = stored(places[place], slope);
        for (size_t channel = 0; channel < 3; ++channel) {
          const double each = std::abs((got[place][channel] / (wanted[channel] * scale)) - 1.);
          most = std::max(most, std::isfinite(each) ? each : 1e30);
        }
      }
      return most;
    };
    constexpr double IN_VIEW = GLOW * SMOKE_TORCH_LEVEL;
    constexpr double ON_RAYS = LEVEL * DIFFUSE_SCALE;
    const uint32_t word = TORCHES | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(LEVEL)} << 16);
    const auto dark = [](const std::vector<Four>& got) { return std::ranges::all_of(got, [](const Four& each) { return each[0] == 0.f && each[1] == 0.f && each[2] == 0.f; }); };
    store.FillWith(BASE, {}, 0.f);
    const double even_view = off(store.Smoke(inside), inside, {}, IN_VIEW);
    Report(even_view <= 1e-3, std::format("21 A4 one light, another number of samples in each cell, in view: at most {:.3f} % off", even_view * 100.));
    const double even_rays = off(store.OnRays(inside, word), inside, {}, ON_RAYS);
    Report(even_rays <= 1e-3, std::format("21 A4 the same for a ray's card, times its level and the walls' unit: at most {:.3f} % off", even_rays * 100.));
    store.FillWith(BASE, SLOPE, 0.5f);
    const double ramp_view = off(store.Smoke(inside), inside, SLOPE, IN_VIEW);
    Report(ramp_view <= 1e-3, std::format("21 A4 a light that grows with the place, in view: at most {:.3f} % off", ramp_view * 100.));
    // A ray's place is moved by up to 2.5 cells each way.
    const double moved = 2.5 * std::max(SLOPE[0] / cells[0] / BASE[0], SLOPE[1] / cells[1] / BASE[1]);
    const double ramp_rays = off(store.OnRays(inside, word), inside, SLOPE, ON_RAYS);
    Report(ramp_rays <= moved + 1e-3, std::format("21 A4 the same for a ray's card: at most {:.3f} % off, its move brings up to {:.3f} %", ramp_rays * 100., moved * 100.));
    const double side = off(store.Smoke(beside), beside, SLOPE, IN_VIEW);
    Report(side <= 1e-3, std::format("21 A4 in view past the store's sides the edge's light: at most {:.3f} % off", side * 100.));
    Report(dark(store.Smoke(past)), "21 A4 in view past its end: none");
    const std::vector<Four> listed = store.Smoke(before);
    const std::vector<Four> plain = store.Smoke(before, {.entry = "Plain"});
    bool same = true;
    double brightest = 0.;
    for (size_t place = 0; place < before.size(); ++place) {
      for (size_t channel = 0; channel < 3; ++channel) same = same && listed[place][channel] == plain[place][channel];
      brightest = std::max<double>(brightest, plain[place][0]);
    }
    Report(same && brightest > 1., "21 A4 in view before the near plane: the listed torches' light to the bit");
    std::vector<Vector> outside = beside;
    outside.insert(outside.end(), past.begin(), past.end());
    for (size_t place = 0; place < before.size(); place += 2) outside.push_back(before[place]);
    Report(dark(store.OnRays(outside, word)), "21 A4 a ray's card outside the store: none");
    Report(dark(store.OnRays(inside, 0u)), "21 A4 a ray's card without a store this frame: none");

    const auto view_fault = [&](const std::string& name, const std::string& from, const std::string& to, const std::string& what) {
      const double each = off(store.Smoke(inside, {.reader_fault = paths.Faulty("rt_smoke_light.hlsli", name, {{from, to}})}), inside, SLOPE, IN_VIEW);
      Report(each > 1e-2, std::format("fault, A4 {}: {:.1f} % off", what, each * 100.));
    };
    view_fault("real_not_read", "if ((rt_fog_state.x & 32u) != 0u) {\n    if (depth", "if (false) {\n    if (depth", "the listed torches at Real too");
    view_fault("samples_left_out", "torches = (samples > 1e-3f) ? torches / (samples * SMOKE_REAL_UNIT) : 0.f;", "torches /= SMOKE_REAL_UNIT;", "not divided by the samples");
    view_fault("glow_left_out", "SmokeStored(stored_at).xyz, stored_at) * (asfloat(rt_light_count.y) * level);", "SmokeStored(stored_at).xyz, stored_at) * level;", "without the glow");
    const std::string past_edge = paths.Faulty("rt_smoke_light.hlsli", "past_the_end", {{"if (depth >= rt_fog_grid.x + rt_fog_grid.y) return 0.f;", ""}});
    Report(!dark(store.Smoke(past, {.reader_fault = past_edge})), "fault, A4 past the store's end its edge's light");
    const auto ray_fault = [&](const std::string& from, const std::string& to, const std::string& what) {
      const double each = off(store.OnRays(inside, word, std::array<tw_test::Planted, 1>{{{"rt_smoke_lit.hlsli", from, to}}}), inside, SLOPE, ON_RAYS);
      Report(each > moved + 1e-2, std::format("fault, A4 a ray's card {}: {:.1f} % off", what, each * 100.));
    };
    const std::string unit = " * ((sun_light.w > 0.f) ? sun_light.w : 1.f));";
    ray_fault(unit, ");", "without the walls' unit");
    ray_fault(unit, " * sun_light.w * sun_light.w);", "with the walls' unit twice");
    ray_fault(unit, " * sun_light.w * TorchFogLeft(true, 0.f, place));", "with a lamp's fog a second time");
    ray_fault("if (!SmokeTorchesReal()) torches = SmokeTorchesAt(place);", "torches = SmokeTorchesAt(place);", "with the ground grid's torches, none at Real");
  }
}

// Part 21's report, a town with houses, without bars: how much of every torch's light the light cells keep in NVIDIA's three forms, what the
// store's memory does to it (this store's sharp read, and her own pair), and how long a torch that went out stays.
void RealTown(gpu::Device* gpu, const Paths& paths) {
  constexpr double DEGREE = 0.017453292519943295;
  constexpr uint32_t WARM = 64;
  constexpr uint32_t FRAMES = 2048;
  constexpr uint32_t RUNS = 16;
  constexpr uint32_t STANDS = 160;
  constexpr uint32_t TURNS = 30;
  std::mt19937 random(2105);
  const auto between = [&](double from, double to) { return std::uniform_real_distribution<double>(from, to)(random); };
  std::vector<std::array<Vector, 2>> houses;
  for (int house = 0; house < 144; ++house) {
    const Vector low = {-84. + (14. * (house % 12)), 0., 20. + (14. * (house / 12))};
    houses.push_back({low, {low[0] + 9., between(5., 9.), low[2] + 9.}});
  }
  const Vector sun = {0.5, 0.64, 0.58};
  Town town = MakeSunny({0., 16., -10.}, -0.2, sun, {}, houses);
  town.softness = 0.00465;
  for (int torch = 0; torch < 300; ++torch) {
    const auto& [low, high] = houses[random() % houses.size()];
    const size_t across = (random() % 2 == 0) ? 0 : 2;
    Vector place = {between(low[0] + 0.5, high[0] - 0.5), between(2.6, 3.4), between(low[2] + 0.5, high[2] - 0.5)};
    place[across] = (random() % 2 == 0) ? low[across] - 0.3 : high[across] + 0.3;
    town.torches.push_back({place, 10.8, {574., between(300., 460.), between(60., 220.)}, torch % 5 == 0});
  }
  RealStore store(gpu, town, paths, THICK, 0.04f, bridge::RT_VOLUME_HIGH, 170.);
  const Cells& cells = store.StoreCells();
  const Camera camera = town.CameraAt(1., 0.);
  // 256 cells of the streets under 12 m, no lamp in one; 64 inside the houses, where no light is.
  constexpr size_t STREETS = 256;
  constexpr size_t ROOMS = 64;
  std::vector<Cells> chosen;
  while (chosen.size() < STREETS + ROOMS) {
    const Cells cell = {4 + static_cast<uint32_t>(random() % (cells[0] - 8)), 4 + static_cast<uint32_t>(random() % (cells[1] - 8)), 48 + static_cast<uint32_t>(random() % 66)};
    const Vector middle = CellPlace(camera, cells, {cell[0] + 0.5, cell[1] + 0.5, cell[2] + 0.5});
    if (middle[1] < 0.6 || middle[1] > 12.) continue;
    const auto deep_in = [&](double depth) {
      return std::ranges::any_of(houses, [&](const std::array<Vector, 2>& house) {
        return middle[0] > house[0][0] + depth && middle[0] < house[1][0] - depth && middle[2] > house[0][2] + depth && middle[2] < house[1][2] - depth && middle[1] < house[1][1] - depth;
      });
    };
    if (chosen.size() < STREETS ? deep_in(0.) : !deep_in(2.)) continue;
    if (std::ranges::any_of(town.torches, [&](const Torch& torch) { return Distance(torch.place, middle) < 2.5; })) continue;
    chosen.push_back(cell);
  }
  store.Choose(chosen, FRAMES / REAL_BLOCK);
  struct Truth {
    double bright = 0.;
    double sun = 0.;
    double height = 0.;
  };
  std::vector<Truth> truth(chosen.size());
  ForEach(chosen.size(), [&](size_t index) {
    constexpr uint32_t POINTS = 2048;
    std::mt19937_64 own(index + 215);
    const auto even = [&] { return static_cast<double>(own() >> 11u) * 0x1p-53; };
    uint32_t points = 0;
    while (points < POINTS) {
      const Vector at = CellPlace(camera, cells, {chosen[index][0] + even(), chosen[index][1] + even(), chosen[index][2] + even()});
      if (at[1] < 0.) continue;
      ++points;
      truth[index].height += at[1] / POINTS;
      for (const Torch& torch : town.torches) {
        const double light = Luminance(RealHeld(RealLight(torch, at))) * RealFogLeft(THICK, torch.place, at);
        // Too dark to count: no ray.
        if (light > 1e-3 && !Hidden(houses, at, torch.place)) truth[index].bright += light / POINTS;
      }
      truth[index].sun += Hidden(houses, at, {at[0] + (sun[0] * 400.), at[1] + (sun[1] * 400.), at[2] + (sun[2] * 400.)}) ? 0. : 1. / POINTS;
    }
  });
  // All streets' light over all of its truth, up to `most` metres high.
  const auto kept = [&](const auto& bright_of, double from, double to) {
    double sum = 0.;
    double wanted = 0.;
    for (size_t cell = 0; cell < STREETS; ++cell) {
      if (truth[cell].height < from || truth[cell].height >= to) continue;
      sum += bright_of(cell);
      wanted += truth[cell].bright;
    }
    return 100. * sum / wanted;
  };
  using Form = std::pair<const char*, std::vector<std::string>>;
  for (const auto& [name, flags] : std::vector<Form>{{"as shipped (a ray in the light cell)", {}}, {"FOG_CELLS_FAIR (none, her enableInitialVisibility off)", {"FOG_CELLS_FAIR"}}, {"FOG_CELLS_TRACED (her traced correction)", {"FOG_CELLS_TRACED"}}}) {
    RealStore::Kernels kernels = store.Make({.flags = flags});
    const Blocks blocks = store.Play(&kernels, WARM + FRAMES, [](uint32_t step) { return RealStore::Moment{.frame = FIRST_FRAME + step, .first = step == 0}; },
                                     [&](uint32_t step) { return (step < WARM) ? UINT32_MAX : (step - WARM) / REAL_BLOCK; });
    std::vector<Added> mean(chosen.size());
    for (const std::vector<Added>& block : blocks) {
      for (size_t cell = 0; cell < mean.size(); ++cell) {
        for (size_t channel = 0; channel < 3; ++channel) mean[cell].light[channel] += block[cell].light[channel] / static_cast<double>(blocks.size());
        mean[cell].samples += block[cell].samples / static_cast<double>(blocks.size());
        mean[cell].square += block[cell].square / static_cast<double>(blocks.size());
      }
    }
    double noise = 0.;
    size_t lit = 0;
    for (size_t cell = 0; cell < STREETS; ++cell) {
      const double bright = mean[cell].Bright();
      if (bright <= 0.) continue;
      noise += std::sqrt(std::max((mean[cell].square / (bright * bright)) - 1., 0.));
      ++lit;
    }
    const auto bright_of = [&](size_t cell) { return mean[cell].Bright() / std::max(mean[cell].samples, 1e-3); };
    std::printf("INFO 21 A5 %s: %.1f %% of every torch's light in the streets, %.1f %% under 3 m, %.1f %% from 3 to 6 m, %.1f %% above; one frame's noise %.2f of a cell's light\n", name, kept(bright_of, 0., 99.), kept(bright_of, 0., 3.),
                kept(bright_of, 3., 6.), kept(bright_of, 6., 99.), noise / static_cast<double>(std::max<size_t>(lit, 1)));
  }
  // The memory: many runs' last frames, for a camera that stands and in the frame a turn of 30 degrees ends.
  for (const auto& [name, flags] : std::vector<Form>{{"this store's sharp memory", {}}, {"SMOKE_HERS_MEMORY, her smooth one, moved", {"SMOKE_HERS_MEMORY"}}}) {
    RealStore::Kernels kernels = store.Make({.flags = flags});
    for (const bool turns : {false, true}) {
      Blocks runs = store.Play(&kernels, RUNS * STANDS,
                               [&](uint32_t step) {
                                 const uint32_t left = STANDS - 1 - (step % STANDS);
                                 const auto turned = [&](uint32_t before) { return turns ? std::min(before, TURNS) * DEGREE : 0.; };
                                 return RealStore::Moment{.frame = FIRST_FRAME + step, .turned = turned(left), .turned_last = turned(left + 1), .first = step % STANDS == 0, .history = true, .sun = true};
                               },
                               [&](uint32_t step) { return (step % STANDS == STANDS - 1) ? step / STANDS : UINT32_MAX; });
      runs.resize(RUNS);
      std::vector<double> mean(chosen.size());
      double noise = 0.;
      double rooms = 0.;
      double streets = 0.;
      double sun_off = 0.;
      for (size_t cell = 0; cell < chosen.size(); ++cell) {
        double square = 0.;
        double sunny = 0.;
        for (const std::vector<Added>& run : runs) {
          const double bright = run[cell].Bright() / std::max(run[cell].samples, 1e-3);
          mean[cell] += bright / RUNS;
          square += bright * bright / RUNS;
          sunny += run[cell].sun / RUNS;
        }
        (cell < STREETS ? streets : rooms) += mean[cell] / static_cast<double>(cell < STREETS ? STREETS : ROOMS);
        if (cell >= STREETS) continue;
        noise += std::sqrt(std::max(square - (mean[cell] * mean[cell]), 0.));
        sun_off += std::abs(sunny - truth[cell].sun) / STREETS;
      }
      std::printf("INFO 21 A5 %s, %s: %.1f %% of every torch's light, noise %.3f of it, inside the houses %.3f of the streets' light; the sun's share %.4f off in the mean\n", name, turns ? "after a turn of 30 frames" : "a standing camera",
                  kept([&](size_t cell) { return mean[cell]; }, 0., 99.), noise / STREETS / streets, rooms / streets, sun_off);
    }
  }
  {
    constexpr uint32_t BURNS = 400;
    RealStore::Kernels kernels = store.Make({});
    const Blocks times = store.Play(&kernels, BURNS + 129, [&](uint32_t step) { return RealStore::Moment{.frame = FIRST_FRAME + step, .first = step == 0, .history = true, .torches = step < BURNS}; },
                                    [&](uint32_t step) { return (step + 1 == BURNS) ? 0u : (step == BURNS + 29) ? 1u : (step == BURNS + 59) ? 2u : (step == BURNS + 127) ? 3u : UINT32_MAX; });
    std::array<double, 4> bright = {};
    for (size_t time = 0; time < bright.size(); ++time) {
      for (size_t cell = 0; cell < STREETS; ++cell) bright[time] += times[time][cell].Bright();
    }
    std::printf("INFO 21 A6 all torches put out, a standing camera: %.1f %% of their light left after 30 frames, %.1f %% after 60, %.1f %% after 128\n", 100. * bright[1] / bright[0], 100. * bright[2] / bright[0], 100. * bright[3] / bright[0]);
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5 || argc > 7) {
    std::printf("usage: smoke_light.exe <repository> <dxc folder> <RTXDI Include> <scratch folder> [torches: 8 floats each | sun: part 15 alone | paths: part 16 alone | cards: part 17 alone | fog: part 20 alone | real: part 21 alone | town: its report] [cards: the folder of the game's .cso]\n");
    return 2;
  }
  const Paths paths = {argv[1], argv[4], argv[3]};
  using Part = void (*)(gpu::Device*, const Paths&);
  for (const auto& [name, part] : std::array<std::pair<const char*, Part>, 5>{{{"sun", Sun}, {"paths", PathSmoke}, {"fog", FogBefore}, {"real", RealTorches}, {"town", RealTown}}}) {
    if (argc != 6 || std::string(argv[5]) != name) continue;
    gpu::Device gpu(argv[2], D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
    part(&gpu, paths);
    std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
    return (failures == 0) ? 0 : 1;
  }
  if (argc == 7) {
    gpu::Device gpu(argv[2], D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
    CardLight(&gpu, paths, argv[6]);
    std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
    return (failures == 0) ? 0 : 1;
  }
  const Town town = MakeTown((argc == 6) ? argv[5] : "");
  size_t hidden = 0;
  for (const Torch& torch : town.torches) hidden += (torch.place[0] < town.wall) ? 1 : 0;
  std::vector<double> depths;
  for (const Vector& puff : town.puffs) depths.push_back(town.CameraAt(0.).Seen(puff)[2]);
  const Town ground = MakeGround(town);
  const Cells cells = bridge::VolumeCells(bridge::RT_VOLUME_HIGH, WIDTH, HEIGHT);
  std::printf("%zu torches, %zu behind the wall; 64 puffs %.1f to %.1f m away\n", town.torches.size(), hidden, *std::ranges::min_element(depths), *std::ranges::max_element(depths));
  Grid(town);

  gpu::Device gpu(argv[2], D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
  Store store(&gpu, town, paths);
  Store whole(&gpu, town, paths, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R16_UNORM);
  // Each puff outside, by its place in the picture.
  const auto say_outside = [&](const std::string& part, const Judged& judged) {
    for (const std::string& line : judged.lines) {
      const Vector seen = town.CameraAt(0.).Seen(town.puffs[std::stoul(line.substr(5))]);
      std::printf("INFO %s outside: %s, at %.3f across, %.3f down, %.1f m\n", part.c_str(), line.c_str(), seen[0], seen[1], seen[2]);
    }
  };
  // The pass with a changed memory (dlaa_helper/rt_smoke_light.hlsli) and other changes of its own.
  using Changes = std::vector<std::pair<std::string, std::string>>;
  const auto memory_copy = [&](const std::string& name, const Changes& memory, Changes changes = {}) {
    changes.emplace_back("\"./rt_smoke_light.hlsli\"", "\"" + paths.Faulty("dlaa_helper\\rt_smoke_light.hlsli", name + "_memory", memory) + "\"");
    return paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", name, changes);
  };
  const std::string cut_whole = "samples = clamp(samples, fewest_samples, most_samples);";
  const std::string cut_light = "return clamp(light, least, most);";
  // A turn's copy: the sharp read is not cut, so its shares can be followed.
  const auto turn_copy = [&](const std::string& name, const Changes& memory, const Changes& changes = {}) {
    Changes all = memory;
    all.emplace_back(cut_whole, "");
    all.emplace_back(cut_light, "return light;");
    return memory_copy(name, all, changes);
  };
  const std::string uncut = turn_copy("uncut", {});
  const auto reader_copy = [&](const std::string& name, const std::string& from, const std::string& to) { return paths.Faulty("rt_smoke_light.hlsli", name, {{from, to}}); };
  const auto pass_copy = [&](const std::string& name, const Changes& changes) { return paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", name, changes); };
  // The most `got` is off `wanted` (its brightness), of it or, below `dim`, of that: places are floats of 0.03 mm here, which a torch's edge shows.
  const auto most_off = [](const std::vector<Four>& got, const auto& wanted, double dim = 100.) {
    double most = 0.;
    for (size_t index = 0; index < got.size(); ++index) {
      const double right = wanted(index);
      most = std::max(most, std::abs(Luminance({got[index][0], got[index][1], got[index][2]}) - right) / std::max(right, dim));
    }
    return most;
  };

  const std::vector<Four> listed = store.Smoke(town.puffs, {.store = false});
  size_t lit = 0;
  for (const Four& row : listed) lit += (row[1] > 0.f) ? 1 : 0;
  const double listed_off = most_off(listed, [&](size_t puff) { return store.ListedLight(town.puffs[puff]); }, 1.);
  Report(listed_off < 1e-3 && lit >= 32, std::format("4 without a store: the listed lights' light at 64 puffs ({} lit), at most {:.5f} % off", lit, listed_off * 100.));
  const std::vector<Four> plain = store.Smoke(town.puffs, {.store = false, .entry = "Plain"});
  const double plain_off = most_off(listed, [&](size_t puff) { return Luminance({plain[puff][0], plain[puff][1], plain[puff][2]}); }, 1.);
  Report(plain_off <= 1e-6, std::format("12 without a store: the listed lights as the game's shader adds them, at most {:.7f} % off", plain_off * 100.));

  // Part 9 and the crowd of 12: a store that nothing lit yet has no share to give, so all the light arrives.
  {
    std::vector<Vector> places;
    std::mt19937 random(7);
    std::uniform_real_distribution<double> even(0., 1.);
    while (places.size() < 4096) {
      const Torch& torch = town.torches[random() % town.torches.size()];
      Vector place = torch.place;
      for (double& axis : place) axis += torch.reach * ((2. * even(random)) - 1.);
      places.push_back(place);
    }
    const auto all_light = [](const Town& of, const Vector& at) { return Luminance(of.Light(at, 0, SIZE_MAX, false)) * GLOW * SMOKE_TORCH_LEVEL; };
    Store blank(&gpu, town, paths, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM, bridge::RT_VOLUME_LOW);
    const size_t wrong = blank.WrongStarts();
    const double off = most_off(blank.Smoke(places), [&](size_t index) { return all_light(town, places[index]); });
    Report(wrong == 0 && off < 1e-3, std::format("9 the table: {} of {} starts wrong; every torch in reach of 4096 places, at most {:.5f} % off", wrong, STARTS, off * 100.));
    Town dark = town;
    dark.torches.clear();
    Store without(&gpu, dark, paths, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM, bridge::RT_VOLUME_LOW);
    Report(most_off(without.Smoke(places), [](size_t) { return 0.; }) == 0., "9 no torch: a whole table of none, no light");
    // 60 torches in reach of one place, more than 32.
    Town crowd = town;
    crowd.torches.clear();
    const Vector middle = town.CameraAt(0.).Place(0.5, 0.5, 100.);
    for (int torch = 0; torch < 60; ++torch) {
      const double way = torch * 0.10471975511965977;
      crowd.torches.push_back({{middle[0] + (5. * std::sin(way)), middle[1], middle[2] + (5. * std::cos(way))}, 10.8, {574., 300. + torch, 100.}});
    }
    Store busy(&gpu, crowd, paths, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM, bridge::RT_VOLUME_LOW);
    const auto crowd_off = [&](const Look& look) { return most_off(busy.Smoke({middle}, look), [&](size_t) { return all_light(crowd, middle); }); };
    const double sixty = crowd_off({});
    Report(sixty < 1e-3, std::format("12 a place with 60 torches: {:.5f} % off", sixty * 100.));
    const double thirty_two = crowd_off({.reader_fault = reader_copy("thirty_two", "first + SMOKE_TORCHES_A_PLACE", "first + 32u")});
    Report(!(thirty_two < 1e-3), std::format("fault, at most 32 torches a place: {:.1f} % off there", thirty_two * 100.));
  }

  const Mixed expected_mixed = Expected(town, cells, town.puffs);
  const std::vector<Vector>& expected = expected_mixed.light;
  const Mixed shaded = Expected(town, cells, town.shaded, {.moved_read = false});
  {
    // The two ways of the processor, each with the smooth read, where a turn leaves cells of every age.
    const Walk smooth = {.moving = FAST_FRAMES, .turn = FAST_TURN, .sharp = false};
    const Mixed cell_by_cell = Expected(town, cells, town.puffs, smooth);
    const Mixed walked = Walked(town, cells, town.puffs, smooth);
    double squares = 0.;
    double most = 0.;
    for (size_t puff = 0; puff < PUFFS; ++puff) {
      const double off = ((cell_by_cell.Arrives(puff) / walked.Arrives(puff)) - 1.) / std::hypot(cell_by_cell.errors[puff], walked.errors[puff]);
      squares += off * off / PUFFS;
      most = std::max(most, std::abs(off));
    }
    Report(squares <= 1.5625 && most <= 4.5, std::format("the processor's two ways: apart by {:.2f} of their standard error in the mean, at most {:.2f}", std::sqrt(squares), most));
  }
  const Got still = whole.Run({.batches = 8, .shares = true});
  const Judged judged = Judge(still.real, expected);
  Report(judged.Right(), "2 a store without its roundings: " + judged.Words());
  say_outside("2", judged);
  const Judged shade = JudgeShares(still.shares, shaded);
  Report(shade.Right(), "10b the shadow, a standing camera, a store without its roundings: " + shade.Words());
  for (const std::string& line : shade.lines) std::printf("INFO 10b outside: %s\n", line.c_str());
  double share_off = 0.;
  for (const auto& batch : still.shares) {
    for (const Vector& row : batch) share_off = std::max(share_off, row[2]);
  }
  Report(share_off < 1e-3, std::format("10b the reader's share is the two averages', divided last: at most {:.6f} off", share_off));
  const Judged shipped = Judge(store.Run({.batches = 8}).real, expected);
  std::printf("INFO 2 the shipped formats (report only): %s\n", shipped.Words().c_str());
  say_outside("2 shipped formats", shipped);
  const double near_off = std::max(store.NearOff(), whole.NearOff());
  Report(near_off < 1e-3, std::format("2 the near plane out of the camera's registers: {:.6f} m off", near_off));
  const uint32_t more_slices = cells[2] + 16;
  const Judged counted = Judge(whole.Run({.batches = 2, .reader_slices = more_slices}).faulty, expected);
  Report(counted.Faulty(), std::format("fault, a reader that counts {} slices: ", more_slices) + counted.Words());
  const Judged few = Judge(whole.Run({.grid_torches = 32, .batches = 2}).real, expected);
  Report(few.Faulty(), "fault, a grid of the first 32 torches: " + few.Words());
  const std::string no_share = paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", "no_share", {{"total * held / picked_weight", "held"}, {"float3(total * held,", "float3(picked_weight * held,"}});
  const Judged share = Judge(whole.Run({.pass_file = no_share, .batches = 2}).real, expected);
  Report(share.Faulty(), "fault, the ray's torch without its share: " + share.Words());

  // The share's own faults, a standing camera: against the walk where it knows them, else against the light at the very place.
  constexpr double STANDING = 0.05;         // part 10's bars of the wrong place
  constexpr double TURNED = 0.08;
  constexpr double SHADED_STANDING = 0.20;  // part 10b's
  constexpr double SHADED_TURNED = 0.45;
  const std::string arrived_only = pass_copy("arrived_only", {{"if (in_air) whole = total * held;", "if (in_air && any(light > 0.f)) whole = total * held;"}});
  const Judged no_shadow = JudgeShares(whole.Run({.pass_file = arrived_only, .batches = 2, .shares = true}).shares, shaded);
  Report(no_shadow.Faulty(), "fault, the light without shadows counted only where a ray arrives: " + no_shadow.Words());

  // Parts 10 and 10b, a standing camera, and the ends of 12: the shipped formats.
  const auto standing = [&](Store* of, const std::string& name, double shaded_bar, bool old_too) {
    const Got got = of->Run({});
    const Placed placed = AtPlace(town, town.puffs, of->Smoke(town.puffs));
    Report(placed.wrong <= STANDING && std::abs(placed.all - 1.) <= 0.03, std::format("10 the light at the very place, {}, a standing camera: ", name) + placed.Words());
    const Placed dark = AtPlace(town, town.shaded, of->Smoke(town.shaded));
    Report(dark.wrong <= shaded_bar, std::format("10b beside the wall, {}, a standing camera: ", name) + dark.Words());
    if (!old_too) return;
    const Placed old = AtPlace(town, town.puffs, got.real[0]);
    Report(old.wrong > STANDING, "fault, the old reader in the same store: " + old.Words());
  };
  standing(&store, "High", SHADED_STANDING, true);
  const Placed uneven = AtPlace(town, town.shaded, store.Smoke(town.shaded, {.reader_fault = reader_copy("even_slices", "sqrt((depth - rt_fog_grid.x) / rt_fog_grid.y)", "((depth - rt_fog_grid.x) / rt_fog_grid.y)")}));
  Report(uneven.wrong > SHADED_STANDING, "fault, a reader with even slices, beside the wall: " + uneven.Words());
  const Placed all_arrives = AtPlace(town, town.shaded, store.Smoke(town.shaded, {.reader_fault = reader_copy("all_arrives", "return (whole > 1e-3f) ? saturate(arrives / whole) : 1.f;", "return 1.f;")}));
  Report(all_arrives.wrong > SHADED_STANDING, "fault, the share left at 1, beside the wall: " + all_arrives.Words());
  const Placed from_world = AtPlace(town, town.puffs, store.Smoke(town.puffs, {.reader_fault = reader_copy("from_world", "world - asfloat(t_rt_smoke_torches.Load(int3(1, 0, 0)).xyz)", "world")}));
  Report(from_world.wrong > STANDING, "fault, the torches' places taken from the world's middle: " + from_world.Words());
  {
    const Camera camera = town.CameraAt(0.);
    constexpr std::array<std::array<double, 4>, 4> SIDES = {{{-0.3, 0.4, 0., 0.4}, {1.2, 0.6, 1., 0.6}, {0.45, -0.2, 0.45, 0.}, {0.3, 1.4, 0.3, 1.}}};
    std::vector<Vector> places;  // each side at four depths: past it, then on it
    for (const double depth : {30., 60., 120., 240.}) {
      for (const auto& side : SIDES) {
        places.push_back(camera.Place(side[0], side[1], depth));
        places.push_back(camera.Place(side[2], side[3], depth));
      }
    }
    // A town's own torches may light none of those: each side's place with the most light kept back by the wall, too.
    for (const auto& side : SIDES) {
      double most_hidden = 5.;
      std::array<Vector, 2> best = {};
      for (int step = 0; step < 64 * 19; ++step) {
        const double depth = 20. * std::pow(25., (step / 19) / 64.);
        const double along = 0.05 * ((step % 19) + 1);
        const auto at = [&](double across, double down) { return (side[0] == side[2]) ? camera.Place(along, down, depth) : camera.Place(across, along, depth); };
        const Vector edge = at(side[2], side[3]);
        const double hidden = Luminance(town.Light(edge, 0, SIZE_MAX, false)) - Luminance(town.Light(edge));
        if (hidden <= most_hidden) continue;
        most_hidden = hidden;
        best = {at(side[0], side[1]), edge};
      }
      if (most_hidden > 5.) places.insert(places.end(), best.begin(), best.end());
    }
    const std::vector<Four> ends = store.Smoke(places);
    double most = 0.;
    for (size_t index = 0; index < ends.size(); index += 2) most = std::max<double>(most, std::abs(ends[index][3] - ends[index + 1][3]));
    Report(most <= 1e-3 && LeastShare(ends) < 0.9, std::format("12 past the picture's sides the edge's share: at most {:.5f} off, the least share {:.3f}", most, LeastShare(ends)));
    std::vector<Vector> behind;
    for (const double back : {1., 5., 20.}) behind.push_back({camera.eye[0] - (camera.forward[0] * back), camera.eye[1], camera.eye[2] - (camera.forward[2] * back)});
    const std::vector<Four> all_of_it = store.Smoke(behind);
    const double behind_off = most_off(all_of_it, [&](size_t index) { return Luminance(town.Light(behind[index], 0, SIZE_MAX, false)) * GLOW * SMOKE_TORCH_LEVEL; });
    Report(behind_off < 1e-3 && LeastShare(all_of_it) >= 0.999, std::format("12 behind the camera all light: {:.5f} % off, the least share {:.4f}", behind_off * 100., LeastShare(all_of_it)));
    const std::vector<Four> not_whole = store.Smoke(town.shaded, {.whole_table = false});
    const double not_whole_off = most_off(not_whole, [&](size_t puff) { return store.ListedLight(town.shaded[puff]) * not_whole[puff][3]; });
    Report(not_whole_off < 1e-3 && LeastShare(not_whole) < 0.9, std::format("12 a table that is not whole: the listed lights times the share, {:.5f} % off, the least share {:.3f}", not_whole_off * 100., LeastShare(not_whole)));
  }

  const std::vector<Vector> along = Expected(town, cells, town.puffs, {.moving = TURN_FRAMES, .as_card = true}).light;
  double age = 0.;  // the last turn's mean, as stored
  const auto turned = [&](Store* of, const std::string& pass_file, bool last_camera, uint32_t runs = 8) {
    std::vector<std::vector<Vector>> pictures;
    age = 0.;
    for (uint32_t run = 0; run < runs; ++run) {
      const Got got = of->Run({.pass_file = pass_file, .moving = TURN_FRAMES, .last_camera = last_camera, .first_frame = FIRST_FRAME * (run + 1), .ages = true});
      pictures.push_back(got.real[0]);
      age += got.age / runs;
    }
    return pictures;
  };
  constexpr uint32_t FAULT_RUNS = 3;
  const std::vector<std::vector<Vector>> pictures = turned(&whole, uncut, true);
  const double whole_frames = age * HISTORY_FRAMES;
  const Judged moved = Judge(pictures, along);
  // Outside: the pass or the sampler's steps? The memory read by 64 loads, against the walk without them. Where a torch's light is steep and the picture
  // moves down by about 1 / 256 cell a frame, the steps may go either way (on paper 1 to 1.5 % at puffs 31, 36 and 39). The loads then have the same bar
  // to keep, and the smooth read is reported; both outside: a fault of the pass (decided before any run).
  if (moved.Right()) {
    Report(true, "3 after a turn, a store without its roundings: " + moved.Words());
  } else {
    std::printf("INFO 3 after a turn, a store without its roundings (outside: the loads decide): %s\n", moved.Words().c_str());
    say_outside("3", moved);
    const std::string loads = turn_copy("loads", {{"const float slices[4] = {w0.z, w1.z, w2.z, w3.z};", "const float slices[4] = {w0.z, w1.z, w2.z, w3.z};\n  const float2 each[4] = {w0.xy, w1.xy, w2.xy, w3.xy};"},
                                                  {"y < 3u", "y < 4u"},
                                                  {"x < 3u", "x < 4u"},
                                                  {"const float3 place = float3(places[x].x, places[y].y, slice);", "const uint3 place = uint3(clamp(int2(middle.xy - 0.5f) + int2(x, y) - 1, 0, int2(cells.xy) - 1), (uint)slice);"},
                                                  {"const float share = shares[x].x * shares[y].y * slices[z];", "const float share = each[x].x * each[y].y * slices[z];"},
                                                  {"light += share * smoke_light_read[set].SampleLevel(smoke_light_linear, place, 0.f);", "light += share * smoke_light_read[set][place];"},
                                                  {"samples += share * smoke_all_read[set].SampleLevel(smoke_light_linear, place, 0.f);", "samples += share * smoke_all_read[set][place];"}});
    const Judged loaded = Judge(turned(&whole, loads, true), Expected(town, cells, town.puffs, {.moving = TURN_FRAMES, .as_card = true, .loads = true}).light);
    Report(loaded.Right(), "3 after a turn, the memory read by loads, against the walk without the sampler's steps: " + loaded.Words());
    say_outside("3 loads", loaded);
  }
  const Judged shipped_moved = Judge(turned(&store, "", true), along);
  const double shipped_slow = whole_frames - (age * HISTORY_FRAMES);
  std::printf("INFO 3 the shipped formats and the bound (report only): %s\n", shipped_moved.Words().c_str());
  say_outside("3 shipped formats", shipped_moved);
  const std::pair<std::string, std::string> stored_255 = {"age / (float)SMOKE_HISTORY_FRAMES;", "age / 255.f;"};
  const Judged coarse = Judge(turned(&store, turn_copy("age_255", {{"return (float)SMOKE_HISTORY_FRAMES * lerp(", "return 255.f * lerp("}}, {stored_255}), true, FAULT_RUNS), along);
  const double coarse_slow = whole_frames - (age * 255.);
  Report(shipped_slow > 0. && coarse_slow > 1.25 * shipped_slow,
         std::format("fault, the age / 255 in the shipped formats: {:.3f} frames slow, the shipped {:.3f}, of {:.3f} in 16 bits (a cell's mean); its light: ", coarse_slow, shipped_slow, whole_frames) + coarse.Words());
  say_outside("3 age / 255", coarse);
  const Judged half_wired = Judge(turned(&whole, turn_copy("stored_255", {}, {stored_255}), true, FAULT_RUNS), along);
  // Judged by its age: the memory is read sharp, so a short history has nearly the long one's light in a turn.
  const double half_frames = age * 255.;
  Report(half_frames < 0.5 * whole_frames,
         std::format("fault, the age stored / 255 and read as a share of 128: {:.1f} frames, {:.1f} with one share (a cell's mean); its light: ", half_frames, whole_frames) + half_wired.Words());
  const Judged stuck = Judge(turned(&whole, uncut, false, FAULT_RUNS), along);
  Report(stuck.Faulty(), "fault, last frame's camera left out: " + stuck.Words());
  const std::pair<std::string, std::string> turned_slices = {"{w0.z, w1.z, w2.z, w3.z}", "{w3.z, w2.z, w1.z, w0.z}"};
  const Judged swapped = Judge(turned(&whole, turn_copy("turned_slices", {turned_slices}), true, FAULT_RUNS), along);
  Report(swapped.Faulty(), "fault, the slices' shares turned round: " + swapped.Words());
  std::printf("INFO 3 the turn's own softness, NVIDIA's average by the processor against a camera that always stood: %s\n", Judge({along}, expected).Words().c_str());
  std::printf("INFO 3 the same, the store: %s\n", Judge(pictures, expected).Words().c_str());

  const Got first = store.Run({.frames = 160});
  const std::vector<Four> first_smoke = store.Smoke(town.shaded);
  const Got second = store.Run({.frames = 160});
  const std::vector<Four> second_smoke = store.Smoke(town.shaded);
  const Got longer = store.Run({.frames = 161});
  const auto bytes_of = [](const Got& got) { return std::format("{:08X}{:08X} {:08X}", got.bytes[0], got.bytes[1], got.bytes[2]); };
  Report(first.bytes == second.bytes && first.bytes != std::array<uint32_t, 3>{} && first_smoke == second_smoke, "5 and 12 two runs, the store and the smoke's light: " + bytes_of(first) + " and " + bytes_of(second));
  // A ray that ends at any hit: the light and the light without shadows are the nearest hit's to the bit. The ray alone is changed: with other
  // branches around it the compiler rounds 8 of 442,368 numbers another way, by up to 0.57 %.
  const std::string any_hit = pass_copy("any_hit", {{"TRACE_NEAREST_REACHING(query, ray, SceneRays())\n        bool in_air", "OCCLUDED_REACHING(query, ray, SceneRays())\n        bool in_air"}});
  const Got blocked = store.Run({.pass_file = any_hit, .frames = 160});
  Report(blocked.bytes == first.bytes, "5 the rays to the nearest hit against the rays to any: " + bytes_of(first) + " and " + bytes_of(blocked));
  Report(first.bytes != longer.bytes, "fault, a frame more: other bytes");

  const std::vector<Vector> along_fast = Expected(town, cells, town.puffs, {.moving = FAST_FRAMES, .turn = FAST_TURN}).light;
  const Mixed shaded_fast = Expected(town, cells, town.shaded, {.moving = FAST_FRAMES, .turn = FAST_TURN, .moved_read = false});
  struct Ends {
    std::vector<std::vector<Vector>> light;   // the store's own
    std::vector<std::vector<Vector>> shares;
    Runs placed;  // the smoke at part 2's puffs, and beside the wall
    Runs shaded;
  };
  // `later`: frames after the turn's end.
  const auto turned_fast = [&](Store* of, const std::string& pass_file, uint32_t runs = FAST_RUNS, uint32_t later = 0) {
    Ends ends;
    for (uint32_t run = 0; run < runs; ++run) {
      const Got got = of->Run({.pass_file = pass_file, .moving = FAST_FRAMES, .turn = FAST_TURN, .frames = FAST_FRAMES + 1 + later, .first_frame = FIRST_FRAME * (run + 1), .shares = true});
      ends.light.push_back(got.real[0]);
      ends.shares.push_back(got.shares[0]);
      ends.placed.Add(AtPlace(town, town.puffs, of->Smoke(town.puffs)));
      ends.shaded.Add(AtPlace(town, town.shaded, of->Smoke(town.shaded)));
    }
    return ends;
  };
  const Ends fast = turned_fast(&store, uncut);
  const Judged fast_judged = Judge(fast.light, along_fast);
  Report(fast_judged.Right(), "6 after a fast turn: " + fast_judged.Words());
  for (const std::string& line : fast_judged.lines) std::printf("INFO 6 outside: %s\n", line.c_str());
  const Judged shade_fast = JudgeShares(fast.shares, shaded_fast);
  Report(shade_fast.Right(), "10b the shadow in the frame a fast turn ends: " + shade_fast.Words());
  for (const std::string& line : shade_fast.lines) std::printf("INFO 10b outside: %s\n", line.c_str());
  const std::string smooth_again = turn_copy("smooth_again", {{"const float3 w0 = f * f - 0.5f * (f * f * f + f);", "const float3 w0 = 0.f;"},
                                                              {"const float3 w1 = 1.5f * f * f * f - 2.5f * f * f + 1.f;", "const float3 w1 = 1.f - f;"},
                                                              {"const float3 w3 = 0.5f * (f * f * f - f * f);", "const float3 w3 = 0.f;"}});
  const Ends smooth_ends = turned_fast(&store, smooth_again);
  const Judged smooth_shade = JudgeShares(smooth_ends.shares, shaded_fast);
  Report(!smooth_shade.Right(), "fault, the smooth read put back, the shadow in the frame a fast turn ends: " + smooth_shade.Words() + "; " + smooth_ends.shaded.Mean().Words());
  const std::string edge = turn_copy("edge_history", {}, {{"if (all(last > 0.f) && all(last < 1.f)) {", "last = clamp(last, 1e-6f, 1.f - 1e-6f);\n    {"}});
  const Judged edge_judged = Judge(turned_fast(&store, edge).light, along_fast);
  Report(!edge_judged.Right(), "fault, a new cell takes the history at the picture's edge: " + edge_judged.Words());
  std::printf("INFO 6 the fast turn's own softness, the store against a camera that always stood: %s\n", Judge(fast.light, expected).Words().c_str());
  const auto ended = [&](const std::string& name, const Ends& ends, double shaded_bar) {
    Report(ends.placed.Mean().wrong <= TURNED && std::abs(ends.placed.Mean().all - 1.) <= 0.03, std::format("10 {} in the frame a fast turn ends: ", name) + ends.placed.Mean().Words());
    const std::string beside = std::format("10b beside the wall, {} in the frame a fast turn ends: ", name) + ends.shaded.Mean().Words();
    if (shaded_bar > 0.) {
      Report(ends.shaded.Mean().wrong <= shaded_bar, beside);
    } else {
      std::printf("INFO %s\n", beside.c_str());
    }
  };
  const Ends kept = turned_fast(&store, "", 8);
  std::printf("INFO 6 the pass as shipped, its bound against the uncut walk: %s\n", Judge(kept.light, along_fast).Words().c_str());
  std::printf("INFO 10b the same for the shadow: %s\n", JudgeShares(kept.shares, shaded_fast).Words().c_str());
  ended("High", kept, SHADED_TURNED);
  for (const uint32_t later : {10u, 30u, 90u}) {
    const Ends after = turned_fast(&store, "", 4, later);
    std::printf("INFO 10b %u frames after it: %s; part 2's puffs: %s\n", later, after.shaded.Mean().Words().c_str(), after.placed.Mean().Words().c_str());
  }

  // Part 11: where no torch is hidden, no light is lost to the cells that reach under the ground.
  const auto over_ground = [&](Store* of, const std::string& name) {
    of->Run({});
    const std::vector<Four> stands = of->Smoke(ground.puffs);
    double least = LeastShare(stands);
    const double off = most_off(stands, [&](size_t puff) { return Luminance(ground.Light(ground.puffs[puff])) * GLOW * SMOKE_TORCH_LEVEL; });
    Report(least >= 0.999, std::format("11 over the ground, {}, a standing camera: the least share {:.4f}, at most {:.2f} % off the light at the place", name, least, off * 100.));
    least = 1.;
    for (uint32_t run = 0; run < 4; ++run) {
      of->Run({.moving = FAST_FRAMES, .turn = FAST_TURN, .frames = FAST_FRAMES + 1, .first_frame = FIRST_FRAME * (run + 1)});
      least = std::min(least, LeastShare(of->Smoke(ground.puffs)));
    }
    Report(least >= 0.999, std::format("11 over the ground, {}, in the frame a fast turn ends: the least share {:.4f}", name, least));
  };
  {
    Store open(&gpu, ground, paths);
    over_ground(&open, "High");
    const std::string in_air = "in_air = !UnderGround(query.CommittedInstanceID() + query.CommittedGeometryIndex(), query.CommittedTriangleFrontFace());";
    const auto planted = [&](const std::string& name, const std::string& to, const std::string& words) {
      open.Run({.pass_file = pass_copy(name, {{in_air, to}})});
      const double least = LeastShare(open.Smoke(ground.puffs));
      Report(least < 0.999, std::format("fault, {}: the least share {:.4f}", words, least));
    };
    planted("ground_shadows", "in_air = true;", "a ray from under the ground counted as shadow");
    open.Run({.pass_file = pass_copy("three_colours", {{"light = float3(total * held, 0.5f * (colour.r - colour.b), 0.5f * colour.g - 0.25f * (colour.r + colour.b));", "light = colour;"}})});
    const double coloured = LeastShare(open.Smoke(ground.puffs, {.reader_fault = paths.Faulty("rt_smoke_light.hlsli", "three_colours_reader",
                                                                                              {{"const float arrives = SmokeStored(at).x;", "const float arrives = dot(SmokeStored(at).rgb, float3(0.2126f, 0.7152f, 0.0722f));"}})}));
    Report(coloured < 0.999, std::format("fault, the light kept as red, green and blue: the least share {:.4f}", coloured));
    planted("other_side", "in_air = !UnderGround(query.CommittedInstanceID() + query.CommittedGeometryIndex(), !query.CommittedTriangleFrontFace());", "the ground's side turned round");
  }
  {
    // A torch 2 m under the ground, 75 m ahead, and the smoke over it.
    Town cellar = ground;
    const Camera camera = ground.CameraAt(0.);
    const double ahead = 75. / std::hypot(camera.forward[0], camera.forward[2]);
    const Vector above = {camera.eye[0] + (camera.forward[0] * ahead), 0., camera.eye[2] + (camera.forward[2] * ahead)};
    cellar.torches = {{{above[0], -2., above[2]}, 10.8, {574., 400., 150.}}};
    cellar.puffs.clear();
    for (const double height : {2., 3., 4.}) cellar.puffs.push_back({above[0], height, above[2]});
    Store under(&gpu, cellar, paths);
    const auto most_share = [&] {
      double most = 0.;
      for (const Four& row : under.Smoke(cellar.puffs)) most = std::max<double>(most, row[3]);
      return most;
    };
    under.Run({});
    const double stands = most_share();
    Report(stands <= 0.01, std::format("11 a torch under the ground, a standing camera: at most {:.4f} of it above", stands));
    under.Run({.moving = FAST_FRAMES, .turn = FAST_TURN, .frames = FAST_FRAMES + 1});
    std::printf("INFO 11 the same in the frame a fast turn ends: at most %.4f\n", most_share());
  }

  // Part 13.
  const auto step_of = [&](uint32_t quality, const std::string& name, double shaded_bar) {
    {
      Store of(&gpu, town, paths, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM, quality);
      standing(&of, name, shaded_bar, false);
      ended(name, turned_fast(&of, "", 4), 0.);
    }
    Store open(&gpu, ground, paths, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM, quality);
    over_ground(&open, name);
  };
  step_of(bridge::RT_VOLUME_MEDIUM, "Medium", 0.50);
  step_of(bridge::RT_VOLUME_ULTRA, "Ultra", 0.15);

  // Part 14: the memory alone.
  {
    Town night = town;
    night.torches.clear();
    Store air(&gpu, night, paths, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R16_UNORM);
    const Camera camera = town.CameraAt(0.);
    constexpr double DEPTH = 100.;  // LIT's middle
    constexpr double BOX_CELLS = static_cast<double>(LIT.size[0]) * LIT.size[1] * LIT.size[2];
    const double fading = std::pow(1. - (1. / (HISTORY_FRAMES + HISTORY_OFFSET)), DRIFT_FRAMES);
    struct Drift {
      std::vector<Four> cells;
      double light = 0.;  // the store's first number, of the box's
      double whole = 0.;  // the light without shadows
      double most = 0.;   // the brightest cell
      std::string Words() const { return std::format("light {:.4f}, without shadows {:.4f} of the box's, the brightest cell {:.4f}", light, whole, most); }
    };
    // The camera walks so many cells a frame at DEPTH: to the right, down the picture, ahead.
    const auto drift = [&](const Vector& cells_a_frame, const std::string& pass_file) {
      const double right = cells_a_frame[0] * 2. * DEPTH / (Camera::ScaleX() * cells[0]);
      const double down = cells_a_frame[1] * 2. * DEPTH / (Camera::ScaleY() * cells[1]);
      const double ahead = cells_a_frame[2] * 2. * std::sqrt(bridge::RT_VOLUME_RANGE * DEPTH) / cells[2];
      for (size_t axis = 0; axis < 3; ++axis) night.back[axis] = (camera.up[axis] * down) - (camera.right[axis] * right) - (camera.forward[axis] * ahead);
      air.Run({.pass_file = pass_file, .moving = DRIFT_FRAMES - 1, .turn = 0., .frames = DRIFT_FRAMES, .lit = true});
      Drift got = {.cells = air.Region()};
      for (Four& cell : got.cells) {
        for (float& value : cell) value = static_cast<float>(value / fading);
        got.light += cell[0] / BOX_CELLS;
        got.whole += cell[3] / BOX_CELLS;
        got.most = std::max<double>({got.most, cell[0], cell[3]});
      }
      return got;
    };
    // The cells against the processor's: the most one is off, and all together over the box's light.
    const auto apart = [&](const Drift& got, const std::vector<double>& wanted) {
      std::array<double, 2> off = {};
      for (size_t index = 0; index < wanted.size(); ++index) {
        const double one = std::max(std::abs(got.cells[index][0] - wanted[index]), std::abs(got.cells[index][3] - wanted[index]));
        off[0] = std::max(off[0], one);
        off[1] += one / BOX_CELLS;
      }
      return off;
    };
    const auto total_of = [&](const std::vector<double>& values) {
      double total = 0.;
      for (const double value : values) total += value / BOX_CELLS;
      return total;
    };
    const std::vector<double> begins = Drifted(night, cells, 0, true);
    const Drift stays = drift({}, "");
    Report(apart(stays, begins)[0] <= 1e-4, std::format("14 a camera that stands: each cell its own, at most {:.6f} off; ", apart(stays, begins)[0]) + stays.Words());
    const Drift jittered = drift({}, pass_copy("jittered", {{"if (all(last > 0.f) && all(last < 1.f)) {",
                                                             "last.xy += ((float2)(Pcg4d(uint4(cell_seed, frame, 53u << 12)).xy >> 8u) * exp2(-24.f) - 0.5f) * 0.05f / cells.xy;\n"
                                                             "    if (all(last > 0.f) && all(last < 1.f)) {"}}));
    Report(!(apart(jittered, begins)[0] <= 1e-4), std::format("fault, the history moved by up to 0.025 cells: {:.6f} off; ", apart(jittered, begins)[0]) + jittered.Words());

    constexpr Vector SIDEWAYS = {0.25, 0., 0.};
    constexpr Vector ALL_WAYS = {0.25, 0.25, 0.25};
    const auto keeps = [](const Drift& got) { return std::abs(got.light - 1.) <= 0.02 && std::abs(got.whole - 1.) <= 0.02; };
    const Drift sideways = drift(SIDEWAYS, "");
    Report(keeps(sideways) && sideways.most <= 1.001, std::format("14 the total light after {} frames sideways: ", DRIFT_FRAMES) + sideways.Words());
    const std::string cut_at_0 = memory_copy("cut_at_0", {{cut_whole, "samples = max(samples, 0.f);"}, {cut_light, "return max(light, 0.f);"}});
    const Drift grows = drift(SIDEWAYS, cut_at_0);
    Report(!keeps(grows), "fault, the bound left out, cut at 0 alone: " + grows.Words());
    const Drift oblique = drift(ALL_WAYS, "");  // leaves night's way for the processor's
    const std::vector<double> walked = Drifted(night, cells, DRIFT_FRAMES, true);
    const double total = total_of(walked);
    const auto follows = [&](const Drift& got) { return std::abs(got.light - total) <= 0.01 && std::abs(got.whole - total) <= 0.01 && apart(got, walked)[1] <= 0.05; };
    Report(follows(oblique) && oblique.most <= 1.001,
           std::format("14 the total light after {} frames in all three directions: the processor's {:.4f}, cell by cell {:.2f} % apart; ", DRIFT_FRAMES, total, apart(oblique, walked)[1] * 100.) + oblique.Words());
    std::printf("INFO 14 the same cut at 0 alone, the processor's: %.4f\n", total_of(Drifted(night, cells, DRIFT_FRAMES, false)));
    const Drift other_slices = drift(ALL_WAYS, memory_copy("other_slices", {turned_slices}));
    Report(!follows(other_slices), std::format("fault, the slices' shares turned round: {:.2f} % apart; ", apart(other_slices, walked)[1] * 100.) + other_slices.Words());
  }

  constexpr uint32_t RESET_STEP = 40;
  const Got reset = store.Run({.frames = 160, .reset_step = RESET_STEP});
  const Got began = store.Run({.frames = 160 - RESET_STEP, .first_frame = FIRST_FRAME + RESET_STEP});
  Report(reset.bytes == began.bytes, std::format("7 a reset in frame {}: {:08X}{:08X}, a store that began there {:08X}{:08X}", RESET_STEP, reset.bytes[0], reset.bytes[1], began.bytes[0], began.bytes[1]));
  Report(first.bytes != began.bytes, "fault, the reset left out: other bytes");

  constexpr uint32_t EVERY_RAY = 0xDD000000u;
  const auto walled = [&](uint32_t mask, uint32_t word) { return store.Run({.frames = 160, .wall_mask = mask, .settings_last = word}).bytes; };
  const std::array<uint32_t, 3> open = walled(0x10, 0u);
  Report(open != first.bytes && walled(0x08, 0u) == open && walled(0x20, 0u) == open, "22 grass at the lower step stops no torch");
  Report(walled(0x01, EVERY_RAY) == first.bytes && walled(0x08, EVERY_RAY) == first.bytes && walled(0x10, EVERY_RAY) == first.bytes, "22 grass at Every Ray stops them as the wall does");
  Report(walled(0x20, EVERY_RAY) == open, "22 a still copy of swaying grass stops none at Every Ray");
  Report(walled(0x10, 0xC5000000u) != first.bytes, "fault, the lower step called Every Ray: other bytes");
  Report(walled(0x20, 0xFD000000u) != open, "fault, the still copies among the rays' instances: other bytes");

  const std::vector<Vector> limited = Expected(town, cells, town.puffs, {.limit = BRIGHTEST / LIMIT_SCALE}).light;
  const Judged whole_judged = Judge(whole.Run({.batches = 8, .diffuse_scale = LIMIT_SCALE}).real, limited);
  Report(whole_judged.Right(), "8 above the brightness limit, a store of 32-bit floats: " + whole_judged.Words());
  for (const std::string& line : whole_judged.lines) std::printf("INFO 8 outside: %s\n", line.c_str());
  const Got bright = store.Run({.batches = 8, .diffuse_scale = LIMIT_SCALE});
  const Judged bright_judged = Judge(bright.real, limited);
  std::printf("INFO 8 the same, the store of half floats (report only; a model of it on the processor, 64 slices: at most 3.30 %% off): %s\n", bright_judged.Words().c_str());
  for (const std::string& line : bright_judged.lines) std::printf("INFO 8 outside: %s\n", line.c_str());
  const Judged unlimited = Judge(bright.real, expected);
  Report(!unlimited.Right(), "8 the limit is reached: against the light without it " + unlimited.Words());
  const std::string each_colour = paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", "each_colour", {{"const float3 colour = picked_light * (total * held / picked_weight);", "const float3 colour = min(picked_light * (total / picked_weight), SMOKE_BRIGHTEST / wall_scale);"},
                                                                                                        {"float3(total * held,", "float3(dot(colour, float3(0.2126f, 0.7152f, 0.0722f)),"}});
  const Judged hue = Judge(whole.Run({.pass_file = each_colour, .batches = 2, .diffuse_scale = LIMIT_SCALE}).real, limited);
  Report(hue.Faulty(), "fault, the limit on each colour by itself: " + hue.Words());

  // Part 19. A torch picked before an infinite one makes the sums there not a number; where all are infinite none is picked.
  // How many puffs' light, and how many shaded puffs' share, are not within 1 % of part 2's first batch: the same frames without infinite torches.
  constexpr uint32_t BROKEN_STEP = 40;
  const auto broken = [&](const std::string& pass_file) {
    const Got got = whole.Run({.pass_file = pass_file, .batches = 1, .shares = true, .broken_step = BROKEN_STEP});
    std::array<size_t, 2> off = {};
    for (size_t puff = 0; puff < PUFFS; ++puff) {
      bool same = true;
      for (size_t axis = 0; axis < 3; ++axis) same = same && std::abs((got.real[0][puff][axis] / still.real[0][puff][axis]) - 1.) <= 0.01;
      if (!same) ++off[0];
      if (!(std::abs((got.shares[0][puff][0] / got.shares[0][puff][1]) - (still.shares[0][puff][0] / still.shares[0][puff][1])) <= 0.01)) ++off[1];
    }
    return off;
  };
  const std::array<size_t, 2> healed = broken("");
  Report(healed[0] == 0 && healed[1] == 0, std::format("19 infinite torches in frame {} alone: {} puffs' light and {} shaded puffs' share are not the store's without them", BROKEN_STEP, healed[0], healed[1]));
  // A cell with such a torch in reach has no sample then, every other one its own: a puff can lose light in that frame, never win any.
  const auto in_that_frame = [&](const std::string& pass_file, uint32_t broken_step) { return whole.Run({.pass_file = pass_file, .frames = BROKEN_STEP + 1, .broken_step = broken_step}).real[0]; };
  const std::vector<Vector> calm = in_that_frame("", UINT32_MAX);
  const auto brighter = [&](const std::vector<Vector>& got) {
    size_t puffs = 0;
    for (size_t puff = 0; puff < PUFFS; ++puff) {
      bool held = true;
      for (size_t axis = 0; axis < 3; ++axis) held = held && got[puff][axis] <= (calm[puff][axis] * 1.001) + 1e-3;
      if (!held) ++puffs;
    }
    return puffs;
  };
  const size_t flashed = brighter(in_that_frame("", BROKEN_STEP));
  Report(flashed == 0, std::format("19 in that frame itself: {} puffs are brighter than without them", flashed));
  const size_t limited_flash = brighter(in_that_frame(
      pass_copy("held_at_limit", {{"    light = 0.f;\n    whole = 0.f;\n", "    whole = SMOKE_BRIGHTEST / max(sun[uint2(SUN_LIGHT_TEXEL, 0)].w, 1e-30f);\n    light = float3(whole, 0.f, 0.f);\n"}}), BROKEN_STEP));
  Report(limited_flash > 0, std::format("fault, such a cell's light held at the brightness limit: {} puffs are brighter in that frame", limited_flash));
  const std::array<size_t, 2> taken = broken(pass_copy("unguarded", {{"if (!all(isfinite(float4(light, whole)))) {", "if (false) {"}}));
  Report(taken[0] > 0 && taken[1] > 0, std::format("fault, the store takes them as they are: {} puffs' light, {} puffs' share", taken[0], taken[1]));
  const std::array<size_t, 2> light_alone = broken(pass_copy("light_guarded", {{"    light = 0.f;\n    whole = 0.f;\n", "    light = 0.f;\n"}}));
  Report(light_alone[1] > 0, std::format("fault, the light alone guarded: {} puffs' light, {} puffs' share", light_alone[0], light_alone[1]));
  std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
