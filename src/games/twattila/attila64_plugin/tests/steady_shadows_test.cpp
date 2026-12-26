/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The steady sun shadow maps (steady_shadows.hpp, as shipped). Without the game's file: the boxes against a second
// program's on 29 recorded cameras, whole texels from frame to frame, and planted faults that must break them. With it:
// the game's own per-frame function of its sun shadow view, run as it is in the file with both hooks in, on a camera of
// the game's own class; only the picture's depth range (a graphics card's answer), the lighting's refresh and the engine
// object are stand-ins.
// steady_shadows_test.exe [<the game's Linux executable> [dll <the plugin DLL> <variant>]]; exit code = failures, 77 =
// the game's part did not run.

#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <random>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../hooks.hpp"
#include "../tweaks.hpp"
#include "fake_loader.hpp"
#include "steady_shadows_cases.h"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;
using steady_shadows::Box;
using steady_shadows::MakeBox;
using steady_shadows::Split;
using steady_shadows::Vector;

constexpr double PI = 3.14159265358979323846;
constexpr size_t LEVELS = 3;
constexpr std::array<uint32_t, LEVELS> LEVEL_MAPS = {2, 3, 4};
constexpr std::array<std::array<float, 2>, LEVELS> LEVEL_TILES = {{{512.f, 1024.f}, {1024.f, 1024.f}, {1024.f, 1024.f}}};
constexpr std::array<double, LEVELS> LEVEL_FAR = {240., 330., 780.};
constexpr double WHOLE_TEXELS = 0.001;       // the bar in doubles
constexpr double WHOLE_TEXELS_FLOAT = 0.05;  // and in the shader's floats
constexpr float BLEND = 0.1f;                // the game's: the share of a map's length in which the next one blends in

template <size_t N>
Vector ToVector(const std::array<float, N>& values) {
  return {values[0], values[1], values[2]};
}

bool game_widths = false;  // the test arm: the widths' running sums in place of NVIDIA's splits
constexpr std::array<std::array<float, 5>, LEVELS> WIDTH_ENDS = {{{0.f, 60.f, 240.f}, {0.f, 30.f, 120.f, 330.f}, {0.f, 30.f, 120.f, 330.f, 780.f}}};

// What decides map `map` of a level for a camera, from the form's own splits.
Split MakeSplit(const Vector& eye, const Vector& forward, const std::array<double, 2>& slopes, const Vector& sun, size_t level,
                uint32_t map, double tile_scale = 1.) {
  std::array<float, 5> ends = {};
  double end = LEVEL_FAR[level];
  for (uint32_t index = LEVEL_MAPS[level]; index > 0; --index, end /= 4.) ends[index] = static_cast<float>(end);
  if (game_widths) ends = WIDTH_ENDS[level];
  return {.eye = eye,
          .forward = forward,
          .slopes = slopes,
          .start = (map == 0) ? 0.f : ends[map] - (BLEND * (ends[map] - ends[map - 1])),
          .end = ends[map + 1],
          .sun = sun,
          .tile = {LEVEL_TILES[level][0] * tile_scale, LEVEL_TILES[level][1] * tile_scale}};
}

// Where a place lands on a box's tile, in texels from its middle.
std::array<double, 2> Texels(const Box& box, const std::array<double, 2>& tile, const Vector& place) {
  return {(steady_shadows::Dot(place, box.right) - box.centre[0]) / (2. * box.radius) * tile[0],
          (steady_shadows::Dot(place, box.up) - box.centre[1]) / (2. * box.radius) * tile[1]};
}

double FromWhole(double value) { return std::abs(value - std::round(value)); }

void TestRecorded() {
  double scale_off = 0.;
  double place_off = 0.;
  for (const RecordedCamera& camera : RECORDED_CAMERAS) {
    size_t expected = 0;
    for (size_t level = 0; level < LEVELS; ++level) {
      for (uint32_t map = 0; map < LEVEL_MAPS[level]; ++map, ++expected) {
        const Box box = MakeBox(MakeSplit(ToVector(camera.eye), ToVector(camera.forward),
                                          {1. / camera.projection[0], 1. / camera.projection[1]}, ToVector(camera.sun), level, map));
        const auto& [scale, right, up] = camera.maps[expected];
        scale_off = std::max(scale_off, std::abs((1. / (2. * box.radius) / scale) - 1.));
        place_off = std::max({place_off, std::abs(.5 - (box.centre[0] / (2. * box.radius)) - right),
                              std::abs(.5 - (box.centre[1] / (2. * box.radius)) - up)});
      }
    }
  }
  std::printf("  29 recorded cameras x 9 maps: scale off by %.1e, place on the tile by %.1e\n", scale_off, place_off);
  Expect(RECORDED_CAMERAS.size() == 29 && scale_off < 1e-6 && place_off < 1e-6, "T1: every box is the second program's");
}

// One camera of a slow pan and a slow walk.
struct Step {
  Vector eye = {};
  Vector forward = {};
};
std::vector<Step> Steps(const Vector& eye, const Vector& forward) {
  std::vector<Step> steps;
  for (int frame = 0; frame < 9; ++frame) {
    const double angle = .25 * PI / 180. * frame;
    steps.push_back({.eye = eye,
                     .forward = {(forward[0] * std::cos(angle)) + (forward[2] * std::sin(angle)), forward[1],
                                 (forward[2] * std::cos(angle)) - (forward[0] * std::sin(angle))}});
  }
  for (int frame = 0; frame < 9; ++frame) {
    steps.push_back({.eye = {eye[0] + (.05 * frame), eye[1], eye[2] + (.025 * frame)}, .forward = forward});
  }
  return steps;
}

enum class Fault { NONE, SIZE_FROM_INVERSE, NO_ROUNDING, RANGE_FROM_PICTURE };

// The picture's slopes as an inverse of the 32-bit view x projection gives them: the far corner taken back to the world.
std::array<double, 2> SlopesFromInverse(const Step& step, const std::array<double, 2>& slopes) {
  const Vector forward = steady_shadows::Normalized(step.forward);
  const Vector right = steady_shadows::Normalized(steady_shadows::Cross({0., 1., 0.}, forward));
  const Vector up = steady_shadows::Cross(forward, right);
  constexpr float FAR_END = 13000.f;
  std::array<std::array<float, 8>, 4> rows = {};
  const std::array<const Vector*, 3> axes = {&right, &up, &forward};
  std::array<std::array<float, 4>, 3> view = {};
  for (size_t row = 0; row < 3; ++row) {
    for (size_t column = 0; column < 3; ++column) view[row][column] = static_cast<float>((*axes[row])[column]);
    view[row][3] = static_cast<float>(-steady_shadows::Dot(*axes[row], step.eye));
  }
  for (size_t column = 0; column < 4; ++column) {
    rows[0][column] = static_cast<float>(1. / slopes[0]) * view[0][column];
    rows[1][column] = static_cast<float>(1. / slopes[1]) * view[1][column];
    rows[2][column] = (view[2][column] * (FAR_END / (FAR_END - 1.f))) - ((column == 3) ? (FAR_END / (FAR_END - 1.f)) : 0.f);
    rows[3][column] = view[2][column];
  }
  for (size_t row = 0; row < 4; ++row) rows[row][4 + row] = 1.f;
  for (size_t column = 0; column < 4; ++column) {
    size_t pivot = column;
    for (size_t row = column; row < 4; ++row) {
      if (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) pivot = row;
    }
    std::swap(rows[pivot], rows[column]);
    const float scale = 1.f / rows[column][column];
    for (float& value : rows[column]) value *= scale;
    for (size_t row = 0; row < 4; ++row) {
      if (row == column) continue;
      const float factor = rows[row][column];
      for (size_t index = 0; index < 8; ++index) rows[row][index] -= factor * rows[column][index];
    }
  }
  std::array<double, 3> ray = {};
  const float last = rows[3][4] + rows[3][5] + rows[3][6] + rows[3][7];
  for (size_t axis = 0; axis < 3; ++axis) {
    ray[axis] = ((rows[axis][4] + rows[axis][5] + rows[axis][6] + rows[axis][7]) / last) - step.eye[axis];
  }
  const double along = steady_shadows::Dot(ray, forward);
  return {steady_shadows::Dot(ray, right) / along, steady_shadows::Dot(ray, up) / along};
}

// The farthest a fixed place is from a whole number of texels between two frames of the steps, over 200 places a map.
double Crawl(Fault fault, double tile_scale) {
  std::mt19937 random(2436);
  double worst = 0.;
  for (size_t index = 0; index < RECORDED_CAMERAS.size(); index += 7) {
    const RecordedCamera& camera = RECORDED_CAMERAS[index];
    const Vector sun = ToVector(camera.sun);
    const std::array<double, 2> slopes = {1. / camera.projection[0], 1. / camera.projection[1]};
    for (size_t level = 0; level < LEVELS; ++level) {
      for (uint32_t map = 0; map < LEVEL_MAPS[level]; ++map) {
        std::vector<Vector> places;
        const Split first = MakeSplit(ToVector(camera.eye), ToVector(camera.forward), slopes, sun, level, map, tile_scale);
        std::uniform_real_distribution<double> along(first.start, first.end);
        std::uniform_real_distribution<double> aside(-.3 * first.end, .3 * first.end);
        for (int place = 0; place < 200; ++place) {
          const double distance = along(random);
          places.push_back({first.eye[0] + (first.forward[0] * distance) + aside(random), first.eye[1] + (first.forward[1] * distance),
                            first.eye[2] + (first.forward[2] * distance) + aside(random)});
        }
        std::vector<std::array<double, 2>> before(places.size());
        int frame = 0;
        for (const Step& step : Steps(first.eye, first.forward)) {
          Split split = first;
          split.eye = step.eye;
          split.forward = step.forward;
          if (fault == Fault::SIZE_FROM_INVERSE) split.slopes = SlopesFromInverse(step, slopes);
          if (fault == Fault::RANGE_FROM_PICTURE) {
            split.start *= 1. + (.001 * frame);
            split.end *= 1. + (.001 * frame);
          }
          Box box = MakeBox(split);
          if (fault == Fault::NO_ROUNDING) {
            const double middle = split.start + (split.end - split.start);  // these splits' sphere sits at the far end
            for (size_t axis = 0; axis < 2; ++axis) {
              const Vector& direction = (axis == 0) ? box.right : box.up;
              box.centre[axis] = steady_shadows::Dot(split.eye, direction)
                                 + (middle * steady_shadows::Dot(steady_shadows::Normalized(split.forward), direction));
            }
          }
          for (size_t place = 0; place < places.size(); ++place) {
            const std::array<double, 2> now = Texels(box, split.tile, places[place]);
            if (frame > 0) worst = std::max({worst, FromWhole(now[0] - before[place][0]), FromWhole(now[1] - before[place][1])});
            before[place] = now;
          }
          ++frame;
        }
      }
    }
  }
  return worst;
}

