/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Contact shadows (contact_shadows.hpp): Ryse's linear depth as the depth Bend Studio's shadows take (contact_depth.hlsli).
#include "./contact_depth.hlsli"

Texture2D<float> linear_depth : register(t0);  // distance / far
RWTexture2D<float> bend_depth : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  uint2 size;
  bend_depth.GetDimensions(size.x, size.y);
  if (any(id.xy >= size)) return;
  // Not below 0: sss_bend reads a depth under 0 as foliage.
  bend_depth[id.xy] = saturate((1.f - CONTACT_NEAR / max(linear_depth[id.xy], CONTACT_NEAR)) * CONTACT_DEPTH_AT_INFINITY);
}
