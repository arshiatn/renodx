/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#ifndef SRC_TWWARHAMMER2_AO_VIEW_HLSLI_
#define SRC_TWWARHAMMER2_AO_VIEW_HLSLI_

// The line-sweep AO's camera (Warhammer, Warhammer II, Troy, Pharaoh: one layout) for the addon's own AO shaders, which
// view_share.hpp doesn't see.
cbuffer camera : register(b0) {
  float4x4 inv_projection : packoffset(c17);
  float4 g_screen_size : packoffset(c27);
  float4 g_viewport_dimensions : packoffset(c29);
}

// The view's part of a texture of `size` texels: below 100% render scale the 3D fills only its top-left corner, and the
// render scale writes that into the camera's viewport (as twattila/bitmask_ssao.hlsli's AoViewScale reads it).
float2 AoViewSize(float2 size) {
  const float2 view = round(size * g_viewport_dimensions.xy / max(g_screen_size.xy, 1.f));
  return all(view >= 1.f) ? min(view, size) : size;
}

#endif  // SRC_TWWARHAMMER2_AO_VIEW_HLSLI_
