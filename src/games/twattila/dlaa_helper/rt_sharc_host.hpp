/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// SHaRC's update grid on the host (rt_d3d12.hpp; test/tw_sharc_update).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace twattila::dlaa_helper {

struct SharcGrid {
  std::array<uint32_t, 2> blocks = {};  // the update's dispatch: a path each
  std::array<float, 2> jitter = {};     // PathConstants::sharc_jitter
};

// A grid of `blocks` over a picture of `size`, and the one place in every block that starts
// its path in `frame`: Halton (2, 3) of (frame mod 128) + 1, half a pixel and a thousandth inside the block's edges [NV:
// dxvk-remix rtx_spatially_hashed_radiance_cache.cpp:203-225, rtx_camera.cpp:209-239].
inline SharcGrid SharcGridOf(uint32_t frame, const std::array<uint32_t, 2>& size, const std::array<uint32_t, 2>& blocks) {
  SharcGrid grid = {.blocks = blocks};
  for (size_t axis = 0; axis < size.size(); ++axis) {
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

// PathConstants::sharc_grid (rt_sharc_update.hlsli reads it): the blocks across and down, how many surfaces a path meets after its first
// (at most 7) and whether the surfaces it adds to the cache are counted.
constexpr uint32_t SharcGridWord(const std::array<uint32_t, 2>& blocks, uint32_t bounces, bool counted) {
  return blocks[0] | (blocks[1] << 13) | (bounces << 26) | (counted ? 0x80000000u : 0u);
}

// The size of the grid while a number of records a frame is asked for (a record: a surface that a path adds to the cache, its first one
// too, a miss not). RTX Remix's rule with its numbers [NV: dxvk-remix a437ee8 rtx_spatially_hashed_radiance_cache.cpp:257-382, .h:98-111]:
// it starts at the largest grid and lets the mean of 16 frames' counts shrink it, or let it grow back.
class SharcTarget {
 public:
  // The blocks of `frame`'s update of a picture of `size`; `records`: the count of the update `age` frames before it, 0 without one.
  std::array<uint32_t, 2> Blocks(uint32_t frame, const std::array<uint32_t, 2>& size, uint32_t target, uint32_t records, uint32_t age) {
    if (frame == frame_ && size == size_ && target == target_) return blocks_;
    constexpr float RECORDS_A_PATH = 1.5f;
    constexpr uint32_t PIXELS_A_BLOCK_SIDE = 128;
    constexpr uint32_t FRAMES = 16;
    const float share = std::min(std::sqrt(static_cast<float>(target) / RECORDS_A_PATH / (static_cast<float>(size[0]) * static_cast<float>(size[1]))), 1.f);
    std::array<uint32_t, 2> least = {};
    std::array<uint32_t, 2> most = {};
    for (size_t axis = 0; axis < size.size(); ++axis) {
      least[axis] = (size[axis] + PIXELS_A_BLOCK_SIDE - 1) / PIXELS_A_BLOCK_SIDE;
      most[axis] = std::clamp(static_cast<uint32_t>(std::ceil(share * static_cast<float>(size[axis]))), least[axis], size[axis]);
    }
    // Hers also goes on over a frame without an update; here a count belongs to its frame, so the next frame starts again.
    const bool restart = size != size_ || target != target_ || frame != frame_ + 1 || records == 0;
    frame_ = frame;
    size_ = size;
    target_ = target;
    if (restart) {
      blocks_ = most;
      start_ = frame;
      mean_ = 0.f;
    } else if (frame - start_ >= age) {  // before it the counts are the last grid's
      const uint32_t counted = frame - start_ - age + 1;
      mean_ += (static_cast<float>(records) - mean_) / static_cast<float>(counted);
      if (counted == FRAMES) {
        const float load = mean_ / static_cast<float>(target);
        const float scale = 1.f / std::sqrt((load < 1.f) ? load * 0.9f : std::max(1.f, load * 0.98f));
        std::array<uint32_t, 2> next = {};
        for (size_t axis = 0; axis < size.size(); ++axis) {
          next[axis] = std::clamp(static_cast<uint32_t>(std::ceil(scale * static_cast<float>(blocks_[axis]))), least[axis], most[axis]);
        }
        start_ = (next != blocks_) ? frame : start_ + 1;  // the same grid: the mean goes on with the last 16
        blocks_ = next;
      }
    }
    return blocks_;
  }
  // The next frame starts again: the cache was emptied, so the paths end elsewhere.
  void Restart() { size_ = {}; }

 private:
  std::array<uint32_t, 2> size_ = {};
  std::array<uint32_t, 2> blocks_ = {};
  uint32_t target_ = 0;
  uint32_t frame_ = 0;
  uint32_t start_ = 0;  // the first frame with this grid, or later while the mean goes on
  float mean_ = 0.f;
};

}  // namespace twattila::dlaa_helper