void TestWholeTexels() {
  for (const double tile_scale : {1., 2., 4.}) {
    const double crawl = Crawl(Fault::NONE, tile_scale);
    std::printf("  maps x %.0f: %.1e texels from a whole number at most\n", tile_scale, crawl);
    Expect(crawl <= WHOLE_TEXELS, "T2: a fixed place moves by whole texels");
  }
  for (const auto& [fault, name] : {std::pair{Fault::SIZE_FROM_INVERSE, "the size from an inverse matrix"},
                                    std::pair{Fault::NO_ROUNDING, "no rounding"},
                                    std::pair{Fault::RANGE_FROM_PICTURE, "the range from the picture"}}) {
    const double crawl = Crawl(fault, 1.);
    std::printf("  %s (planted fault: %s, %.2f texels)\n", ((crawl > WHOLE_TEXELS) ? "CAUGHT" : "MISSED"), name, crawl);
    Expect(crawl > WHOLE_TEXELS, "T2: a planted fault makes the edges crawl");
  }
}

// A sun straight above, and one on the horizon: square axes, a finite box, whole texels.
void TestOddSuns() {
  bool good = true;
  for (const Vector& sun : {Vector{0., -1., 0.}, Vector{1e-5, -1., 0.}, Vector{0., -1., 1e-3}, Vector{1., 0., 0.}, Vector{0., 0., -1.},
                            Vector{.02, -.9998, 0.}}) {
    const Split split = MakeSplit({100., 5., -300.}, {.6, -.2, .7}, {1.13, .64}, sun, 2, 1);
    const Box box = MakeBox(split);
    good = good && std::abs(steady_shadows::Dot(box.right, box.up)) < 1e-9 && std::abs(steady_shadows::Dot(box.right, box.sun)) < 1e-9
           && std::abs(steady_shadows::Dot(box.up, box.up) - 1.) < 1e-9 && std::isfinite(box.radius) && box.radius > 0.
           && steady_shadows::Dot(steady_shadows::Cross(box.right, box.up), box.sun) > .999
           && FromWhole(box.centre[0] / (2. * box.radius) * split.tile[0]) < 1e-6;
  }
  Expect(good, "a sun straight above or on the horizon has square axes and a whole-texel box");
}

// --- The game's own function.

constexpr uintptr_t FRAME_FUNCTION = 0x30e5340;
constexpr uintptr_t RANGE_FUNCTION = 0x30e4f90;
constexpr uintptr_t LIGHTING_FUNCTION = 0x30b6290;
constexpr uintptr_t CAMERA_MAKER = 0x300ed40;
constexpr uintptr_t LIGHT_CAMERA_TABLE = 0x3c35e80;
constexpr uintptr_t ENGINE_POINTER = 0x52516d0;
constexpr uintptr_t WARP_SWITCH = 0x5255982;
constexpr uintptr_t STRETCH_SWITCH = 0x525591a;
constexpr uintptr_t BLEND_VALUE = 0x5255dfc;
constexpr uintptr_t REACH_VALUE = 0x5255cc8 + 0x64;
constexpr uintptr_t WIDTH_SCALE = 0x5252cb8 + 0x64;  // of the maps' widths, in the game's older way alone
constexpr uintptr_t SUN_FUNCTION = 0x30b4870;        // the way the sun's light goes, out of the scene's lighting
constexpr size_t SCENE_LIGHTING = 0x22b0;
constexpr float REACH = 150.f;
constexpr float SUN_HEIGHT = 23.4f;
constexpr size_t VIEW_BYTES = 0x1b00;
constexpr size_t SCENE_BYTES = 0x2400;
constexpr size_t CAMERA_BYTES = 0x160;
constexpr size_t VIEW_RANGE = 0xcc0;
constexpr size_t VIEW_PLANES = 0x154;
constexpr size_t VIEW_STARTS = 0xfc;        // where each map starts to blend in
constexpr size_t VIEW_TILE_PLACES = 0x114;  // four whole numbers a map: left, top, right, bottom in the texture
constexpr size_t VIEW_TEXTURE = 0x1ab8;     // the texture's width and height
constexpr uintptr_t READER_FUNCTION = 0x30eb450;

using FrameFn = void(ATTILA64_GAME_CALL*)(uint8_t* view) noexcept;
using SunFn = float*(ATTILA64_GAME_CALL*)(float* out, const void* lighting) noexcept;
using CameraMakerFn = void(ATTILA64_GAME_CALL*)(void* camera, const float* place, const float* target, const float* up, float angle,
                                                float aspect, float near_end, float far_end, float zero) noexcept;

struct Range {
  float near_end = 0.f;
  float far_end = 0.f;
};
Range picture;  // the picture's nearest and farthest place

ATTILA64_GAME_CALL bool FakeRange(uint8_t* view) noexcept {
  auto& range = At<Range>(view, VIEW_RANGE);
  const bool changed = range.near_end != picture.near_end || range.far_end != picture.far_end || At<uint8_t>(view, 0xcbc) != 0;
  range = picture;
  return changed;
}
ATTILA64_GAME_CALL void FakeLighting(void*) noexcept {}
ATTILA64_GAME_CALL void* FakeCopy(void* to, const void* from, size_t bytes) noexcept { return std::memcpy(to, from, bytes); }
ATTILA64_GAME_CALL int FakeEngineMode(void*) noexcept { return 0; }

alignas(16) std::array<uint8_t, SCENE_BYTES> scene;
alignas(16) std::array<uint8_t, CAMERA_BYTES> camera;
alignas(16) std::array<uint8_t, 0x400> weather;  // the scene points at it; a zero byte here means the light stands still
std::array<void*, 0x300> scene_table;
std::array<void*, 0x300> engine_table;
ATTILA64_GAME_CALL void* FakeMainCamera(void*) noexcept { return camera.data(); }

struct alignas(16) View {
  std::array<uint8_t, VIEW_BYTES> bytes = {};
};

void SetCamera(const Vector& eye, const Vector& forward, const std::array<float, 2>& projection) {
  const std::array<float, 3> place = {static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2])};
  std::array<float, 3> target = {};
  for (size_t axis = 0; axis < 3; ++axis) target[axis] = static_cast<float>(eye[axis] + forward[axis]);
  constexpr std::array<float, 3> UP = {0.f, 1.f, 0.f};
  reinterpret_cast<CameraMakerFn>(CAMERA_MAKER)(camera.data(), place.data(), target.data(), UP.data(),
                                                2.f * std::atan(1.f / projection[1]), projection[1] / projection[0], 1.f, 13000.f, 0.f);
}

View MakeView(size_t level, float size_scale, uint32_t kind = 0) {
  View view;
  uint8_t* const at = view.bytes.data();
  At<void*>(at, steady_shadows::VIEW_SCENE) = scene.data();
  At<uint32_t>(at, steady_shadows::VIEW_MAP_KIND) = kind;
  At<uint32_t>(at, steady_shadows::VIEW_LEVEL) = static_cast<uint32_t>(level);
  At<uint32_t>(at, steady_shadows::VIEW_COUNT) = LEVEL_MAPS[level];
  At<std::array<float, 3>>(at, steady_shadows::VIEW_SUN) = {0.f, -1.f, 0.f};  // as the game makes a view
  for (size_t axis = 0; axis < 2; ++axis) {
    At<float>(at, steady_shadows::VIEW_TILE + (4 * axis)) = LEVEL_TILES[level][axis] * size_scale;
    At<float>(at, VIEW_TEXTURE + (4 * axis)) = ((level == 0) ? 1024.f : 2048.f) * size_scale;
  }
  for (size_t map = 0; map < 4; ++map) {
    At<uintptr_t>(at, steady_shadows::VIEW_LIGHTS + (steady_shadows::LIGHT_BYTES * map)) = LIGHT_CAMERA_TABLE;
  }
  return view;
}

// The scene's sun view, when the frame's view is another one (the smoke's).
View* sun_view_of_scene = nullptr;
void Frame(View* view) {
  View* const sun_view = ((sun_view_of_scene != nullptr) ? sun_view_of_scene : view);
  At<void*>(scene.data(), steady_shadows::SCENE_SUN_VIEW) = sun_view->bytes.data();
  reinterpret_cast<FrameFn>(FRAME_FUNCTION)(view->bytes.data());
}

