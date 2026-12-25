/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numbers>

// Camera cuts: a frame whose camera jumped from the last frame's, so the anti-aliasing / upscaler / Ray
// Reconstruction / frame generation history no longer belongs to it. The games give no cut flag (but Attila 64's battles,
// by its plugin: NoteEngineCut below), so the cut is told from the two cameras' poses, on the host, before the frame's
// requests: every vendor wants it set on the first frame after the jump [NV: DLSS Programming Guide 310.9.16 3.13 Scene
// Transitions; DLSS-RR Integration Guide 3.8; DLSS-FG NVSDK_NGX_DLSSG_Parameter_Reset; Streamline
// ProgrammingGuide.md:1207-1208 Constants::reset] [REF: FidelityFX SDK 2.4.0 super-resolution-upscaler.md:279-283,
// frame-interpolation-api.md:346; XeSS-SR developer guide :360-362; XeSS-FG developer guide :883-893]. Plain C++ (no D3D): the add-on's NoteCamera and test/tw_camera_cut both call Test.
namespace twattila::camera_cut {

// This frame's main view cut from the last frame's: anti_aliasing.hpp's NoteCamera sets it at the frame's first sight of
// the main view's camera (the game's AO draw or the first sun light draw, before any pass that keeps a history reads it),
// its Update clears it at each present.
// Every history starts again on it as on a gap: TAA, the upscalers, Ray Reconstruction and frame generation (Apply), and
// the add-on's own (the AO filter, the reflections' resolve, the Light Bounce, the particle history) [NV: DLSS
// Programming Guide 310.9.16 3.13: every temporal history resets on the cut's first frame]. One flag for the frame: a
// decision made later (Apply, after the tone mapper) comes after those passes ran.
inline std::atomic_bool frame_cut = false;
// A cut no trace request has told the helper yet (rt_core.hpp's RT_DI_RESET): one seen only after its frame's trace, or in a
// frame without one, goes with the next.
inline std::atomic_bool untold_cut = false;

// Metres the camera may move in one frame before it can be a cut [OURS: particle_history's 25 m reused; NVIDIA RTX Remix
// uses 300 game units (RtCamera::isCameraCut, rtx.uniqueObjectDistance), UE 100 m (CameraTranslationThreshold)].
constexpr float MOVE_LIMIT = 25.f;
// The same in this frame's world units (a campaign unit 25 m, a battle's 1 m): anti_aliasing.hpp's Update sets it at each
// present from the bridge's metres per unit; NoteCamera and the particle history read it.
inline std::atomic<float> move_limit = MOVE_LIMIT;
// Any of the camera's axes (right, up, forward) turned more than 45 degrees in one frame [REF, adapted: UE
// IsLargeCameraMovement, BaseEngine.ini CameraRotationThreshold=45, which UE applies to occlusion queries; RTX Remix
// has no rotation test]. Right and up cover the roll.
constexpr float TURN_LIMIT_COSINE = 0.70710678f;
// The speed guard: a move or turn over its limit is a cut only when its rate (per second) is more than this many times
// the higher of the last two tested frames' [OURS: Remix and UE use a fixed limit alone; Total War's camera speeds span
// orders of magnitude (zoom height, the campaign's smaller world, 10-240 fps), so a fixed limit alone either misses
// jumps or fires on fast pans. Continuous motion keeps its rate, a teleport jumps it]. Named edge: a second jump within
// two frames of a cut, not over this many times the first one's rate, is not told (the cut frame's rate is kept so a held
// fast motion is one cut, not one a frame). And a pan that starts over the limit is one cut, at its first frame (from
// rest there is no rate to compare).
constexpr float RATE_RATIO = 4.f;

// A camera's world position and axes (the view matrix's rows 0-2: right, up, forward; any uniform scale).
struct Pose {
  std::array<float, 3> position = {};
  std::array<std::array<float, 3>, 3> axes = {};
};

// The last two tested frames' rates per second (cut frames' too) and the last test's seconds; {} = from rest (after a
// frame that was not tested: the limits alone decide).
struct Tracker {
  std::array<float, 2> move_rates = {};
  std::array<float, 2> turn_rates = {};
  float seconds = 0.f;
};

struct Measure {
  float move = 0.f;
  float turn_degrees = 0.f;
  bool cut = false;
};

// Whether `current` is a cut from `previous`, `seconds` (> 0) after the last test. The translation test's form is
// RTX Remix's (the camera origin's distance against a limit [NV: RTX Remix rtx_camera.cpp RtCamera::isCameraCut, MIT;
// no code taken]); the rotation test UE's [REF: UE IsLargeCameraMovement]; the guard ours (above). The rates are kept
// on every call, the cut frame's too, so a held fast motion is one cut, not one a frame. The span is the longer of
// this and the last test's seconds: the game's camera step may use the frame before's time, so a hitch frame (more
// distance in a longer frame) does not look like a jump.
[[nodiscard]] inline Measure Test(const Pose& previous, const Pose& current, float seconds, float move_limit,
                                  Tracker* tracker) {
  assert(seconds > 0.f);
  const auto dot = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  };
  std::array<float, 3> moved = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    moved[axis] = current.position[axis] - previous.position[axis];
  }
  float least_cosine = 1.f;
  for (size_t axis = 0; axis < 3; ++axis) {
    const auto& before = previous.axes[axis];
    const auto& now = current.axes[axis];
    least_cosine = std::min(least_cosine, dot(before, now) / std::sqrt(dot(before, before) * dot(now, now)));
  }
  // Rounding can put a cosine just outside [-1, 1].
  const float turn_degrees = std::acos(std::clamp(least_cosine, -1.f, 1.f)) * (180.f / std::numbers::pi_v<float>);
  const float move = std::sqrt(dot(moved, moved));
  const float span = std::max(seconds, tracker->seconds);
  const float move_rate = move / span;
  const float turn_rate = turn_degrees / span;
  const float move_recent = std::max(tracker->move_rates[0], tracker->move_rates[1]);
  const float turn_recent = std::max(tracker->turn_rates[0], tracker->turn_rates[1]);
  const bool cut = (move > move_limit && move_rate > RATE_RATIO * move_recent)
                   || (least_cosine < TURN_LIMIT_COSINE && turn_rate > RATE_RATIO * turn_recent);
  tracker->move_rates = {move_rate, tracker->move_rates[0]};
  tracker->turn_rates = {turn_rate, tracker->turn_rates[0]};
  tracker->seconds = seconds;
  return {.move = move, .turn_degrees = turn_degrees, .cut = cut};
}

