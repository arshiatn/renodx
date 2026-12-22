// Attila placed rope rows with what a hit's material needs of each instance (rt_capture_values.hlsli): the instance rows of the
// game's 0x3926A823, one point an instance through stream output.
#include "./rt_capture_values.hlsli"

void main(
  float3 v0 : POSITION0,
  float3 v1 : NORMAL0,
  float2 v2 : TEXCOORD0,
  float2 v3 : TEXCOORD1,
  float2 v4 : TEXCOORD2,
  float4 v5 : POSITION1,
  float4 v6 : POSITION2,
  float4 v7 : POSITION3,
  float4 v8 : POSITION4,
  out float4 row0 : TEXCOORD0,
  out float4 row1 : TEXCOORD1,
  out float4 row2 : TEXCOORD2,
  out uint4 record : TEXCOORD3,
  out RtInstanceValues rt_values)
{
  row0 = v5;
  row1 = v6;
  row2 = v7;
  record = 0u;
  rt_values = (RtInstanceValues)0;
  rt_values.words0.x = asuint(v8.w);
}