void MakeGame() {
  WriteJump(RANGE_FUNCTION, reinterpret_cast<void*>(&FakeRange));
  WriteJump(LIGHTING_FUNCTION, reinterpret_cast<void*>(&FakeLighting));
  WriteJump(0x409c60, reinterpret_cast<void*>(&FakeCopy));
  scene_table[0x58 / 8] = reinterpret_cast<void*>(&FakeMainCamera);
  engine_table[0x6e8 / 8] = reinterpret_cast<void*>(&FakeEngineMode);
  At<void*>(scene.data(), 0) = scene_table.data();
  At<void*>(scene.data(), 0x498) = weather.data();
  static void* engine_object = engine_table.data();
  At<void*>(reinterpret_cast<void*>(ENGINE_POINTER), 0) = &engine_object;
  // The sun's two angles in degrees; the second is its height, as in the recorded day.
  At<float>(scene.data(), 0x22f8) = 24.f;
  At<float>(scene.data(), 0x22fc) = SUN_HEIGHT;
  // What the game's start writes: its splits follow the picture's depth, its blend zone, its reach towards the sun.
  At<uint8_t>(reinterpret_cast<void*>(STRETCH_SWITCH), 0) = 1;
  At<float>(reinterpret_cast<void*>(BLEND_VALUE), 0) = BLEND;
  At<float>(reinterpret_cast<void*>(REACH_VALUE), 0) = REACH;
}

// A map's light camera as the readers get it: the tile's texel of a place, in the shader's floats.
struct Reader {
  std::array<std::array<float, 4>, 3> rows = {};  // 0 to 1 across, 0 to 1 up, the depth
  std::array<float, 2> tile = {};
};
Reader ReadMap(View* view, uint32_t map) {
  uint8_t* const at = view->bytes.data();
  uint8_t* const light = at + steady_shadows::VIEW_LIGHTS + (steady_shadows::LIGHT_BYTES * map);
  Reader reader;
  for (size_t row = 0; row < 3; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      float sum = 0.f;
      for (size_t index = 0; index < 4; ++index) {
        sum += At<float>(light, steady_shadows::LIGHT_PROJECTION + (16 * row) + (4 * index))
               * At<float>(light, steady_shadows::LIGHT_VIEW + (16 * index) + (4 * column));
      }
      reader.rows[row][column] = (row == 2) ? sum : (sum * .5f) + ((column == 3) ? .5f : 0.f);
    }
  }
  for (size_t axis = 0; axis < 2; ++axis) reader.tile[axis] = At<float>(at, steady_shadows::VIEW_TILE + (4 * axis));
  return reader;
}
template <typename Number>
std::array<Number, 3> Read(const Reader& reader, const Vector& place) {
  std::array<Number, 3> result = {};
  for (size_t row = 0; row < 3; ++row) {
    Number sum = 0;
    for (size_t column = 0; column < 3; ++column) {
      sum += static_cast<Number>(static_cast<float>(place[column])) * static_cast<Number>(reader.rows[row][column]);
    }
    sum += static_cast<Number>(reader.rows[row][3]);
    result[row] = (row < 2) ? sum * static_cast<Number>(reader.tile[row]) : sum;
  }
  return result;
}

struct Walk {
  std::vector<Step> steps;
  std::vector<Range> pictures;
};
Walk MakeWalk(const RecordedCamera& recorded) {
  Walk walk = {.steps = Steps(ToVector(recorded.eye), ToVector(recorded.forward))};
  for (size_t frame = 0; frame < walk.steps.size(); ++frame) {
    walk.pictures.push_back({.near_end = 4.f + (.3f * static_cast<float>(frame)), .far_end = 610.f + (7.f * static_cast<float>(frame % 5))});
  }
  return walk;
}
void RunFrame(const Walk& walk, size_t frame, const RecordedCamera& recorded, View* view) {
  picture = walk.pictures[frame];
  SetCamera(walk.steps[frame].eye, walk.steps[frame].forward, recorded.projection);
  Frame(view);
}

struct Moved {
  double exact = 0.;    // from a whole texel, the matrices' floats multiplied in doubles
  double shader = 0.;   // the same in the shader's floats
};
// 200 fixed places of each map over the walk: how far from whole texels they move.
Moved MapsMove(const RecordedCamera& recorded, size_t level, float size_scale, uint32_t kind = 0) {
  const Walk walk = MakeWalk(recorded);
  std::mt19937 random(2436);
  View view = MakeView(level, size_scale, kind);
  std::array<std::vector<Vector>, 4> places;
  std::array<std::vector<std::array<double, 3>>, 4> exact_before;
  std::array<std::vector<std::array<float, 3>>, 4> shader_before;
  Moved moved;
  for (size_t frame = 0; frame < walk.steps.size(); ++frame) {
    RunFrame(walk, frame, recorded, &view);
    for (uint32_t map = 0; map < LEVEL_MAPS[level]; ++map) {
      if (frame == 0) {
        const float end = At<float>(view.bytes.data(), steady_shadows::VIEW_ENDS + (4 * (map + 1)));
        std::uniform_real_distribution<double> along(.3 * end, end);
        std::uniform_real_distribution<double> aside(-.3 * end, .3 * end);
        for (int index = 0; index < 200; ++index) {
          const double distance = along(random);
          const Step& step = walk.steps[0];
          places[map].push_back({step.eye[0] + (step.forward[0] * distance) + aside(random), step.eye[1] + (step.forward[1] * distance),
                                 step.eye[2] + (step.forward[2] * distance) + aside(random)});
        }
      }
      const Reader reader = ReadMap(&view, map);
      std::vector<std::array<double, 3>> exact;
      std::vector<std::array<float, 3>> shader;
      for (const Vector& place : places[map]) {
        exact.push_back(Read<double>(reader, place));
        shader.push_back(Read<float>(reader, place));
      }
      for (size_t index = 0; frame > 0 && index < exact.size(); ++index) {
        for (size_t axis = 0; axis < 2; ++axis) {
          moved.exact = std::max(moved.exact, FromWhole(exact[index][axis] - exact_before[map][index][axis]));
          moved.shader = std::max(moved.shader, FromWhole(double{shader[index][axis]} - double{shader_before[map][index][axis]}));
        }
      }
      exact_before[map] = std::move(exact);
      shader_before[map] = std::move(shader);
    }
  }
  return moved;
}

// The views of a walk frame by frame: what a run without the hooks leaves.
std::vector<View> Record(const RecordedCamera& recorded, size_t level, uint32_t kind = 0) {
  const Walk walk = MakeWalk(recorded);
  View view = MakeView(level, 1.f, kind);
  std::vector<View> views;
  for (size_t frame = 0; frame < walk.steps.size(); ++frame) {
    RunFrame(walk, frame, recorded, &view);
    views.push_back(view);
  }
  return views;
}

// Two runs' views to the byte; the first frame that differs goes to the log. Left out: three bytes a light camera. The
// game makes the camera on its stack, writes the byte at +0x150 only and copies the whole block, so the three after it
// are whatever the stack held.
bool Same(const std::vector<View>& left, const std::vector<View>& right) {
  if (left.size() != right.size()) return false;
  for (size_t frame = 0; frame < left.size(); ++frame) {
    std::string offsets;
    for (size_t offset = 0; offset < VIEW_BYTES; ++offset) {
      if (left[frame].bytes[offset] == right[frame].bytes[offset]) continue;
      const bool in_lights = offset >= steady_shadows::VIEW_LIGHTS && offset < steady_shadows::VIEW_LIGHTS + (4 * steady_shadows::LIGHT_BYTES);
      const size_t in_light = (offset - steady_shadows::VIEW_LIGHTS) % steady_shadows::LIGHT_BYTES;
      if (!in_lights || in_light <= 0x150 || in_light > 0x153) offsets += std::format(" {:#x}", offset);
    }
    if (offsets.empty()) continue;
    std::printf("  frame %zu differs at%s\n", frame, offsets.substr(0, 400).c_str());
    return false;
  }
  return true;
}

// One view of the steady form against the boxes this program's own numbers give; false at the first difference. The sun is
// the scene's, never the view's. `older_way`: the maps' parts are the ones the game's older way wrote.
bool IsSteady(View* view, const RecordedCamera& recorded, const Step& step, size_t level, float size_scale, bool older_way = false) {
  uint8_t* const at = view->bytes.data();
  std::array<float, 3> light_way = {};
  reinterpret_cast<SunFn>(SUN_FUNCTION)(light_way.data(), scene.data() + SCENE_LIGHTING);
  const Vector sun = ToVector(light_way);
  bool same = true;
  for (uint32_t map = 0; map < LEVEL_MAPS[level]; ++map) {
    // The view's own eye and direction: the game keeps them while the camera moves by less than its limits.
    const Vector eye = {At<float>(at, steady_shadows::VIEW_EYE), At<float>(at, steady_shadows::VIEW_EYE + 4), At<float>(at, steady_shadows::VIEW_EYE + 8)};
    same = same && std::abs(eye[0] - step.eye[0]) < .02 && std::abs(eye[2] - step.eye[2]) < .02;
    const Vector forward = {At<float>(at, 0xcf8), At<float>(at, 0xcfc), At<float>(at, 0xd00)};
    Split split = MakeSplit(eye, forward, {1. / recorded.projection[0], 1. / recorded.projection[1]}, sun, level, map, size_scale);
    if (older_way) {
      split.start = At<float>(at, VIEW_STARTS + (4 * map));
      split.end = At<float>(at, steady_shadows::VIEW_ENDS + (4 * (map + 1)));
    }
    const Box box = MakeBox(split);
    uint8_t* const light = at + steady_shadows::VIEW_LIGHTS + (steady_shadows::LIGHT_BYTES * map);
    const auto view_at = [&](size_t row, size_t column) { return At<float>(light, steady_shadows::LIGHT_VIEW + (16 * row) + (4 * column)); };
    const auto projection_at = [&](size_t row, size_t column) {
      return At<float>(light, steady_shadows::LIGHT_PROJECTION + (16 * row) + (4 * column));
    };
    const std::array<const Vector*, 3> axes = {&box.right, &box.up, &box.sun};
    for (size_t row = 0; row < 3; ++row) {
      for (size_t column = 0; column < 3; ++column) same = same && view_at(row, column) == static_cast<float>((*axes[row])[column]);
    }
    const double tolerance = 1e-6 * box.radius;
    same = same && std::abs(view_at(0, 3) + box.centre[0]) <= tolerance + 1e-4 && std::abs(view_at(1, 3) + box.centre[1]) <= tolerance + 1e-4
           && std::abs((projection_at(0, 0) * box.radius) - 1.) < 1e-6 && std::abs((projection_at(1, 1) * box.radius) - 1.) < 1e-6
           && projection_at(0, 1) == 0.f && projection_at(0, 3) == 0.f && projection_at(1, 0) == 0.f && projection_at(3, 3) == 1.f;
    for (const size_t warp : {steady_shadows::LIGHT_WARP, steady_shadows::LIGHT_WARP_INVERSE}) {
      same = same && std::equal(steady_shadows::IDENTITY.begin(), steady_shadows::IDENTITY.end(), &At<float>(light, warp));
    }
    // Along the sun: the sphere, and the game's reach before it.
    const float depth = At<float>(light, 0x48);
    same = same && std::abs(depth - (2. * box.radius) - REACH) < .01 * box.radius && std::abs((projection_at(2, 2) * depth) - 1.f) < 1e-4;
  }
  return same;
}

