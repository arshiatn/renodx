/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch light for smoke, the store of light in space: the helper's own pass (dlaa_helper/rt_smoke_light.hlsl) on the graphics card, read
// by the smoke's own reader (rt_smoke_light.hlsli), against a sum of the processor's own.
// 1. the torches' grid (rt_light_list.hpp): each cell holds the torches whose circle meets it, in the list's order, and no place has a
//    torch in reach that its cell lacks;
// 2. 300 torches of a town, a wall that hides half of them, 64 puffs of smoke 20 m and farther from a still camera: each puff's mean
//    is the processor's within 3 standard errors + 1 %, all 64 together within 1 %. Judged like 3 on a store without its roundings
//    (32-bit floats, the age in 16 bits), which the processor's sum does not know; the shipped formats (half floats, 8 bits) are
//    reported;
// 3. a camera that turned and moved for 639 frames, in the frame it comes to stand: the same bars, against NVIDIA's average along that
//    way (a read between the cells in every frame spreads the light); the processor's own number says how far that is from part 2's;
// 4. without a store the smoke has the listed lights' light; 5. two runs leave the same bytes;
// 6. a fast turn, 90 degrees in 30 frames, in the frame it ends: the bars of 3, with cells of every age from 0 to 30 frames;
// 7. RT_DI_RESET in one frame: the store is to the byte one that began there;
// 8. torches above NVIDIA's brightness limit: each point's light held at it with its hue kept, the bars of 2, in a store of 32-bit
//    floats. At the limit most of a cell's frames bring the same light and a few far less; an average in half floats [NV: RTX Remix's
//    store too] takes the few in and rounds the many small steps back away (a step is 1 / 133 of what is missing): the half store's
//    distance is reported, not judged.
// The bars know no count of slices: the processor's sum goes over the store's own cells (RT_VOLUME_SLICES).
// Planted faults: the age stored / 255 in the shipped formats: a read between the cells rounds it in every frame of the turn, so it runs
// slow against an age in 16 bits; twice as coarse a step, 2.2 times as slow around one puff in a processor's model of the pass. Bar: 1.25 times. Judged by
// the ages, for how far the light shows them hangs on the torches; the same in the store alone, a grid of the first 32 torches, a reader whose slices are even, a reader that counts 64 slices, the ray's torch without its share, last frame's camera
// left out while it turns, a cell new to the picture that takes the history at the picture's edge, the reset left out, the limit on
// each colour by itself.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/rt_light_list.hpp"
#include "../tw_rt_neeat/gpu.hpp"

namespace {

namespace bridge = twattila::dlaa_bridge;
using twattila::dlaa_helper::GridTorch;
using twattila::dlaa_helper::TORCH_GRID_CELL;
using twattila::dlaa_helper::TORCH_GRID_CELLS;

using Vector = std::array<double, 3>;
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
constexpr double HISTORY_MOVE = 0.05;
constexpr double BRIGHTEST = 1000.;  // the light x the sun's diffuse scale
constexpr uint32_t TURN_FRAMES = 639;
constexpr double TURN = 0.0025;  // radians a frame, about a cell
constexpr uint32_t FAST_FRAMES = 30;
constexpr double FAST_TURN = 0.05235987755982988;  // 3 degrees
constexpr uint32_t FAST_RUNS = 32;
constexpr float LIMIT_SCALE = 40.f;  // the limit at 25, below most puffs' light
constexpr uint32_t PLACES = 1u << 20u;  // a puff, the processor's
constexpr uint32_t WARM_FRAMES = 640;
constexpr uint32_t BATCH_FRAMES = 384;
constexpr uint32_t FIRST_FRAME = 1000;
constexpr size_t LISTED_ROOM = 32768;  // rt_scene.hlsli
constexpr uint32_t STARTS = (TORCH_GRID_CELLS * TORCH_GRID_CELLS) + 1;
constexpr uint32_t ENTRY_ROOM = 1u << 19u;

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

struct Town {
  std::vector<Torch> torches;
  double wall = 0.;  // the plane x = wall
  Vector eye = {};   // where the camera comes to stand
  // The camera `before` frames before it stands: it turns, walks beside the wall and sinks.
  Camera CameraAt(double before, double turn = TURN) const { return {{eye[0], eye[1] + (before * 0.004), eye[2] - (before * 0.03)}, 0.12 - (before * turn), -0.02}; }
  std::vector<Vector> puffs;

