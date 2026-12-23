/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Where an instance of an Unreal draw stands, in metres (rt_core Host::unreal; one point an instance, TEXCOORD0-3 as every
// rows shader's): its own transform and origin times the object's rows, as the game's vertex shader makes them (UE 4.21 and
// 4.23, LocalVertexFactory.ush). Its fade between two levels of detail is a pixel pattern there: kept is the level drawn by
// more than half, exactly one at every point of a fade [NV: dx12_forest_ray_tracing forest_3_register_plants.comp.hlsl:124-190, one
// selected level a plant. OURS: where it changes, the middle of the game's own fade: a draw brings no level ranges of its own].
cbuffer unreal_vertex_factory : register(b0)
{
  float4 factory[32];  // the game's: the fade's rows, then at `offset_row` where the draw's instances start
}
cbuffer unreal_object : register(b12)
{
  float4 object[4];
}
cbuffer unreal_layout : register(b13)
{
  uint2 offset_row;  // x; y: 1 where the game's shader reads the fade
  uint2 unreal_padding;
}
Buffer<float4> instance_origins : register(t10);
Buffer<float4> instance_transforms : register(t11);

void main(uint instance : SV_InstanceID, out float4 row0 : TEXCOORD0, out float4 row1 : TEXCOORD1, out float4 row2 : TEXCOORD2,
          out float4 record : TEXCOORD3)
{
  const uint r = offset_row.x;
  const uint at = instance + asuint(factory[r].x);
  const float4 transform0 = instance_transforms[at * 3u];
  const float3 transform1 = instance_transforms[at * 3u + 1u].xyz;
  const float3 transform2 = instance_transforms[at * 3u + 2u].xyz;
  const float4 origin = instance_origins[at];
  const float3 a = transform0.x * object[0].xyz + transform0.y * object[1].xyz + transform0.z * object[2].xyz;
  const float3 b = transform1.x * object[0].xyz + transform1.y * object[1].xyz + transform1.z * object[2].xyz;
  const float3 c = transform2.x * object[0].xyz + transform2.y * object[1].xyz + transform2.z * object[2].xyz;
  const float3 place = origin.x * object[0].xyz + origin.y * object[1].xyz + origin.z * object[2].xyz + object[3].xyz;
  // The game's fade (its rows r - 6 to r - 1): distances from two camera places against each level's ends.
  const float distance0 = length(place - factory[r - 3u].xyz) + factory[r - 6u].w * origin.w;
  const float distance1 = length(place - factory[r - 2u].xyz) + factory[r - 6u].w * origin.w;
  const float level = dot(float3(factory[r - 6u].xyz < distance0), factory[r - 4u].xyz) * factory[r - 3u].w
                      + dot(float3(factory[r - 5u].xyz < distance1), factory[r - 4u].xyz) * factory[r - 2u].w;
  const float hidden = trunc(transform0.w / 256.f);
  const float pick = lerp(factory[r - 1u].w, factory[r - 1u].z, hidden);
  const float determinant = dot(a, cross(b, c));
  const bool kept = (offset_row.y == 0u || (pick >= 0.5f && level >= -0.5f && level < 0.5f)) && abs(determinant) >= 1e-12f && all(isfinite(a)) && all(isfinite(b))
                    && all(isfinite(c)) && all(isfinite(place));
  // rt_place leaves out what stands past 200 km.
  const float3 moved = kept ? place * 0.01f : 1e30f;
  row0 = float4(a.x, b.x, c.x, moved.x);
  row1 = float4(a.y, b.y, c.y, moved.y);
  row2 = float4(a.z, b.z, c.z, moved.z);
  record = 0.f;
}
