/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

#include "battle_step.hpp"
#include "loader_api.h"
#include "plugin_block.h"
#include "sites.h"

// ROW_STEADY_SHADOWS: sun shadow maps whose texels stay where they are in the world while the camera turns and moves.
//
// The game fits each map tightly round what the picture shows of its split, turns it with the camera and bends it (its
// warp): with every step of the camera the texels under a shadow's edge are others, and the edge crawls. The form here
// is NVIDIA's in Donut (CascadedShadowMap.cpp:154-226 SetupForPlanarViewStable, PlanarShadowMap.cpp:115-131
// SetupDynamicDirectionalLightView), the same as Microsoft's advice ("Common Techniques to Improve Shadow Depth Maps",
// Moving the Light in Texel-Sized Increments):
// - The splits end at far / 4^k and the first starts at the camera. The far end is one number for the whole battle (in
//   Donut the caller's): the sum of the game's own widths for its Shadows level, where the game stretches it to what the
//   picture shows. It is counted from the eye, Donut's from the near plane a metre ahead (CascadedShadowMap.cpp:164-168).
// - A map's box is a square round the sphere through its split's eight corners. Its size comes from the projection and
//   the split alone, so it changes only with them. Never from an inverse matrix: the rounding there changes the size a
//   little every frame, and the edges crawl again.
// - The axes across the sun come from the sun alone, and the box's middle is rounded to whole texels along each. The
//   tiles of the game's Medium level are half as wide as they are high, so each axis has its own texel (Donut's size of a
//   map and of a texel are pairs too). No warp.
// - The game's shaders pick a map by the distance and blend two of them (Donut's read the first map whose box holds the
//   place), so a map starts where the game starts to blend into it: NVIDIA's Falcor 4.4 widens its splits by the blend
//   zone for the same reason (CSM.cpp:552-555). The zone's size stays the game's number.
// - Along the sun the box keeps the game's reach towards the sun: Donut's lightSpaceZUp, the caller's number (NVIDIA,
//   "Cascaded Shadow Maps", 2007, Shadow-map generation: the near side goes far enough to hold the occluders). NVIDIA's
//   demo takes half its scene (KickstartRT_Sample_Main.cpp:4178-4179); here the game's fixed bias is a share of the depth
//   range, so a reach of 1200 m would make 18 cm of it near the camera, where 150 m makes 2.7.
//
// Two entry hooks: the splits' ends, and the light's camera of one map. The game culls its casters with that camera,
// draws them with it and hands it to every shader that reads the map, so all three move together. Its own function still
// makes the camera, from our box, and the rows that must be exact to the bit are written after it. The campaign map (its
// smoke's maps too) and a camera without a plain perspective keep the game's form: the campaign's camera stands farther
// from the ground than its shadow range reaches, so a range from the eye would leave the ground without shadows. NVIDIA's
// form for that is Donut's SetupForCubemapView (CascadedShadowMap.cpp:228-281), all maps round one given place, not built.
// The interface's 3D portraits have a light camera of their own class and never come here.
//
// Beside them a patch of one instruction, in from the init on: when a battle starts, the game gives each building, tree and
// siege engine one length, how far its shadow reaches: the longest of some rays along the sun, from points on the upper
// edge of its bounding ball to the ground. A caster is drawn only into the maps whose piece of the view the ball reaches
// when it is drawn out by that length. A point that lies under the ground writes 0.1 m over the longest so far, and the
// outermost points come last: a big part whose middle lies deep in the ground lost its shadow in every map but its own.
// [OURS OP-226: a point under the ground is skipped; reason: the loop and its points are the game's, only the rule is
// published: the DigitalRune engine (BSD) takes the largest of its samples behind a caster as its shadow's length, and the
// safe test where it finds none (OcclusionCulling.fx PSQueryShadowCaster)]. NVIDIA's Donut has no length and tests each
// caster's box against each map's (DrawStrategy.cpp:80, 105; View.cpp:82); the game's length saves draws. Nothing is lost:
// the ground stops the light at such a point, so no shadow lies beyond it, and what lies before it is in the ball. The
// length is the longest of the other points; with none left it stays 0, for which the game makes Donut's test itself.
namespace twattila::attila64_plugin::steady_shadows {

inline constexpr size_t MAP_LIMIT = 4;
inline constexpr double SPLIT_EXPONENT = 4.;  // CascadedShadowMap.h, the default

using Vector = std::array<double, 3>;
[[nodiscard]] static double Dot(const Vector& a, const Vector& b) noexcept {
  return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
}
[[nodiscard]] static Vector Cross(const Vector& a, const Vector& b) noexcept {
  return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
}
[[nodiscard]] static Vector Normalized(const Vector& a) noexcept {
  const double scale = 1. / std::sqrt(Dot(a, a));
  return {a[0] * scale, a[1] * scale, a[2] * scale};
}

// What decides a map's box.
struct Split {
  Vector eye = {};
  Vector forward = {};
  std::array<double, 2> slopes = {};  // half the picture's width and height at a distance of 1
  double start = 0.;                  // along `forward`
  double end = 0.;
  Vector sun = {};                     // the way its light goes
  std::array<double, 2> tile = {};  // texels across and up
};

// A map's box in the light's axes: `centre` across and up lies on whole texels, `along` is the sphere's middle itself.
struct Box {
  Vector right = {};
  Vector up = {};
  Vector sun = {};
  std::array<double, 2> centre = {};
  double along = 0.;
  double radius = 0.;
};

[[nodiscard]] static Box MakeBox(const Split& split) noexcept {
  Box box;
  box.sun = Normalized(split.sun);
  // Straight from above there is no "across the vertical": any fixed axis does.
  box.right = Normalized(
      Cross(box.sun, ((std::abs(box.sun[1]) > 0.9999) ? Vector{0., 0., 1.} : Vector{0., 1., 0.})));
  box.up = Cross(box.sun, box.right);

  // CascadedShadowMap.cpp:195-206.
  const double half_diagonal = std::hypot(split.slopes[0], split.slopes[1]);
  const double length = split.end - split.start;
  const double near_radius = half_diagonal * split.start;
  const double far_radius = half_diagonal * split.end;
  const double middle = std::clamp(
      ((length * length) + (far_radius * far_radius) - (near_radius * near_radius)) / (2. * length), 0., length);
  box.radius = std::hypot(far_radius, length - middle);

  const Vector forward = Normalized(split.forward);
  Vector centre = split.eye;
  for (size_t axis = 0; axis < centre.size(); ++axis) {
    centre[axis] += forward[axis] * (split.start + middle);
  }
  // PlanarShadowMap.cpp:121-126.
  const std::array<double, 2> place = {Dot(centre, box.right), Dot(centre, box.up)};
  for (size_t axis = 0; axis < place.size(); ++axis) {
    const double texel = 2. * box.radius / split.tile[axis];
    box.centre[axis] = std::round(place[axis] / texel) * texel;
  }
  box.along = Dot(centre, box.sun);
  return box;
}

// The game's functions. The light's camera of one map: `corners` are the eight of its split, `rotation` the light's axes
// (three rows, an axis a column, the last one the way the sun's light goes), `start` the split's, `forward` the camera's.
using LightCameraFn = void(ATTILA64_GAME_CALL*)(uint8_t* view, uint8_t* light, const float* corners, const float* rotation,
                                                float start, const float* forward) noexcept;
using SplitsFn = void(ATTILA64_GAME_CALL*)(uint8_t* view) noexcept;
using MainCameraFn = const uint8_t*(ATTILA64_GAME_CALL*)(void* scene) noexcept;
using ProjectionFn = void(ATTILA64_GAME_CALL*)(float* projection, const uint8_t* camera) noexcept;

inline constexpr size_t MAIN_CAMERA_SLOT = 0x58 / sizeof(void*);  // of the scene
inline constexpr size_t PROJECTION_SLOT = 0x1e8 / sizeof(void*);  // of a camera
inline constexpr size_t SCENE_SUN_VIEW = 0x4a0;                    // of the scene: null until the game makes it

// The view that owns a sun shadow map's tiles (the sun's, and the smaller one that smoke is drawn into).
inline constexpr size_t VIEW_SCENE = 0x78;
inline constexpr size_t VIEW_MAP_KIND = 0xb4;  // 0 a battle, 1 the campaign map: of the sun's view only
inline constexpr size_t VIEW_LEVEL = 0xb8;     // 0 Medium, 1 High, 2 Max
inline constexpr size_t VIEW_COUNT = 0xcc;
inline constexpr size_t VIEW_COUNT_BEFORE = 0xd0;  // another number than the count: the splits are made again next frame
inline constexpr size_t VIEW_ENDS = 0xe8;          // the frame's: the first map's start, then each map's end
inline constexpr size_t VIEW_TILE = 0x10c;         // texels across and up
inline constexpr size_t VIEW_LIGHTS = 0x2d8;
inline constexpr size_t LIGHT_BYTES = 0x1d8;
inline constexpr size_t VIEW_SPLITS = 0xc58;  // what the splits function writes: VIEW_ENDS of the frames to come
inline constexpr size_t VIEW_EYE = 0xcec;
// The way the sun's light went when the game last looked for a change. While its older way of the maps runs (new_shadows
// off) nobody writes it: in a battle that began that way it says straight down. The sun is in the axes the game hands over.
inline constexpr size_t VIEW_SUN = 0xe98;

// A light's camera: matrices by rows, a place as a column.
inline constexpr size_t LIGHT_VIEW = 0xc0;
inline constexpr size_t LIGHT_PROJECTION = 0x100;
inline constexpr size_t LIGHT_WARP = 0x154;
inline constexpr size_t LIGHT_WARP_INVERSE = 0x194;
inline constexpr std::array<float, 16> IDENTITY = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f,
                                                   0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};

