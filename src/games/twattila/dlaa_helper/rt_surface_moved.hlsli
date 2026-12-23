/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Whether a pixel's surface moved by itself across the view: the hybrid's bounced light (rt_gi_bridge.hlsli) and the path tracer
// (rt_rtxdi_pt_bridge.hlsli) ask it, each of its own RAB_Surface (`position`) and with its own word for SURFACE_GAME_MOTION: whether
// `render_motion` holds this frame's motion, its objects' too. Included behind both and behind rt_camera.hlsli, whose SurfaceGone sees
// the way along the view.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_MOVED_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_MOVED_HLSLI_

// Whether the texel's surface moved by itself since last frame, what Remix has from its objects (hasStaticObjectMotion, the motion
// vector in the world). [OURS OP-010: the test for it. No object is known here, and the shared motion has no depth yet (R-2381).] The
// shared motion is over a quarter texel off the camera's.
bool SurfaceMoved(uint2 texel, RAB_Surface surface) {
  const uint2 pixel = min(texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  const float2 camera_motion = UnshearedScreen(surface.position, previous_view_projection) - UnshearedScreen(surface.position, view_projection);
  return SURFACE_GAME_MOTION && any(abs(render_motion[pixel] - camera_motion) > 0.25f * (float)bounce_scale);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_MOVED_HLSLI_
