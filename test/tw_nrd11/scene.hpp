/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "nrd_settings.hpp"

// What the D3D11 side (tests.cpp) and the D3D12 side (helper.cpp) both play.
namespace scene {

constexpr float FRAME_MS = 16.66f;

enum class Signal : uint32_t { DIFFUSE_SH, SPECULAR, SPECULAR_SH };
constexpr std::array<const char*, 3> SIGNAL_NAMES = {"diffuse SH", "specular", "specular SH"};
constexpr std::array<nrd::Denoiser, 3> DENOISERS = {nrd::Denoiser::REBLUR_DIFFUSE_SH, nrd::Denoiser::REBLUR_SPECULAR, nrd::Denoiser::REBLUR_SPECULAR_SH};
// Each signal's inputs, then its outputs (the plain specular has one of each).
constexpr std::array<std::array<nrd::ResourceType, 4>, 3> RESOURCES = {{
    {nrd::ResourceType::IN_DIFF_SH0, nrd::ResourceType::IN_DIFF_SH1, nrd::ResourceType::OUT_DIFF_SH0, nrd::ResourceType::OUT_DIFF_SH1},
    {nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST, nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST, nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST,
     nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST},
    {nrd::ResourceType::IN_SPEC_SH0, nrd::ResourceType::IN_SPEC_SH1, nrd::ResourceType::OUT_SPEC_SH0, nrd::ResourceType::OUT_SPEC_SH1},
}};
constexpr uint32_t Outputs(Signal signal) { return (signal == Signal::SPECULAR) ? 1u : 2u; }

struct Play {
  Signal signal = Signal::DIFFUSE_SH;
  std::array<uint32_t, 2> textures = {};
  bool moves = false;          // the camera
  bool screen_motion = false;  // a texture of motion, and a walker
  uint32_t frames = 0;
  std::array<uint32_t, 2> judged = {};  // frames whose outputs are handed out
  bool motion_depth = false;            // Run is told that the motion's z holds the change of the view depth
  bool ahead = false;                   // the walker is before the camera, at one place in the last frame, not on his way across
  float ahead_step = 0.f;               // his way along z in a frame, then
  float depth_sign = 1.f;               // of the motion's z
  bool world_motion = false;            // the motion is metres in the world, NRD's 3D form
  uint32_t seed = 0;                    // of the rays
};

// The walker's place in Play::ahead's last frame: his front 5.2 m before the still camera.
constexpr float AHEAD_X = -0.45f;
constexpr float AHEAD_Z = 0.4f;

// scene.hlsl's.
struct Constants {
  std::array<float, 4> right;
  std::array<float, 4> up;
  std::array<float, 4> forward;
  std::array<float, 4> eye;
  std::array<std::array<float, 4>, 3> last_rows;
  std::array<float, 2> drawn_jitter;
  std::array<uint32_t, 2> rect;
  std::array<uint32_t, 2> textures;
  uint32_t frame;
  uint32_t signal;
  float walker;
  float walker_step;
  uint32_t screen_motion;
  float fill;
  float walker_z;
  float walker_z_step;
  float depth_sign;
  float world_motion;
};

// A frame's camera: its rows (clip = dot(place, row)) for places from its own eye, without the jitter.
struct Camera {
  std::array<float, 16> rows = {};
  std::array<float, 3> eye = {};
  std::array<float, 3> right = {};
  std::array<float, 3> up = {};
  std::array<float, 3> forward = {};
  std::array<float, 2> scale = {};
  std::array<float, 2> drawn_jitter = {};  // over the rect, x right, y down
};

inline float Dot(const std::array<float, 3>& a, const std::array<float, 3>& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

inline Camera CameraAt(const Play& play, uint32_t frame, const std::array<uint32_t, 2>& rect) {
  const float time = play.moves ? static_cast<float>(frame) : 0.f;
  const float yaw = 0.05f + (0.006f * time);
  constexpr float PITCH = -0.12f;
  Camera camera = {
      .eye = {(0.05f * time) - 0.4f, 2.4f + (0.01f * time), (0.06f * time) - 5.f},
      .right = {std::cos(yaw), 0.f, -std::sin(yaw)},
      .forward = {std::sin(yaw) * std::cos(PITCH), std::sin(PITCH), std::cos(yaw) * std::cos(PITCH)},
      .scale = {1.7f * static_cast<float>(play.textures[1]) / static_cast<float>(play.textures[0]), 1.7f},
  };
  const auto& [x, y, z] = camera.forward;
  camera.up = {(y * camera.right[2]) - (z * camera.right[1]), (z * camera.right[0]) - (x * camera.right[2]), (x * camera.right[1]) - (y * camera.right[0])};
  for (size_t axis = 0; axis < 3; ++axis) {
    camera.rows[axis] = camera.scale[0] * camera.right[axis];
    camera.rows[4 + axis] = camera.scale[1] * camera.up[axis];
    camera.rows[8 + axis] = camera.forward[axis];
    camera.rows[12 + axis] = camera.forward[axis];
  }
  camera.rows[11] = -0.5f;
  const auto halton = [](uint32_t index, uint32_t base) {
    float value = 0.f;
    float share = 1.f;
    for (; index != 0; index /= base) {
      share /= static_cast<float>(base);
      value += share * static_cast<float>(index % base);
    }
    return value;
  };
  camera.drawn_jitter = {(halton((frame % 32) + 1, 2) - 0.5f) / static_cast<float>(rect[0]), (halton((frame % 32) + 1, 3) - 0.5f) / static_cast<float>(rect[1])};
  return camera;
}

inline Constants ConstantsAt(const Play& play, uint32_t frame, const std::array<uint32_t, 2>& rect, float fill) {
  const Camera now = CameraAt(play, frame, rect);
  const Camera last = CameraAt(play, (frame == 0) ? 0 : (frame - 1), rect);
  constexpr float STEP = 0.05f;
  Constants made = {
      .right = {now.right[0], now.right[1], now.right[2], now.scale[0]},
      .up = {now.up[0], now.up[1], now.up[2], now.scale[1]},
      .forward = {now.forward[0], now.forward[1], now.forward[2], 0.f},
      .eye = {now.eye[0], now.eye[1], now.eye[2], 0.f},
      .drawn_jitter = now.drawn_jitter,
      .rect = rect,
      .textures = play.textures,
      .frame = frame + (play.seed * 4096u),
      .signal = static_cast<uint32_t>(play.signal),
      .walker = ((play.screen_motion && !play.ahead) ? (-2.f + (STEP * static_cast<float>(frame))) : (play.ahead ? AHEAD_X : -2.f)),
      .walker_step = ((play.screen_motion && !play.ahead) ? STEP : 0.f),
      .screen_motion = play.screen_motion ? 1u : 0u,
      .fill = fill,
      .walker_z = (play.ahead ? (AHEAD_Z - (play.ahead_step * static_cast<float>(play.frames - 1 - frame))) : 9.f),
      .walker_z_step = (play.ahead ? play.ahead_step : 0.f),
      .depth_sign = play.depth_sign,
      .world_motion = play.world_motion ? 1.f : 0.f,
  };
  for (size_t row = 0; row < made.last_rows.size(); ++row) {
    const float* const from = &last.rows[(row == 2) ? 12 : (row * 4)];
    made.last_rows[row] = {from[0], from[1], from[2], -Dot({from[0], from[1], from[2]}, last.eye)};
  }
  return made;
}

inline nrd::ReblurSettings Settings(Signal signal, uint32_t frames_since_reset) {
  return twattila::NrdRadianceSettings(twattila::NrdFps(FRAME_MS), frames_since_reset, 1.f, false, twattila::NRD_LIGHT_SECONDS,
                                       (signal == Signal::SPECULAR) ? 1.f : twattila::NRD_RESOLVED_LOBE_FACTOR);
}

// helper.dll's: `play` through Nrd12, a new device each. `pixels`: the judged frames' outputs, RGBA16F, frame by frame; `commons`: what NRD
// was told in each frame; `ms`: the median of Run's time on the card over the last half of the frames.
using HelperPlay = bool(const char* folder, const Play* play, uint16_t* pixels, nrd::CommonSettings* commons, double* ms);

}  // namespace scene
