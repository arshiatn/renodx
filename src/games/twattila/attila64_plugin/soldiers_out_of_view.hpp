/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "battle_step.hpp"
#include "loader_api.h"
#include "plugin_block.h"

// ROW_SOLDIERS_OUT_OF_VIEW: soldiers outside the picture for the rays, whose shadows, reflections and bounced light can be in
// it.
//
// Before the game poses and draws a soldier it asks the scene which views hold his ball, and one that none holds is dropped:
// the rays then lose him at the picture's edge. NVIDIA's advice is a larger view for what the rays can still meet ("Best
// Practices for Using NVIDIA RTX Ray Tracing (Updated)": cull by an expanded view, distance and size); its form is Donut's
// frustum.grow(distance) (include/donut/core/math/frustum.h:84). A ball grown by the distance against the same planes is the
// same test. The game then poses, packs and draws him with its own code; the card clips him from the picture.
//
// Everything that shares the soldiers' drawing asks this one question: men, riders, horses, elephants and other animals, siege
// engines, carts. Ships and what lies broken ask their own.
namespace twattila::attila64_plugin::soldiers_out_of_view {

// A view's answers.
enum ViewAnswer : uint32_t {
  VIEW_NOT_ASKED = 0,
  VIEW_OUTSIDE = 1,
  VIEW_INSIDE = 2,
  VIEW_CUTS = 3,  // its parts are asked one by one
};

// The game's answer to one question, in its layout.
struct Answer {
  uint32_t all_views = VIEW_NOT_ASKED;  // the largest of the views' answers
  uint32_t main_view = VIEW_NOT_ASKED;
  std::array<uint32_t, 4> shadow_maps = {};
  uint32_t picked_pixel = 0;
  uint32_t added = 0;  // the game neither writes nor reads this word: ADDED for a soldier the reach brought in
  uint64_t view_marks = 0;  // a bit for each view that draws it
  uint8_t held_by_cascades = 0;
  std::array<uint8_t, 7> reserved_end = {};
};
static_assert(sizeof(Answer) == 0x30 && offsetof(Answer, main_view) == 4 && offsetof(Answer, view_marks) == 0x20);
// The soldiers' answer goes on behind it: whether to queue his flat shadow in the game's shadow maps.
inline constexpr size_t ANSWER_FLAT_SHADOW = 0x31;
inline constexpr uint32_t ADDED = 0x44414f53;

// The game's own "Proximity Fading" setting fades a soldier close in front of the camera, by his distance along the view,
// and draws a faded one over the lit picture and not into the G-buffer. A soldier behind the camera has a distance below 0:
// he would be faded away and never reach the rays. For an added one the distance counts as far away; every soldier the
// picture shows keeps the game's fade.
inline constexpr size_t DRAW_ANSWER = 0x2c0;  // the answer in the drawing function's frame, from its rsp at the fade
inline constexpr float NOT_NEAR_METRES = 1e9f;

struct Ball {
  std::array<float, 3> centre = {};
  float radius = 0.f;
};

inline constexpr size_t DISPLAY_BATTLE = 8;
inline constexpr size_t SOLDIER_RADIUS = 0x30;
inline constexpr std::array<size_t, 3> SOLDIER_CENTRE = {0x40, 0x50, 0x60};
inline constexpr size_t PICTURE_FLAGS = 0x11c;
inline constexpr uint8_t PICTURE_FLAT = 0x40;  // drawn as a flat picture: never asked, no meshes

// The hooked question: false drops the soldier.
using QuestionFn = bool(ATTILA64_GAME_CALL*)(void* display, void* soldier, void* picture, const float* camera,
                                             uint8_t* answer) noexcept;
using SceneFn = void*(ATTILA64_GAME_CALL*)(void* battle) noexcept;
using SceneQuestionFn = Answer*(ATTILA64_GAME_CALL*)(Answer* answer, void* scene, const Ball* ball, uint32_t flags,
                                                     const Answer* parent, float shadow_length) noexcept;
inline constexpr uintptr_t BATTLE_SCENE = 0xb97660;
inline constexpr size_t SCENE_QUESTION_SLOT = 0x118 / sizeof(void*);
inline constexpr uint32_t QUESTION_NO_SHADOWS = 0;  // the main view alone

// What the reasoning is about, as FNV-1a (64 bits): the call and what its caller does with the answer, the hooked function
// behind the hook's bytes, the scene's getter, the ball's test against six planes, the ball's constructor (the game's ball
// is `Ball`), the scene's question and its two parts, the question's place in the scene's table (data), and in the drawing
// function the fade before and behind the hook's bytes, where it leaves the fade, and where the answer lies in its frame.
inline constexpr std::array<battle_step::CodeRange, 13> CODE_RANGES = {{
    {.address = 0xa532dc, .length = 0x3a, .hash = 0x96af722344b8096b},
    {.address = 0xa56865, .length = 0x1b6, .hash = 0x41bfba334782f3d7},
    {.address = 0xb97660, .length = 0x10, .hash = 0xb5ef96b32ff08e14},
    {.address = 0x3014550, .length = 0x18a, .hash = 0xac21694001663a23},
    {.address = 0x3035780, .length = 0x22, .hash = 0xbb65d50718cc2478},
    {.address = 0x30b5110, .length = 0x10f, .hash = 0xf3919bff91433ee6},
    {.address = 0x3152400, .length = 0x28b, .hash = 0x437e8eeb8a4fdaff},
    {.address = 0x3303e10, .length = 0xcc, .hash = 0x6afc5f706f20231d},
    {.address = 0x3be7328, .length = 0x8, .hash = 0x9592592841feb640},
    {.address = 0xa56b5b, .length = 0x8c, .hash = 0xd408b2e1cc98c9ba},
    {.address = 0xa56df2, .length = 0xce, .hash = 0x7c8f6b09b68bcf71},
    {.address = 0xa56ec6, .length = 0x24, .hash = 0x2d646ca31988fbd3},
    {.address = 0xa57441, .length = 0xb, .hash = 0x1d28c51f3148609e},
}};
[[nodiscard]] static bool CheckGameCode(const LoaderApi& loader) noexcept {
  return battle_step::CheckCodeRanges(CODE_RANGES, {}, "renodx_attila64: soldiers out of view: game code differs (%#x+%#x)",
                                      loader);
}

struct State {
  std::atomic<bool> start_pending = false;  // the code check held at init and no game start has taken it yet
  bool on = false;                          // from the game's start on, written there on its main thread
};
static State state;

// The hook's work with a reach above 0, on any of the game's threads: reads the soldier and the scene, writes only the
// caller's answer. The game's "yes" also comes from a sun shadow map that holds him, and then he is posed but not drawn in
// the main view, so the main view's part of the answer decides here, not the yes.
[[nodiscard]] static bool Run(QuestionFn original, void* display, void* soldier, void* picture, const float* camera,
                              uint8_t* answer, float reach) noexcept {
  const bool game_said = original(display, soldier, picture, camera, answer);
  auto& views = *reinterpret_cast<Answer*>(answer);
  views.added = 0;  // the caller's stack may still hold the last soldier's
  if ((battle_step::At<uint8_t>(picture, PICTURE_FLAGS) & PICTURE_FLAT) != 0) return game_said;
  if (views.main_view != VIEW_OUTSIDE) return game_said;

  const Ball ball = {
      .centre = {battle_step::At<float>(soldier, SOLDIER_CENTRE[0]), battle_step::At<float>(soldier, SOLDIER_CENTRE[1]),
                 battle_step::At<float>(soldier, SOLDIER_CENTRE[2])},
      .radius = battle_step::At<float>(soldier, SOLDIER_RADIUS) + reach,
  };
  void* const scene = reinterpret_cast<SceneFn>(BATTLE_SCENE)(battle_step::At<void*>(display, DISPLAY_BATTLE));
  Answer grown;
  (*reinterpret_cast<const SceneQuestionFn* const*>(scene))[SCENE_QUESTION_SLOT](&grown, scene, &ball, QUESTION_NO_SHADOWS,
                                                                                nullptr, 0.f);
  if (grown.main_view == VIEW_NOT_ASKED || grown.main_view == VIEW_OUTSIDE) return game_said;

  // Inside, never "cuts": with that a part of his could be asked for by itself, with its own ball that is not grown, and be
  // dropped. The marks of the shadow maps that hold him stay. No flat shadow for one the game had dropped.
  views.all_views = VIEW_INSIDE;
  views.main_view = VIEW_INSIDE;
  views.view_marks |= grown.view_marks;
  views.added = ADDED;
  if (!game_said) {
    answer[ANSWER_FLAT_SHADOW] = 0;
  }
  return true;
}

}  // namespace twattila::attila64_plugin::soldiers_out_of_view
