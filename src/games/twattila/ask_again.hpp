/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <cstdint>

namespace twattila {

// Textures that could not be made (no memory left) are asked for again 60 frames later, then after twice as long each time, up to 64 times
// as long, and said once [NV: dxvk-remix rtx_geometry_initializer.cpp:192-222]. One for each set, beside its size; `= {}` once it was
// made, or when another one is wanted (asked for at once).
struct AskAgain {
  uint64_t at = 0;        // the frame that asks again
  uint32_t failures = 0;  // in a row

  [[nodiscard]] bool Waits(uint64_t frame) const { return failures != 0 && frame < at; }

  // True: the first in a row, to be said.
  bool Failed(uint64_t frame) {
    at = frame + (60u << std::min(failures, 6u));
    ++failures;
    return failures == 1;
  }
};

}  // namespace twattila
