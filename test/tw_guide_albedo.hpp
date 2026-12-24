/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray Reconstruction's two albedo guides in the tests. The bridge has them as R11G11B10_FLOAT; a test of a guides shader's formulas
// binds R16G16B16A16_FLOAT, which its float stores take as well and which keeps every byte value apart, and reads bytes here.
#pragma once

#include <DirectXPackedVector.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace tw_test {

// Half floats, four a texel, as 8 bits a channel: `Out` a byte (four a texel) or a word (red in its lowest byte).
template <typename Out, typename In>
std::vector<Out> AlbedoBytes(const std::vector<In>& texels) {
  std::vector<uint16_t> halves(texels.size() * sizeof(In) / sizeof(uint16_t));
  std::memcpy(halves.data(), texels.data(), halves.size() * sizeof(uint16_t));
  std::vector<uint8_t> bytes(halves.size());
  std::ranges::transform(halves, bytes.begin(), [](uint16_t half) {
    return static_cast<uint8_t>((std::clamp(DirectX::PackedVector::XMConvertHalfToFloat(half), 0.f, 1.f) * 255.f) + 0.5f);
  });
  std::vector<Out> packed(bytes.size() / sizeof(Out));
  std::memcpy(packed.data(), bytes.data(), bytes.size());
  return packed;
}

}  // namespace tw_test
