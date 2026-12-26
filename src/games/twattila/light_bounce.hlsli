/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Light Bounce (Experimental): Attila's, Thrones of Britannia's and Rome II's G-buffer and camera for the trace and the
// apply (light_bounce_prepare.hlsli, light_bounce_trace.hlsli, light_bounce_apply.hlsli), as their deferred sun light
// (directionallight.hlsl) reads them; light_bounce.hpp binds that draw's channels 1-4 at t42-t45 and its camera at
// b11 (the last frame's at b10).
cbuffer camera_VS_PS : register(b11) {
  float3 camera_position : packoffset(c0);
  float4x4 view : packoffset(c1);
  float4x4 projection : packoffset(c5);
  float4x4 view_projection : packoffset(c9);
  float4x4 inv_view : packoffset(c13);
  float4x4 inv_projection : packoffset(c17);
  float4x4 inv_view_projection : packoffset(c21);
  float4 camera_near_far : packoffset(c25);
  float time_in_sec : packoffset(c26);
  float2 g_inverse_focal_length : packoffset(c26.y);
  float g_vertical_fov : packoffset(c26.w);
  float4 g_screen_size : packoffset(c27);
  float g_vpos_texel_offset : packoffset(c28);
  float4 g_viewport_dimensions : packoffset(c29);
}

// The last frame's camera_VS_PS (light_bounce.hpp copies it after each trace): what BouncePrevious reads.
cbuffer previous_camera : register(b10) {
  float3 previous_camera_position : packoffset(c0);
  float4x4 previous_view_projection : packoffset(c9);
  float4x4 previous_inv_view : packoffset(c13);
  float4x4 previous_inv_projection : packoffset(c17);
#if defined(BOUNCE_OWN_MOTION)
  float4 previous_viewport_dimensions : packoffset(c29);
#endif
}

// The sun draw's lighting_VS_PS (light_bounce.hpp binds it at b9): what BounceDiffuseBound reads.
cbuffer bounce_lighting : register(b9) {
  // Attila's and Thrones' yzw (x: g_apply_environment_specular), Rome II's xyz (LB.sun_direction_first).
  float4 bounce_sun_direction : packoffset(c0);
  float3 bounce_sun_colour : packoffset(c1);
  float3 bounce_ambient_cube[6] : packoffset(c2);  // +x, -x, +y, -y, +z, -z
  float bounce_hdr_on : packoffset(c11);
}

#include "./light_bounce.h"
#include "./light_bounce_gbuffer.hlsli"

BounceGBuffer gbuffer_normal : register(t42);  // channel 1: world normal x 0.5 + 0.5, gloss
BounceGBuffer gbuffer_colour : register(t43);  // channel 2: albedo (gamma 2), metalness; the skin model's: its colour, a Phong scale
BounceGBuffer gbuffer_constants : register(t44);  // channel 3: a its flags
BounceGBuffer gbuffer_depth : register(t45);   // channel 4

float BounceDepth(int2 texel) {
  return BounceLoad(gbuffer_depth, texel).x;
}

// At a depth buffer value `depth`, by one of the camera's inverse projections.
float3 BouncePositionAt(int2 texel, float depth, float4x4 inverse) {
  const float2 uv = (float2(texel) + 0.5f + g_vpos_texel_offset) * g_viewport_dimensions.zw;
  const float4 ndc = float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), depth, 1.f);
  const float4 position = float4(dot(ndc, inverse._m00_m10_m20_m30), dot(ndc, inverse._m01_m11_m21_m31),
                                 dot(ndc, inverse._m02_m12_m22_m32), dot(ndc, inverse._m03_m13_m23_m33));
  return position.xyz / position.w;
}

// The trace rebuilds the prepared geometry's positions from their depth.
float3 BounceViewPositionAt(int2 texel, float depth) {
  return BouncePositionAt(texel, depth, inv_projection);
}

float3 BounceViewPosition(int2 texel) {
  return BounceViewPositionAt(texel, BounceDepth(texel));
}

float3 BounceWorldNormal(int2 texel) {
  return normalize(BounceLoad(gbuffer_normal, texel).xyz * 2.f - 1.f);
}

float3 BounceViewNormal(int2 texel) {
  const float3 world = BounceWorldNormal(texel);
  return normalize(float3(dot(world, view._m00_m10_m20), dot(world, view._m01_m11_m21), dot(world, view._m02_m12_m22)));
}

// LIGHT_BOUNCE_MODELS (Attila's builds, Rome II's and Thrones' apply; the other games' keep the standard model alone): the
// lighting model at `texel` is SunDraw::diffuse_rule, the draw's own, or what the includer says before this file.
#if defined(LIGHT_BOUNCE_MODELS) && !defined(BOUNCE_DIFFUSE_RULE)
#define BOUNCE_DIFFUSE_RULE(texel) LB.diffuse_rule
#endif

// As the game's ambient: albedo (gamma 2) x (1 - metalness) on the standard lighting model (rule 0; all its 26 sun and 36
// point light shaders square it), the colour as it is on the skin model (rule 1; all its 24 and 36: 592DA747's r6, 0D7A1213's
// r2), whose G-buffer shaders store no square root (A482BA91 beside its standard twin BB381C44) and whose alpha is a Phong
// scale. The game's third model, unlit, has no light of ours on it: its sun draws are no SunDraw.
float3 BounceDiffuseAlbedo(int2 texel) {
  const float4 colour = BounceLoad(gbuffer_colour, texel);
#if defined(BOUNCE_DIFFUSE_RULE)
  [flatten]
  if (BOUNCE_DIFFUSE_RULE(texel) == 1.f) return colour.rgb;
#endif
  return colour.rgb * colour.rgb * (1.f - colour.a);
}

