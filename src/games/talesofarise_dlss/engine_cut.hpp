/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

// Camera cuts by Unreal's own word, from the View's constants: the pass that asks first in the frame knows it.
namespace talesofarise::dlss {

// The View's rows of PreViewTranslation, PrevTranslatedWorldToClip and PrevPreViewTranslation (TranslatedWorldToClip is its
// first four).
struct CutRows {
  uint32_t pre_view_translation;
  uint32_t previous_translated_world_to_clip;
  uint32_t previous_pre_view_translation;
};
constexpr CutRows UE421_CUT_ROWS = {.pre_view_translation = 62, .previous_translated_world_to_clip = 83, .previous_pre_view_translation = 105};
// Four rows more after WorldToClip (rows 4 to 7): ClipToPrevClip at 118 and the jitter at 122, 4.21's at 114 and 118.
constexpr CutRows UE423_CUT_ROWS = {.pre_view_translation = 66, .previous_translated_world_to_clip = 87, .previous_pre_view_translation = 109};

// The last camera one asker saw and the one before it, as the View held them.
struct CutWatch {
  std::array<float, 20> camera = {};
  std::array<float, 20> previous_camera = {};
};

// On a cut (also a time reset or a very large camera movement) UE makes this frame's camera, jitter included, its previous
// one and drops its TAA's history (Tales of Arise, exe+0x1A873C9-0x1A87756). Otherwise the previous camera is the last frame's
// (another jitter, or a still camera without jitter: then the same as the last frame's own). A paused world keeps an old
// previous camera, which can match by chance: unchanged since the last frame.
inline bool EngineCut(std::span<const std::array<float, 4>> view, const CutRows& rows, CutWatch* last) {
  const auto camera_of = [&view](uint32_t matrix, uint32_t translation) {
    std::array<float, 20> camera = {};
    std::memcpy(camera.data(), view[matrix].data(), 64);
    std::memcpy(camera.data() + 16, view[translation].data(), 12);
    return camera;
  };
  const auto camera = camera_of(0, rows.pre_view_translation);
  const auto previous_camera = camera_of(rows.previous_translated_world_to_clip, rows.previous_pre_view_translation);
  const bool cut = previous_camera == camera && camera != last->camera && previous_camera != last->previous_camera;
  *last = {.camera = camera, .previous_camera = previous_camera};
  return cut;
}

}  // namespace talesofarise::dlss
