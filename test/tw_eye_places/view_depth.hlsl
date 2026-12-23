/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// V1's draws (tests.cpp TestViewDepth): one mesh with the game's kind of vertex shader (GAME_VS, GAME_PS: the add-on patches it), and the same
// mesh through RTXDI FullSample's own functions, which the test reads out of her GBufferHelpers.hlsli ("THE_FUNCTIONS": GetMotionVector,
// ViewDepthToWorldPos) and compiles as they stand: HERS_VS, HERS_PS (her view depth), HERS_CS (her places).
cbuffer draw : register(b0)
{
  float4 rows[4];                       // the game's view-projection as uploaded, jittered: rows on column vectors
  row_major float4x4 world_to_clip;     // the same for row vectors
  row_major float4x4 clip_to_view;
  row_major float4x4 view_to_world;
  float4 size;                          // xy the picture's, zw 1 / it
}

#if defined(GAME_VS)
float4 main(float3 place : POSITION) : SV_Position
{
  const float4 world = float4(place, 1.f);
  return float4(dot(rows[0], world), dot(rows[1], world), dot(rows[2], world), dot(rows[3], world));
}
#elif defined(GAME_PS)
uint main(float4 position : SV_Position, uint face : SV_PrimitiveID) : SV_Target0 { return face + 1u; }
#elif defined(CLIP_Z_PS)
// The planted fault: the word right, clip z where the view depth belongs.
void main(float4 position : SV_Position, uint face : SV_PrimitiveID, out uint number : SV_Target0, out float2 own : SV_Target7)
{
  number = face + 1u;
  own = float2(asfloat(asuint(position.z) | 0xC0000000u), position.z);
}
#else
// The parts of her structures those functions read.
struct PlanarViewConstants
{
  float4x4 matWorldToClip;
  float4x4 matClipToView;
  float4x4 matViewToWorld;
  float2 viewportSizeInv;
  float2 clipToWindowScale;
  float2 pixelOffset;
};
struct InstanceData
{
  float3x4 transform;
  float3x4 prevTransform;
};
PlanarViewConstants View()
{
  PlanarViewConstants view;
  view.matWorldToClip = world_to_clip;
  view.matClipToView = clip_to_view;
  view.matViewToWorld = view_to_world;
  view.viewportSizeInv = size.zw;
  view.clipToWindowScale = float2(0.5f, -0.5f) * size.xy;
  view.pixelOffset = 0.f;
  return view;
}
#include "THE_FUNCTIONS"
#if defined(HERS_VS)
void main(float3 i_place : POSITION, out float4 o_position : SV_Position, out float3 o_object : OBJECTPOS)
{
  o_position = mul(float4(i_place, 1.f), world_to_clip);
  o_object = i_place;
}
#elif defined(HERS_PS)
void main(float4 position : SV_Position, float3 object_place : OBJECTPOS, uint face : SV_PrimitiveID, out uint number : SV_Target0, out float2 own : SV_Target7)
{
  InstanceData instance;
  instance.transform = float3x4(1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f);
  instance.prevTransform = instance.transform;
  float clip_depth;
  float view_depth;
  number = face + 1u;
  GetMotionVector(View(), View(), instance, object_place, object_place, clip_depth, view_depth);
  own = float2(0.f, view_depth);
}
#else
Texture2D<float> depth : register(t0);
Texture2D<float2> own : register(t1);
RWTexture2D<float4> places : register(u0);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  places[id.xy] = (depth[id.xy] < 1.f ? float4(ViewDepthToWorldPos(View(), int2(id.xy), own[id.xy].y), 1.f) : 0.f);
}
#endif
#endif
