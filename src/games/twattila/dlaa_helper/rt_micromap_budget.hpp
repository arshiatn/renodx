/*
* Copyright (c) 2022-2026, NVIDIA CORPORATION. All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

// The memory that opacity micromaps may hold beside a game, after dxvk-remix a437ee8 rtx_opacity_micromap_manager.cpp:122-257 and .h:57-69
// (OpacityMicromapMemoryManager), her numbers. Without Direct3D (test/tw_full_card).
#pragma once

#include <algorithm>
#include <cstdint>

#include "./rt_full_card.hpp"

namespace twattila::dlaa_helper {

class MicromapBudget {
 public:
  // Once a request, before any array is asked for. `free`: the smaller of now's reading and the last request's end. `system_budget`: what
  // Windows lets this process hold on the card, not the card's size.
  void Update(uint64_t free, uint64_t system_budget, bool low_memory) {
    const double share = double{0.15f} / (low_memory ? 2 : 1);
    const uint64_t most = std::min(static_cast<uint64_t>(share * static_cast<double>(system_budget)), MOST);
    // Between the two marks it stays: others may take memory and give it back without the arrays going and coming.
    if (free < VIDEO_ROOM_FLOOR || free > VIDEO_ROOM_KEPT) {
      budget_ = std::min(free - std::min(VIDEO_ROOM_KEPT, free) + used_, most);
    }
    if (budget_ < LEAST) {
      budget_ = 0;
    }
  }

  // False: no room, nothing is counted; the bake stays listed.
  [[nodiscard]] bool Allocate(uint64_t bytes) {
    if (bytes > budget_ - std::min(used_, budget_)) return false;
    used_ += bytes;
    return true;
  }
  // An array let go of: it counts as used until its memory is back.
  void Release(uint64_t bytes) { leaving_ += bytes; }
  void Returned(uint64_t bytes) {
    leaving_ -= std::min(bytes, leaving_);
    used_ -= std::min(bytes, used_);
  }

  [[nodiscard]] uint64_t Budget() const { return budget_; }
  [[nodiscard]] uint64_t Used() const { return used_; }
  // What has to go yet for the budget to hold.
  [[nodiscard]] uint64_t Over() const {
    const uint64_t staying = used_ - std::min(leaving_, used_);
    return staying - std::min(budget_, staying);
  }

 private:
  static constexpr uint64_t LEAST = uint64_t{128} << 20;
  static constexpr uint64_t MOST = uint64_t{1536} << 20;
  uint64_t budget_ = 0;
  uint64_t used_ = 0;
  uint64_t leaving_ = 0;
};

}  // namespace twattila::dlaa_helper
