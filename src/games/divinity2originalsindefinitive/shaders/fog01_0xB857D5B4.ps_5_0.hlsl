// ---- Created with 3Dmigoto v1.3.16 on Sun Nov 15 18:38:20 2026
// The orthographic camera's DeferredFog (EngineShaders.pak Orthographic/, level B). Fog (Extra): as fog00's.

cbuffer _Globals : register(b0)
{
  float4 VPtoRTScaleBias : packoffset(c0);
}

cbuffer PerFrame : register(b13)
{
  float4x4 global_LightPropertyMatrix : packoffset(c0);
  float4x3 global_FogPropertyMatrix : packoffset(c4);
  float4 global_Data : packoffset(c7);
  float4 global_Data2 : packoffset(c8);
}

cbuffer PerView : register(b12)
{
  row_major float4x4 global_View : packoffset(c0);
  row_major float4x4 global_Projection : packoffset(c4);
  row_major float4x4 global_ViewProjection : packoffset(c8);
  float4 global_ViewPos : packoffset(c12);
  float4 global_ViewInfo : packoffset(c13);
  float4 global_ScaleAndBias : packoffset(c14);
}

Texture2D<float4> LinearDepth : register(t0);
Texture2D<float4> Base : register(t1);


// 3Dmigoto declarations
#define cmp -
#include "../shared.h"


void main(
  float4 v0 : SV_Position0,
  float2 v1 : TexCoord0,
  float3 v2 : TexCoord1,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xy = -VPtoRTScaleBias.zw * global_ViewInfo.zw + v0.xy;
  r0.z = global_ViewInfo.w + -r0.y;
  r0.xy = r0.xz / global_ViewInfo.zw;
  r0.xy = r0.xy * float2(2,2) + float2(-1,-1);
  r1.xy = (int2)v0.xy;
  r1.zw = float2(0,0);
  r0.z = LinearDepth.Load(r1.xyz).x;
  r1.xyzw = Base.Load(r1.xyw).xyzw;
  r0.xyz = v2.xyz * r0.xyz;
  r2.xyz = global_View._m10_m11_m12 * r0.yyy;
  r0.xyw = r0.xxx * global_View._m00_m01_m02 + r2.xyz;
  r0.xyz = r0.zzz * global_View._m20_m21_m22 + r0.xyw;
  r0.w = global_ViewPos.y + r0.y;
  r0.x = dot(r0.xyz, r0.xyz);
  r0.x = sqrt(r0.x);
  r0.xy = saturate(-r0.xx * global_Data2.zx + global_Data2.wy);
  r0.z = -global_FogPropertyMatrix._m22 + r0.w;
  r0.z = r0.z / global_FogPropertyMatrix._m32;
  r0.x = max(r0.x, r0.z);
  r0.x = min(1, r0.x);
  // Fog (Extra): the scene's share past the height fog (x) and the distance fog (y), 1 = no fog;
  // the fog's part (1 - share) x SI.fog_strength.
  if (SI.fog_strength != 1.f) {
    r0.x = saturate(1.f - SI.fog_strength * (1.f - r0.x));
    r0.y = saturate(1.f - SI.fog_strength * (1.f - r0.y));
  }
  r2.x = global_FogPropertyMatrix._m10;
  r2.y = global_FogPropertyMatrix._m11;
  r2.z = global_FogPropertyMatrix._m12;
  r1.xyz = -r2.xyz + r1.xyz;
  o0.w = r1.w;
  r0.xzw = r0.xxx * r1.xyz + r2.xyz;
  r1.x = global_FogPropertyMatrix._m00;
  r1.y = global_FogPropertyMatrix._m01;
  r1.z = global_FogPropertyMatrix._m02;
  r0.xzw = -r1.xyz + r0.xzw;
  o0.xyz = r0.yyy * r0.xzw + r1.xyz;
  return;
}