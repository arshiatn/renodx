/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp), first of a frame's passes: the nested maps' views from this frame's sun and
// camera (their constants are on the GPU only). Each map is the sphere round its piece of the view, on whole texels
// [NVIDIA: Donut CascadedShadowMap.cpp:189-216, PlanarShadowMap.cpp:121-131]. Every piece begins at the camera [Microsoft,
// "Cascaded Shadow Maps": fit to scene], not where the one before ends: at a narrow angle (a zoomed camera) neither map was
// whole there, a part-lit seam across the smoke's shadows. From about 52 degrees up the spheres are the same.
#include "./smoke_map.hlsli"

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4 inverse_view_projection[4] : packoffset(c21);  // rows acting on column vectors (rt_positions)
}

cbuffer lighting_VS_PS : register(b1)
{
  float4 lighting_registers[4];
}

Texture2D<float4> rays_sun : register(t0);  // the rays' sun texture (rt_sun.cs_5_0.hlsl): texel 0 toward the sun, w 0: none yet

RWStructuredBuffer<SmokeView> view : register(u0);
RWTexture2D<float4> sent : register(u1);  // the same for the helper's fog (dlaa_helper/rt_smoke_map.hlsli): four texels a map

float LightingFloat(uint index)
{
  return lighting_registers[index / 4u][index % 4u];
}

float3 FromCamera(float2 ndc)
{
  const float4 clip = float4(ndc, 0.5f, 1.f);
  const float4 world = float4(dot(inverse_view_projection[0], clip), dot(inverse_view_projection[1], clip),
                              dot(inverse_view_projection[2], clip), dot(inverse_view_projection[3], clip));
  return world.xyz / world.w - camera_position;
}

[numthreads(1, 1, 1)]
void main()
{
  float3 toward_sun;
  if (g_smoke_sun_direction < 0.f) {
    // The sun the rays' quads and the fog's rays use this frame.
    const float4 rays = rays_sun.Load(int3(0, 0, 0));
    toward_sun = (rays.w != 0.f) ? rays.xyz : 0.f;
  } else {
    const uint sun_index = (uint)g_smoke_sun_direction;
    const float3 sun_direction = float3(LightingFloat(sun_index), LightingFloat(sun_index + 1u), LightingFloat(sun_index + 2u));
    const float length_squared = dot(sun_direction, sun_direction);
    toward_sun = (length_squared > 0.f) ? -sun_direction * rsqrt(length_squared) : 0.f;
  }
  const float3 corner = FromCamera(float2(-1.f, -1.f));
  const float3 opposite = FromCamera(float2(1.f, 1.f));
  // The view's direction from two steps in one plane of depth: the upscaler's jitter moves the corners, not that plane.
  float3 forward = normalize(cross(FromCamera(float2(1.f, -1.f)) - corner, FromCamera(float2(-1.f, 1.f)) - corner));
  forward *= (dot(forward, corner) < 0.f) ? -1.f : 1.f;
  const float half_diagonal = 0.5f * length(corner / dot(corner, forward) - opposite / dot(opposite, forward));  // at 1 m
  for (uint map = 0u; map < SMOKE_MAPS; ++map) {
    SmokeView next = (SmokeView)0;
    if (toward_sun.y > 0.f) {
      const float far = SMOKE_MAP_REACH * exp2(-2.f * float(SMOKE_MAPS - 1u - map));
      const float far_half = half_diagonal * far;
      const float middle = min((far * far + far_half * far_half) / (2.f * far), far);
      const float radius = sqrt(far_half * far_half + (far - middle) * (far - middle));
      // Rounded up by at most 1/64, the start on whole slices: the shadows hold still while the camera moves and jitters.
      const float step = exp2(floor(log2(radius)) - 6.f);
      const float3 centre = camera_position + forward * middle;
      next.right = normalize(cross((abs(toward_sun.y) < 0.9900357f) ? float3(0.f, 1.f, 0.f) : float3(1.f, 0.f, 0.f), toward_sun));
      next.up = cross(toward_sun, next.right);
      next.toward_sun = toward_sun;
      next.radius = ceil(radius / step) * step;
      next.texel = 2.f * next.radius / float(g_smoke_map_size);
      next.corner = round(float2(dot(centre, next.right), dot(centre, next.up)) / next.texel) * next.texel - next.radius;
      next.start = round((dot(centre, toward_sun) + next.radius) / (next.radius / 32.f)) * (next.radius / 32.f);
    }
    view[map] = next;
    const float3 eye = float3(dot(g_smoke_eye, next.right), dot(g_smoke_eye, next.up), dot(g_smoke_eye, next.toward_sun));
    sent[uint2(map * 4u, 0u)] = float4(next.right, next.radius);
    sent[uint2(map * 4u + 1u, 0u)] = float4(next.up, next.texel);
    sent[uint2(map * 4u + 2u, 0u)] = float4(next.toward_sun, next.start - eye.z);
    sent[uint2(map * 4u + 3u, 0u)] = float4(next.corner - eye.xy, 0.f, 0.f);
  }
}
