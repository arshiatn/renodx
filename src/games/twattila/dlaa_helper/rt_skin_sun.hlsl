/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The sun on skin, in colour, under Ray Reconstruction (Coloured Skin Shadows): the light that leaves a pixel's skin went in at a point
// beside it, and the sun's ray leaves from there with that point's colour weight [NV: NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:488 and
// RaytracingShared.hlsli:1322-1351; RTXCR 9db7dd3 subsurface.hlsli:310-446; RTX Remix a437ee8 rtxcr_material.slangh:140-190]. One point
// a pixel and frame, as all three; Ray Reconstruction takes the noise.
// A dispatch of its own after the trace, into a texture of its own: the matte light alone reads it, in the game's skin shader
// (screen_space_shadows.hpp SKIN_READ). The highlight, water and particles keep the pixel's own ray (rt_sun_pixel.hlsli).
// The point is taken to the screen: positions and guide_normals say what stands there [NV: RTXCR 9db7dd3 RtxcrSssGuide.md step 3.2,
// "trace a ray or project to screen space"]. The light at the point stays the pixel's, only its shadow moves [OURS OP-397: the light
// is the game's own formula].
// Build (build.ps1): a plain .hlsl, the add-on's CMake glob builds every *.cs_6_5.hlsl here without the define of its twin.
#include "./rt_scene.hlsli"
#include "./rt_camera.hlsli"
#include "./rt_sun.hlsli"
#include "./rt_sun_light.hlsli"
#include "./rt_skin_point.hlsli"
#include "../material_id.hlsli"

Texture2D<float4> guide_normals : register(t12);  // a: material_id.hlsli's marks
// rgb: weight x what the sun sends through / SKIN_SUN_UNIT, a 1: skin; 0 elsewhere (today's grey shadow there).
RWTexture2D<unorm float4> skin_sun : register(u192);

// The weights go up to 1 over the smallest colour's share: 8 holds every skin but a near pure red one (0.3 % of its blue is cut) and one
// painted blue (2 % of its red) [OURS OP-563: NVIDIA's go into a float texture]. The skin shader's patch multiplies it back
// (screen_space_shadows.hpp Patch).
static const float SKIN_SUN_UNIT = 8.f;
// How far (metres) from the drawn point the skin that its pixel shows may lie, else another man behind it would count [OURS OP-565: the
// screen has no ray whose length NVIDIA's numbers could be: RTX Remix's is 2 x the material's largest radius, rtxcr_material.slangh:182,
// NRD-Sample's has no end, RaytracingShared.hlsli:1341]. 9,997 of 10,000 drawn points lie nearer to their pixel, at any skin colour.
static const float SKIN_ENTRY_REACH = 0.1f;

// CONTROL_SKIN_SUN_ALL=<times> (test/tw_skin_sun/plays.py: the recorded takes are older than the marks): every surface is skin that the sun
// lights, its profile that many times as wide.
#if defined(CONTROL_SKIN_SUN_ALL)
static const float SKIN_SCALE = CONTROL_SKIN_SUN_ALL;
bool Marked(uint2 pixel, float mark) { return any(guide_normals[pixel].xyz != 0.f); }
#else
static const float SKIN_SCALE = 1.f;
bool Marked(uint2 pixel, float mark) { return GuideHas(guide_normals[pixel].a, mark); }
#endif

// The pixel that shows the skin at `beside`, turned from the sun too [NV: RaytracingShared.hlsli:1343], or `pixel` itself where none is there.
uint2 SkinPixelAt(uint2 pixel, float3 beside, out bool found) {
  found = false;
  const float4 clip = ClipOf(beside, view_projection);
  if (!(clip.w > 0.f)) return pixel;
  const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f + PictureShift(clip.w);
  if (any(uv < 0.f) || any(uv >= 1.f)) return pixel;
  const uint2 shown = min(uint2(uv * float2(width, height)), uint2(width, height) - 1u);
  const float4 place = positions[shown];
  if (place.w <= 0.f || !Marked(shown, GUIDE_SKIN) || distance(place.xyz, beside) > SKIN_ENTRY_REACH * UnitsPerMetre()) return pixel;
  found = true;
  return shown;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  fade_pixel = id.xy;
  if (id.x >= width || id.y >= height) return;
  skin_sun[id.xy] = 0.f;
  const float4 position = positions[id.xy];
  const float4 toward_sun = sun[uint2(0, 0)];
  if (position.w <= 0.f || toward_sun.w == 0.f || !Marked(id.xy, GUIDE_SKIN)) return;
  // Nothing to colour where the game's formula, at the pixel's own normal, gives no light [NV: TraceOpaque.cs.hlsl:491 `Luminance( Ldirect ) != 0`].
  if (!Marked(id.xy, GUIDE_LIT_BEHIND)) return;
  const bool coloured = (path_flags & PATH_TINT) != 0u;
  // White noise: rt_sun_pixel.hlsli takes the lanes below 3584 [NV: DLSS-RR Integration Guide 3.5; RaytracingShared.hlsli:1338 Rng::Hash].
  SkinPoint drawn = DrawSkinPoint(saturate(guide_albedo[id.xy].rgb), float2(Random(uint4(id.xy, frame, DIM_SUN_DISK + 3584u)),
                                                                            Random(uint4(id.xy, frame, DIM_SUN_DISK + 3585u))));
  // Round the depth's normal, the way round evenly [NV: RaytracingShared.hlsli:1333].
  const float3 beside = position.xyz + DiskPoint(SurfaceNormal(int2(id.xy), position), drawn.radius * SKIN_SCALE * UnitsPerMetre(),
                                                 float2(1.f, Random(uint4(id.xy, frame, DIM_SUN_DISK + 3586u))));
  bool found;
  const uint2 shown = SkinPixelAt(id.xy, beside, found);
  // No skin there: the pixel's own place without the weight [NV: RaytracingShared.hlsli:1343, "fallback to diffuse without SSS"].
  if (!found) drawn.weight = 1.f;
  float3 lit;
  if (all(shown == id.xy)) {
    // The pixel's own ray went this way already.
    lit = visibility[id.xy] * (coloured ? (1.f - tint[id.xy].rgb) : 1.f);
  } else {
    SceneRayFlags();
    const float4 entry = positions[shown];
    const SunPixel from = SunPixelAt(int2(shown), entry, grass_shadow_range <= 0.f || entry.w <= grass_shadow_range);
    const float3 toward = SunLightPoint(toward_sun.xyz, float2(Random(uint4(id.xy, frame, DIM_SUN_DISK + 3587u)),
                                                               Random(uint4(id.xy, frame, DIM_SUN_DISK + 3588u))));
    float3 colour;
    float smoke;
    lit = SunSeen(from, PixelSunStart(from.position, from.normal, toward), toward, colour, smoke);
    if (coloured) lit *= colour;
  }
  skin_sun[id.xy] = float4(saturate(drawn.weight * lit / SKIN_SUN_UNIT), 1.f);
}