// The game's widths of the splits in a battle, in metres: a row a level, a number a map.
inline constexpr uintptr_t SPLIT_WIDTHS = 0x3bed2d0;
inline constexpr uint32_t LEVEL_COUNT = 3;

// What the reasoning is about, as FNV-1a (64 bits): the splits function and the light camera's behind the hooks' bytes,
// their one caller, and the widths' table (data). Without the square roots' calls, which the game code row writes, and
// the 16 bytes on each side that the site generator keeps clear of hashed code. The caller's first five bytes are left
// out: the loader's shadow refresh puts its jump there. The first two are the shadow length's: from where a point is found to
// lie under the ground to its store, and from the next point to the loop's end.
inline constexpr std::array<battle_step::CodeRange, 18> CODE_RANGES = {{
    {.address = 0xa97d18, .length = 0x208, .hash = 0x6c746eba561ec4bc},
    {.address = 0xa97f47, .length = 0x109, .hash = 0x593434522c2b6d93},
    {.address = 0x30e5135, .length = 0x1ff, .hash = 0x69958a9143f2b89d},
    {.address = 0x30e5345, .length = 0x712, .hash = 0x9091175a95cbf200},
    {.address = 0x30e5a7c, .length = 0x274, .hash = 0x3656d91f6fa11490},
    {.address = 0x30e5d15, .length = 0x4d, .hash = 0x4bf528d7ee082d96},
    {.address = 0x30e5d87, .length = 0x49, .hash = 0x837122a2ef172783},
    {.address = 0x30e5df5, .length = 0x49, .hash = 0x8dc98e2069ae357f},
    {.address = 0x30e5e63, .length = 0x49, .hash = 0x5fdb15cbcd4b102f},
    {.address = 0x30e5ed1, .length = 0x49, .hash = 0x5d2db90a18e5a0f3},
    {.address = 0x30e5f3f, .length = 0x19e, .hash = 0x894ca97867087b2d},
    {.address = 0x30e6102, .length = 0x4db, .hash = 0xec839eefba3fb7cc},
    {.address = 0x30e65e5, .length = 0x119c, .hash = 0x0621fca00ed5dde1},
    {.address = 0x30e77a6, .length = 0x23, .hash = 0x3a718786bc479cbd},
    {.address = 0x30e77ee, .length = 0x268, .hash = 0xcb81f859f5fbc5b7},
    {.address = 0x30e7a7b, .length = 0xb2, .hash = 0xadd705c7de139683},
    {.address = 0x30e7b52, .length = 0x10b2, .hash = 0x12892eec78fd2213},
    {.address = 0x3bed2d0, .length = 0x30, .hash = 0xd5c7a4e6305c4bb9},
}};
[[nodiscard]] static bool CheckGameCode(const LoaderApi& loader) noexcept {
  return battle_step::CheckCodeRanges(CODE_RANGES, {}, "renodx_attila64: steady shadow maps: game code differs (%#x+%#x)",
                                      loader);
}

