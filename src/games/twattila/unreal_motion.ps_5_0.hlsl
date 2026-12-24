/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The second draw of what the wind moves (unreal_motion.hpp), after dxbc.hpp AddLastPlace's vertex shader: the way from this frame's place to last
// frame's, and the depth of the surface it belongs to (unreal_motion.hlsli reads both).
uint2 main(float4 now : MOTION0, float4 last : MOTION1, float4 position : SV_Position) : SV_Target0 {
  // Behind last frame's camera: none [NV: Donut motion_vectors.hlsli:29-31].
  const float2 motion = (last.w > 0.f ? last.xy / last.w - now.xy / now.w : 0.f);
  const uint2 halves = f32tof16(motion);
  return uint2(halves.x | (halves.y << 16), asuint(position.z));
}