// The camera of the last trace of a host whose anti-aliasing sees the frame's camera only after the trace, or not at all
// (Ryse with anti-aliasing Off, Shogun 2 with the game's own DLSS): rt_core.hpp Host::cut_at_trace.
struct TraceCamera {
  Pose pose;
  Tracker tracker;
  std::chrono::steady_clock::time_point time;
  uint64_t frame = UINT64_MAX;  // none
};
// The last such trace began with a cut: the engine's own word for it, where that comes later in the frame, is the same cut.
inline std::atomic_bool trace_cut = false;

// Such a host's cut, told before its trace reads a history [NV: dxvk-remix rtx_context.cpp:423, before every pass that is
// given it (:444, :1965 NRD, :2024 DLSS)]. `last`: the host's own. frame_cut stays as it is, only NoteCamera's
// hosts clear it at the present.
inline void NoteTraceCamera(uint64_t frame, std::chrono::steady_clock::time_point now, const Pose& pose, TraceCamera* last) {
  if (last->frame == frame) return;
  // After frames without a trace: against the last camera known [NV: RTX Remix rtx_camera.cpp:126-128], from rest (the limits alone
  // decide). SHaRC's cache is emptied by a told cut alone, not by the gap.
  const bool joined = last->frame != UINT64_MAX && last->frame + 1 == frame;
  Tracker rest;
  if (!joined) last->tracker = {};
  if (last->frame != UINT64_MAX
      && Test(last->pose, pose, std::max(std::chrono::duration<float>(now - last->time).count(), 1e-6f),
              move_limit.load(std::memory_order_relaxed), (joined ? &last->tracker : &rest))
             .cut) {
    untold_cut.store(true, std::memory_order_relaxed);
  }
  trace_cut.store(untold_cut.load(std::memory_order_relaxed), std::memory_order_relaxed);
  last->pose = pose;
  last->time = now;
  last->frame = frame;
}