// Cover (T3) and casters (T4) on the light cameras themselves, and the six planes the game culls with.
void TestCover() {
  std::mt19937 random(3);
  std::uniform_real_distribution<double> edge(-1., 1.);
  std::uniform_real_distribution<double> share(0., 1.);
  size_t places = 0;
  size_t faint = 0;
  bool covered = true;
  bool casters = true;
  bool planes = true;
  bool closed = true;
  for (const RecordedCamera& recorded : RECORDED_CAMERAS) {
    for (size_t level = 0; level < LEVELS; ++level) {
      View view = MakeView(level, 1.f);
      picture = {.near_end = 3.f, .far_end = 700.f};
      SetCamera(ToVector(recorded.eye), ToVector(recorded.forward), recorded.projection);
      Frame(&view);
      uint8_t* const at = view.bytes.data();
      const Vector sun = {At<float>(at, steady_shadows::VIEW_SUN), At<float>(at, steady_shadows::VIEW_SUN + 4), At<float>(at, steady_shadows::VIEW_SUN + 8)};
      const Vector forward = steady_shadows::Normalized(ToVector(recorded.forward));
      const Vector right = steady_shadows::Normalized(steady_shadows::Cross({0., 1., 0.}, forward));
      const Vector up = steady_shadows::Cross(forward, right);
      for (uint32_t map = 0; map < LEVEL_MAPS[level]; ++map) {
        const Reader reader = ReadMap(&view, map);
        const double before = (map == 0) ? 0. : At<float>(at, steady_shadows::VIEW_ENDS + (4 * (map - 1)));
        const double start = At<float>(at, steady_shadows::VIEW_ENDS + (4 * map));
        const double end = At<float>(at, steady_shadows::VIEW_ENDS + (4 * (map + 1)));
        const double read_from = (map == 0) ? 0.1 : start - (BLEND * (start - before));
        // One radius outside the box, on each of its six sides: outside of a plane.
        uint8_t* const light = at + steady_shadows::VIEW_LIGHTS + (steady_shadows::LIGHT_BYTES * map);
        const auto light_row = [&](size_t matrix, size_t row) {
          const float* const values = &At<float>(light, matrix + (16 * row));
          return std::array<double, 4>{values[0], values[1], values[2], values[3]};
        };
        const double radius = 1. / light_row(steady_shadows::LIGHT_PROJECTION, 0)[0];
        const double depth = 1. / light_row(steady_shadows::LIGHT_PROJECTION, 2)[2];
        const double depth_start = -light_row(steady_shadows::LIGHT_PROJECTION, 2)[3] * depth;
        for (size_t side = 0; side < 6; ++side) {
          std::array<double, 3> in_light = {0., 0., depth_start + (.5 * depth)};
          in_light[side / 2] += (((side & 1) != 0) ? 1. : -1.) * ((side < 4) ? 2. * radius : (.5 * depth) + radius);
          Vector place = {};
          for (size_t row = 0; row < 3; ++row) {
            const std::array<double, 4> direction = light_row(steady_shadows::LIGHT_VIEW, row);
            for (size_t axis = 0; axis < 3; ++axis) place[axis] += direction[axis] * (in_light[row] - direction[3]);
          }
          bool outside = false;
          for (size_t plane = 0; plane < 6; ++plane) {
            const float* const normal = &At<float>(at, VIEW_PLANES + (0x60 * map) + (16 * plane));
            outside = outside || (normal[0] * place[0]) + (normal[1] * place[1]) + (normal[2] * place[2]) + normal[3] < 0.;
          }
          closed = closed && outside;
        }
        const double fade = ((map + 1 == LEVEL_MAPS[level]) ? .2 : BLEND) * (end - start);  // the last map fades out over 0.2
        for (int index = 0; index < 2000; ++index) {
          // Half of them on the picture's border, where a sphere's box is nearest.
          const double x = ((index & 1) != 0) ? std::copysign(1., edge(random)) : edge(random);
          const double y = ((index & 1) != 0) ? std::copysign(1., edge(random)) : edge(random);
          const double distance = std::lerp(read_from, end, ((index & 2) != 0) ? 1. - (.02 * share(random)) : share(random));
          Vector place = ToVector(recorded.eye);
          Vector caster = {};
          for (size_t axis = 0; axis < 3; ++axis) {
            place[axis] += distance * (forward[axis] + (right[axis] * x / recorded.projection[0]) + (up[axis] * y / recorded.projection[1]));
            caster[axis] = place[axis] - (sun[axis] * REACH);
          }
          const double weight = std::min(1., (end - distance) / fade);
          const auto [u, v, z] = Read<double>(reader, place);
          const bool inside = u >= 2. && v >= 2. && u <= reader.tile[0] - 2. && v <= reader.tile[1] - 2.;
          ++places;
          faint += (inside ? 0 : 1);
          covered = covered && z >= 0. && z <= 1.0001 && (inside || (weight < .1 && u >= -.51 && v >= -.51 && u <= reader.tile[0] + .51 && v <= reader.tile[1] + .51));
          casters = casters && Read<double>(reader, caster)[2] >= -1e-4;
          if (!inside) continue;
          // The six planes of the map: a place in the box is on the inner side of each.
          for (size_t plane = 0; plane < 6; ++plane) {
            const float* const normal = &At<float>(at, VIEW_PLANES + (0x60 * map) + (16 * plane));
            planes = planes && ((normal[0] * place[0]) + (normal[1] * place[1]) + (normal[2] * place[2]) + normal[3]) >= -1e-3 * end;
          }
        }
      }
    }
  }
  std::printf("  cover: %zu places, %zu within 2 texels of a map's edge, all of them faded below a tenth\n", places, faint);
  Expect(covered, "T3: every place a map is read at lies in it, the filter's 2 texels to spare where it counts for a tenth or more");
  Expect(casters, "T4: what stands up to the game's reach before a visible place towards the sun is in its map");
  Expect(planes, "the game's six culling planes of each map hold every place of it");
  Expect(closed, "and a place one radius outside a map's box is outside of one of them");
}

// The game's own function that makes the matrices its shaders read, against ReadMap: across from the tile's left, up from
// its lower edge, and half a texel on.
void TestReader() {
  double worst = 0.;
  for (size_t level = 0; level < LEVELS; ++level) {
    const RecordedCamera& recorded = RECORDED_CAMERAS[level];
    View view = MakeView(level, 2.f);
    uint8_t* const at = view.bytes.data();
    for (int map = 0; map < 4; ++map) {
      const auto& tile = At<std::array<float, 2>>(at, steady_shadows::VIEW_TILE);
      const std::array<int, 2> corner = {(map & 1) * static_cast<int>(tile[0]), (map >> 1) * static_cast<int>(tile[1])};
      At<std::array<int, 4>>(at, VIEW_TILE_PLACES + (16 * map)) = {corner[0], corner[1], corner[0] + static_cast<int>(tile[0]), corner[1] + static_cast<int>(tile[1])};
    }
    RunFrame(MakeWalk(recorded), 0, recorded, &view);
    alignas(16) std::array<std::array<float, 16>, 4> matrices = {};
    reinterpret_cast<void(ATTILA64_GAME_CALL*)(uint8_t*, float*)>(READER_FUNCTION)(at, matrices[0].data());
    std::mt19937 random(7);
    for (uint32_t map = 0; map < LEVEL_MAPS[level]; ++map) {
      const Reader reader = ReadMap(&view, map);
      const double end = At<float>(at, steady_shadows::VIEW_ENDS + (4 * (map + 1)));
      std::uniform_real_distribution<double> aside(-.5 * end, .5 * end);
      for (int index = 0; index < 100; ++index) {
        const Vector place = {recorded.eye[0] + aside(random), recorded.eye[1] + aside(random), recorded.eye[2] + aside(random)};
        const std::array<double, 3> own = Read<double>(reader, place);
        std::array<double, 3> theirs = {};
        for (size_t row = 0; row < 3; ++row) {
          const float* const values = matrices[map].data() + (4 * row);
          theirs[row] = (values[0] * double{static_cast<float>(place[0])}) + (values[1] * double{static_cast<float>(place[1])})
                        + (values[2] * double{static_cast<float>(place[2])}) + values[3];
        }
        const auto& texture = At<std::array<float, 2>>(at, VIEW_TEXTURE);
        const auto& corner = At<std::array<int, 4>>(at, VIEW_TILE_PLACES + (16 * map));
        const double across = (theirs[0] * texture[0]) - corner[0] - .5;
        const double down = (theirs[1] * texture[1]) - corner[1] - .5;
        worst = std::max({worst, std::abs(across - own[0]), std::abs(down - (reader.tile[1] - own[1])), 1000. * std::abs(theirs[2] - own[2])});
      }
    }
  }
  std::printf("  the shaders' matrices: %.4f texels from ReadMap's at most\n", worst);
  Expect(worst <= WHOLE_TEXELS_FLOAT, "the matrices the game hands to its shaders are the light cameras' as this test reads them");
}