  // One torch's light at a place, with `shadowed` dark where the wall stands between.
  double Arriving(const Torch& torch, const Vector& at, bool shadowed) const {
    if (shadowed && (torch.place[0] < wall) != (at[0] < wall)) return 0.;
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
  const std::array<uint32_t, 2> cells = bridge::VolumeCells(bridge::RT_VOLUME_HIGH, WIDTH, HEIGHT);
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
  return town;
}

// What the reader's mean over frames and pixels must be: the light of every torch, over the cells its smooth read and its move of 5
// cells reach, and those the store's own average mixes in. The average is followed back in time: from a cell either the frame's own point
// (with the weight that frame has) or, by the shares of the smooth read, a cell of the frame before, which is where the cell's middle was
// then, moved by up to 0.025 cells. `moving`: frames the camera turned before it stood (Town::CameraAt), by `turn` each; the store began
// with the turn. `limit`: a point whose torches together, shadowed or not, are brighter has its light scaled down to it.
std::vector<Vector> Expected(const Town& town, uint32_t moving, double turn = TURN, double limit = 1e30) {
  const std::array<uint32_t, 2> across = bridge::VolumeCells(bridge::RT_VOLUME_HIGH, WIDTH, HEIGHT);
  const Vector cells = {static_cast<double>(across[0]), static_cast<double>(across[1]), static_cast<double>(bridge::RT_VOLUME_SLICES)};
  std::vector<Camera> cameras;  // 0: the last frame's
  for (uint32_t before = 0; before <= moving; ++before) cameras.push_back(town.CameraAt(before, turn));
  const uint32_t frames = (moving != 0) ? moving + 1 : UINT32_MAX;
  // A place in cells as the camera of `before` has it (the middle of the first cell is 0.5).
  const auto seen_by = [&](uint32_t before, const Vector& place) {
    const Vector seen = cameras[std::min(before, moving)].Seen(place);
    return Vector{seen[0] * cells[0], seen[1] * cells[1], std::sqrt(std::clamp((seen[2] - NEAR_PLANE) / bridge::RT_VOLUME_RANGE, 0., 1.)) * cells[2]};
  };
  const auto place_of = [&](uint32_t before, const Vector& at) {
    const double share = at[2] / cells[2];
    return cameras[std::min(before, moving)].Place(at[0] / cells[0], at[1] / cells[1], NEAR_PLANE + (share * share * bridge::RT_VOLUME_RANGE));
  };
  const auto inside = [&](const Vector& at) { return at[0] > 0. && at[1] > 0. && at[2] > 0. && at[0] < cells[0] && at[1] < cells[1] && at[2] < cells[2]; };
  std::vector<Vector> expected(town.puffs.size());
  std::vector<double> errors(town.puffs.size());
  std::vector<uint32_t> ages(town.puffs.size());
  const auto one = [&](size_t puff) {
    const Vector& stands = town.puffs[puff];
    const double distance = cameras[0].Seen(stands)[2];
    // Only the torches that reach the cells about the puff. A slice is 2 sqrt(range x distance) / slices thick: within 7 of them, which 6 square
    // roots of the distance were at 64 slices.
    const double about = (384. / cells[2]) * std::sqrt(distance);
    Town close = town;
    std::erase_if(close.torches, [&](const Torch& torch) {
      return std::hypot(torch.place[0] - stands[0], torch.place[1] - stands[1], torch.place[2] - stands[2]) > torch.reach + about + (0.15 * distance);
    });
    // How many frames before the last one its place came into the picture, and so each frame's weight.
    uint32_t born = 0;
    while (born + 1 < frames && born < 4 * TURN_FRAMES && inside(seen_by(born + 1, stands))) ++born;
    ages[puff] = born;
    std::vector<double> weights;
    for (uint32_t before = 0; before <= born; ++before) {
      const uint32_t age = std::min(born - before, HISTORY_FRAMES);
      weights.push_back((age > 1) ? 1. / (age + HISTORY_OFFSET) : 1.);
    }
    std::mt19937_64 random(puff + 3);
    const auto even = [&] { return static_cast<double>(random() >> 11u) * 0x1p-53; };
    // One of the cells a smooth read at `at` mixes, by its share.
    const auto pick = [&](const Vector& at) {
      Vector cell = {};
      for (size_t axis = 0; axis < 3; ++axis) cell[axis] = std::clamp(std::floor(at[axis] - 0.5 + even()), 0., cells[axis] - 1.);
      return cell;
    };
    Vector sum = {};
    double squares = 0.;
    for (uint32_t sample = 0; sample < PLACES; ++sample) {
      Vector at = seen_by(0, stands);
      for (size_t axis = 0; axis < 2; ++axis) at[axis] = std::clamp(at[axis] + ((even() - 0.5) * 5.), 0., cells[axis]);
      Vector cell = pick(at);
      uint32_t before = 0;
      while (before < born && even() >= weights[before]) {
        Vector last = seen_by(before + 1, place_of(before, {cell[0] + 0.5, cell[1] + 0.5, cell[2] + 0.5}));
        for (size_t axis = 0; axis < 2; ++axis) last[axis] += (even() - 0.5) * HISTORY_MOVE;
        if (!inside(last)) break;
        cell = pick(last);
        ++before;
      }
      const Vector point = place_of(before, {cell[0] + even(), cell[1] + even(), cell[2] + even()});
      Vector light = close.Light(point);
      if (const double bright = Luminance(close.Light(point, 0, SIZE_MAX, false)); bright > limit) {
        for (double& colour : light) colour *= limit / bright;
      }
      for (size_t axis = 0; axis < 3; ++axis) sum[axis] += light[axis] * GLOW * SMOKE_TORCH_LEVEL / PLACES;
      squares += Luminance(light) * Luminance(light) / PLACES;
    }
    expected[puff] = sum;
    const double mean = Luminance(sum) / (GLOW * SMOKE_TORCH_LEVEL);
    errors[puff] = std::sqrt(((squares / (mean * mean)) - 1.) / PLACES);
  };
  std::vector<std::jthread> threads;
  for (size_t first = 0; first < 16; ++first) {
    threads.emplace_back([&, first] {
      for (size_t puff = first; puff < town.puffs.size(); puff += 16) one(puff);
    });
  }
  threads.clear();
  std::printf("INFO the processor's own numbers, %s: standard error up to %.2f %%", (moving != 0) ? "a turn" : "a standing camera", *std::ranges::max_element(errors) * 100.);
  if (moving != 0) std::printf(", places in the picture for %u to %u frames", *std::ranges::min_element(ages), *std::ranges::max_element(ages));
  std::printf("\n");
  return expected;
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
  uint32_t first_frame = FIRST_FRAME;  // other random numbers
  std::string reader_fault;          // a changed reader, read beside the real one
  uint32_t reader_slices = bridge::RT_VOLUME_SLICES;  // the count that one gets
  bool ages = false;                                  // read the ages too
  uint32_t reset_step = UINT32_MAX;  // the frame with RT_DI_RESET, as rt_d3d12.hpp takes it: the other set is not last frame's
  float diffuse_scale = DIFFUSE_SCALE;  // the sun texture's
  uint32_t broken_step = UINT32_MAX;    // the frame in which every second torch is infinite
};

struct Got {
  std::vector<std::vector<Vector>> real;   // each batch's mean a puff
  std::vector<std::vector<Vector>> faulty;
  std::array<uint32_t, 2> bytes = {};
  double age = 0.;  // the last frame's mean over the cells, as stored
};

class Store {
 public:
  // `format`: the light's; with 32-bit floats the pass stores its average as it is. `age_format`: its age's.
  Store(gpu::Device* device, const Town& town, const Paths& paths, DXGI_FORMAT format, DXGI_FORMAT age_format)
      : gpu_(device), town_(town), paths_(paths), format_(format), age_format_(age_format) {
    cells_ = bridge::VolumeCells(bridge::RT_VOLUME_HIGH, WIDTH, HEIGHT);
    for (int set = 0; set < 2; ++set) {
      light_[set] = gpu_->Texture(cells_[0], cells_[1], format_, bridge::RT_VOLUME_SLICES);
      age_[set] = gpu_->Texture(cells_[0], cells_[1], age_format_, bridge::RT_VOLUME_SLICES);
    }
    sun_ = gpu_->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    list_ = gpu_->Buffer(LISTED_ROOM * 2 * sizeof(bridge::RtLight));
    starts_ = gpu_->Buffer(uint64_t{STARTS} * 4);
    entries_ = gpu_->Buffer(uint64_t{ENTRY_ROOM} * 4);
    std::vector<std::array<float, 4>> puffs;
    for (const Vector& puff : town_.puffs) puffs.push_back({static_cast<float>(puff[0]), static_cast<float>(puff[1]), static_cast<float>(puff[2]), 0.f});
    puffs_ = gpu_->Upload(puffs.data(), puffs.size() * 16);
    MakeWall();
    gpu_->Finish();
  }

