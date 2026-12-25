/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// FN's shaders (tests.cpp TestFaceNormals). DONUT_PS: the add-on's own line for the drawn triangle's normal in plain text, packed by Donut's
// function; TURNED_PS: the planted fault, the cross product as RTXDI has it for her right-handed world; HERS_PS: RTXDI's Vulkan line
// (RasterizedGBuffer.hlsl:146) on the interpolated place of the map; UNPACK_CS: the helper's unpacking beside Donut's. "THE_FUNCTIONS": Donut's own
// functions, for UNPACK_CS the helper's UnpackFace too, read from their files.
#define select(condition, yes, no) ((condition) ? (yes) : (no))
#include "THE_FUNCTIONS"

#if defined(UNPACK_CS)
StructuredBuffer<uint> texels : register(t0);
RWStructuredBuffer<float4> answers : register(u0);  // the helper's normal, 1: it says there is one; Donut's normal, its texel packed again

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  float3 face;
  const bool there = UnpackFace(texels[id.x], face);
  const float3 theirs = octToNdirUnorm32(texels[id.x] & 0xFFFEFFFFu);  // the lowest bit of the upper half says a plant, no part of its normal
  answers[2u * id.x] = float4(face, there ? 1.f : 0.f);
  answers[2u * id.x + 1u] = float4(theirs, asfloat(ndirToOctUnorm32(face)));
}
#elif defined(HERS_PS)
void main(float4 position : SV_Position, float3 i_place : OBJECTPOS, uint face : SV_PrimitiveID, out uint number : SV_Target0, out uint normal : SV_Target5)
{
  number = face + 1u;
  normal = ndirToOctUnorm32(normalize(cross(ddx(i_place), ddy(i_place))));  // turned as ours, so that only the places differ
}
#else
cbuffer face_rows : register(b11)
{
  float4 way[3];
}

void main(float4 position : SV_Position, uint face : SV_PrimitiveID, out uint number : SV_Target0, out uint normal : SV_Target5)
{
  const float3 at = float3(position.xy, 1.f);
  const float3 place = float3(dot(way[0].xyz, at), dot(way[1].xyz, at), dot(way[2].xyz, at)) * position.w;
  number = face + 1u;
#if defined(TURNED_PS)
  normal = ndirToOctUnorm32(normalize(cross(ddy(place), ddx(place))));
#else
  normal = ndirToOctUnorm32(normalize(cross(ddx(place), ddy(place))));
#endif
}
#endif
