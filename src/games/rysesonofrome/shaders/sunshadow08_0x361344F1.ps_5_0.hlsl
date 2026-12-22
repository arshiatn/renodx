// Ryse: Son of Rome sun shadow mask, a permutation of sunshadow00 (the kernel scaled per pixel). From 0x361344F1.ps_5_0.cso (3Dmigoto;
// ShaderCache.pak, in no frame trace yet: test/tw_ryse_permutations against the game's bytes). Sun Shadow Softness
// (SI.sun_shadow_softness) swaps its kernel for contact-hardening PCSS (sun_shadow_pcss.hlsli).
#include "../shared.h"
#include "../sun_shadow_pcss.hlsli"

cbuffer PER_BATCH : register(b0)
{
  float4 vBasisMagnitudes : packoffset(c0);
  float4 vWBasisY : packoffset(c1);
  float4 vAdaption : packoffset(c2);
  float4 vWBasisX : packoffset(c3);
  float4 BlendInfo : packoffset(c4);
  float4 irreg_kernel_2d[8] : packoffset(c5);
  float4 KernelAdjustmentParams : packoffset(c13);
  float4 PS_NearFarClipDist : packoffset(c14);
  row_major float4x4 TexGen2 : packoffset(c15);
  float4 fDepthShift : packoffset(c19);
  float4 fShadowFadingDist : packoffset(c20);
  float4 vCamPos : packoffset(c21);
  float4 fOneDivFarDist : packoffset(c22);
  float4 vWBasisZ : packoffset(c23);
  float4 fDepthTestBias : packoffset(c24);
  float4 vInvShadowMapSize : packoffset(c25);
  float4 fKernelRadius : packoffset(c26);
}

SamplerState sceneDepthSampler_s : register(s0);
SamplerState sRotSampler_s : register(s2);
SamplerState edgeMaskS_s : register(s5);
SamplerComparisonState SAMPLER_STATE_depthMapSampler_s : register(s1);
Texture2D<float4> sceneDepthSampler : register(t0);
Texture2D<float4> sRotSampler : register(t1);
Texture2D<float4> depthMapSampler0 : register(t2);
Texture2D<float4> edgeMaskS : register(t5);


// 3Dmigoto declarations
#define cmp -