  Got Run(const Asked& asked) {
    std::vector<std::string> flags = {"-D", "PATH_REGIR", "-I", paths_.rtxdi};
    if (format_ != DXGI_FORMAT_R16G16B16A16_FLOAT) flags.insert(flags.end(), {"-D", "CONTROL_F16_STORE_RAW"});
    gpu::Pass pass = gpu_->Compile(asked.pass_file.empty() ? paths_.Source("dlaa_helper\\rt_smoke_light.hlsl") : asked.pass_file, "main", flags);
    gpu_->Bind(&pass, {{"smoke_light[0]", {light_[0].Get(), format_}},
                       {"smoke_light[1]", {light_[1].Get(), format_}},
                       {"smoke_age[0]", {age_[0].Get(), age_format_}},
                       {"smoke_age[1]", {age_[1].Get(), age_format_}},
                       {"smoke_light_read[0]", {light_[0].Get(), format_}},
                       {"smoke_light_read[1]", {light_[1].Get(), format_}},
                       {"smoke_age_read[0]", {age_[0].Get(), age_format_}},
                       {"smoke_age_read[1]", {age_[1].Get(), age_format_}},
                       {"torch_grid_starts", {starts_.Get(), DXGI_FORMAT_R32_UINT, STARTS}},
                       {"torch_grid_torches", {entries_.Get(), DXGI_FORMAT_R32_UINT, ENTRY_ROOM}},
                       {"lights_all", {list_.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(LISTED_ROOM * 2), sizeof(bridge::RtLight)}},
                       {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}}},
               scene_);
    Reader real = MakeReader("Puffs", {});
    Reader bytes = MakeReader("Bytes", {});
    Reader ages = asked.ages ? MakeReader("Ages", {}) : Reader{};
    const bool second_reader = !asked.reader_fault.empty() || asked.reader_slices != bridge::RT_VOLUME_SLICES;
    std::vector<std::string> reader_flags;
    if (!asked.reader_fault.empty()) reader_flags = {"-D", "READER_FILE=\"" + asked.reader_fault + "\""};
    Reader faulty = second_reader ? MakeReader("Puffs", reader_flags) : Reader{};
    faulty.slices = asked.reader_slices;

    std::vector<std::array<float, 4>> sun(16);
    sun[2] = {1.f, 1.f, 1.f, asked.diffuse_scale};
    gpu_->WriteTexture(sun_.Get(), sun.data(), 16);
    gpu_->Execute();