// --- How far a caster's shadow reaches: the game's own loop over the points of one caster, entered at its first point and
// left behind its last. The ground is a function of this test, as is the ray along the sun to it.

constexpr uintptr_t LENGTH_LOOP = 0xa97b25;
constexpr uintptr_t LENGTH_LOOP_END = 0xa98050;
constexpr uintptr_t GROUND_FUNCTION = 0x773b90;
constexpr uintptr_t GROUND_RAY_FUNCTION = 0x5e1710;
constexpr size_t LENGTH_FRAME_BYTES = 0x1d8;

struct LengthCall {
  alignas(16) std::array<uint8_t, LENGTH_FRAME_BYTES + 8> stack = {};  // the loop's own locals
  void* angles = nullptr;                                             // its rbx
  float* length = nullptr;                                            // its r14
};
extern "C" uintptr_t steady_test_loop = LENGTH_LOOP;
extern "C" uintptr_t steady_test_stack = 0;
// The loop keeps its locals on the stack and calls out from there: they are copied onto ours, and copied back is nothing.
__attribute__((naked)) ATTILA64_GAME_CALL void EnterLengthLoop(LengthCall*) {
  asm(R"(
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, steady_test_stack(%rip)
    subq $0x1d8, %rsp
    movq 0x1e0(%rdi), %rbx
    movq 0x1e8(%rdi), %r14
    movq %rdi, %rsi
    movq %rsp, %rdi
    movl $0x3b, %ecx
    cld
    rep movsq
    xorl %r15d, %r15d
    jmpq *steady_test_loop(%rip)
  )");
}
__attribute__((naked)) void LeaveLengthLoop() {
  asm(R"(
    movq steady_test_stack(%rip), %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    retq
  )");
}

// Hills: a sum of six waves whose steepest slope is about `slope` degrees; none for 0.
struct Ground {
  std::array<std::array<double, 4>, 6> waves = {};  // height, across, along, phase
  [[nodiscard]] double Height(double x, double z) const {
    double height = 0.;
    for (const auto& [size, across, along, phase] : waves) height += size * std::sin((across * x) + (along * z) + phase);
    return height;
  }
};
Ground MakeGround(double slope, std::mt19937* random) {
  Ground ground;
  std::uniform_real_distribution<double> share(0., 1.);
  for (auto& [size, across, along, phase] : ground.waves) {
    const double number = std::lerp(2. * PI / 400., 2. * PI / 90., share(*random));
    const double way = 2. * PI * share(*random);
    size = std::tan(slope * PI / 180.) / number / std::sqrt(3.);
    across = number * std::cos(way);
    along = number * std::sin(way);
    phase = 2. * PI * share(*random);
  }
  return ground;
}
// How far along `way` the ground is; 0 where the ray meets none, -1 where it starts under it.
double RayToGround(const Ground& ground, const Vector& from, const Vector& way) {
  if (from[1] <= ground.Height(from[0], from[2])) return -1.;
  const auto under = [&](double along) {
    return from[1] + (way[1] * along) <= ground.Height(from[0] + (way[0] * along), from[2] + (way[2] * along));
  };
  for (double along = .5; along < 600.; along += .5) {
    if (!under(along)) continue;
    // The half metre is halved until it is a millimetre: lengths here are as short as 6 m.
    double open = along - .5;
    for (double step = .25; step > .001; step *= .5) open += (under(open + step) ? 0. : step);
    return open;
  }
  return 0.;
}

Ground test_ground;
ATTILA64_GAME_CALL float FakeGround(void*, const float* place) noexcept { return static_cast<float>(test_ground.Height(place[0], place[1])); }
std::array<float, 8> ray_hit = {};
ATTILA64_GAME_CALL void FakeGroundRay(void*, uint8_t* hits, const float* ray) noexcept {
  const double along = RayToGround(test_ground, {ray[1], ray[2], ray[3]}, {double{ray[4]} - ray[1], double{ray[5]} - ray[2], double{ray[6]} - ray[3]});
  ray_hit[5] = static_cast<float>(along);  // the hit's distance, at +0x14
  At<uint32_t>(hits, 4) = ((along > 0.) ? 1 : 0);
  At<void*>(hits, 8) = ray_hit.data();
}

struct Caster {
  Vector centre = {};
  double radius = 0.;
};
// The game's length of a caster: its points stand at sin a = 0, +1/n, -1/n, +2/n, ... with n = radius / 2, rounded up.
float GameLength(const Caster& caster, const Vector& sun, const Vector& across, const Vector& upper, bool* any_under) {
  const int count = static_cast<int>(std::ceil(.5 * caster.radius));
  std::vector<float> angles = {0.f};
  for (int index = 1; index < count; ++index) {
    for (const double sign : {1., -1.}) angles.push_back(static_cast<float>(sign * std::asin(static_cast<double>(index) / count)));
  }
  *any_under = false;
  for (const float angle : angles) {
    Vector point = caster.centre;
    for (size_t axis = 0; axis < 3; ++axis) point[axis] += caster.radius * ((across[axis] * std::sin(angle)) + (upper[axis] * std::cos(angle)));
    *any_under = *any_under || point[1] <= test_ground.Height(point[0], point[2]);
  }
  alignas(16) static std::array<uint8_t, 0x400> battle = {};
  alignas(16) static std::array<uint8_t, 0x100> world = {};
  alignas(16) static std::array<uint8_t, 0x200> physics = {};
  alignas(16) static std::array<uint8_t, 0x80> grid = {};
  At<void*>(battle.data(), 0x20) = world.data();
  At<void*>(world.data(), 0x68) = physics.data();
  At<void*>(physics.data(), 0xf8) = grid.data();
  At<void*>(physics.data(), 0x128) = grid.data();
  At<float>(grid.data(), 0x24) = 1e6f;  // half the map's side
  for (size_t axis = 0; axis < 3; ++axis) {
    At<float>(battle.data(), 0x2cc + (4 * axis)) = static_cast<float>(sun[axis]);
    At<float>(battle.data(), 0x2d8 + (4 * axis)) = static_cast<float>(across[axis]);
    At<float>(battle.data(), 0x2e4 + (4 * axis)) = static_cast<float>(upper[axis]);
  }
  struct AngleList {
    uint32_t capacity = 0;
    uint32_t count = 0;
    const float* values = nullptr;
  } list = {.count = static_cast<uint32_t>(angles.size()), .values = angles.data()};
  std::array<uint64_t, 2> hits = {};
  uint8_t shown = 0;  // the game's debug lines
  std::array<const void*, 3> closure = {nullptr, battle.data(), &shown};
  float length = 0.f;
  LengthCall call = {.angles = &list, .length = &length};
  uint8_t* const stack = call.stack.data();
  At<void*>(stack, 0x60) = reinterpret_cast<uint8_t*>(hits.data()) + 4;
  At<float>(stack, 0x74) = static_cast<float>(caster.centre[1]);
  At<float>(stack, 0x78) = static_cast<float>(caster.centre[2]);
  At<float>(stack, 0x7c) = static_cast<float>(caster.centre[0]);
  At<void*>(stack, 0x80) = &list.count;
  At<void*>(stack, 0x88) = hits.data();
  At<float>(stack, 0x94) = static_cast<float>(caster.radius);
  At<void*>(stack, 0x98) = closure.data();
  At<void*>(stack, 0xa0) = battle.data();
  EnterLengthLoop(&call);
  return length;
}

