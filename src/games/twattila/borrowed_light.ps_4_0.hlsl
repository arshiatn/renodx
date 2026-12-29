/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The light a half see-through thing borrows (R-3372): the one of a solid pixel at or near its own [NV: RTX Remix a437ee8
// composite_alpha_blend.comp.slang:88-276, its starting values rtx_composite.h:105-122]. Never drawn alone: borrowed_light.hpp puts this
// program into each of the game's shaders of such things, before their ambient light; Shader Model 4.0, the oldest of theirs.
// - The thing's own pixel first, then up to 6 tries in all, 10 pixels around it, x 1.6 after each miss, within 2 to 200 (:118, :135, :205, :241).
// - A pixel fits when it is no sky and has light, lies in the thing's plane (within 0.2, and their distances from the eye differ by less than a fifth)
//   or nearer than BESIDE, and faces its way (above 0.9) (:175-188). The thing's way: its normal on the side that is seen.
// - Its light: all of the diffuse without its own colour, and what it reflects, its own reflectivity in it (:49-84).
// Her two helps over the thing's own pixels are left out, both switches of hers: four neighbours share their finds (:216-237; this is one pixel of a
// draw, no group), and the same object is asked for behind the first try (:179-187; no picture says yet which pixels a thing covers).
#include "./noise.hlsli"

Texture2D<float> ground_depth : register(t100);     // the game's depth behind the thing; 1: the sky
Texture2D<float4> ground_normal : register(t101);   // xyz the normal, of length 1, on the side that is seen
Texture2D<float4> ground_diffuse : register(t102);  // rgb the diffuse light on it, w above 0: it has some
Texture2D<float4> ground_shine : register(t103);    // rgb what it reflects
Texture2DArray<float2> blue_noise : register(t104);  // borrowed_ground.hpp NOISE: two of the 64 masks in a slice

cbuffer borrowed_light : register(b13)  // borrowed_light.hpp Constants
{
  float4 pixel_ways[3];  // dxbc.hpp FACE_ROWS_SLOT's: a pixel's place from the eye is dot(row.xyz, float3(SV_Position.xy, 1)) x its view depth
  float2 view_depth;     // which is x / (y - SV_Position.z)
  uint2 view_size;       // pixels; 0: no light to borrow, the thing keeps the game's
  uint frame;
  uint ground_flags;     // the ground's pass's alone
  uint asks_blue_noise;  // 0: white noise
}

static const uint TRIES = 6u;
static const float FIRST_RADIUS = 10.f;
static const float WIDER = 1.6f;
static const float IN_PLANE = 0.2f;
static const float ALIKE = 0.9f;
static const float BESIDE = 0.001f;  // her 0.1 of a unit that is 1 cm (rtx_options.h:306), here 1 m

// `along`: its view depth.
float3 PlaceFromEye(float2 position, float along)
{
  const float3 on_pixel = float3(position, 1.f);
  return float3(dot(pixel_ways[0].xyz, on_pixel), dot(pixel_ways[1].xyz, on_pixel), dot(pixel_ways[2].xyz, on_pixel)) * along;
}

float ViewDepth(float depth) { return view_depth.x / (view_depth.y - depth); }

// The `number`th of a pixel's numbers in this frame [NV: noise.slangh:149-157 R2, :173-180 createRNG, its pass starts at the 4th
// (composite_alpha_blend.comp.slang:117), :227-242 getNextSampleBlueNoise].
float BlueNoise(uint2 pixel, uint number)
{
  static const float G = 1.32471795724474602596f;
  const uint2 moved = uint2(frac(float((frame / 64u) + 4u + number) / float2(G, G * G)) * 128.f);
  const float2 masks = blue_noise.Load(int4(int2((pixel + moved) & 127u), int(frame & 31u), 0));
  return (((frame & 32u) != 0u) ? masks.y : masks.x) * (255.f / 256.f);
}

// `diffuse`.w: 1 found, 0 none (the game's light then).
void main(float4 position : SV_Position, float3 normal : NORMAL, out float4 diffuse : SV_Target0, out float4 shine : SV_Target1)
{
  diffuse = 0.f;
  shine = 0.f;
  const float3 place = PlaceFromEye(position.xy, ViewDepth(position.z));
  // The normal turned to the side of the triangle that is seen: the thing may be a leaf or a cloth of two sides [NV: RTX Remix a437ee8
  // surface_interaction.slangh:282, :422-424]. The eye is at 0, so that side has dot(side, seen) < 0. Its places from SV_Position.w: a far
  // thing's z is too coarse for the steps between two pixels. A side that is no number (a triangle seen edge-on) turns nothing.
  const float3 seen = PlaceFromEye(position.xy, position.w);
  const float3 side = cross(ddx(seen), ddy(seen));
  const float3 turned = (dot(side, seen) * dot(side, normal) > 0.f) ? -normal : normal;
  const float distance = length(place);
  const int2 own = int2(position.xy);
  const int2 last = int2(view_size) - 1;
  int2 pixel = own;
  float radius = FIRST_RADIUS;
  const uint tries = (view_size.x != 0u) ? TRIES : 0u;
  [loop]
  for (uint attempt = 0u; attempt < tries; ++attempt) {
    const float depth = ground_depth.Load(int3(pixel, 0));
    const float4 light = ground_diffuse.Load(int3(pixel, 0));
    const float3 found = PlaceFromEye(float2(pixel) + 0.5f, ViewDepth(depth));
    const float3 apart = found - place;
    const bool in_plane = abs(dot(normalize(apart), turned)) < IN_PLANE && abs(length(found) - distance) < distance * 0.2f;
    if (depth < 1.f && light.w > 0.f && (in_plane || length(apart) < BESIDE) && dot(ground_normal.Load(int3(pixel, 0)).xyz, turned) > ALIKE) {
      diffuse = float4(light.rgb, 1.f);
      shine = float4(ground_shine.Load(int3(pixel, 0)).rgb, 0.f);
      break;
    }
    radius *= WIDER;
    float2 offset;
    [branch]
    if (asks_blue_noise != 0u) {
      offset = float2(BlueNoise(uint2(own), attempt * 2u), BlueNoise(uint2(own), (attempt * 2u) + 1u));
    } else {
      // For Ray Reconstruction [NV: DLSS-RR Integration Guide 310.9.16 3.5: "Do use high quality hash functions and white noise"], as our other
      // passes that it cleans. RTX Remix keeps her blue noise under it too: of NVIDIA's two forms the guide's is our choice.
      offset = WhiteNoise(uint2(own), (frame * TRIES) + attempt).xy;
    }
    offset = offset * 2.f - 1.f;
    pixel = int2(clamp(float2(own) + offset * radius, 0.f, float2(last)));
    radius = clamp(radius, 2.f, 200.f);
  }
}