    Got got;
    Camera last = {};
    const uint32_t all = asked.frames + (asked.batches * BATCH_FRAMES);
    for (uint32_t step = 0; step < all; ++step) {
      const uint32_t frame = asked.first_frame + step;
      const uint32_t set = frame & 1u;
      const double before = asked.moving - std::min<double>(step, asked.moving);
      const Camera camera = town_.CameraAt(before, asked.turn);
      if (step == 0 || before > 0. || step == asked.moving) SetTorches(&pass, camera, asked.grid_torches);
      if (step == asked.broken_step || step == asked.broken_step + 1) SetTorches(&pass, camera, asked.grid_torches, step == asked.broken_step);
      const Rows rows = camera.Registers(camera.eye);
      const Rows world = camera.Registers({});
      const Rows last_rows = (asked.last_camera ? last : camera).Registers(camera.eye);
      std::array<float, 12> last_three = {};
      std::copy_n(last_rows.begin(), 8, last_three.begin());
      std::copy_n(last_rows.begin() + 12, 4, last_three.begin() + 8);
      const float near_plane = bridge::VolumeNear(world.data());
      near_ = std::max(near_, std::abs(near_plane - NEAR_PLANE));
      gpu::Device::Set(&pass, "Settings", "frame", frame);
      gpu::Device::Set(&pass, "Paths", "view_projection", rows);
      gpu::Device::Set(&pass, "SmokeLightPass", "smoke_cells", std::array<uint32_t, 3>{cells_[0], cells_[1], bridge::RT_VOLUME_SLICES});
      gpu::Device::Set(&pass, "SmokeLightPass", "smoke_pass", set | ((step != 0 && step != asked.reset_step) ? 2u : 0u));
      gpu::Device::Set(&pass, "SmokeLightPass", "smoke_near", near_plane);
      gpu::Device::Set(&pass, "SmokeLightPass", "smoke_range", static_cast<float>(bridge::RT_VOLUME_RANGE));
      gpu::Device::Set(&pass, "SmokeLightLast", "smoke_last_rows", last_three);
      gpu::Device::Set(&pass, "SmokeLightLast", "smoke_last_near", near_plane);
      gpu_->Dispatch(&pass, (cells_[0] + 15) / 16, (cells_[1] + 7) / 8, bridge::RT_VOLUME_SLICES);
      gpu_->Execute();
      last = camera;
      if (step >= asked.frames) {
        Read(&real, set, frame, world, near_plane);
        if (second_reader) Read(&faulty, set, frame, world, near_plane);
        gpu_->Execute();
        if ((step + 1 - asked.frames) % BATCH_FRAMES == 0) {
          got.real.push_back(Means(&real));
          if (second_reader) got.faulty.push_back(Means(&faulty));
        }
      }
      if (step + 1 == all) {
        if (asked.batches == 0) {
          // One picture of the store: many draws of the same frame.
          for (uint32_t draw = 0; draw < 64; ++draw) Read(&real, set, frame + draw, world, near_plane);
          got.real.push_back(Means(&real));
        }
        SetView(&bytes.pass[set], frame, world, near_plane);
        gpu_->Dispatch(&bytes.pass[set], (cells_[0] + 7) / 8, (cells_[1] + 7) / 8, bridge::RT_VOLUME_SLICES);
        gpu_->Execute();
        const auto sums = gpu_->Read<uint32_t>(bytes.results.Get(), 2);
        got.bytes = {sums[0], sums[1]};
        if (asked.ages) {
          SetView(&ages.pass[set], frame, world, near_plane);
          gpu_->Dispatch(&ages.pass[set], (cells_[0] + 7) / 8, (cells_[1] + 7) / 8, bridge::RT_VOLUME_SLICES);
          gpu_->Execute();
          for (const uint32_t sum : gpu_->Read<uint32_t>(ages.results.Get(), bridge::RT_VOLUME_SLICES)) got.age += sum / (32640. * cells_[0] * cells_[1] * bridge::RT_VOLUME_SLICES);
        }
      }
    }
    return got;
  }