// What the site of a point under the ground gets in place of its store: a no-op of the same seven bytes.
inline constexpr std::array<uint8_t, 7> POINT_SKIPPED = {0x0f, 0x1f, 0x80, 0x00, 0x00, 0x00, 0x00};
static_assert(SITES[LABEL_SHADOW_LENGTH_UNDER].length == POINT_SKIPPED.size());

struct State {
  bool game_widths = false;                 // the test arm INI_STEADY_SHADOW_SPLITS, written at init
  std::atomic<bool> start_pending = false;  // the code check held at init and no game start has taken it yet
  bool on = false;                          // from the game's start on, written there on its main thread
};
static State state;

// Whether `view` gets the steady form now: the row's code is the game's, the add-on asks for it, and the maps are a
// battle's. The scene's sun view says which: the smoke's view carries no mark of its own.
[[nodiscard]] static bool Wanted(uint8_t* view, uint32_t core_wanted) noexcept {
  if (!state.on || (core_wanted & CORE_STEADY_SHADOWS) == 0) return false;
  auto* const sun_view = battle_step::At<uint8_t*>(battle_step::At<uint8_t*>(view, VIEW_SCENE), SCENE_SUN_VIEW);
  const uint32_t count = battle_step::At<uint32_t>(view, VIEW_COUNT);
  return sun_view != nullptr && battle_step::At<uint32_t>(sun_view, VIEW_MAP_KIND) == 0
         && battle_step::At<uint32_t>(view, VIEW_LEVEL) < LEVEL_COUNT && count >= 2 && count <= MAP_LIMIT;
}

