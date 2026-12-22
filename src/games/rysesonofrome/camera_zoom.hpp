/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cmath>
#include <cstdint>

// The camera's zoom in the upscalers' motion (0x52594501). All of the game's motion - its TAA's camera, moving objects, blended
// hair - projects last frame's view with THIS frame's projection. NVIDIA's motion is the place in last frame's own picture
// (DLSS Programming Guide 3.6.1; RTXCR RtxcrHairGuide.md, matWorldToClipPrev), and frame generation gets that camera beside it
// (ClipToPrevClip), so the two disagreed: 15 pixels a frame at 4K's edge while the view narrows from 55 to 45 degrees in half
// a second.
namespace rysesonofrome {

// Last frame's projection scales over this frame's, across and up: a place there = the middle + (the game's - the middle) x
// this. Of two world -> clip matrices without jitter (row by row, row 3 of unit length; a symmetric projection).
inline std::array<float, 2> CameraZoom(const std::array<float, 16>& previous, const std::array<float, 16>& current) {
  std::array<float, 2> zoom;
  for (uint32_t axis = 0; axis < 2; ++axis) {
    const auto scale = [axis](const std::array<float, 16>& m) {
      const float* row = m.data() + (axis * 4);
      return std::sqrt((row[0] * row[0]) + (row[1] * row[1]) + (row[2] * row[2]));
    };
    zoom[axis] = scale(previous) / scale(current);
  }
  return zoom;
}

}  // namespace rysesonofrome