  // Part 4: no store, the listed lights: puff for puff the brightest torch not listed yet.
  void Listed() {
    std::vector<size_t> listed;
    const auto light_of = [&](size_t torch, const Vector& at) {  // no wall: the listed lights cast no shadow on smoke
      const Torch& of = town_.torches[torch];
      const double left = std::max(1. - (std::hypot(of.place[0] - at[0], of.place[1] - at[1], of.place[2] - at[2]) / of.reach), 0.);
      return of.linear ? left : left * left;
    };
    for (size_t puff = 0; listed.size() < 32; puff = (puff + 1) % PUFFS) {
      size_t brightest = SIZE_MAX;
      double most = -1.;
      for (size_t torch = 0; torch < town_.torches.size(); ++torch) {
        const double light = light_of(torch, town_.puffs[puff]) * Luminance(town_.torches[torch].colour);
        if (light <= most || std::ranges::find(listed, torch) != listed.end()) continue;
        most = light;
        brightest = torch;
      }
      listed.push_back(brightest);
    }
    Reader reader = MakeReader("Puffs", {}, false);
    std::array<std::array<float, 4>, 128> places = {};
    std::array<std::array<float, 4>, 128> colours = {};
    for (size_t index = 0; index < 32; ++index) {
      const Torch& torch = town_.torches[listed[index]];
      places[index] = {static_cast<float>(torch.place[0]), static_cast<float>(torch.place[1]), static_cast<float>(torch.place[2]), static_cast<float>(torch.reach)};
      colours[index] = {static_cast<float>(torch.colour[0]), static_cast<float>(torch.colour[1]), static_cast<float>(torch.colour[2]), torch.linear ? 1.f : 0.f};
    }
    gpu::Pass* pass = reader.pass.data();
    gpu::Device::Set(pass, "rt_local_lights", "rt_light_positions", places);
    gpu::Device::Set(pass, "rt_local_lights", "rt_light_colours", colours);
    gpu::Device::Set(pass, "rt_local_lights", "rt_light_count", std::array<uint32_t, 4>{32, std::bit_cast<uint32_t>(GLOW), 0, 0});
    gpu_->Dispatch(pass, PUFFS, 1, 1);
    gpu_->Execute();
    const std::vector<Vector> means = Means(&reader);
    double worst = 0.;
    size_t lit = 0;
    for (size_t puff = 0; puff < PUFFS; ++puff) {
      Vector light = {};
      for (const size_t torch : listed) {
        for (size_t axis = 0; axis < 3; ++axis) light[axis] += town_.torches[torch].colour[axis] * light_of(torch, town_.puffs[puff]) * GLOW * SMOKE_TORCH_LEVEL;
      }
      if (Luminance(light) > 0.) ++lit;
      worst = std::max(worst, std::abs(Luminance(means[puff]) - Luminance(light)) / std::max(Luminance(light), 1.));
    }
    Report(worst < 1e-3 && lit >= 32, std::format("4 without a store: the listed lights' light at 64 puffs ({} lit), at most {:.5f} % off", lit, worst * 100.));
  }

  double NearOff() const { return near_; }

 private:
  struct Reader {
    std::array<gpu::Pass, 2> pass;  // reads set 0, set 1
    gpu::ComPtr<ID3D12Resource> results;
    uint32_t slices = bridge::RT_VOLUME_SLICES;
  };

  Reader MakeReader(const std::string& entry, const std::vector<std::string>& flags, bool store = true) {
    Reader reader;
    reader.results = gpu_->Buffer(PUFFS * 16);
    for (int set = 0; set < 2; ++set) {
      reader.pass[set] = gpu_->Compile(paths_.repository + "\\test\\tw_smoke_light\\probe.hlsl", entry, flags);
      gpu::Views views = {{"puffs", {puffs_.Get(), DXGI_FORMAT_UNKNOWN, PUFFS, 16}},
                          {"results", {reader.results.Get(), DXGI_FORMAT_UNKNOWN, PUFFS, 16}},
                          {"bytes", {reader.results.Get(), DXGI_FORMAT_UNKNOWN, 2, 4}},
                          {"ages", {reader.results.Get(), DXGI_FORMAT_UNKNOWN, bridge::RT_VOLUME_SLICES, 4}},
                          {"stored_ages", {age_[set].Get(), age_format_}}};
      if (store) views["t_rt_volume_light"] = {light_[set].Get(), format_};
      gpu_->Bind(&reader.pass[set], views);
    }
    Clear(&reader);
    return reader;
  }

  void Clear(Reader* reader) {
    const std::array<std::array<float, 4>, PUFFS> zeros = {};
    gpu_->Write(reader->results.Get(), zeros.data(), sizeof(zeros));
    gpu_->Execute();
  }

  // b9's glow and b10 as the add-on fills them.
  void SetView(gpu::Pass* pass, uint32_t frame, const Rows& world, float near_plane, uint32_t slices = bridge::RT_VOLUME_SLICES) const {
    std::array<float, 12> three = {};
    std::copy_n(world.begin(), 8, three.begin());
    std::copy_n(world.begin() + 12, 4, three.begin() + 8);
    gpu::Device::Set(pass, "rt_local_lights", "rt_light_count", std::array<uint32_t, 4>{0, std::bit_cast<uint32_t>(GLOW), 0, 0});
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_state", std::array<uint32_t, 4>{2, 0, 0, frame});
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_grid", std::array<float, 4>{near_plane, static_cast<float>(bridge::RT_VOLUME_RANGE), static_cast<float>(slices), 1.f / static_cast<float>(slices)});
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_rows", three);
    gpu::Device::Set(pass, "rt_fog_view", "rt_fog_cells", std::array<uint32_t, 4>{cells_[0], cells_[1], slices, 0});
  }

