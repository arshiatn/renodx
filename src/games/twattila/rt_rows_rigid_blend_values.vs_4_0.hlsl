// Attila blended rigid rows with what a hit's material needs of each instance (rt_capture_values.hlsli):
// motion_record_rigid_blend_sm3's (_wind_sm3's) rows and record of the game's 0xB06CB969 and 0x10FE7EBC (one input signature),
// one point an instance through stream output.
#include "./motion.hlsli"
#include "./rt_capture_values.hlsli"

void main(
  float4 v0 : POSITION0,
  float2 v1 : TEXCOORD0,
  float4 v2 : NORMAL0,
  float4 v3 : NORMAL1,
  float4 v4 : NORMAL2,
  float4 v5 : COLOR0,
  float4 v6 : POSITION1,
  float4 v7 : POSITION2,
  float4 v8 : POSITION3,
  float4 v9 : TEXCOORD1,
  out float4 motion_row0 : TEXCOORD0,
  out float4 motion_row1 : TEXCOORD1,
  out float4 motion_row2 : TEXCOORD2,
  out uint4 motion_record : TEXCOORD3,
  out RtInstanceValues rt_values)
{
  motion_row0 = v6;
  motion_row1 = v7;
  motion_row2 = v8;
  motion_record = uint4(motion_unit.x, motion_unit.w, 0u, 0u);
  rt_values = (RtInstanceValues)0;
  rt_values.words0.xy = asuint(v9.zw);
  rt_values.words4 = asuint(v6);
  rt_values.words8 = asuint(v7);
  rt_values.words12 = asuint(v8);
}
