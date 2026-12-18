// sun.hlsl vs30_main (sm_3_0): the sun disc, projected with sun_VS's own matrices, so the main camera's jitter
// (anti_aliasing.hpp JitterCamera) never reaches it. All geometry of the frame takes the jitter [NV: DLSS SDK 310.9.16
// DLSS_Programming_Guide_Release.pdf §3.7 p21, §3.7.2 p22]: the main view's, clip x / y per w as the camera's rows get
// it, added x w (sun_jitter at b11: anti_aliasing.hpp OnSunDiscDraw; 0 in other views and after the tone mapper, where
// this is the game's code). [OURS] jitter x w, not §3.7.2's projection edit (jitter x view z): equal for a perspective
// projection, the exact viewport shift for any (anti_aliasing.hpp OnSunDiscDraw).

cbuffer sun_VS : register(b0)
{
  float4x4 g_world_view : packoffset(c0);
  float4x4 g_projection : packoffset(c4);
  float g_sun_scale : packoffset(c8);
}

cbuffer sun_jitter : register(b11)
{
  float4 sun_jitter;  // xy: clip x / y per w
}

void main(
  float4 v0 : POSITION0,
  float2 v1 : TEXCOORD0,
  out float4 o0 : SV_Position0,
  out float2 o1 : TEXCOORD0)
{
  float4 r0;
  r0.x = v0.x * g_sun_scale + g_world_view._m30;
  r0.y = v0.y * g_sun_scale + g_world_view._m31;
  r0.z = g_world_view._m32;
  r0.w = g_world_view._m33;
  o0.x = dot(r0.xyzw, g_projection._m00_m10_m20_m30);
  o0.y = dot(r0.xyzw, g_projection._m01_m11_m21_m31);
  o0.z = dot(r0.xyzw, g_projection._m02_m12_m22_m32);
  o0.w = dot(r0.xyzw, g_projection._m03_m13_m23_m33);
  o0.xy += sun_jitter.xy * o0.w;
  o1.xy = v1.xy;
  return;
}