  void Read(Reader* reader, uint32_t set, uint32_t frame, const Rows& world, float near_plane) {
    SetView(&reader->pass[set], frame, world, near_plane, reader->slices);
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

  // The frame's list from this eye and its grid, as rt_d3d12.hpp makes them.
  void SetTorches(gpu::Pass* pass, const Camera& camera, size_t grid_torches, bool broken = false) {
    const std::array<float, 3> eye = {static_cast<float>(camera.eye[0]), static_cast<float>(camera.eye[1]), static_cast<float>(camera.eye[2])};
    const std::array<double, 2> corner = {twattila::dlaa_helper::TorchGridCorner(eye[0]), twattila::dlaa_helper::TorchGridCorner(eye[2])};
    std::vector<bridge::RtLight> list;
    std::vector<GridTorch> grid;
    for (uint32_t index = 0; index < town_.torches.size(); ++index) {
      const Torch& torch = town_.torches[index];
      bridge::RtLight light = {.reach = static_cast<float>(torch.reach), .kind = torch.linear ? bridge::RT_LIGHT_LINEAR : bridge::RT_LIGHT_SMOOTH};
      for (size_t axis = 0; axis < 3; ++axis) {
        light.place[axis] = static_cast<float>(torch.place[axis] - camera.eye[axis]);
        light.colour[axis] = (broken && index % 2 == 1) ? std::numeric_limits<float>::infinity() : static_cast<float>(torch.colour[axis]);
      }
      list.push_back(light);
      if (index < grid_torches) grid.push_back({static_cast<float>(torch.place[0] - corner[0]), static_cast<float>(torch.place[2] - corner[1]), light.reach, index});
    }
    std::vector<uint32_t> starts;
    std::vector<uint32_t> entries;
    if (!twattila::dlaa_helper::MakeTorchGrid(grid, ENTRY_ROOM, &starts, &entries)) gpu::Fail("the grid has no room");
    gpu_->Write(list_.Get(), list.data(), list.size() * sizeof(list[0]));
    gpu_->Write(starts_.Get(), starts.data(), starts.size() * 4);
    gpu_->Write(entries_.Get(), entries.data(), entries.size() * 4);
    gpu_->Execute();
    gpu::Device::Set(pass, "SmokeLightPass", "torch_grid_eye", std::array<float, 2>{static_cast<float>(camera.eye[0] - corner[0]), static_cast<float>(camera.eye[2] - corner[1])});
  }

  // The wall from the eye: endless up and along, so it is the same from every place of a camera that keeps its x.
  void MakeWall() {
    const float x = static_cast<float>(town_.wall - town_.eye[0]);
    constexpr float FAR_AWAY = 5000.f;
    const std::array<std::array<float, 3>, 6> vertices = {{{x, -FAR_AWAY, -FAR_AWAY}, {x, FAR_AWAY, -FAR_AWAY}, {x, FAR_AWAY, FAR_AWAY}, {x, -FAR_AWAY, -FAR_AWAY}, {x, FAR_AWAY, FAR_AWAY}, {x, -FAR_AWAY, FAR_AWAY}}};
    const gpu::ComPtr<ID3D12Resource> vertex_buffer = gpu_->Upload(vertices.data(), sizeof(vertices));
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                                                     .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
                                                     .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = 6, .VertexBuffer = {.StartAddress = vertex_buffer->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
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
    D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = 0x01};
    instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
    instance.AccelerationStructure = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
    const gpu::ComPtr<ID3D12Resource> instances = gpu_->Upload(&instance, sizeof(instance));
    scene_ = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = instances->GetGPUVirtualAddress()});
  }

  gpu::Device* gpu_;
  const Town& town_;
  const Paths& paths_;
  DXGI_FORMAT format_;
  DXGI_FORMAT age_format_;
  std::array<uint32_t, 2> cells_ = {};
  std::array<gpu::ComPtr<ID3D12Resource>, 2> light_;
  std::array<gpu::ComPtr<ID3D12Resource>, 2> age_;
  gpu::ComPtr<ID3D12Resource> sun_;
  gpu::ComPtr<ID3D12Resource> list_;
  gpu::ComPtr<ID3D12Resource> starts_;
  gpu::ComPtr<ID3D12Resource> entries_;
  gpu::ComPtr<ID3D12Resource> puffs_;
  std::vector<gpu::ComPtr<ID3D12Resource>> wall_;
  D3D12_GPU_VIRTUAL_ADDRESS scene_ = 0;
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

}  // namespace

