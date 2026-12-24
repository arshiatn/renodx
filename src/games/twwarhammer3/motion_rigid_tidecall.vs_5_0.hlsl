/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of the waves of spells (Tidecall, the Lore of Mists' wave: vs 0x37734907), placed by their instance's rows v6-v8 and pushed
// along the normal by a texture that scrolls with their own clock v11.w: the game's place now and, by last frame's rows and clock
// (motion_rigid.cs), last frame.
#include "./motion_placed.hlsli"

struct Material  // xml_auto_array_parameters (t3), what the place reads of it
{
  float unread[17];
  float2 displacement_pan;
  float displacement_scale;
  float2 displacement_tiling;
  float unread_after[70];
};

SamplerState s_xml_sampler : register(s1);
Texture2D<float4> t_xml_displacement_texture : register(t2);
StructuredBuffer<Material> xml_auto_array_parameters : register(t3);

float3 Wave(float4 corner, float2 uv, float3 packed_normal, float4 rows[3], float clock, Material material)
{
  const float3 normal = normalize(Turned(normalize(packed_normal * 2.f - 1.f), rows));
  const float2 scrolled = (clock * material.displacement_pan + uv) * material.displacement_tiling;
  const float height = t_xml_displacement_texture.SampleLevel(s_xml_sampler, scrolled, 0.f).z;
  return (1.f - uv.y) * (height * (normal * material.displacement_scale)) + Placed(max(corner.w, 1.f) * corner.xyz, rows);
}

PlacedMotion main(
  float4 v0 : POSITION0,
  float4 v1 : TEXCOORD0,
  float4 v2 : NORMAL0,
  float4 v3 : NORMAL1,
  float4 v4 : NORMAL2,
  float4 v5 : COLOR0,
  float4 v6 : POSITION1,
  float4 v7 : POSITION2,
  float4 v8 : POSITION3,
  float4 v9 : POSITION4,
  float4 v10 : POSITION5,
  float4 v11 : POSITION6,
  float4 v12 : POSITION7,
  uint2 v13 : POSITION8)
{
  const Material material = xml_auto_array_parameters[v13.x + g_material_offset];
  float4 rows[3] = {v6, v7, v8};
  float4 previous_rows[3];
  float previous_clock = v11.w;
  MotionPreviousRigidPlacement(rows, previous_rows, previous_clock);
  return PlacedOutputs(Wave(v0, v1.xy, v2.xyz, rows, v11.w, material), Wave(v0, v1.xy, v2.xyz, previous_rows, previous_clock, material));
}