// The first map's start and each map's end (CascadedShadowMap.cpp:181-222; in the test arm the game's widths one behind
// the other), as the view keeps them: count + 1 numbers.
[[nodiscard]] static std::array<float, MAP_LIMIT + 1> SteadySplits(uint8_t* view) noexcept {
  const uint32_t count = std::min(battle_step::At<uint32_t>(view, VIEW_COUNT), uint32_t{MAP_LIMIT});
  const auto* const widths =
      reinterpret_cast<const float*>(SPLIT_WIDTHS) + (MAP_LIMIT * battle_step::At<uint32_t>(view, VIEW_LEVEL));
  double end = 0.;
  for (const float width : std::span(widths, count)) end += width;
  std::array<float, MAP_LIMIT + 1> ends = {};
  for (uint32_t map = count; map > 0; --map) {
    ends[map] = static_cast<float>(end);
    end = (state.game_widths ? end - widths[map - 1] : end / SPLIT_EXPONENT);
  }
  return ends;
}

// The splits hook's work.
static void RunSplits(SplitsFn original, uint8_t* view, uint32_t core_wanted) noexcept {
  original(view);
  if (!Wanted(view, core_wanted)) return;
  const std::array<float, MAP_LIMIT + 1> splits = SteadySplits(view);
  std::copy_n(splits.data(), battle_step::At<uint32_t>(view, VIEW_COUNT) + 1, &battle_step::At<float>(view, VIEW_SPLITS));
}

