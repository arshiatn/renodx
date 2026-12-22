/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC's update grid on the host (rt_d3d12.hpp; test/tw_sharc_update).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace twattila::dlaa_helper {

struct SharcGrid {
  std::array<uint32_t, 2> blocks = {};  // the update's dispatch: a path each
  std::array<float, 2> jitter = {};     // PathConstants::sharc_jitter
};

// The blocks of `downscale` x `downscale` render pixels of a picture of `size`, and the one place in every block that starts
// its path in `frame`: Halton (2, 3) of (frame mod 128) + 1, half a pixel and a thousandth inside the block's edges [NV:
// dxvk-remix rtx_spatially_hashed_radiance_cache.cpp:203-225, rtx_camera.cpp:209-239].
inline SharcGrid SharcGridOf(uint32_t frame, const std::array<uint32_t, 2>& size, uint32_t downscale) {
  SharcGrid grid;
  for (size_t axis = 0; axis < size.size(); ++axis) {
    grid.blocks[axis] = (size[axis] + downscale - 1) / downscale;
    const uint32_t base = (axis == 0 ? 2u : 3u);
    double place = 0.0;
    double fraction = 1.0;
    for (uint32_t index = (frame % 128u) + 1u; index != 0; index /= base) {
      fraction /= base;
      place += fraction * (index % base);
    }
    const double inner = ((0.5 + 0.001) / size[axis]) * grid.blocks[axis];
    grid.jitter[axis] = static_cast<float>(inner + ((1.0 - (2.0 * inner)) * place));
  }
  return grid;
}

}  // namespace twattila::dlaa_helper