// The most diffuse light the game's sun draw gives the pixel (directionallight.hlsl as tools/tw/sun_attila's
// sun_B6DA03C5.asm reads: the sun's N.L x albedo^2 x (1 - max(metalness, its Fresnel)) x sun_colour x the shadow, the
// ambient cube at normalize(n x (1, 4, 1)) by its squares x albedo^2 x (1 - metalness) x the SSAO, with g_hdr_on
// x 0.004 and the cube x 360; the specular added on top; Thrones the same, Rome II with the sun at c0.xyz): the same
// without the shadow, the Fresnel share and the SSAO, so the game's diffuse lies below it and its specular above it
// where the sun reaches (in full shadow the environment cube's reflection stays where it is below).
// [OURS: an upper bound, the game keeps no diffuse-only light; R-687]
#define BOUNCE_DIFFUSE_BOUND
float3 BounceDiffuseBound(int2 texel) {
  const float3 sun_direction = (LB.sun_direction_first < 0.5f) ? bounce_sun_direction.xyz : bounce_sun_direction.yzw;
  const float3 normal = BounceWorldNormal(texel);
  const float3 cube_normal = normalize(normal * float3(1.f, 4.f, 1.f));
  const float3 weights = cube_normal * cube_normal;
  const float3 cube = weights.x * bounce_ambient_cube[(cube_normal.x < 0.f) ? 1 : 0]
                      + weights.y * bounce_ambient_cube[(cube_normal.y < 0.f) ? 3 : 2]
                      + weights.z * bounce_ambient_cube[(cube_normal.z < 0.f) ? 5 : 4];
  const float2 scales = (bounce_hdr_on > 0.f) ? float2(0.004f, 1.44f) : float2(1.f, 1.f);
  return BounceDiffuseAlbedo(texel)
         * (bounce_sun_colour * (max(dot(normal, -sun_direction), 0.f) * scales.x) + cube * scales.y);
}

float BouncePixelsPerMetre(float distance) {
  return 0.5f * g_viewport_dimensions.y * projection._m11 / distance;
}

float2 BounceViewportSize() {
  return g_viewport_dimensions.xy;
}

float3 BouncePrevious(float3 view_position) {
  const float3 world = mul(float4(view_position, 1.f), inv_view).xyz;
  const float4 clip = mul(float4(world, 1.f), previous_view_projection);
  // Behind the last camera (or none yet): off screen.
  if (!(clip.w > 0.f)) return float3(-1e9f, -1e9f, 0.f);
  const float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
  return float3(uv * g_viewport_dimensions.xy - g_vpos_texel_offset, length(world - previous_camera_position));
}

// The last frame's view, in its render pixels; without BOUNCE_OWN_MOTION taken for one of this frame's size, as in BouncePrevious.
float2 BounceLastViewportSize() {
#if defined(BOUNCE_OWN_MOTION)
  return previous_viewport_dimensions.xy;
#else
  return g_viewport_dimensions.xy;
#endif
}

// A view-space direction in world space.
float3 BounceWorldDirection(float3 direction) {
  return mul(float4(direction, 0.f), inv_view).xyz;
}

// From the last frame's camera through `place` of its view (BounceTapsAt's, as BouncePositionAt has a texel's middle), in world space.
float3 BounceLastDirection(float2 place) {
  const float2 uv = (place + g_vpos_texel_offset) / BounceLastViewportSize();
  const float4 position = mul(float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.5f, 1.f), previous_inv_projection);
  return normalize(mul(float4(position.xyz / position.w, 0.f), previous_inv_view).xyz);
}

#if defined(BOUNCE_OWN_MOTION)
#include "./material_id.hlsli"
#include "./motion.hlsli"
// What moves on its own (light_bounce.hpp SetOwnMotion binds object_motion.hpp's three targets; none: nothing does).
Texture2D<uint2> bounce_redrawn : register(t61);
Texture2D<float2> bounce_drawn_motion : register(t62);
Texture2D<float> bounce_drawn_depth : register(t63);
Texture2D<uint2> bounce_stencil : register(t64);  // the game's stencil in g (none, as under its MSAA: no plants)

// Whether `pixel`, whose depth buffer value is `depth`, moves on its own by a motion that is known: in render pixels to where it was,
// without the jitter. False: the camera's motion is all there is (motion.hlsli MOTION_NONE, MOTION_NOT_KNOWN).
bool BounceOwnMotion(int2 pixel, float depth, out float2 motion) {
  return ObjectMotionAt(bounce_redrawn, bounce_drawn_motion, bounce_drawn_depth, pixel, depth, motion) == MOTION_KNOWN;
}

// NRD's material id (MaterialId): BOUNCE_STRAND grass, leaves, branches, far trees and cloth, 3 soldiers and animals, 0 the rest.
static const uint BOUNCE_STRAND = 2u;
uint BounceMaterial(int2 pixel) {
  return (uint)MaterialId(bounce_stencil.Load(int3(pixel, 0)).g);
}
#endif