void TestLengths() {
  WriteJump(GROUND_FUNCTION, reinterpret_cast<void*>(&FakeGround));
  WriteJump(GROUND_RAY_FUNCTION, reinterpret_cast<void*>(&FakeGroundRay));
  WriteJump(LENGTH_LOOP_END, reinterpret_cast<void*>(&LeaveLengthLoop));
  auto* const site = reinterpret_cast<uint8_t*>(uintptr_t{SITES[LABEL_SHADOW_LENGTH_UNDER].address});
  std::array<uint8_t, 7> game_bytes = {};
  std::copy_n(site, game_bytes.size(), game_bytes.data());
  Expect(std::equal(game_bytes.begin(), game_bytes.end(), SITES[LABEL_SHADOW_LENGTH_UNDER].window.data() + SITE_MARGIN), "the site holds the game's store");
  constexpr double HEIGHT = 23.4 * PI / 180.;
  const Vector sun = {-std::cos(HEIGHT), -std::sin(HEIGHT), 0.};
  const Vector across = {0., 0., 1.};
  const Vector upper = {-std::sin(HEIGHT), std::cos(HEIGHT), 0.};
  std::mt19937 random(1221);
  std::uniform_real_distribution<double> unit(-1., 1.);
  int casters = 0;
  int deep = 0;         // casters whose middle lies far enough under flat ground that the outermost points do too
  int deep_lost = 0;    //   of them with 0.1 m as the game leaves them
  int kept = 0;         // casters without a point under the ground
  int boxes = 0;        // casters without a length: the game tests their box
  double least = 1e9;   // the new length as a share of the longest ray of the whole ball's face
  bool same = true;
  for (const double slope : {0., 10.}) {
    for (const auto& [radius, depths] : {std::pair{8., std::array{0., .5, .8}}, std::pair{15., std::array{0., .4, .6}}, std::pair{40., std::array{0., .3, .5}}}) {
      for (const double depth : depths) {
        for (int index = 0; index < 40; ++index) {
          test_ground = MakeGround(slope, &random);
          Caster caster = {.centre = {500. * unit(random), 0., 500. * unit(random)}, .radius = radius};
          caster.centre[1] = test_ground.Height(caster.centre[0], caster.centre[2]) - (depth * radius);
          double needed = 0.;
          for (int ray = 0; ray < 400; ++ray) {
            const std::array<double, 2> place = {unit(random), unit(random)};
            if (std::hypot(place[0], place[1]) >= 1.) continue;
            Vector point = caster.centre;
            for (size_t axis = 0; axis < 3; ++axis) point[axis] += radius * ((across[axis] * place[0]) + (upper[axis] * place[1]));
            needed = std::max(needed, RayToGround(test_ground, point, sun));
          }
          bool any_under = false;
          const float before = GameLength(caster, sun, across, upper, &any_under);
          std::ranges::copy(steady_shadows::POINT_SKIPPED, site);
          const float after = GameLength(caster, sun, across, upper, &any_under);
          std::ranges::copy(game_bytes, site);
          ++casters;
          if (slope == 0. && depth >= .5 * ((radius == 8.) ? 1.6 : (radius == 15.) ? 1.2 : .6)) {
            ++deep;
            deep_lost += ((before == .1f) ? 1 : 0);
          }
          if (!any_under) {
            ++kept;
            same = same && std::bit_cast<uint32_t>(before) == std::bit_cast<uint32_t>(after);
          }
          if (after == 0.f) {
            ++boxes;
          } else if (needed > 0.) {
            least = std::min(least, after / needed);
          }
        }
      }
    }
  }
  std::printf("  shadow lengths by the game's own loop: %d casters, %d without a point under the ground, %d by their box; at least %.3f of the longest ray\n",
              casters, kept, boxes, least);
  Expect(kept > 0 && same, "L1: without a point under the ground the length is the game's, bit for bit");
  Expect(least >= .95, "L2: a point under the ground skipped, a caster's length is 95 % of its longest ray or more");
  std::printf("  %s (planted fault: the game's store back in: 0.1 m for %d of %d deep casters on flat ground)\n", ((deep_lost == deep && deep > 0) ? "CAUGHT" : "MISSED"),
              deep_lost, deep);
  test_ground = {};
  bool any_under = false;
  std::ranges::copy(steady_shadows::POINT_SKIPPED, site);
  Expect(GameLength({.centre = {0., -20., 0.}, .radius = 15.}, sun, across, upper, &any_under) == 0.f && any_under,
         "L4: a caster wholly under the ground keeps length 0: the game tests its box");
  std::ranges::copy(game_bytes, site);
  Expect(deep > 0 && deep_lost == deep, "L3: with the game's store every deep caster on flat ground gets 0.1 m");
}

void TestCode() {
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  Expect(steady_shadows::CheckGameCode(api), "the game's code and widths are the ones read, with both hooks in");
  bool seen = true;
  for (const battle_step::CodeRange& range : steady_shadows::CODE_RANGES) {
    for (const uint32_t offset : {0u, range.length / 2, range.length - 1}) {
      auto* const byte = reinterpret_cast<uint8_t*>(uintptr_t{range.address} + offset);
      *byte ^= 1;
      seen = seen && !steady_shadows::CheckGameCode(api);
      *byte ^= 1;
    }
  }
  Expect(seen, "a changed byte in any range is seen");
}

// The light camera's hook. Planted: the sun out of the view's own copy, which the game's older way does not write.
bool sun_from_view = false;
ATTILA64_GAME_CALL void LightCameraEntry(uint8_t* view, uint8_t* light, const float* corners, const float* rotation, float start,
                                         const float* forward) {
  std::array<float, 9> axes = {};
  std::copy_n(rotation, axes.size(), axes.data());
  for (size_t axis = 0; axis < 3; ++axis) axes[(3 * axis) + 2] = At<float>(view, steady_shadows::VIEW_SUN + (4 * axis));
  SteadyLightCameraEntry(view, light, corners, (sun_from_view ? axes.data() : rotation), start, forward);
}

