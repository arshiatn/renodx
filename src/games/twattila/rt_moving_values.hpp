/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "./dlaa_bridge.h"

namespace twattila {

// Where the add-on writes the corners' values of a frame's moving draws: a frame behind the one before it, round one buffer, so that a ray
// in last frame's scene still finds that frame's [NV: RTX Remix rtx_scene_manager.cpp:702-730, two buffers in turn; here one, whose halves
// are as large as the frames are]. A frame of more than half of it writes over the last one's: the helper sees it (MovingValueRanges).
class MovingValueRing {
 public:
  static constexpr uint32_t ROOM = dlaa_bridge::RT_MOVING_VALUES;

  // The first place of a draw's `corners`, which stand in a row; none: this frame has no room left for them.
  [[nodiscard]] std::optional<uint32_t> Find(uint32_t corners) const {
    if (wrapped_) return (corners <= first_ - next_) ? std::optional(next_) : std::nullopt;
    if (corners <= ROOM - next_) return next_;
    const bool frame_empty = taken_ == 0;
    return (corners <= (frame_empty ? ROOM : first_)) ? std::optional(0u) : std::nullopt;
  }
  // Whether they would follow the frame's last ones: a surface's draws say one first place for all.
  [[nodiscard]] bool GoesOn(uint32_t corners) const { return Find(corners) == next_; }

  // Find's place, taken. The caller has asked whether there is one: D3D11 stops every target when one is full.
  uint32_t Take(uint32_t corners) {
    const uint32_t place = Find(corners).value_or(0u);
    if (taken_ == 0) {
      first_ = place;
    } else if (place < next_) {
      wrapped_ = true;
    }
    next_ = place + corners;
    taken_ += corners;
    return place;
  }
  void EndFrame() {
    first_ = next_;
    taken_ = 0;
    wrapped_ = false;
  }
  // This frame's corners.
  [[nodiscard]] uint32_t Taken() const { return taken_; }

 private:
  uint32_t first_ = 0;  // where this frame began
  uint32_t next_ = 0;
  uint32_t taken_ = 0;
  bool wrapped_ = false;  // it went on from the buffer's start
};

// The helper's side: whether the values that the last trace's moving draws had still stand under this one's.
class MovingValueRanges {
 public:
  // A draw of this trace, whether its surface is taken or not: its values are written.
  void Add(uint32_t first, uint32_t corners) {
    const uint32_t end = first + corners;
    stand_ = stand_ && std::ranges::none_of(last_, [&](const Range& last) { return first < last.end && last.first < end; });
    if (!now_.empty() && now_.back().end == first) {
      now_.back().end = end;
    } else {
      now_.push_back({.first = first, .end = end});
    }
  }
  void EndTrace() {
    last_ = std::exchange(now_, {});
    stand_ = true;
  }
  // The buffer itself went.
  void Lose() { stand_ = false; }
  [[nodiscard]] bool Stand() const { return stand_; }

 private:
  struct Range {
    uint32_t first = 0;
    uint32_t end = 0;
  };
  std::vector<Range> last_;
  std::vector<Range> now_;
  bool stand_ = false;
};

}  // namespace twattila
