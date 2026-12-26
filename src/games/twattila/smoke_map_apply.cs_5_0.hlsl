/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Smoke shadows without rays (smoke_map.hpp), last of a frame's passes: the sun's occlusion for the patched sun shaders
// (t49): each pixel's own (Bend's or the rays', t2; unbound: 0) with what the smoke along its ray to the sun lets through
// multiplied in. The sun shaders multiply their shadow by 1 - this: the sun's term alone, by a factor, nothing compressed.
#include "./smoke_map.hlsli"

Texture2DArray<float2> map : register(t0);
#ifdef SMOKE_MAP_MS
Texture2DMS<float4> depth : register(t1);
#else
Texture2D<float4> depth : register(t1);
#endif
Texture2D<float> occlusion : register(t2);
StructuredBuffer<SmokeView> view : register(t3);
#ifdef SMOKE_MAP_SHARE
RWTexture2D<float> dimmed : register(u0);  // 1 - K (rt_sun_share.cs): below 0 where the pixel's one pick was the sun
#else
RWTexture2D<unorm float> dimmed : register(u0);
#endif
SamplerState linear_clamp : register(s0);

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4 inverse_view_projection[4] : packoffset(c21);  // rows acting on column vectors (rt_positions)
}

SmokeView SmokeViewOf(uint map)
{
  return view[map];
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  uint2 target;
  dimmed.GetDimensions(target.x, target.y);
  if (any(id.xy >= target)) return;
  const uint2 render_size = uint2(g_smoke_render_size);
  const float kept = occlusion[id.xy];
  if (any(id.xy >= render_size)) {
    dimmed[id.xy] = kept;
    return;
  }
#ifdef SMOKE_MAP_MS
  const float z = depth.Load(int2(id.xy), 0).x;
#else
  const float z = depth.Load(int3(id.xy, 0)).x;
#endif
  if (z <= 0.f || z >= 1.f) {
    dimmed[id.xy] = kept;
    return;
  }
  const float2 ndc = (float2(id.xy) + 0.5f) / g_smoke_render_size * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float4 clip = float4(ndc, z, 1.f);
  const float4 world = float4(dot(inverse_view_projection[0], clip), dot(inverse_view_projection[1], clip),
                              dot(inverse_view_projection[2], clip), dot(inverse_view_projection[3], clip));
  float3 place = world.xyz / world.w;
  if (g_smoke_sea != 0.f && place.y < 0.f && camera_position.y > 0.f) {
    place = lerp(camera_position, place, camera_position.y / (camera_position.y - place.y));  // the water above the floor, as rt_positions
  }
  dimmed[id.xy] = 1.f - (1.f - kept) * pow(SmokeMapLight(map, linear_clamp, g_smoke_slices, place), g_smoke_strength);
}
