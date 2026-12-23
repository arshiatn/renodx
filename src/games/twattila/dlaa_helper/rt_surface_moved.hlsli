/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Whether a pixel's surface moved by itself: the hybrid's bounced light (rt_gi_bridge.hlsli) and the path tracer (rt_rtxdi_pt_bridge.hlsli)
// ask it, each of its own RAB_Surface (`position`, `normal`) and with its own word for SURFACE_GAME_MOTION: whether `render_motion` holds
// this frame's motion, its objects' too. Included behind both and behind rt_camera.hlsli.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_MOVED_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_MOVED_HLSLI_

// Whether the texel's surface moved by itself since last frame, what Remix has from its objects (hasStaticObjectMotion, the motion
// vector in the world). [OURS: the test for it. No object is known here, and the shared motion has no depth yet (R-2381).] Across
// the view: the shared motion is over a quarter texel off the camera's. Along it: where a still surface was on last frame's screen
// (the four positions around that place blended) the scene lay off this surface's plane by over half the rays' offset, the way
// from the surface to its rays' start. A place without last frame's surface counts as moved.
bool SurfaceMoved(uint2 texel, RAB_Surface surface) {
  const uint2 pixel = min(texel * bounce_scale + bounce_scale / 2u, uint2(width, height) - 1u);
  const float2 camera_motion = UnshearedScreen(surface.position, previous_view_projection) - UnshearedScreen(surface.position, view_projection);
  if (SURFACE_GAME_MOTION && any(abs(render_motion[pixel] - camera_motion) > 0.25f * (float)bounce_scale)) return true;
  const float4 position = positions[pixel];
  const float4 clip = ClipOf(position.xyz, previous_view_projection);
  if (clip.w <= 0.f) return true;
  const float2 place = (clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f) * float2(width, height) - 0.5f;
  const uint2 last = uint2(width, height) - 1u;
  if (any(place < 0.f) || any(place > (float2)last)) return true;
  const uint2 low = uint2(place);
  const uint2 high = min(low + 1u, last);
  const float2 part = frac(place);
  const float3 above = lerp(KeptPosition(low).xyz, KeptPosition(uint2(high.x, low.y)).xyz, part.x);
  const float3 below = lerp(KeptPosition(uint2(low.x, high.y)).xyz, KeptPosition(high).xyz, part.x);
  return !(abs(dot(lerp(above, below, part.y) - position.xyz, surface.normal)) <= 0.5f * SurfaceOffset(position.w));
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SURFACE_MOVED_HLSLI_
