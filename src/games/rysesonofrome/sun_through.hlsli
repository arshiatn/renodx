/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shared by the two passes into the sun's shadow mask (0x52C5E003, rt_sun_keep; contact_shadows.hpp): their constants, and
// where a pixel's only sunlight is what the game lets through it from behind. The game's lighting (cs 0x897232B5) gives both, the
// light in front and the light through, one shadow mask.
// The constants are the tiled lighting's own (b0) and the add-on's (b1).
cbuffer PerBatch : register(b0) {
  float4 frustum_top_left;     // the far plane's corners from the camera (world)
  float4 frustum_bottom_left;
  float4 camera_position;
  float4 projection_parameters;
  float4 toward_sun;
  float4 ssdo_parameters;
  float4 frustum_top_right;
  float4 screen_size;          // width, height, 1 / width, 1 / height
};

cbuffer ContactShadows : register(b1) {
  float strength;    // 0-1
  float keeps_maps;  // where the game's own shadow stays under the rays (KeepsMap)
  float2 padding;
};

Texture2D<float4> through_normals : register(t6);  // the G-buffer's: the normal, how much comes through (over 0.504)
Texture2D<float4> through_colours : register(t7);  // its colour in z, w
Texture2D<float4> through_marks : register(t8);    // w: the game's skin mark (near the camera)

// [OURS OP-346: under the rays the game's own shadow stays where the sun only shines through skin. NVIDIA asks the sun's shadow by
// a ray where the light goes in (RTXCR subsurface.hlsli:112-121); the game's light through is painted, and a ray through a closed
// head is always blocked.]
static const uint THROUGH_SKIN = 2u;

// 0: no such pixel (also with the G-buffer unbound); 1: leaves and other thin things; THROUGH_SKIN: skin.
uint SunThrough(int2 pixel) {
  const float4 normal = through_normals.Load(int3(pixel, 0)) * 2.f - 1.f;
  // From N.L = 0 down the light in front is 0.
  if (!(normal.w > 0.00787401572f) || dot(normal.xyz, toward_sun.xyz) > 0.f) return 0u;
  const float2 chroma = through_colours.Load(int3(pixel, 0)).zw - 0.5f;
  const float3 root = float3(normal.w + (1.402f * chroma.y), normal.w - (0.3441f * chroma.x) - (0.7141f * chroma.y), normal.w + (1.772f * chroma.x));
  // Every skin shader of the game writes exp(-(1 - thickness value) x (8, 40, 64)): red, its 5th and its 8th power.
  const float red = saturate(root.r);
  const float red_4 = red * red * red * red;
  const bool skin = through_marks.Load(int3(pixel, 0)).w > 0.f
                    || (abs(root.g - (red_4 * red)) < 0.02f && abs(root.b - (red_4 * red_4)) < 0.02f);
  return skin ? THROUGH_SKIN : 1u;
}

// Whether the game's own shadow stays at such a pixel under the rays: on skin, which its own far side blocks (a leaf does not
// block itself). `keeps_maps`: 0 never (the game's maps are empty).
bool KeepsMap(uint through) {
  return keeps_maps != 0.f && through == THROUGH_SKIN;
}
