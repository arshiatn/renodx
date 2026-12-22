// Attila rigid rows with what a hit's material needs of each instance (rt_capture_values.hlsli): motion_record_rigid_sm3's
// (sm41's, _terrain_blend_sm3's) rows and record of the game's 0x347F3DD9, 0xD830AD9B, 0x9AEE504E and 0xE03E161C (one input
// signature), one point an instance through stream output, and the four vectors those shaders hand on.
#include "./motion.hlsli"
#include "./rt_capture_values.hlsli"

void main(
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
  rt_values.words0 = asuint(v9);
  rt_values.words4 = asuint(v10);
  rt_values.words8 = asuint(v11);
  rt_values.words12 = asuint(v12);
}
