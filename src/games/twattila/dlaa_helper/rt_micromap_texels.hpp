/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

// Which of a leaf mesh's triangles get a micromap: RTX Remix's rule, for the processor's bakes, as rt_omm_uvs.cs_6_5.hlsl has it
// for the graphics card's (test/tw_omm_uvs compares the two). A bake reads every texel a micro-triangle covers, so a triangle
// whose texture coordinates run over a lot of texels can hold the card for seconds.
// [NV: RTX Remix rtx_opacity_micromap_manager.cpp:820-863 calculateNumTexelsPerMicroTriangle, :957-986; MIT]
namespace twattila::dlaa_helper {

// RtxOptions.md: conservativeEstimation.maxTexelTapsPerMicroTriangle ("64 as a safer cap. 512 has been found to cause a timeout").
inline constexpr float TEXELS_A_MICRO_TRIANGLE = 64.f;
// RtxOptions.md: conservativeEstimation.minValidOMMTrianglesInMeshPercentage: a mesh with fewer such triangles gets no micromaps.
inline constexpr float KEPT_TRIANGLES_SHARE = 0.75f;
// A refused triangle's three corners in the bake: (-3, -3) as halves, no area, so no texels to go through.
inline constexpr uint32_t COLLAPSED_CORNER = 0xC200C200u;
// In the card's count of kept triangles: a corner of the bake was severed (rt_omm_uvs.cs_6_5.hlsl).
inline constexpr uint32_t KEPT_SEVERED = 0x80000000u;
inline constexpr uint32_t MICROMAP_UNKNOWN_OPAQUE = 0xFFFFFFFCu;  // D3D12's special micromap index -4: the alpha test decides

// Whether a triangle (a packed half UV a corner) has at most that many texels in a micro-triangle at the bake's finest level.
inline bool WithinTexelBudget(std::span<const uint32_t, 3> packed, uint32_t level, uint32_t texels) {
  const auto uv = [&](size_t corner, uint32_t axis) {
    return DirectX::PackedVector::XMConvertHalfToFloat(static_cast<DirectX::PackedVector::HALF>(packed[corner] >> (16u * axis)));
  };
  std::array<float, 2> span = {};
  for (uint32_t axis = 0; axis < 2; ++axis) {
    const float first = uv(0, axis);
    float low = first;
    float high = first;
    for (size_t corner = 0; corner < 3; ++corner) {
      const float place = uv(corner, axis);
      if (!(std::fabs(place) <= 65504.f)) return false;  // infinite, or no number
      // The triangle's first micro-triangle: the others have its size.
      const float micro = first + ((place - first) / static_cast<float>(1u << level));
      low = std::min(low, micro);
      high = std::max(high, micro);
    }
    span[axis] = std::floor(high * static_cast<float>(texels) + 0.501f) - std::floor(low * static_cast<float>(texels) - 0.501f) + 1.f;
  }
  return std::round(span[0] * span[1]) <= TEXELS_A_MICRO_TRIANGLE;
}

inline bool EnoughTrianglesKept(uint32_t kept, uint32_t triangles) {
  return static_cast<float>(kept) >= KEPT_TRIANGLES_SHARE * static_cast<float>(triangles);
}

// The refused triangles' corners in `packed` (three a triangle) collapsed; how many triangles are kept.
inline uint32_t CollapseTriangles(std::span<uint32_t> packed, uint32_t level, uint32_t texels) {
  uint32_t kept = 0;
  for (size_t corner = 0; corner + 3 <= packed.size(); corner += 3) {
    const std::span<uint32_t, 3> triangle = packed.subspan(corner).first<3>();
    if (WithinTexelBudget(triangle, level, texels)) {
      ++kept;
    } else {
      std::ranges::fill(triangle, COLLAPSED_CORNER);
    }
  }
  return kept;
}

}  // namespace twattila::dlaa_helper