// The game's per-frame function without the hooks, then with them: off, on, and what may not take the steady form.
void TestGame(const std::array<uint8_t*, 2>& sites) {
  const RecordedCamera& recorded = RECORDED_CAMERAS[0];
  std::array<std::vector<View>, LEVELS> game;
  for (size_t level = 0; level < LEVELS; ++level) game[level] = Record(recorded, level);
  const std::vector<View> game_campaign = Record(recorded, 2, 1);
  Expect(Same(Record(recorded, 2), game[2]), "control: two runs of the game's own function leave the same bytes");
  {
    std::vector<View> changed = game[2];
    changed.back().bytes[steady_shadows::VIEW_LIGHTS + (3 * steady_shadows::LIGHT_BYTES) + 0x154] ^= 1;
    Expect(!Same(changed, game[2]), "control: one changed bit is seen");
  }
  const Moved today = MapsMove(recorded, 2, 1.f);
  std::printf("  the game's form: %.2f texels from a whole number (control)\n", today.exact);
  Expect(today.exact > .1, "control: the game's own maps do not move by whole texels");
  At<uint8_t>(reinterpret_cast<void*>(WARP_SWITCH), 0) = 1;
  const std::vector<View> game_warped = Record(recorded, 2);
  At<uint8_t>(reinterpret_cast<void*>(WARP_SWITCH), 0) = 0;
  const auto warp_is_none = [](View view, uint32_t map) {
    return std::equal(steady_shadows::IDENTITY.begin(), steady_shadows::IDENTITY.end(),
                      &At<float>(view.bytes.data(), steady_shadows::VIEW_LIGHTS + (steady_shadows::LIGHT_BYTES * map) + steady_shadows::LIGHT_WARP));
  };
  Expect(warp_is_none(game[2][0], 0) && !warp_is_none(game_warped[0], 0), "control: the game's warp switch bends its maps");

  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  for (const auto& [label, hook, site] : {std::tuple{LABEL_STEADY_SPLITS, reinterpret_cast<void*>(&SteadySplitsEntry), sites[0]},
                                          std::tuple{LABEL_STEADY_LIGHT_CAMERA, reinterpret_cast<void*>(&LightCameraEntry), sites[1]}}) {
    originals[label] = api.hook(reinterpret_cast<uintptr_t>(site), site, 5, hook);
    Expect(originals[label] != nullptr && *site == 0xe9, "the hook goes in");
  }
  loader = &api;
  TestCode();
  const auto want = [](bool on) {
    if (on) {
      block.core_wanted.fetch_or(CORE_STEADY_SHADOWS);
    } else {
      block.core_wanted.fetch_and(~CORE_STEADY_SHADOWS);
    }
  };
  // T6: off, every byte of the view is the game's, on every frame of the walk; with the switch on but the code not
  // read, and on the campaign map, too.
  Expect((CORE_WANTED_DEFAULT & CORE_STEADY_SHADOWS) == 0 && !steady_shadows::state.on, "off without the add-on, and before the game's start");
  steady_shadows::state.on = true;
  want(false);
  for (size_t level = 0; level < LEVELS; ++level) Expect(Same(Record(recorded, level), game[level]), "T6: off, the view is the game's to the byte");
  want(true);
  steady_shadows::state.on = false;
  Expect(Same(Record(recorded, 2), game[2]), "T6: without the code check the view is the game's to the byte");
  steady_shadows::state.on = true;
  Expect(Same(Record(recorded, 2, 1), game_campaign), "the campaign map's view is the game's to the byte");
  // The smoke's view beside the sun's: kind 0 on every map, so the scene's sun view decides.
  for (const uint32_t sun_kind : {0u, 1u}) {
    View sun = MakeView(2, 1.f, sun_kind);
    sun_view_of_scene = &sun;
    Expect(Same(Record(recorded, 2), game[2]) == (sun_kind == 1),
           "a view without a mark: the game's to the byte where the scene's sun view is the campaign's, else steady");
    sun_view_of_scene = nullptr;
  }

  // On: the form, at every level and size, on every recorded camera; whole texels in the shader's floats.
  bool steady = true;
  for (size_t level = 0; level < LEVELS; ++level) {
    for (const RecordedCamera& camera_of_case : RECORDED_CAMERAS) {
      const Walk walk = MakeWalk(camera_of_case);
      View view = MakeView(level, 1.f);
      for (size_t frame = 0; frame < walk.steps.size(); ++frame) {
        RunFrame(walk, frame, camera_of_case, &view);
        steady = steady && IsSteady(&view, camera_of_case, walk.steps[frame], level, 1.f);
      }
    }
  }
  Expect(steady, "T1: the light cameras the game makes are the form's, on every frame of 29 walks at every level");
  for (const float size_scale : {1.f, 2.f, 4.f}) {
    Moved worst;
    for (size_t level = 0; level < LEVELS; ++level) {
      for (const RecordedCamera& camera_of_case : RECORDED_CAMERAS) {
        const Moved moved = MapsMove(camera_of_case, level, size_scale);
        worst = {.exact = std::max(worst.exact, moved.exact), .shader = std::max(worst.shader, moved.shader)};
      }
    }
    std::printf("  steady maps x %.0f: %.4f texels from a whole number, %.4f in the shader's floats\n", size_scale, worst.exact, worst.shader);
    Expect(worst.shader <= WHOLE_TEXELS_FLOAT, "T2: whole texels in the shader's floats");
  }
  RecordedCamera far_away = recorded;
  far_away.eye = {-3000.f, 60.f, 2900.f};
  const Moved far_moved = MapsMove(far_away, 2, 2.f);
  std::printf("  4 km from the world's middle at 4096: %.4f, %.4f in the shader's floats\n", far_moved.exact, far_moved.shader);
  Expect(far_moved.shader <= WHOLE_TEXELS_FLOAT, "T2: whole texels in the shader's floats, 4 km from the world's middle");
  // Another sun: one near the horizon, one straight above; and the test arm's splits at every level.
  bool other_suns = true;
  for (const auto& [across, height] : {std::pair{24.f, 2.f}, std::pair{200.f, 89.99f}, std::pair{0.f, 90.f}}) {
    At<float>(scene.data(), 0x22f8) = across;
    At<float>(scene.data(), 0x22fc) = height;
    const Walk walk = MakeWalk(recorded);
    View view = MakeView(2, 2.f);
    for (size_t frame = 0; frame < walk.steps.size(); ++frame) {
      RunFrame(walk, frame, recorded, &view);
      other_suns = other_suns && IsSteady(&view, recorded, walk.steps[frame], 2, 2.f);
    }
    std::printf("  the sun's angle %.2f: %.4f of its direction is upright\n", height, At<float>(view.bytes.data(), steady_shadows::VIEW_SUN + 4));
    other_suns = other_suns && MapsMove(recorded, 2, 2.f).shader <= WHOLE_TEXELS_FLOAT;
  }
  Expect(other_suns, "a sun near the horizon and one straight above: the form's light cameras, whole texels");
  At<float>(scene.data(), 0x22f8) = 24.f;
  At<float>(scene.data(), 0x22fc) = SUN_HEIGHT;
  bool arm = true;
  for (size_t level = 0; level < LEVELS; ++level) {
    for (const bool widths : {true, false}) {
      steady_shadows::state.game_widths = widths;
      const Walk walk = MakeWalk(recorded);
      View view = MakeView(level, 2.f);
      RunFrame(walk, 0, recorded, &view);
      game_widths = true;
      // At Medium the two are one: 60 and 240 m.
      arm = arm && IsSteady(&view, recorded, walk.steps[0], level, 2.f) == (widths || level == 0);
      game_widths = false;
    }
  }
  Expect(arm, "the test arm: the maps end where the game's widths end, and only with its key");
  TestReader();
  TestCover();

  // The warp switch bends nothing here.
  At<uint8_t>(reinterpret_cast<void*>(WARP_SWITCH), 0) = 1;
  {
    const Walk walk = MakeWalk(recorded);
    View view = MakeView(2, 1.f);
    RunFrame(walk, 0, recorded, &view);
    Expect(IsSteady(&view, recorded, walk.steps[0], 2, 1.f), "the game's warp switch on: the maps are steady all the same");
  }
  At<uint8_t>(reinterpret_cast<void*>(WARP_SWITCH), 0) = 0;

  // The game's older way (its new_shadows off, the add-on's New Shadows): fixed widths from the near plane on. The maps lie
  // along the scene's sun there too, and by whole texels.
  At<uint8_t>(reinterpret_cast<void*>(STRETCH_SWITCH), 0) = 0;
  At<float>(reinterpret_cast<void*>(WIDTH_SCALE), 0) = 1.f;
  {
    const Walk walk = MakeWalk(recorded);
    const auto along_the_sun = [&] {
      bool along = true;
      for (size_t level = 0; level < LEVELS; ++level) {
        View view = MakeView(level, 1.f);
        for (size_t frame = 0; frame < walk.steps.size(); ++frame) {
          RunFrame(walk, frame, recorded, &view);
          along = along && IsSteady(&view, recorded, walk.steps[frame], level, 1.f, true);
        }
      }
      return along;
    };
    Expect(along_the_sun(), "the game's older way: the maps are steady and lie along the scene's sun");
    sun_from_view = true;
    const bool missed = along_the_sun();
    sun_from_view = false;
    std::printf("  %s (planted fault: the sun out of the view's own copy)\n", (missed ? "MISSED" : "CAUGHT"));
    Expect(!missed, "the game's older way: a sun straight above in place of the scene's is seen");
    Expect(MapsMove(recorded, 2, 1.f).shader <= WHOLE_TEXELS_FLOAT, "the game's older way: whole texels in the shader's floats");
    View view = MakeView(2, 1.f);
    RunFrame(walk, 0, recorded, &view);
    const float* const ends = &At<float>(view.bytes.data(), steady_shadows::VIEW_ENDS);
    Expect(ends[0] == 1.f && ends[1] == 31.f && ends[4] == 781.f
               && At<std::array<float, 3>>(view.bytes.data(), steady_shadows::VIEW_SUN) == std::array{0.f, -1.f, 0.f},
           "control: it was the older way: the widths behind the near plane, and a view that knows no sun");
    At<uint8_t>(reinterpret_cast<void*>(STRETCH_SWITCH), 0) = 1;
    RunFrame(walk, 0, recorded, &view);
    Expect(IsSteady(&view, recorded, walk.steps[0], 2, 1.f),
           "back in the newer way in the same battle: the form's splits on the first frame");
  }

  // The switch turned while the camera stands still, where the game keeps its splits: the second frame is the other form's.
  {
    const Walk walk = MakeWalk(recorded);
    View view = MakeView(2, 1.f);
    View from_start = MakeView(2, 1.f);
    want(false);
    for (int frame = 0; frame < 3; ++frame) RunFrame(walk, 0, recorded, &view);
    want(true);
    const float near_before = At<float>(view.bytes.data(), steady_shadows::VIEW_SPLITS);
    RunFrame(walk, 0, recorded, &view);
    RunFrame(walk, 0, recorded, &view);
    Expect(near_before > 0.f && At<float>(view.bytes.data(), steady_shadows::VIEW_SPLITS) == 0.f && IsSteady(&view, recorded, walk.steps[0], 2, 1.f),
           "turned on while the camera stands: steady on the second frame");
    want(false);
    RunFrame(walk, 0, recorded, &view);
    RunFrame(walk, 0, recorded, &view);
    for (int frame = 0; frame < 3; ++frame) RunFrame(walk, 0, recorded, &from_start);
    Expect(std::equal(&view.bytes[steady_shadows::VIEW_ENDS], &view.bytes[steady_shadows::VIEW_LIGHTS + (4 * steady_shadows::LIGHT_BYTES)],
                      &from_start.bytes[steady_shadows::VIEW_ENDS]),
           "turned off while the camera stands: the game's splits, tiles, planes and light cameras on the second frame");
    want(true);
  }
  // Two maps at the level of four (Two Shadow Cascades Under Rays, with the rays turned off again).
  {
    View view = MakeView(2, 1.f);
    At<uint32_t>(view.bytes.data(), steady_shadows::VIEW_COUNT) = 2;
    const Walk walk = MakeWalk(recorded);
    RunFrame(walk, 0, recorded, &view);
    const float* const ends = &At<float>(view.bytes.data(), steady_shadows::VIEW_ENDS);
    Expect(ends[0] == 0.f && ends[1] == 30.f && ends[2] == 120.f, "two maps at Max: the first two widths' range");
  }
  // One map, or none (the game's Shadows off): the game's own.
  {
    View view = MakeView(2, 1.f);
    At<uint32_t>(view.bytes.data(), steady_shadows::VIEW_COUNT) = 0;
    const Walk walk = MakeWalk(recorded);
    RunFrame(walk, 0, recorded, &view);
    Expect(At<float>(view.bytes.data(), steady_shadows::VIEW_SPLITS) > 0.f, "shadows off: nothing of ours is written");
  }
  // A camera with a flat (orthographic) matrix of its own.
  {
    const Walk walk = MakeWalk(recorded);
    View view = MakeView(2, 1.f);
    RunFrame(walk, 0, recorded, &view);
    RunFrame(walk, 0, recorded, &view);
    const float steady_scale = At<float>(view.bytes.data(), steady_shadows::VIEW_LIGHTS + steady_shadows::LIGHT_PROJECTION);
    At<std::array<float, 16>>(camera.data(), 0xc0) = steady_shadows::IDENTITY;
    At<std::array<float, 16>>(camera.data(), 0x100) = steady_shadows::IDENTITY;
    At<uint8_t>(camera.data(), 0xbc) = 1;
    Frame(&view);
    Expect(At<float>(view.bytes.data(), steady_shadows::VIEW_LIGHTS + steady_shadows::LIGHT_PROJECTION) != steady_scale,
           "a camera without a perspective keeps the game's light camera");
  }
  loader = nullptr;
}

