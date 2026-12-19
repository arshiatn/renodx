/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <array>
#include <cstddef>

namespace twattila {

// What a D3D11 context's Get calls write into consecutive slots: the references they add released with it.
template <typename T, size_t COUNT>
struct BoundSlots : std::array<T*, COUNT> {
  BoundSlots() : std::array<T*, COUNT>{} {}
  ~BoundSlots() {
    for (T* object : *this) {
      if (object != nullptr) {
        object->Release();
      }
    }
  }
  BoundSlots(const BoundSlots&) = delete;
  BoundSlots& operator=(const BoundSlots&) = delete;
};

}  // namespace twattila
