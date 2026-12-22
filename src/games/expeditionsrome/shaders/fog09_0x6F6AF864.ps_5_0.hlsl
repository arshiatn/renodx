// Expeditions: Rome fog composite: exponential height fog, its colour from a cube map, plus volumetric fog (fog07's third form).
// From 0x6F6AF864.ps_5_0.cso (3Dmigoto). Volumetric Fog slider (HDR only, experimental) scales
// the volumetric part; height fog, light shaft occlusion and the rest stay stock.
#include "../shared.h"
Texture2D<float4> t3 : register(t3);

Texture3D<float4> t2 : register(t2);

TextureCube<float4> t1 : register(t1);

Texture2D<float4> t0 : register(t0);

SamplerState s3_s : register(s3);

SamplerState s2_s : register(s2);

SamplerState s1_s : register(s1);

SamplerState s0_s : register(s0);

cbuffer cb2 : register(b2)
{
  float4 cb2[8];
}

cbuffer cb1 : register(b1)
{
  float4 cb1[186];
}

cbuffer cb0 : register(b0)
{
  float4 cb0[1];
}




// 3Dmigoto declarations
#define cmp -


void main(
  float4 v0 : TEXCOORD0,
  float3 v1 : TEXCOORD1,
  float4 v2 : SV_POSITION0,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2,r3;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.x = t0.SampleLevel(s1_s, v0.xy, 0).x;
  r0.y = r0.x * cb1[61].x + cb1[61].y;
  r0.z = r0.x * cb1[61].z + -cb1[61].w;
  r0.z = 1 / r0.z;
  r0.y = r0.y + r0.z;
  r1.xyz = v1.xyz * r0.yyy;
  r0.z = dot(r1.xyz, r1.xyz);
  r0.z = sqrt(r0.z);
  r0.w = dot(r1.xyz, cb1[56].xyz);
  r0.z = r0.z / r0.w;
  r0.z = cb1[185].z * r0.z;
  r0.z = max(0, r0.z);
  r2.z = min(cb2[0].z, cb1[63].z);
  r0.w = cb1[63].z + -r2.z;
  r1.w = v1.z * r0.y + r0.w;
  r0.w = dot(r1.xyw, r1.xyw);
  r1.z = rsqrt(r0.w);
  r0.w = r1.z * r0.w;
  r0.z = max(cb2[0].w, r0.z);
  r3.x = dot(cb1[123].xyz, float3(1,1,1));
  r3.x = cmp(0 < r3.x);
  if (r3.x != 0) {
    r2.xy = cb1[63].xy;
    r2.w = 1;
    r2.x = dot(cb1[123].xyzw, r2.xyzw);
    r2.y = dot(r1.xyw, cb1[123].xyz);
    r2.x = -r2.x / r2.y;
    r2.y = cmp(0 < r2.x);
    r2.w = cmp(r2.x < 1);
    r2.y = r2.w ? r2.y : 0;
    r2.x = r2.x * r0.w;
    r2.x = max(r2.x, r0.z);
    r0.z = r2.y ? r2.x : r0.z;
  }
  r2.x = cmp(0 < r0.z);
  r2.y = r0.z * r1.z;
  r2.z = r2.y * r1.w + r2.z;
  r2.y = -r2.y * r1.w + r1.w;
  r0.z = -r0.z * r1.z + 1;
  r0.z = r0.z * r0.w;
  r1.z = -cb2[3].y + r2.z;
  r1.z = cb2[0].y * r1.z;
  r1.z = max(-127, r1.z);
  r1.z = exp2(-r1.z);
  r1.z = cb2[3].x * r1.z;
  r2.z = -cb2[1].w + r2.z;
  r2.z = cb2[1].y * r2.z;
  r2.z = max(-127, r2.z);
  r2.z = exp2(-r2.z);
  r2.z = cb2[1].z * r2.z;
  r1.z = r2.x ? r1.z : cb2[0].x;
  r2.z = r2.x ? r2.z : cb2[1].x;
  r0.z = r2.x ? r0.z : r0.w;
  r2.x = r2.x ? r2.y : r1.w;
  r2.y = cb2[0].y * r2.x;
  r2.y = max(-127, r2.y);
  r2.w = exp2(-r2.y);
  r2.w = 1 + -r2.w;
  r2.w = r2.w / r2.y;
  r3.x = -r2.y * 0.240226507 + 0.693147182;
  r2.y = cmp(0.00999999978 < abs(r2.y));
  r2.y = r2.y ? r2.w : r3.x;
  r2.x = cb2[1].y * r2.x;
  r2.x = max(-127, r2.x);
  r2.w = exp2(-r2.x);
  r2.w = 1 + -r2.w;
  r2.w = r2.w / r2.x;
  r3.x = -r2.x * 0.240226507 + 0.693147182;
  r2.x = cmp(0.00999999978 < abs(r2.x));
  r2.x = r2.x ? r2.w : r3.x;
  r2.x = r2.z * r2.x;
  r1.z = r1.z * r2.y + r2.x;
  r0.z = r1.z * r0.z;
  r2.xy = cmp(float2(0,0) < cb2[3].zw);
  if (r2.x != 0) {
    r1.z = saturate(r0.w * cb2[7].x + cb2[7].y);
    r2.xz = float2(1,-1) * cb2[6].yx;
    r3.x = dot(r1.xy, r2.xz);
    r3.y = dot(r1.xy, cb2[6].xy);
    r3.z = r1.w;
    r1.xyw = t1.SampleLevel(s2_s, r3.xyz, 0).xyz;
    r2.xzw = t1.SampleLevel(s2_s, r3.xyz, cb2[7].z).xyz;
    r1.xyw = -r2.xzw + r1.xyw;
    r1.xyz = r1.zzz * r1.xyw + r2.xzw;
    r1.xyz = cb2[2].xyz * r1.xyz;
  } else {
    r1.xyz = cb2[2].xyz;
  }
  r0.z = exp2(-r0.z);
  r0.z = min(1, r0.z);
  r0.z = max(cb2[2].w, r0.z);
  r0.w = cmp(cb2[3].w < r0.w);
  r0.w = r0.w ? r2.y : 0;
  r0.z = r0.w ? 1 : r0.z;
  r0.w = 1 + -r0.z;
  r1.xyz = r1.xyz * r0.www;
  r0.w = cmp(0 < cb2[7].w);
  if (r0.w != 0) {
    r0.y = r0.y * cb1[184].x + cb1[184].y;
    r0.y = log2(r0.y);
    r0.y = cb1[184].z * r0.y;
    r2.z = cb1[183].z * r0.y;
    r0.yw = -cb1[125].xy + v2.xy;
    r2.xy = cb1[185].xy * r0.yw;
    r2.xyzw = t2.SampleLevel(s0_s, r2.xyz, 0).xyzw;
    if (HDR >= 1.f) r2.xyzw = ScaleVolumetricFog(r2.xyzw, SI.volumetric_fog);
  } else {
    r2.xyzw = float4(0,0,0,1);
  }
  r1.xyz = r1.xyz * r2.www + r2.xyz;
  r2.w = r2.w * r0.z;
  r0.y = t3.Sample(s3_s, v0.xy).x;
  r0.yzw = r1.xyz * r0.yyy;
  r2.xyz = cb1[129].yyy * r0.yzw;
  r0.y = cmp(0 < cb0[0].x);
  r0.x = cmp(r0.x == 0.000000);
  r0.x = r0.x ? r0.y : 0;
  o0.xyzw = r0.xxxx ? float4(0,0,0,1) : r2.xyzw;
  return;
}