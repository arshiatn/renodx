/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun as a light of the direct-light memory (R-2545): a point of its disk from the memory's uv, the solid ray (RTXDI's
// RAB_GetConservativeVisibility) and the exact ray of one point (V, its colour and the smoke). SunPixelAt and SunSeen are
// the function form of rt_sun_pixel.hlsli's text: a change there belongs here too, and test/tw_rt_sun_light/sun_seen_cs.hlsl
// compares the two at every pixel. Not shared text: that file has to compile to the bytes it has (its "Deviation U2").
// For ONE ray a pixel, all points of the disk from the pixel's one place: with Ray Tracing at Output Resolution rt_sun_pixel
// starts each of its rays from a place of its own.
// Its includer has rt_scene.hlsli, rt_camera.hlsli and rt_sun.hlsli first and has called SceneRayFlags().

#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_LIGHT_HLSLI_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_LIGHT_HLSLI_

// The direction to the point `uv` of the sun's disk around `centre`, evenly over it: rt_sun_pixel.hlsli's.
float3 SunLightPoint(float3 centre, float2 uv) {
  return (sun_cone > 0.f) ? normalize(centre + DiskPoint(centre, sun_cone, uv)) : centre;
}

// What a pixel's sun rays take (their start: rt_camera.hlsli PixelSunStart).
struct SunPixel {
  float4 position;  // StartPlace's
  float3 normal;  // the depth's, at the pixel's drawn place
  uint sheet;  // the cloth or sail it shows, with Banners Without Self-Shadows (NO_SHEET)
  uint card;   // the flat soldier it shows (NO_CARD): his own card of the sun's is passed over
  bool near_grass;
};

SunPixel SunPixelAt(int2 pixel, float4 position, bool near_grass) {
  SunPixel result;
  result.position = StartPlace(position);
  result.normal = SurfaceNormal(pixel, position);
  result.sheet = NO_SHEET;
  result.card = (geo_normals[pixel] == TEXEL_FLAT_SOLDIER) ? SoldierCardAt(position, position.xyz - sun[uint2(1, 0)].xyz) : NO_CARD;
  result.near_grass = near_grass;
  if ((flags & SHEETS_UNSELFED) != 0u && (flags & SHEETS_MET) != 0u) {
    sun_cards_only = true;  // the drawn surface itself is looked for
    result.sheet = ShownSheet(position);
    sun_cards_only = false;
  }
  return result;
}

// The solid ray: "if unsure, assume the light is visible"; see-through and cut-out things are left out (cloth is built not
// opaque). [NV: RTXDI RAB_VisibilityTest.hlsli GetConservativeVisibility]
// `origin`: the kept start of the surface whose drawn triangle is `face` (rt_scene.hlsli RayStart).
// `last` (LAST_SCENE_PASS alone): the same ray in the last trace's scene [NV: RTXDI FullSample the same file, :71-77].
// CONTROL_SUN_SOLID_ALL (tests): cloth and leaves block too. Must fail A-8c.
#if defined(LAST_SCENE_PASS)
bool SunSeenConservative(float3 origin, float3 direction, DrawnFace face, bool last = false) {
#else
bool SunSeenConservative(float3 origin, float3 direction, DrawnFace face) {
#endif
#if defined(CONTROL_SUN_SOLID_ALL)
  sun_cards_only = true;
  const bool blocked = Occluded(origin, direction, 1.0e4f, NO_GRASS_SMOKE);
  sun_cards_only = false;
  return !blocked;
#else
  RayDesc ray;
  ray.Origin = LightRayStart(origin, face, direction);
  ray.Direction = direction;
  ray.TMin = RayBegin(face, REUSE_RAY_OFFSET);
  ray.TMax = 1.0e4f;
#if defined(LAST_SCENE_PASS)
  if (last) ray.Origin -= trace_step.xyz;  // that scene stands from its own trace's eye (0: none)
#endif
  SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) solid;
#if defined(LAST_SCENE_PASS)
  if (last) {
    solid.TraceRayInline(scene_previous, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
  } else {
    solid.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
  }
#else
  solid.TraceRayInline(scene, RAY_FLAG_NONE, NO_GRASS_SMOKE, ray);
#endif
  solid.Proceed();
  return solid.CommittedStatus() != COMMITTED_TRIANGLE_HIT;
#endif
}

// The exact ray of one point of the disk from `start` (PixelSunStart, or the start the memory keeps for the pixel): V (leaves,
// cloth, grass, smoke) and, with Coloured Shadows, `colour`, the colour the light took on its way (1: none). `smoke`: the
// smoke's part of V. `t_min`: PixelSunStart's.
float SunSeen(SunPixel pixel, float3 start, float3 direction, out float3 colour, out float smoke, float t_min = 0.f) {
  colour = 1.f;
  smoke = 1.f;
  sun_tint = 1.f;
  sun_cards_only = true;  // SmokeTransmittance below asks the flat soldiers' own cards, turned to the sun
  float seen = SunRay(start, direction, NO_GRASS_SMOKE, ((flags & SHEETS_UNSELFED) != 0u) ? pixel.sheet : NO_SHEET, t_min).x;
  sun_cards_only = false;
  colour = sun_tint;
  if (seen > 0.f && pixel.near_grass) {
    RayDesc ray;
    ray.Origin = start;
    ray.Direction = direction;
    ray.TMin = min(GRASS_SELF_SURFACE_OFFSETS * SurfaceOffset(StartDistance(pixel.position)), GRASS_SELF_REACH);
    ray.TMax = min(GRASS_SHADOW_HEIGHT / max(direction.y, 1.0001413e-3f), GRASS_SHADOW_REACH);
    SCENE_QUERY(RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) grass;
    grass.TraceRayInline(scene, scene_ray_flags, GRASS, ray);
    uint candidates = 0u;
    while (grass.Proceed()) {
      if (++candidates > MAX_CANDIDATES) {
        grass.Abort();
      } else if (CANDIDATE_PASSES(grass)) {
        grass.CommitNonOpaqueTriangleHit();
      }
    }
    if (grass.CommittedStatus() == COMMITTED_TRIANGLE_HIT) seen = 0.f;
  }
  if (seen > 0.f) {
    start_card = pixel.card;
    smoke = SmokeTransmittance(start, direction, 1.0e4f);
    start_card = NO_CARD;
  }
  return seen * smoke;
}

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SUN_LIGHT_HLSLI_
