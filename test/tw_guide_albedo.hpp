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
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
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

// Ray Reconstruction's own diffuse albedo guide where a surface gives off `light` (rr_specular.hlsli RrGlowAlbedo, then
// RrDiffuseAlbedo), in doubles: RTXPT's lines one by one [NV: RTXPT 303b408 PathTracerHandleHit.hlsli:381; DenoisingGuidesBaker.hlsl
// :355-357, :475-479, :489-495; Utils.hlsli:97-102].
inline std::array<double, 3> GlowAlbedo(const std::array<double, 3>& diffuse, const std::array<double, 3>& light, const std::array<double, 3>& specular) {
  const auto average = [](const std::array<double, 3>& colour) { return (colour[0] + colour[1] + colour[2]) / 3.; };
  std::array<double, 3> stable = {};
  for (size_t channel = 0; channel < 3; ++channel) stable[channel] = std::isnan(light[channel]) ? 0. : std::clamp(light[channel], 0., 65504.);
  const double brightest = std::max({1e-7, stable[0], stable[1], stable[2]});
  for (double& value : stable) value = std::sqrt(value * (brightest / (brightest + 1.)) / brightest);
  const double stable_average = average(stable);
  const double weight = stable_average / (average(diffuse) + std::sqrt(stable_average) + 1e-7);
  std::array<double, 3> guide = {};
  for (size_t channel = 0; channel < 3; ++channel) {
    const double grey_mixed = (0.8 * stable[channel]) + (0.2 * 0.5);
    guide[channel] = std::max(diffuse[channel] + ((grey_mixed - diffuse[channel]) * weight), 0.);
  }
  if (average(guide) + average(specular) < 0.0001) {
    for (double& value : guide) value += 0.0001;
  }
  return guide;
}

// Lights for it: ordinary, none, a channel below 0 (a glow shader's own subtraction), not a number, without end.
constexpr std::array<std::array<float, 4>, 5> GLOW_LIGHTS = {{{0.5f, 0.25f, 0.125f, 0.f},
                                                              {},
                                                              {-0.1f, 0.5f, 0.f, 0.f},
                                                              {std::numeric_limits<float>::quiet_NaN(), 0.5f, 0.f, 0.f},
                                                              {std::numeric_limits<float>::infinity(), 0.5f, 0.f, 0.f}}};

}  // namespace tw_test
