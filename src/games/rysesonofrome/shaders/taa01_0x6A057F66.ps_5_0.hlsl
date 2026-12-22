// Ryse: Son of Rome's other TAA (no color box of the history's neighbors, a sharpened current color). From
// 0x6A057F66.ps_5_0.cso (3Dmigoto).
// Stock: current t0 (center and the four pixels around), history t1, linear depth t2, packed velocity t3 (the
// reprojection as taa00's), squares in and square root out, vParams: x sharpening, z / w the blend. Its saturate cut every
// highlight at Paper White: kept with the game's own SDR look (HDR 0) alone.
#include "../shared.h"

cbuffer PER_BATCH : register(b0)
{
  row_major float4x4 mViewProjPrev : packoffset(c0);
  float4 vParams : packoffset(c4);
  float4 WorldViewPos : packoffset(c5);
  float4 PS_NearFarClipDist : packoffset(c6);
  float4 PS_ScreenSize : packoffset(c7);
}

SamplerState _tex0_s : register(s0);
SamplerState _tex1_s : register(s1);
SamplerState _tex2_s : register(s2);
SamplerState _tex3_s : register(s3);
Texture2D<float4> _tex0 : register(t0);
Texture2D<float4> _tex1 : register(t1);
Texture2D<float4> _tex2 : register(t2);
Texture2D<float4> _tex3 : register(t3);

#define cmp -

void main(
  float4 v0 : SV_Position0,
  float4 v1 : TEXCOORD0,
  float4 v2 : TEXCOORD1,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2,r3,r4,r5;

  r0.x = _tex2.Sample(_tex2_s, v1.xy).x;
  r0.xyz = v2.xyz * r0.xxx + WorldViewPos.xyz;
  r1.xyz = mViewProjPrev._m20_m21_m23 * r0.zzz + mViewProjPrev._m30_m31_m33;
  r0.yzw = mViewProjPrev._m10_m11_m13 * r0.yyy + r1.xyz;
  r0.xyz = mViewProjPrev._m00_m01_m03 * r0.xxx + r0.yzw;
  r0.xy = r0.xy / r0.zz;
  r0.xy = -v1.xy + r0.xy;
  r0.zw = _tex3.Sample(_tex3_s, v1.xy).xy;
  r1.xy = float2(-0.498039216,-0.498039216) + r0.zw;
  r0.z = cmp(r0.z == 0.000000);
  r1.zw = r1.xy + r1.xy;
  r1.xy = cmp(float2(0,0) < r1.xy);
  r1.xy = r1.xy ? float2(1,1) : float2(-1,-1);
  r1.zw = r1.zw * r1.zw;
  r1.xy = r1.zw * r1.xy;
  r0.xy = r0.zz ? r0.xy : r1.xy;
  r0.xy = v1.xy + r0.xy;
  r0.xyz = _tex1.Sample(_tex1_s, r0.xy).xyz;
  r0.xyz = r0.xyz * abs(r0.xyz);
  r1.xy = -PS_ScreenSize.zw + v1.xy;
  r1.xyz = _tex0.Sample(_tex0_s, r1.xy).xyz;
  r2.xyz = r1.xyz * abs(r1.xyz);
  r3.xyzw = PS_ScreenSize.zwzw * float4(1,-1,-1,1) + v1.xyxy;
  r4.xyz = _tex0.Sample(_tex0_s, r3.xy).xyz;
  r3.xyz = _tex0.Sample(_tex0_s, r3.zw).xyz;
  r4.xyz = r4.xyz * abs(r4.xyz);
  r5.xyz = min(r4.xyz, r2.xyz);
  r2.xyz = max(r4.xyz, r2.xyz);
  r1.xyz = r1.xyz * abs(r1.xyz) + r4.xyz;
  r1.xyz = r3.xyz * abs(r3.xyz) + r1.xyz;
  r3.xyz = r3.xyz * abs(r3.xyz);
  r2.xyz = max(r3.xyz, r2.xyz);
  r3.xyz = min(r5.xyz, r3.xyz);
  r4.xy = PS_ScreenSize.zw + v1.xy;
  r4.xyz = _tex0.Sample(_tex0_s, r4.xy).xyz;
  r5.xyz = r4.xyz * abs(r4.xyz);
  r1.xyz = r4.xyz * abs(r4.xyz) + r1.xyz;
  r3.xyz = min(r5.xyz, r3.xyz);
  r2.xyz = max(r5.xyz, r2.xyz);
  r4.xyz = float3(0.25,0.25,0.25) * r1.xyz;
  r5.xyz = _tex0.Sample(_tex0_s, v1.xy).xyz;
  r5.xyz = r5.xyz * abs(r5.xyz) + -r4.xyz;
  // Stock: saturate. HDR keeps what is above 1, and a wide gamut's negatives as far as the pixels around have them.
  r4.xyz = vParams.xxx * r5.xyz + r4.xyz;
  r4.xyz = (HDR != 0.f) ? max(r4.xyz, min(0.f, r3.xyz)) : saturate(r4.xyz);
  r3.xyz = min(r4.xyz, r3.xyz);
  r0.xyz = max(r3.xyz, r0.xyz);
  r2.xyz = max(r4.xyz, r2.xyz);
  r0.xyz = min(r2.xyz, r0.xyz);
  r2.xyz = r4.xyz + -r0.xyz;
  r1.xyz = r1.xyz * float3(0.25,0.25,0.25) + -r4.xyz;
  r1.xyz = sqrt(abs(r1.xyz));
  r0.w = vParams.w + -vParams.z;
  r1.xyz = r1.xyz * r0.www + vParams.zzz;
  r1.xyz = rcp(r1.xyz);
  r1.xyz = saturate(r1.xyz);
  r0.xyz = r1.xyz * r2.xyz + r0.xyz;
  o0.w = 1 + -r1.x;
  // Stock: sqrt (signed here).
  o0.xyz = sign(r0.xyz) * sqrt(abs(r0.xyz));
}
