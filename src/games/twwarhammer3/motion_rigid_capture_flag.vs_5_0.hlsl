/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The motion of the capture flags (vs 0x444F1190), placed by their instance's rows v6-v8 and waving by time_in_sec in their own space:
// the game's place now and, by last frame's rows (motion_rigid.cs) and time, last frame.
#include "./motion_placed.hlsli"

struct Material  // xml_auto_array_parameters (t2)
{
  float2 icon_uv_offset;
  float2 icon_uv_scale;
  float main_wave_strength;
  float major_wave_frequency;
  float minor_wave_frequency;
  float minor_wave_strength;
};

StructuredBuffer<Material> xml_auto_array_parameters : register(t2);

float3 Flag(float4 corner, float3 packed_normal, float weight, float4 rows[3], float seconds, Material material)
{
  const float3 normal = normalize(Turned(normalize(packed_normal * 2.f - 1.f), rows));
  float3 x_axis = float3(rows[0].x, rows[1].x, rows[2].x);
  float3 y_axis = float3(rows[0].y, rows[1].y, rows[2].y);
  float3 z_axis = float3(rows[0].z, rows[1].z, rows[2].z);
  const float3 scale = float3(length(x_axis), length(y_axis), length(z_axis));
  x_axis /= scale.x;
  y_axis /= scale.y;
  z_axis /= scale.z;
  // The corner and the normal in the flag's own space, as the game finds them.
  const float3 from_middle = Placed(max(corner.w, 1.f) * corner.xyz, rows) - float3(rows[0].w, rows[1].w, rows[2].w);
  const float3 own = float3(dot(from_middle, x_axis), dot(from_middle, y_axis), dot(from_middle, z_axis)) / scale;
  const float3 own_normal = float3(dot(normal, x_axis), dot(normal, y_axis), dot(normal, z_axis));
  const float phase = seconds * 3.f;
  const float wave = material.main_wave_strength * (sin(own.y * material.major_wave_frequency + phase) + 1.f)
                     + material.minor_wave_strength * (sin(own.x * material.minor_wave_frequency + phase) + 1.f);
  return Placed(weight * (wave * own_normal) + own, rows);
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
  MotionPreviousRigidPlacement(rows, previous_rows);
  return PlacedOutputs(Flag(v0, v2.xyz, v5.w, rows, time_in_sec, material), Flag(v0, v2.xyz, v5.w, previous_rows, motion_times.x, material));
}