void main(
  float4 v0 : SV_POSITION0,
  float4 v1 : TEXCOORD0,
  float4 v2 : TEXCOORD1,
  float3 v3 : TEXCOORD4,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2,r3,r4;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.x = edgeMaskS.Sample(edgeMaskS_s, v2.xy).x;
  r0.x = max(vAdaption.z, r0.x);
  r0.xyz = fKernelRadius.yxx * r0.xxx;
  r0.w = sceneDepthSampler.Sample(sceneDepthSampler_s, v2.xy).x;
  r1.xyz = v3.xyz * r0.www;
  r1.x = dot(r1.xyz, r1.xyz);
  r1.x = sqrt(r1.x);
  r1.yzw = vBasisMagnitudes.xyz * r0.www;
  r1.yz = v0.xy * r1.yz;
  r2.xyzw = vWBasisX.xyzw * r1.yyyy;
  r2.xyzw = vWBasisZ.xyzw * r1.wwww + r2.xyzw;
  r2.xyzw = vWBasisY.xyzw * r1.zzzz + r2.xyzw;
  r2.xyzw = vCamPos.xyzw + r2.xyzw;
  r1.yz = r2.xy / r2.ww;
  r1.w = -fDepthTestBias.x + r2.z;
  r1.w = max(0, r1.w);
  r1.w = min(0.999998987, r1.w);
  // Sun Shadow Softness: the lit share from PCSS in place of the game's rotated filter.
  float pcss_lit = -1.f;
  if (SI.sun_shadow_softness > 0.f) {
    float2 screen_size;
    sceneDepthSampler.GetDimensions(screen_size.x, screen_size.y);
    pcss_lit = RyseSunShadowPcss(depthMapSampler0, SAMPLER_STATE_depthMapSampler_s, float3(r1.yz, r1.w), vWBasisX.xyz, vWBasisY.xyz,
                                 vWBasisZ.xyz, vBasisMagnitudes.xyz, screen_size, v0.xy);
  }
  r2.xyz = ddx_coarse(r1.zyy);
  r3.xyz = ddy_coarse(r1.zyy);
  r2.xyz = max(abs(r3.xyz), abs(r2.xyz));
  r2.xyz = KernelAdjustmentParams.xxx / r2.xyz;
  r2.xyz = max(float3(1,1,1), r2.xyz);
  r2.xyz = min(KernelAdjustmentParams.yyy, r2.xyz);
  r2.xyz = r2.xyz * r1.xxx;
  r2.xyz = max(float3(1,1,1), r2.xyz);
  r0.xyz = r2.xyz * r0.xyz;
  r0.xyz = min(KernelAdjustmentParams.zzz, r0.xyz);
  r1.x = 15 * r0.x;
  r0.xyz = vInvShadowMapSize.xxx * r0.xyz;
  r2.xy = v1.zw * r0.ww + v1.xy;
  r2.xy = r2.xy * r1.xx;
  r2.xy = sRotSampler.Sample(sRotSampler_s, r2.xy).xy;
  r2.xyz = r2.yxx * r0.xyz;
  r2.w = -r2.x;
  r3.xyzw = irreg_kernel_2d[0].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[0].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r1.yzyz;
  r4.x = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.w).x;
  r4.y = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.w).x;
  r3.xyzw = irreg_kernel_2d[1].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[1].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r1.yzyz;
  r4.z = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.w).x;
  r4.w = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.w).x;
  r0.x = dot(r4.xyzw, float4(0.0833333358,0.0833333358,0.0833333358,0.0833333358));
  r3.xyzw = irreg_kernel_2d[2].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[2].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r1.yzyz;
  r4.x = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.w).x;
  r4.y = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.w).x;
  r3.xyzw = irreg_kernel_2d[3].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[3].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r1.yzyz;
  r4.z = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.w).x;
  r4.w = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.w).x;
  r0.y = dot(r4.xyzw, float4(0.0833333358,0.0833333358,0.0833333358,0.0833333358));
  r0.x = r0.x + r0.y;
  r3.xyzw = irreg_kernel_2d[4].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[4].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r1.yzyz;
  r4.x = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.w).x;
  r4.y = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.w).x;
  r3.xyzw = irreg_kernel_2d[5].yyzz * r2.xyzw;
  r2.xyzw = r2.zwxz * irreg_kernel_2d[5].xxww + r3.xyzw;
  r2.xyzw = r2.xyzw + r1.yzyz;
  r0.yz = float2(-0.5,-0.5) + r1.yz;
  r0.yz = abs(r0.yz) + abs(r0.yz);
  r0.y = max(r0.y, r0.z);
  r0.y = r0.y * r0.y;
  r0.y = r0.y * r0.y;
  r0.y = r0.y * r0.y;
  r0.y = saturate(-fShadowFadingDist.x * r0.y + 1);
  r4.z = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r2.xy, r1.w).x;
  r4.w = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r2.zw, r1.w).x;
  r0.z = dot(r4.xyzw, float4(0.0833333358,0.0833333358,0.0833333358,0.0833333358));
  r0.x = r0.x + r0.z;
  if (pcss_lit >= 0.f) r0.x = pcss_lit;
  r0.x = -r0.x * r0.x + 1;
  r0.x = r0.x * r0.y;
  r1.xy = v0.xy;
  r1.z = 1;
  r0.yzw = r1.xyz * r0.www;
  r1.xyzw = TexGen2._m10_m11_m12_m13 * r0.zzzz;
  r1.xyzw = r0.yyyy * TexGen2._m00_m01_m02_m03 + r1.xyzw;
  r1.xyzw = r0.wwww * TexGen2._m20_m21_m22_m23 + r1.xyzw;
  r1.xyzw = TexGen2._m30_m31_m32_m33 + r1.xyzw;
  r0.yz = r1.xy / r1.ww;
  r0.w = r1.z * fOneDivFarDist.x + -0.975000024;
  r0.w = 40.0000381 * r0.w;
  r0.yz = r0.yz * float2(2,2) + float2(-1,-1);
  r0.yz = min(float2(1,1), abs(r0.yz));
  r0.yz = -BlendInfo.zz + r0.yz;
  r0.yz = BlendInfo.ww * r0.yz;
  r0.y = max(r0.y, r0.z);
  r0.y = saturate(max(r0.y, r0.w));
  r0.y = r0.x * r0.y;
  r0.z = cmp(TexGen2._m33 != 0.000000);
  o0.xyzw = r0.zzzz ? r0.yyyy : r0.xxxx;
  return;
}