// The light camera hook's work.
static void RunLightCamera(LightCameraFn original, uint8_t* view, uint8_t* light, const float* corners, const float* rotation,
                           float start, const float* forward, uint32_t core_wanted) noexcept {
  const size_t map = static_cast<size_t>(light - (view + VIEW_LIGHTS)) / LIGHT_BYTES;
  const bool wanted = Wanted(view, core_wanted);
  // The game keeps its splits while the camera stands still: when the row went on or off since they were made, it makes
  // them again next frame (its own way after a change of the count). One frame has the one form's splits in the other's
  // boxes, which hold them all the same.
  if (map == 0 && battle_step::At<uint32_t>(view, VIEW_LEVEL) < LEVEL_COUNT) {
    const std::array<float, MAP_LIMIT + 1> steady = SteadySplits(view);
    if (std::equal(steady.begin(), steady.begin() + 2, &battle_step::At<float>(view, VIEW_SPLITS)) != wanted) {
      battle_step::At<uint32_t>(view, VIEW_COUNT_BEFORE) = UINT32_MAX;
    }
  }
  // A perspective by rows: the slopes' inverses on the diagonal, and the depth as the last coordinate.
  std::array<float, 16> projection = {};
  if (wanted && map < MAP_LIMIT) {
    void* const scene = battle_step::At<void*>(view, VIEW_SCENE);
    const uint8_t* const camera = (*reinterpret_cast<const MainCameraFn* const*>(scene))[MAIN_CAMERA_SLOT](scene);
    (*reinterpret_cast<const ProjectionFn* const*>(camera))[PROJECTION_SLOT](projection.data(), camera);
  }
  if (!(projection[0] > 0.f && projection[5] > 0.f && projection[14] == 1.f && projection[15] == 0.f)) {
    original(view, light, corners, rotation, start, forward);
    return;
  }

  const auto vector = [](const float* values) { return Vector{values[0], values[1], values[2]}; };
  const auto* const tile = &battle_step::At<float>(view, VIEW_TILE);
  const Box box = MakeBox({
      .eye = vector(&battle_step::At<float>(view, VIEW_EYE)),
      .forward = vector(forward),
      .slopes = {1. / projection[0], 1. / projection[5]},
      .start = start,
      .end = (&battle_step::At<float>(view, VIEW_ENDS))[map + 1],
      .sun = {rotation[2], rotation[5], rotation[8]},
      .tile = {tile[0], tile[1]},
  });
  std::array<float, 9> box_rotation = {};
  std::array<float, 24> box_corners = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    box_rotation[(3 * axis) + 0] = static_cast<float>(box.right[axis]);
    box_rotation[(3 * axis) + 1] = static_cast<float>(box.up[axis]);
    box_rotation[(3 * axis) + 2] = static_cast<float>(box.sun[axis]);
    for (size_t corner = 0; corner < 8; ++corner) {
      const auto side = [&](size_t bit) { return ((corner & bit) != 0) ? box.radius : -box.radius; };
      box_corners[(3 * corner) + axis] = static_cast<float>((box.right[axis] * (box.centre[0] + side(1)))
                                                            + (box.up[axis] * (box.centre[1] + side(2)))
                                                            + (box.sun[axis] * (box.along + side(4))));
    }
  }
  original(view, light, box_corners.data(), box_rotation.data(), start, forward);

  // The game took the box's middle and size back from the corners, each rounded: across and up they are written as they
  // are, so that they are the same number in every frame that has the same box.
  auto* const light_view = &battle_step::At<float>(light, LIGHT_VIEW);
  auto* const light_projection = &battle_step::At<float>(light, LIGHT_PROJECTION);
  for (size_t axis = 0; axis < 2; ++axis) {
    light_view[(4 * axis) + 3] = static_cast<float>(-box.centre[axis]);
    std::fill_n(light_projection + (4 * axis), 4, 0.f);
    light_projection[5 * axis] = static_cast<float>(1. / box.radius);
  }
  std::ranges::copy(IDENTITY, &battle_step::At<float>(light, LIGHT_WARP));
  std::ranges::copy(IDENTITY, &battle_step::At<float>(light, LIGHT_WARP_INVERSE));
}

}  // namespace twattila::attila64_plugin::steady_shadows