int main(int argc, char** argv) {
  if (argc != 5 && argc != 6) {
    std::printf("usage: smoke_light.exe <repository> <dxc folder> <RTXDI Include> <scratch folder> [torches: 8 floats each]\n");
    return 2;
  }
  const Paths paths = {argv[1], argv[4], argv[3]};
  const Town town = MakeTown((argc == 6) ? argv[5] : "");
  size_t hidden = 0;
  for (const Torch& torch : town.torches) hidden += (torch.place[0] < town.wall) ? 1 : 0;
  std::vector<double> depths;
  for (const Vector& puff : town.puffs) depths.push_back(town.CameraAt(0.).Seen(puff)[2]);
  std::printf("%zu torches, %zu behind the wall; 64 puffs %.1f to %.1f m away\n", town.torches.size(), hidden, *std::ranges::min_element(depths), *std::ranges::max_element(depths));
  Grid(town);

  gpu::Device gpu(argv[2], D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
  Store store(&gpu, town, paths, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R8_UNORM);
  Store whole(&gpu, town, paths, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R16_UNORM);
  // Each puff outside, by its place in the picture.
  const auto say_outside = [&](const std::string& part, const Judged& judged) {
    for (const std::string& line : judged.lines) {
      const Vector seen = town.CameraAt(0.).Seen(town.puffs[std::stoul(line.substr(5))]);
      std::printf("INFO %s outside: %s, at %.3f across, %.3f down, %.1f m\n", part.c_str(), line.c_str(), seen[0], seen[1], seen[2]);
    }
  };
  store.Listed();

  const std::vector<Vector> expected = Expected(town, 0);
  const std::string even_slices = paths.Faulty("rt_smoke_light.hlsli", "even_slices", {{"sqrt((depth - rt_fog_grid.x) / rt_fog_grid.y)", "((depth - rt_fog_grid.x) / rt_fog_grid.y)"}});
  const Got still = whole.Run({.batches = 8, .reader_fault = even_slices});
  const Judged judged = Judge(still.real, expected);
  Report(judged.Right(), "2 a store without its roundings: " + judged.Words());
  say_outside("2", judged);
  const Judged shipped = Judge(store.Run({.batches = 8}).real, expected);
  std::printf("INFO 2 the shipped formats (report only): %s\n", shipped.Words().c_str());
  say_outside("2 shipped formats", shipped);
  const double near_off = std::max(store.NearOff(), whole.NearOff());
  Report(near_off < 1e-3, std::format("2 the near plane out of the camera's registers: {:.6f} m off", near_off));
  const Judged slices = Judge(still.faulty, expected);
  Report(!slices.Right(), "fault, a reader with even slices: " + slices.Words());
  const Judged counted = Judge(whole.Run({.batches = 2, .reader_slices = bridge::RT_VOLUME_SLICES + 16}).faulty, expected);
  Report(!counted.Right(), std::format("fault, a reader that counts {} slices: ", bridge::RT_VOLUME_SLICES + 16) + counted.Words());
  const Judged few = Judge(whole.Run({.grid_torches = 32, .batches = 2}).real, expected);
  Report(!few.Right(), "fault, a grid of the first 32 torches: " + few.Words());
  const std::string no_share = paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", "no_share", {{"picked_light * (total / picked_weight)", "picked_light"}});
  const Judged share = Judge(whole.Run({.pass_file = no_share, .batches = 2}).real, expected);
  Report(!share.Right(), "fault, the ray's torch without its share: " + share.Words());

  const std::vector<Vector> along = Expected(town, TURN_FRAMES);
  double age = 0.;  // the last turn's mean, as stored
  const auto turned = [&](Store* of, const std::string& pass_file, bool last_camera) {
    std::vector<std::vector<Vector>> pictures;
    age = 0.;
    for (uint32_t run = 0; run < 8; ++run) {
      const Got got = of->Run({.pass_file = pass_file, .moving = TURN_FRAMES, .last_camera = last_camera, .first_frame = FIRST_FRAME * (run + 1), .ages = true});
      pictures.push_back(got.real[0]);
      age += got.age / 8.;
    }
    return pictures;
  };
  const std::vector<std::vector<Vector>> pictures = turned(&whole, "", true);
  const double whole_frames = age * HISTORY_FRAMES;
  const Judged moved = Judge(pictures, along);
  Report(moved.Right(), "3 after a turn, a store without its roundings: " + moved.Words());
  say_outside("3", moved);
  const Judged shipped_moved = Judge(turned(&store, "", true), along);
  const double shipped_slow = whole_frames - (age * HISTORY_FRAMES);
  std::printf("INFO 3 the shipped formats (report only): %s\n", shipped_moved.Words().c_str());
  say_outside("3 shipped formats", shipped_moved);
  const std::pair<std::string, std::string> stored_255 = {"age / (float)SMOKE_HISTORY_FRAMES;", "age / 255.f;"};
  const std::string read_255 = paths.Faulty("dlaa_helper\\rt_smoke_light.hlsli", "read_255", {{"age = (float)SMOKE_HISTORY_FRAMES * lerp(", "age = 255.f * lerp("}});
  const std::string age_255 = paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", "age_255", {stored_255, {"\"./rt_smoke_light.hlsli\"", "\"" + read_255 + "\""}});
  const Judged coarse = Judge(turned(&store, age_255, true), along);
  const double coarse_slow = whole_frames - (age * 255.);
  Report(shipped_slow > 0. && coarse_slow > 1.25 * shipped_slow,
         std::format("fault, the age / 255 in the shipped formats: {:.3f} frames slow, the shipped {:.3f}, of {:.3f} in 16 bits (a cell's mean); its light: ", coarse_slow, shipped_slow, whole_frames) + coarse.Words());
  say_outside("3 age / 255", coarse);
  const Judged half_wired = Judge(turned(&whole, paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", "stored_255", {stored_255}), true), along);
  Report(!half_wired.Right(), "fault, the age stored / 255 and read as a share of 128: " + half_wired.Words());
  const Judged stuck = Judge(turned(&whole, "", false), along);
  Report(!stuck.Right(), "fault, last frame's camera left out: " + stuck.Words());
  std::printf("INFO 3 the turn's own softness, NVIDIA's average by the processor against a camera that always stood: %s\n", Judge({along}, expected).Words().c_str());
  std::printf("INFO 3 the same, the store: %s\n", Judge(pictures, expected).Words().c_str());

  const Got first = store.Run({.frames = 160});
  const Got second = store.Run({.frames = 160});
  const Got longer = store.Run({.frames = 161});
  Report(first.bytes == second.bytes && first.bytes != std::array<uint32_t, 2>{}, std::format("5 two runs: {:08X}{:08X} and {:08X}{:08X}", first.bytes[0], first.bytes[1], second.bytes[0], second.bytes[1]));
  Report(first.bytes != longer.bytes, "fault, a frame more: other bytes");

  const std::vector<Vector> along_fast = Expected(town, FAST_FRAMES, FAST_TURN);
  const auto turned_fast = [&](const std::string& pass_file) {
    std::vector<std::vector<Vector>> ends;
    for (uint32_t run = 0; run < FAST_RUNS; ++run) {
      ends.push_back(store.Run({.pass_file = pass_file, .moving = FAST_FRAMES, .turn = FAST_TURN, .frames = FAST_FRAMES + 1, .first_frame = FIRST_FRAME * (run + 1)}).real[0]);
    }
    return ends;
  };
  const std::vector<std::vector<Vector>> fast = turned_fast("");
  const Judged fast_judged = Judge(fast, along_fast);
  Report(fast_judged.Right(), "6 after a fast turn: " + fast_judged.Words());
  for (const std::string& line : fast_judged.lines) std::printf("INFO 6 outside: %s\n", line.c_str());
  const std::string edge = paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", "edge_history", {{"if (all(last > 0.f) && all(last < 1.f)) {", "last = clamp(last, 1e-6f, 1.f - 1e-6f);\n    {"}});
  const Judged edge_judged = Judge(turned_fast(edge), along_fast);
  Report(!edge_judged.Right(), "fault, a new cell takes the history at the picture's edge: " + edge_judged.Words());
  std::printf("INFO 6 the fast turn's own softness, the store against a camera that always stood: %s\n", Judge(fast, expected).Words().c_str());

  constexpr uint32_t RESET_STEP = 40;
  const Got reset = store.Run({.frames = 160, .reset_step = RESET_STEP});
  const Got began = store.Run({.frames = 160 - RESET_STEP, .first_frame = FIRST_FRAME + RESET_STEP});
  Report(reset.bytes == began.bytes, std::format("7 a reset in frame {}: {:08X}{:08X}, a store that began there {:08X}{:08X}", RESET_STEP, reset.bytes[0], reset.bytes[1], began.bytes[0], began.bytes[1]));
  Report(first.bytes != began.bytes, "fault, the reset left out: other bytes");

  const std::vector<Vector> limited = Expected(town, 0, TURN, BRIGHTEST / LIMIT_SCALE);
  const Judged whole_judged = Judge(whole.Run({.batches = 8, .diffuse_scale = LIMIT_SCALE}).real, limited);
  Report(whole_judged.Right(), "8 above the brightness limit, a store of 32-bit floats: " + whole_judged.Words());
  for (const std::string& line : whole_judged.lines) std::printf("INFO 8 outside: %s\n", line.c_str());
  const Got bright = store.Run({.batches = 8, .diffuse_scale = LIMIT_SCALE});
  const Judged bright_judged = Judge(bright.real, limited);
  std::printf("INFO 8 the same, the store of half floats (report only; a model of it on the processor, 64 slices: at most 3.30 %% off): %s\n", bright_judged.Words().c_str());
  for (const std::string& line : bright_judged.lines) std::printf("INFO 8 outside: %s\n", line.c_str());
  const Judged unlimited = Judge(bright.real, expected);
  Report(!unlimited.Right(), "8 the limit is reached: against the light without it " + unlimited.Words());
  const std::string each_colour = paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", "each_colour", {{"light *= min(brightness, SMOKE_BRIGHTEST) / max(brightness, 1e-30f);", "light = min(light, SMOKE_BRIGHTEST / wall_scale);"}});
  const Judged hue = Judge(whole.Run({.pass_file = each_colour, .batches = 2, .diffuse_scale = LIMIT_SCALE}).real, limited);
  Report(!hue.Right(), "fault, the limit on each colour by itself: " + hue.Words());
  // Against the store of part 2 that never saw them, the same frames. Every second torch: a torch picked before an infinite one makes the
  // cell's light not a number; where all are infinite none is picked, and the light is 0 without a guard.
  constexpr uint32_t BROKEN_STEP = 40;
  constexpr uint32_t BROKEN_BATCHES = 4;
  std::vector<Vector> untouched(PUFFS);
  for (size_t puff = 0; puff < PUFFS; ++puff) {
    for (size_t axis = 0; axis < 3; ++axis) {
      for (uint32_t batch = 0; batch < BROKEN_BATCHES; ++batch) untouched[puff][axis] += still.real[batch][puff][axis] / BROKEN_BATCHES;
    }
  }
  const Judged healed = Judge(store.Run({.batches = BROKEN_BATCHES, .broken_step = BROKEN_STEP}).real, untouched);
  Report(healed.Right(), std::format("9 infinite torches in frame {} alone, against the store without them: ", BROKEN_STEP) + healed.Words());
  const std::string unguarded = paths.Faulty("dlaa_helper\\rt_smoke_light.hlsl", "unguarded", {{"  if (!all(isfinite(light))) light = 0.f;\n", ""}});
  const std::vector<Vector> broken = store.Run({.pass_file = unguarded, .batches = 1, .broken_step = BROKEN_STEP}).real[0];
  const auto lost = std::ranges::count_if(broken, [](const Vector& puff) { return !std::ranges::all_of(puff, [](double value) { return std::isfinite(value); }); });
  Report(lost > 0, std::format("fault, the store takes them as they are: {} of 64 puffs not a number", lost));
  std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
