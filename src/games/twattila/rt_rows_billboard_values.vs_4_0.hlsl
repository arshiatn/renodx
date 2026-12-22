// What a hit's material needs of each of Attila's far trees (rt_capture_values.hlsli; the game's 0x4D50E1C7 and its other
// builds, one input signature), one point an instance through stream output. No rows: the cards are captured each frame.
#include "./rt_capture_values.hlsli"

void main(
  float4 v0 : POSITION0,
  float4 v1 : TEXCOORD0,
  float4 v2 : TEXCOORD1,
  float4 v3 : TEXCOORD2,
  float v4 : TEXCOORD3,
  out RtInstanceValues rt_values)
{
  rt_values = (RtInstanceValues)0;
  rt_values.words0 = asuint(float4(v3.w, v3.y, 1.f - v2.w, v4));
}
