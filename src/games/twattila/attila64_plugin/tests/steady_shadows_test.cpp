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
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "../hooks.hpp"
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

// What decides map `map` of a level for a camera, from the form's own splits.
Split MakeSplit(const Vector& eye, const Vector& forward, const std::array<double, 2>& slopes, const Vector& sun, size_t level,
                uint32_t map, double tile_scale = 1.) {
  std::array<float, 5> ends = {};
  double end = LEVEL_FAR[level];
  for (uint32_t index = LEVEL_MAPS[level]; index > 0; --index, end /= 4.) ends[index] = static_cast<float>(end);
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
constexpr float REACH = 150.f;
constexpr size_t VIEW_BYTES = 0x1b00;
constexpr size_t SCENE_BYTES = 0x2400;
constexpr size_t CAMERA_BYTES = 0x160;
constexpr size_t VIEW_RANGE = 0xcc0;
constexpr size_t VIEW_PLANES = 0x154;

using FrameFn = void(ATTILA64_GAME_CALL*)(uint8_t* view) noexcept;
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
std::array<void*, 0x300> scene_table;
std::array<void*, 0x300> engine_table;
void* engine = engine_table.data();
ATTILA64_GAME_CALL void* FakeMainCamera(void*) noexcept { return camera.data(); }

struct alignas(16) View {
  std::array<uint8_t, VIEW_BYTES> bytes = {};
  bool operator==(const View& other) const { return bytes == other.bytes; }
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
  for (size_t axis = 0; axis < 2; ++axis) {
    At<float>(at, steady_shadows::VIEW_TILE + (4 * axis)) = LEVEL_TILES[level][axis] * size_scale;
  }
  for (size_t map = 0; map < 4; ++map) {
    At<uintptr_t>(at, steady_shadows::VIEW_LIGHTS + (steady_shadows::LIGHT_BYTES * map)) = LIGHT_CAMERA_TABLE;
  }
  return view;
}

void Frame(View* view) { reinterpret_cast<FrameFn>(FRAME_FUNCTION)(view->bytes.data()); }

bool MakeGame() {
  WriteJump(RANGE_FUNCTION, reinterpret_cast<void*>(&FakeRange));
  WriteJump(LIGHTING_FUNCTION, reinterpret_cast<void*>(&FakeLighting));
  WriteJump(0x409c60, reinterpret_cast<void*>(&FakeCopy));
  scene_table[0x58 / 8] = reinterpret_cast<void*>(&FakeMainCamera);
  engine_table[0x6e8 / 8] = reinterpret_cast<void*>(&FakeEngineMode);
  At<void*>(scene.data(), 0) = scene_table.data();
  static void* engine_object = engine_table.data();
  At<void*>(reinterpret_cast<void*>(ENGINE_POINTER), 0) = &engine_object;
  // The sun's two angles in degrees.
  At<float>(scene.data(), 0x22f8) = 24.f;
  At<float>(scene.data(), 0x22fc) = -68.f;
  // What the game's start writes: its splits follow the picture's depth, its blend zone, its reach towards the sun.
  At<uint8_t>(reinterpret_cast<void*>(STRETCH_SWITCH), 0) = 1;
  At<float>(reinterpret_cast<void*>(BLEND_VALUE), 0) = BLEND;
  At<float>(reinterpret_cast<void*>(REACH_VALUE), 0) = REACH;
  return true;
}

void PrintView(View* view) {
  uint8_t* const at = view->bytes.data();
  std::printf("  ends");
  for (size_t index = 0; index < 5; ++index) std::printf(" %.2f", At<float>(at, steady_shadows::VIEW_ENDS + (4 * index)));
  std::printf("  sun %.4f %.4f %.4f  eye %.2f %.2f %.2f\n", At<float>(at, steady_shadows::VIEW_SUN), At<float>(at, steady_shadows::VIEW_SUN + 4),
              At<float>(at, steady_shadows::VIEW_SUN + 8), At<float>(at, steady_shadows::VIEW_EYE), At<float>(at, steady_shadows::VIEW_EYE + 4),
              At<float>(at, steady_shadows::VIEW_EYE + 8));
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  WerSetFlags(WER_FAULT_REPORTING_NO_UI);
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
  MakeGame();
  picture = {.near_end = 6.f, .far_end = 700.f};
  SetCamera({-880.7, 5.5, 442.4}, {-.923, -.369, -.107}, {.882948f, 1.569685f});
  View view = MakeView(2, 1.f);
  Frame(&view);
  PrintView(&view);
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
