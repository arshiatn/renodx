/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Whether a pixel's surface moved by itself: the hybrid's bounced light (rt_gi_bridge.hlsli) and the path tracer
// (rt_rtxdi_pt_bridge.hlsli) ask it, each of its own RAB_Surface (`position`) and with its own words for SURFACE_GAME_MOTION, whether
// `render_motion` holds this frame's motion, its objects' too, and SURFACE_GAME_DEPTH, whether its z holds the change of the view depth.
// Included behind both and behind rt_camera.hlsli, whose SurfaceGone looks from the last frame's surface.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_MOVED_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_MOVED_HLSLI_

// Whether the texel's surface moved by itself since last frame, what Remix has from its objects (hasStaticObjectMotion, the motion
// vector in the world). [OURS OP-010: the test for it, for no object is known here.] The shared motion is over a quarter texel off the
// camera's: across the view, or along it by as many metres as a quarter texel has there, past the half floats' step (2^-10 of it).
bool SurfaceMoved(uint2 texel, RAB_Surface surface) {
  const uint2 pixel = min(texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  const float3 shared_motion = render_motion[pixel].xyz;
  const float2 camera_motion = UnshearedScreen(surface.position, previous_view_projection) - UnshearedScreen(surface.position, view_projection);
  const float camera_change = ClipOf(surface.position, previous_view_projection).w - ClipOf(surface.position, view_projection).w;
  const bool across = any(abs(shared_motion.xy - camera_motion) > 0.25f * (float)bounce_scale);
  const bool along = abs(shared_motion.z - camera_change) > QuarterPixel(surface.position) * (float)bounce_scale + abs(camera_change) / 1024.f;
  return (SURFACE_GAME_MOTION && across) || (SURFACE_GAME_DEPTH && along);
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_MOVED_HLSLI_