// The engine's own word for a cut (Attila 64's battles: attila64_plugin_link.hpp OnCameraCut), NVIDIA's form: the
// application says that the frame before has no connection to the current one, on that very frame [NV: Streamline
// ProgrammingGuide.md:1207-1208; DLSS Programming Guide 310.9.16 3.13]. The word holds for the frame whose number it
// carries alone, and it stands beside the limit, either one is a cut [NV: RTX Remix a437ee8c rtx_camera.cpp:117-128
// invalidateViewHistory, isViewHistoryInvalidated]. It comes from the game's code on the thread that draws, before
// the frame's draw calls, in a callback that may take no lock.
// This frame's number for that callback: anti_aliasing.hpp's Update stores its own (the low 32 bits) where it raises it.
inline std::atomic<uint32_t> frame_number = 0;
// The newest word not taken yet, in one value: its frame's number (high half) and its thread's id (low half, never 0);
// 0: none. Two in one frame are one cut.
inline std::atomic<uint64_t> engine_cut = 0;

// What the engine's word is for the frame whose camera is seen now; the numbers stand in the log of NoteCamera.
enum class EngineCut : uint8_t {
  NONE = 0,
  CUT = 1,
  STILL = 2,         // the camera stands where it was: the frames are connected, no cut
  OTHER_FRAME = 3,   // told in another frame: not used
  OTHER_THREAD = 4,  // told on another thread than the one that draws: not used
};
// The most a camera that stands where it was differs from the last drawn one (metres, degrees): then the two frames
// are connected, and the flag's own meaning is no [NV: Streamline ProgrammingGuide.md:1207-1208]. [OURS: the check and
// its two numbers; reason: the game raises its word for a new camera at the same view too, and no source gives a
// number; 0.1 degrees is above float32 rounding, at most 0.03 for a view rebuilt from its place and target]
constexpr float STILL_MOVE = 0.01f;
constexpr float STILL_TURN_DEGREES = 0.1f;

// What the engine said with its word, for the log of NoteCamera alone: no decision reads it. Each thread keeps its own
// newest, so the thread that draws reads its own whole, without a lock.
struct EngineJump {
  uint32_t serial = 0;  // the jumps so far, this one included; 0: none
  std::array<float, 3> place = {};
  std::array<float, 3> target = {};
};
inline thread_local EngineJump engine_jump = {};

inline void NoteEngineCut(uint32_t thread, const EngineJump& jump = {}) {
  engine_jump = jump;
  engine_cut.store((uint64_t{frame_number.load(std::memory_order_relaxed)} << 32) | thread, std::memory_order_relaxed);
}

// Takes the engine's word at the frame's first sight of the main view's camera. `measure`: Test's of this frame, in
// world units of `metres_per_unit`; null after a gap (no last drawn camera to compare with: the word stands).
[[nodiscard]] inline EngineCut TakeEngineCut(uint32_t frame, uint32_t thread, const Measure* measure, float metres_per_unit) {
  const uint64_t told = engine_cut.exchange(0, std::memory_order_relaxed);
  if (told == 0) return EngineCut::NONE;
  if (static_cast<uint32_t>(told >> 32) != frame) return EngineCut::OTHER_FRAME;
  if (static_cast<uint32_t>(told) != thread) return EngineCut::OTHER_THREAD;
  if (measure != nullptr && measure->move * metres_per_unit < STILL_MOVE && measure->turn_degrees < STILL_TURN_DEGREES) {
    return EngineCut::STILL;
  }
  return EngineCut::CUT;
}

}  // namespace twattila::camera_cut
