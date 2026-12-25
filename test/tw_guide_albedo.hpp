/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ray Reconstruction's two albedo guides in the tests. The bridge has them as R11G11B10_FLOAT; a test of a guides shader's formulas
// binds R16G16B16A16_FLOAT, which its float stores take as well and which keeps every byte value apart, and reads bytes here. A test
// that holds the bytes against a formula of its own binds R32G32B32A32_FLOAT: the card cuts a half, so a value just over a byte's
// middle would read as the byte below.
#pragma once

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace tw_test {

// Floats, whole (`In` = four of them) or half, four a texel, as 8 bits a channel: `Out` a byte (four a texel) or a word (red in its
// lowest byte).
template <typename Out, typename In>
std::vector<Out> AlbedoBytes(const std::vector<In>& texels) {
  std::vector<float> values;
  if constexpr (std::is_same_v<In, std::array<float, 4>>) {
    values.resize(texels.size() * 4);
    std::memcpy(values.data(), texels.data(), values.size() * sizeof(float));
  } else {
    std::vector<uint16_t> halves(texels.size() * sizeof(In) / sizeof(uint16_t));
    std::memcpy(halves.data(), texels.data(), halves.size() * sizeof(uint16_t));
    values.resize(halves.size());
    std::ranges::transform(halves, values.begin(), DirectX::PackedVector::XMConvertHalfToFloat);
  }
  std::vector<uint8_t> bytes(values.size());
  std::ranges::transform(values, bytes.begin(), [](float value) { return static_cast<uint8_t>((std::clamp(value, 0.f, 1.f) * 255.f) + 0.5f); });
  std::vector<Out> packed(bytes.size() / sizeof(Out));
  std::memcpy(packed.data(), bytes.data(), bytes.size());
  return packed;
}

}  // namespace tw_test
