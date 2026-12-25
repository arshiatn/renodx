// Attila tree rows with what a hit's material needs of each instance (rt_capture_values.hlsli): motion_record_tree's rows and
// record of the game's branches and leaves (one input signature), or with RT_ROWS_UPRIGHT rt_rows_tree_upright's, one point an
// instance through stream output.
#include "./motion.hlsli"
#include "./rt_capture_values.hlsli"

void main(
  float4 v0 : POSITION0,
  float4 v1 : POSITION1,
  float4 v2 : POSITION2,
  float4 v3 : POSITION3,
  float4 v4 : POSITION4,
  float2 v5 : POSITION5,
  float4 v6 : POSITION6,
  float4 v7 : POSITION7,
  float4 v8 : TEXCOORD0,
  float4 v9 : TEXCOORD1,
  float4 v10 : TEXCOORD2,
  float4 v11 : TEXCOORD3,
  float4 v12 : TEXCOORD4,
  float4 v13 : TEXCOORD5,
  float3 v14 : TEXCOORD6,
  out float4 motion_row0 : TEXCOORD0,
  out float4 motion_row1 : TEXCOORD1,
  out float4 motion_row2 : TEXCOORD2,
  out uint4 motion_record : TEXCOORD3,
  out RtInstanceValues rt_values)
{
#if defined(RT_ROWS_UPRIGHT)
  motion_row0 = v11;
  motion_row1 = v12;
  motion_row2 = v13;
  motion_record = uint4(0u, 0u, 0u, asuint(1.f - v14.y));
#else
  motion_row0 = v8;
  motion_row1 = v9;
  motion_row2 = v10;
  motion_record = uint4(motion_unit.x, motion_unit.w, 0u, asuint(1.f - v14.y));
#endif
  rt_values.words0 = asuint(float4(v14.x, 1.f - v14.y, v14.z, 0.f));
  // The rows along the ground, whichever ones its shape stands by: the game turns a tree's normal by them alone.
  rt_values.words4 = asuint(v8);
  rt_values.words8 = asuint(v9);
  rt_values.words12 = asuint(v10);
}
