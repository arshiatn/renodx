// Ryse: Son of Rome sun shadow mask, a permutation of sunshadow02 (the kernel scaled per pixel). From 0xC3C994D9.ps_5_0.cso (3Dmigoto;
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
SamplerComparisonState SAMPLER_STATE_depthMapSampler_s : register(s1);
Texture2D<float4> sceneDepthSampler : register(t0);
Texture2D<float4> sRotSampler : register(t1);
Texture2D<float4> depthMapSampler0 : register(t2);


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

  r0.x = sceneDepthSampler.Sample(sceneDepthSampler_s, v2.xy).x;
  r0.yzw = v3.xyz * r0.xxx;
  r0.y = dot(r0.yzw, r0.yzw);
  r0.y = sqrt(r0.y);
  r1.xyz = vBasisMagnitudes.xyz * r0.xxx;
  r0.zw = v0.xy * r1.xy;
  r2.xyzw = vWBasisX.xyzw * r0.zzzz;
  r1.xyzw = vWBasisZ.xyzw * r1.zzzz + r2.xyzw;
  r1.xyzw = vWBasisY.xyzw * r0.wwww + r1.xyzw;
  r1.xyzw = vCamPos.xyzw + r1.xyzw;
  r0.zw = r1.xy / r1.ww;
  r1.x = -fDepthTestBias.x + r1.z;
  r1.x = max(0, r1.x);
  r1.x = min(0.999998987, r1.x);
  // Sun Shadow Softness: the lit share from PCSS in place of the game's rotated filter.
  float pcss_lit = -1.f;
  if (SI.sun_shadow_softness > 0.f) {
    float2 screen_size;
    sceneDepthSampler.GetDimensions(screen_size.x, screen_size.y);
    pcss_lit = RyseSunShadowPcss(depthMapSampler0, SAMPLER_STATE_depthMapSampler_s, float3(r0.zw, r1.x), vWBasisX.xyz, vWBasisY.xyz,
                                 vWBasisZ.xyz, vBasisMagnitudes.xyz, screen_size, v0.xy);
  }
  r1.yzw = ddx_coarse(r0.wzz);
  r2.xyz = ddy_coarse(r0.wzz);
  r1.yzw = max(abs(r2.xyz), abs(r1.yzw));
  r1.yzw = KernelAdjustmentParams.xxx / r1.yzw;
  r1.yzw = max(float3(1,1,1), r1.yzw);
  r1.yzw = min(KernelAdjustmentParams.yyy, r1.yzw);
  r1.yzw = r1.yzw * r0.yyy;
  r1.yzw = max(float3(1,1,1), r1.yzw);
  r1.yzw = fKernelRadius.yxx * r1.yzw;
  r1.yzw = min(KernelAdjustmentParams.zzz, r1.yzw);
  r0.y = 15 * r1.y;
  r1.yzw = vInvShadowMapSize.xxx * r1.yzw;
  r2.xy = v1.zw * r0.xx + v1.xy;
  r2.xy = r2.xy * r0.yy;
  r2.xy = sRotSampler.Sample(sRotSampler_s, r2.xy).xy;
  r2.xyz = r2.yxx * r1.yzw;
  r2.w = -r2.x;
  r3.xyzw = irreg_kernel_2d[0].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[0].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r0.zwzw;
  r4.x = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.x).x;
  r4.y = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.x).x;
  r3.xyzw = irreg_kernel_2d[1].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[1].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r0.zwzw;
  r4.z = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.x).x;
  r4.w = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.x).x;
  r0.y = dot(r4.xyzw, float4(0.0833333358,0.0833333358,0.0833333358,0.0833333358));
  r3.xyzw = irreg_kernel_2d[2].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[2].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r0.zwzw;
  r4.x = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.x).x;
  r4.y = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.x).x;
  r3.xyzw = irreg_kernel_2d[3].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[3].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r0.zwzw;
  r4.z = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.x).x;
  r4.w = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.x).x;
  r1.y = dot(r4.xyzw, float4(0.0833333358,0.0833333358,0.0833333358,0.0833333358));
  r0.y = r1.y + r0.y;
  r3.xyzw = irreg_kernel_2d[4].yyzz * r2.xzzw;
  r3.xyzw = r2.zwxz * irreg_kernel_2d[4].xxww + r3.xyzw;
  r3.xyzw = r3.xyzw + r0.zwzw;
  r4.x = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.xy, r1.x).x;
  r4.y = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r3.zw, r1.x).x;
  r3.xyzw = irreg_kernel_2d[5].yyzz * r2.xyzw;
  r2.xyzw = r2.zwxz * irreg_kernel_2d[5].xxww + r3.xyzw;
  r2.xyzw = r2.xyzw + r0.zwzw;
  r0.zw = float2(-0.5,-0.5) + r0.zw;
  r0.zw = abs(r0.zw) + abs(r0.zw);
  r0.z = max(r0.z, r0.w);
  r0.z = r0.z * r0.z;
  r0.z = r0.z * r0.z;
  r0.z = r0.z * r0.z;
  r0.z = saturate(-fShadowFadingDist.x * r0.z + 1);
  r4.z = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r2.xy, r1.x).x;
  r4.w = depthMapSampler0.SampleCmpLevelZero(SAMPLER_STATE_depthMapSampler_s, r2.zw, r1.x).x;
  r0.w = dot(r4.xyzw, float4(0.0833333358,0.0833333358,0.0833333358,0.0833333358));
  r0.y = r0.y + r0.w;
  if (pcss_lit >= 0.f) r0.y = pcss_lit;
  r0.y = -r0.y * r0.y + 1;
  r0.y = r0.y * r0.z;
  r1.xy = v0.xy;
  r1.z = 1;
  r0.xzw = r1.xyz * r0.xxx;
  r1.xyzw = TexGen2._m10_m11_m12_m13 * r0.zzzz;
  r1.xyzw = r0.xxxx * TexGen2._m00_m01_m02_m03 + r1.xyzw;
  r1.xyzw = r0.wwww * TexGen2._m20_m21_m22_m23 + r1.xyzw;
  r1.xyzw = TexGen2._m30_m31_m32_m33 + r1.xyzw;
  r0.xz = r1.xy / r1.ww;
  r0.w = r1.z * fOneDivFarDist.x + -0.975000024;
  r0.w = 40.0000381 * r0.w;
  r0.xz = r0.xz * float2(2,2) + float2(-1,-1);
  r0.xz = min(float2(1,1), abs(r0.xz));
  r0.xz = -BlendInfo.zz + r0.xz;
  r0.xz = BlendInfo.ww * r0.xz;
  r0.x = max(r0.x, r0.z);
  r0.x = saturate(max(r0.x, r0.w));
  r0.x = r0.y * r0.x;
  r0.z = cmp(TexGen2._m33 != 0.000000);
  o0.xyzw = r0.zzzz ? r0.xxxx : r0.yyyy;
  return;
}
