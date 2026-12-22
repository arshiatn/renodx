/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The self test's own small "game" (tests.cpp Scene): camera_VS_PS's registers as Attila's (c0 the eye, c9-c12 the rows with
// the jitter), instances by a per-instance row. MOTION: its motion pass, which knows each instance's earlier row by its
// number, as the test's own code moved it (the judge has to find that out by itself).
cbuffer camera : register(b0)
{
  float4 c[30];
};
#ifdef MOTION
cbuffer camera_before : register(b1)
{
  float4 before_c[30];
};
#endif

struct In {
  float3 position : POSITION;
  float4 place : PLACE;  // xyz, the step of its walk
#ifdef MOTION
  float4 before_place : BEFORE_PLACE;
#endif
};

struct Corner {
  float4 position : SV_Position;
  float3 local : LOCAL;
#ifdef MOTION
  float4 now : NOW;
  float4 before : BEFORE;
#endif
};

float4 Clip(float4 rows[30], float3 local, float4 place)
{
#if KIND == 1
  local.x += 0.2f * sin(place.w + local.y * 2.f);  // walks: its shape changes too
#elif KIND == 2
  local.y += 0.05f * place.w;
#elif KIND == 3
  local.z += 0.02f * place.w;
#elif KIND == 4
  local.y *= 1.5f;
#elif KIND == 5
  local = float3(local.x * 0.12f, (local.y + 0.5f) * 0.4f, local.z);  // a tuft
  local.x += 0.05f * local.y * sin(place.w);
#endif
  const float4 at = float4(local + place.xyz, 1.f);
  return float4(dot(rows[9], at), dot(rows[10], at), dot(rows[11], at), dot(rows[12], at));
}

Corner vertex_main(In input)
{
  Corner corner;
  corner.position = Clip(c, input.position, input.place);
  corner.local = input.position;
#ifdef MOTION
  corner.now = corner.position;
  corner.before = Clip(before_c, input.position, input.before_place);
#endif
  return corner;
}

void Holes(float3 local)
{
#if KIND == 3
  const float2 cell = frac(local.xy * 5.f);
  if (cell.x + cell.y < 0.7f) discard;
#endif
}

#ifdef MOTION
void pixel_main(Corner corner, out float2 motion : SV_Target0, out float depth : SV_Target1)
{
  Holes(corner.local);
  const float2 jitter = float2(dot(c[9].xyz, c[12].xyz), dot(c[10].xyz, c[12].xyz)) / dot(c[12].xyz, c[12].xyz);
  const float2 before_jitter = float2(dot(before_c[9].xyz, before_c[12].xyz), dot(before_c[10].xyz, before_c[12].xyz)) / dot(before_c[12].xyz, before_c[12].xyz);
  motion = ((corner.before.xy / corner.before.w - before_jitter) - (corner.now.xy / corner.now.w - jitter)) * float2(0.5f, -0.5f) * c[29].xy;
  depth = corner.position.z;
}
#else
void pixel_main(Corner corner, out float4 albedo : SV_Target0, out float4 normal : SV_Target1, out float4 gloss : SV_Target2)
{
  Holes(corner.local);
  albedo = float4(frac(corner.local), 1.f);
  normal = float4(0.f, 1.f, 0.f, 0.f);
  gloss = 0.5f;
}
#endif
