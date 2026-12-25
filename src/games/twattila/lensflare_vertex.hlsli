/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
#ifndef SRC_GAMES_TWATTILA_LENSFLARE_VERTEX_HLSLI_
#define SRC_GAMES_TWATTILA_LENSFLARE_VERTEX_HLSLI_

// lenseflare.hlsl's vertex shader of the sun's flares 0 to 3 (one code in every Total War game): a quad at the sun, its size
// and light by the part of the sun that is seen. The game counts the sun's pixels and divides by a whole sun's at the
// display's size; below 100% the sun is drawn at the render size, so the count is divided by the render share of the area.
// The including file defines LENS_FLARE (0: flares 0 and 2, 1, 3) and, where they differ, LENS_FLARE_VIEW /
// LENS_FLARE_PROJECTION (the matrices' first rows in b0) and LENS_FLARE_SHARE (default: render_scale.hlsli's, cb12).
#ifndef LENS_FLARE_VIEW
#define LENS_FLARE_VIEW       1
#define LENS_FLARE_PROJECTION 5
#endif
#ifndef LENS_FLARE_SHARE
#include "./render_scale.hlsli"
#define LENS_FLARE_SHARE (FrameRenderShare().x * FrameRenderShare().y)
#endif
#if LENS_FLARE == 0
static const float2 FLARE_ANGLE = float2(0.600000024f, 0.400000006f);
static const float2 FLARE_SIZE = float2(1.5f, 0.5f);
static const float FLARE_LIGHT = 0.400000006f;
#elif LENS_FLARE == 1
static const float2 FLARE_ANGLE = float2(0.600000024f, 0.400000006f);
static const float2 FLARE_SIZE = float2(0.600000024f, 0.400000006f);
static const float FLARE_LIGHT = 2.5f;
#elif LENS_FLARE == 3
static const float2 FLARE_ANGLE = float2(0.699999988f, 0.300000012f);
static const float2 FLARE_SIZE = float2(0.899999976f, 0.100000001f);
static const float FLARE_LIGHT = 2.f;
#else
#error LENS_FLARE: 0 (flares 0 and 2), 1 or 3
#endif

cbuffer camera_VS_PS : register(b0) {
  float4 g_camera_rows[10] : packoffset(c0);
}

cbuffer lense_flare_VS : register(b1) {
  float sun_occlusion : packoffset(c0);
  float3 sun_position : packoffset(c0.y);
  float sun_flare : packoffset(c1);
}

void main(
    float4 v0 : POSITION0,
    float4 v1 : COLOR0,
    float2 v2 : TEXCOORD0,
    out float4 o0 : SV_Position0,
    out float4 o1 : COLOR0,
    out float2 o2 : TEXCOORD0) {
  const float seen = min(1.f, sun_occlusion / LENS_FLARE_SHARE);

  // The angle between the view and the sun (the game's arc cosine): full strength in the middle of the view.
  const float facing = dot(g_camera_rows[LENS_FLARE_VIEW + 2].xyz, sun_position * rsqrt(dot(sun_position, sun_position)));
  const float polynomial = ((abs(facing) * -0.0187292993f + 0.0742610022f) * abs(facing) - 0.212114394f) * abs(facing) + 1.57072878f;
  const float root = sqrt(1.f - abs(facing));
  const float angle = polynomial * root + ((facing < -facing) ? (root * polynomial * -2.f + 3.14159274f) : 0.f);
  const float strength = ((1.f - min(1.f, 1.63702226f * angle)) * FLARE_ANGLE.x + FLARE_ANGLE.y) * seen;

  const float4 sun = float4(sun_position, 1.f);
  const float2 corner = v0.xy * (strength * FLARE_SIZE.x + FLARE_SIZE.y);
  const float4 place = float4(corner * 3600.f + float2(dot(sun, g_camera_rows[LENS_FLARE_VIEW]), dot(sun, g_camera_rows[LENS_FLARE_VIEW + 1])),
                              dot(sun, g_camera_rows[LENS_FLARE_VIEW + 2]), 1.f);
  o0 = float4(dot(place, g_camera_rows[LENS_FLARE_PROJECTION]), dot(place, g_camera_rows[LENS_FLARE_PROJECTION + 1]),
              dot(place, g_camera_rows[LENS_FLARE_PROJECTION + 2]), dot(place, g_camera_rows[LENS_FLARE_PROJECTION + 3]));
  o1 = float4((strength * sun_flare * FLARE_LIGHT).xxx, 1.f);
  o2 = v2;
}

#endif  // SRC_GAMES_TWATTILA_LENSFLARE_VERTEX_HLSLI_