// The built DLL on the game's image. `variant`: which keys and files the start finds, and what must come out.
struct DllCase {
  std::wstring_view name;
  const wchar_t* size_key = nullptr;    // ShadowMapSize
  const wchar_t* steady_key = nullptr;  // SteadyShadowMaps
  bool addon_file = true;
  bool rays = false;  // the add-on's RaysShadowTheSun
  bool dx11 = true;
  bool row_off = false;       // the row's install key at 0
  uint32_t changed_byte = 0;  // before the init
  uint32_t changed_late = 0;  // between the init and the game's start
  float size = 4096.f;        // the maps at Max
  bool automatic = true;      // the block says that Automatic made them bigger
  bool steady = true;
  bool widths = false;  // the test arm's key
};
constexpr std::array<DllCase, 18> DLL_CASES = {{
    {.name = L"first-start"},
    {.name = L"first-start-rays", .rays = true, .size = 2048.f, .automatic = false},
    {.name = L"no-addon", .addon_file = false, .size = 2048.f, .automatic = false},
    {.name = L"zero-steady", .size_key = L"0", .steady_key = L"1", .addon_file = false, .rays = true},
    {.name = L"zero-not-steady", .size_key = L"0", .steady_key = L"0", .size = 2048.f, .automatic = false},
    {.name = L"size-1", .size_key = L"1", .steady_key = L"0", .automatic = false},
    {.name = L"size-2", .size_key = L"2", .steady_key = L"1", .size = 8192.f, .automatic = false},
    {.name = L"size-game", .size_key = L"3", .steady_key = L"1", .size = 2048.f, .automatic = false},
    {.name = L"size-past", .size_key = L"4", .steady_key = L"1", .size = 2048.f, .automatic = false},
    {.name = L"not-dx11", .dx11 = false, .size = 2048.f, .automatic = false},
    {.name = L"row-off", .row_off = true, .size = 2048.f, .automatic = false, .steady = false},
    {.name = L"code", .changed_byte = 0x30e8000, .size = 2048.f, .automatic = false, .steady = false},
    {.name = L"site", .changed_byte = 0x30e65e1, .size = 2048.f, .automatic = false, .steady = false},
    {.name = L"code-late", .changed_late = 0x30e8000, .steady = false},
    {.name = L"loader-refresh", .changed_byte = 0x30e5340},
    {.name = L"widths", .widths = true},
    {.name = L"length-code", .changed_byte = 0xa97d25, .size = 2048.f, .automatic = false, .steady = false},
    {.name = L"length-site", .changed_byte = 0xa97f33, .size = 2048.f, .automatic = false, .steady = false},
}};

int TestDll(const wchar_t* dll_path, std::wstring_view variant) {
  const auto found = std::ranges::find(DLL_CASES, variant, &DllCase::name);
  if (found == DLL_CASES.end()) {
    std::printf("FAIL: no such variant\n");
    return 1;
  }
  const DllCase& test = *found;
  std::array<wchar_t, MAX_PATH> exe = {};
  GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
  const std::wstring folder(exe.data(), std::wstring_view(exe.data()).rfind(L'\\') + 1);
  const std::wstring ini = folder + L"ReShade.ini";
  const std::wstring addon = folder + ADDON_FILE;
  DeleteFileW(ini.c_str());
  DeleteFileW(addon.c_str());
  const auto key = [&](const wchar_t* section, const wchar_t* name, const wchar_t* text) {
    if (text != nullptr) WritePrivateProfileStringW(section, name, text, ini.c_str());
  };
  key(INI_VALUES_SECTION, INI_SHADOW_MAP_SIZE, test.size_key);
  key(INI_VALUES_SECTION, INI_STEADY_SHADOW_MAPS, test.steady_key);
  key(INI_VALUES_SECTION, INI_STEADY_SHADOW_SPLITS, (test.widths ? L"1" : nullptr));
  key(INI_ADDON_SECTION, INI_ADDON_RAYS_SHADOW_THE_SUN, (test.rays ? L"1" : nullptr));
  key(INI_SECTION, ROW_INI_KEYS[ROW_STEADY_SHADOWS], (test.row_off ? L"0" : nullptr));
  if (test.addon_file) {
    CloseHandle(CreateFileW(addon.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
  }
  SetEnvironmentVariableA(tweaks::ROUTE_VARIABLE, (test.dx11 ? "1" : nullptr));
  WriteTweakObjects();
  WriteLoaderGuards();
  if (test.changed_byte != 0) *reinterpret_cast<uint8_t*>(uintptr_t{test.changed_byte}) ^= 1;
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  const int result = plugin.init(&api);
  DeleteFileW(ini.c_str());
  DeleteFileW(addon.c_str());
  const bool row_in = !test.row_off && (test.changed_byte == 0 || test.changed_byte == 0x30e5340);
  Expect(result == 0 && ((plugin.block->rows_applied & RowBit(ROW_STEADY_SHADOWS)) != 0) == row_in
             && ((plugin.block->rows_refused & RowBit(ROW_STEADY_SHADOWS)) != 0) == !row_in
             && (plugin.block->rows_applied & RowBit(ROW_SHADOW_MAP)) != 0,
         "DLL: the row is in, or refused");
  const Site& length_site = SITES[LABEL_SHADOW_LENGTH_UNDER];
  if (test.changed_byte == length_site.address + 3) *reinterpret_cast<uint8_t*>(uintptr_t{test.changed_byte}) ^= 1;
  Expect(std::memcmp(reinterpret_cast<const void*>(uintptr_t{length_site.address}),
                     (row_in ? steady_shadows::POINT_SKIPPED.data() : length_site.window.data() + SITE_MARGIN), length_site.length) == 0,
         "DLL: a point under the ground is skipped, or its site stays the game's");
  for (const SiteLabel label : {LABEL_STEADY_SPLITS, LABEL_STEADY_LIGHT_CAMERA}) {
    const Site& site = SITES[label];
    std::array<uint8_t, 5> game_bytes = {};
    std::copy_n(site.window.data() + SITE_MARGIN, game_bytes.size(), game_bytes.data());
    if (test.changed_byte == site.address + 1) game_bytes[1] ^= 1;
    const auto* const bytes = reinterpret_cast<const uint8_t*>(uintptr_t{site.address});
    Expect(row_in ? *bytes == 0xe9 : std::equal(game_bytes.begin(), game_bytes.end(), bytes),
           "DLL: both hooks go in, or both sites stay the game's");
  }
  // Medium's game size is half of the others'; a size that is written is the same at every level.
  for (const auto& [label, size] : {std::pair{LABEL_SHADOW_SIZE_MAX, test.size}, std::pair{LABEL_SHADOW_SIZE_HIGH, test.size},
                                    std::pair{LABEL_SHADOW_SIZE_MEDIUM, ((test.size == 2048.f) ? 1024.f : test.size)}}) {
    const auto* const sizes = reinterpret_cast<const float*>(uintptr_t{SITES[label].address});
    Expect(sizes[0] == size && sizes[1] == size, "DLL: the maps' size at this start, at each level");
  }
  Expect(((plugin.block->notices.load() & NOTICE_STEADY_MAP_SIZE) != 0) == test.automatic,
         "DLL: the block says whether Automatic wrote it");
  if (test.changed_late != 0) *reinterpret_cast<uint8_t*>(uintptr_t{test.changed_late}) ^= 1;
  plugin.game_started(&api);
  for (const uint32_t changed : {test.changed_byte, test.changed_late}) {
    if (changed != 0 && changed != length_site.address + 3) *reinterpret_cast<uint8_t*>(uintptr_t{changed}) ^= 1;
  }
  game_widths = test.widths;
  Expect(Logged("renodx_attila64: steady shadow maps: ready") == test.steady && Logged("ready, the game's split widths (test)") == test.widths
             && Logged("steady shadow maps: game code differs (0x30e7b52+0x10b2)") == (test.changed_byte == 0x30e8000 || test.changed_late == 0x30e8000),
         "DLL: the row's line at the game's start");
  Expect(((plugin.block->rows_changed.load() & RowBit(ROW_STEADY_SHADOWS)) != 0) == (test.changed_late != 0),
         "DLL: code changed after the init takes the row out of the add-on's offer");
  MakeGame();
  const RecordedCamera& recorded = RECORDED_CAMERAS[3];
  const Walk walk = MakeWalk(recorded);
  View view = MakeView(2, 1.f);
  Expect((plugin.block->core_wanted.load() & CORE_STEADY_SHADOWS) == 0, "DLL: the switch is off without the add-on");
  RunFrame(walk, 0, recorded, &view);
  Expect(!IsSteady(&view, recorded, walk.steps[0], 2, 1.f), "DLL: without the switch the maps are the game's");
  plugin.block->core_wanted.fetch_or(CORE_STEADY_SHADOWS);
  RunFrame(walk, 1, recorded, &view);
  RunFrame(walk, 2, recorded, &view);
  Expect(IsSteady(&view, recorded, walk.steps[2], 2, 1.f) == test.steady, "DLL: with it they are steady, where the row runs");
  for (const std::string& line : log_lines) {
    if (line.find("steady") != std::string::npos || line.find("shadow map") != std::string::npos) std::printf("  %s\n", line.c_str());
  }
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  WerSetFlags(WER_FAULT_REPORTING_NO_UI);
  // A crash in the game's code names its place.
  AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* fault) -> LONG {
    if (fault->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
      std::printf("  access violation: code at %#llx, address %#llx, return address %#llx\n", fault->ContextRecord->Rip,
                  fault->ExceptionRecord->ExceptionInformation[1], *reinterpret_cast<const uint64_t*>(fault->ContextRecord->Rsp));
    }
    return EXCEPTION_CONTINUE_SEARCH;
  });
  TestRecorded();
  TestWholeTexels();
  TestOddSuns();
  if (argc < 2) {
    std::printf("SKIPPED: the game's part of steady_shadows_test needs the game's Linux executable\n%s: %d checks, %d failure(s)\n",
                ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
    return (failures == 0) ? EXIT_SKIPPED : failures;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  if (argc > 4 && std::wstring_view(argv[2]) == L"dll") return TestDll(argv[3], argv[4]);
  MakeGame();
  TestLengths();
  TestGame({reinterpret_cast<uint8_t*>(uintptr_t{SITES[LABEL_STEADY_SPLITS].address}),
            reinterpret_cast<uint8_t*>(uintptr_t{SITES[LABEL_STEADY_LIGHT_CAMERA].address})});
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
