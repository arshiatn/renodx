// ---- Created with 3Dmigoto v1.3.16 on Tue Dec 22 09:20:46 2026

cbuffer lense_flare_PS : register(b0)
{
  float2 texel_size : packoffset(c0);
}

SamplerState input_sampler_s : register(s0);
Texture2D<float4> input_sampler : register(t0);


#include "../shared.h"

// 3Dmigoto declarations
#define cmp -


void main(
  float4 v0 : SV_Position0,
  float4 v1 : COLOR0,
  float2 v2 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2,r3;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xy = texel_size.xy + v2.xy;
  r0.zw = float2(-0.5,-0.5) + r0.xy;
  r1.xyzw = input_sampler.SampleLevel(input_sampler_s, r0.xy, r0.y).xyzw;
  r2.xyzw = float4(3.5999999,3.5999999,3,3) * r0.zwzw;
  r0.x = dot(r2.zw, r2.zw);
  r0.y = dot(r2.xy, r2.xy);
  r0.xy = sqrt(r0.xy);
  r0.xy = r0.xy + r0.xy;
  r0.xy = min(float2(1,1), r0.xy);
  r0.xy = float2(1,1) + -r0.xy;
  r2.xy = r0.zw * float2(3,3) + float2(0.5,0.5);
  r2.xyzw = input_sampler.SampleLevel(input_sampler_s, r2.xy, r2.y).xyzw;
  r2.xyz = r2.xyz * r0.xxx;
  r0.x = dot(r2.xyz, float3(1,1,1));
  r0.x = 0.800000012 * r0.x;
  r0.x = log2(r0.x);
  r0.x = saturate(0.693147182 * r0.x);
  r2.xyz = r2.xyz * r0.xxx;
  r2.xyz = float3(0,0.200000003,1.60000002) * r2.xyz;
  r3.xy = r0.zw * float2(3.5999999,3.5999999) + float2(0.5,0.5);
  r3.xyzw = input_sampler.SampleLevel(input_sampler_s, r3.xy, r3.y).xyzw;
  r3.xyz = r3.xyz * r0.yyy;
  r0.x = dot(r3.xyz, float3(1,1,1));
  r0.x = 0.800000012 * r0.x;
  r0.x = log2(r0.x);
  r0.x = saturate(0.693147182 * r0.x);
  r3.xyz = r3.xyz * r0.xxx;
  r2.xyz = r3.xyz * float3(1,0.100000001,5) + r2.xyz;
  r3.xyzw = float4(1.32000005,1.32000005,1.20000005,1.20000005) * r0.zwzw;
  r0.x = dot(r3.xy, r3.xy);
  r0.y = dot(r3.zw, r3.zw);
  r0.xy = sqrt(r0.xy);
  r0.xy = r0.xy + r0.xy;
  r0.xy = min(float2(1,1), r0.xy);
  r0.xy = float2(1,1) + -r0.xy;
  r3.xy = r0.zw * float2(1.32000005,1.32000005) + float2(0.5,0.5);
  r3.xyzw = input_sampler.SampleLevel(input_sampler_s, r3.xy, r3.y).xyzw;
  r3.xyz = r3.xyz * r0.xxx;
  r0.x = dot(r3.xyz, float3(1,1,1));
  r0.x = 0.800000012 * r0.x;
  r0.x = log2(r0.x);
  r0.x = saturate(0.693147182 * r0.x);
  r3.xyz = r3.xyz * r0.xxx;
  r2.xyz = r3.xyz * float3(0,0,4) + r2.xyz;
  r3.xy = r0.zw * float2(1.20000005,1.20000005) + float2(0.5,0.5);
  r3.xyzw = input_sampler.SampleLevel(input_sampler_s, r3.xy, r3.y).xyzw;
  r3.xyz = r3.xyz * r0.yyy;
  r0.x = dot(r3.xyz, float3(1,1,1));
  r0.x = 0.800000012 * r0.x;
  r0.x = log2(r0.x);
  r0.x = saturate(0.693147182 * r0.x);
  r3.xyz = r3.xyz * r0.xxx;
  r2.xyz = r3.xyz * float3(0.0599999987,0,3) + r2.xyz;
  r3.xyzw = float4(-0.444000006,-0.444000006,-0.40200001,-0.40200001) * r0.zwzw;
  r0.x = dot(r3.xy, r3.xy);
  r0.y = dot(r3.zw, r3.zw);
  r0.xy = sqrt(r0.xy);
  r0.xy = r0.xy + r0.xy;
  r0.xy = min(float2(1,1), r0.xy);
  r0.xy = float2(1,1) + -r0.xy;
  r3.xy = r0.zw * float2(-0.444000006,-0.444000006) + float2(0.5,0.5);
  r3.xyzw = input_sampler.SampleLevel(input_sampler_s, r3.xy, r3.y).xyzw;
  r3.xyz = r3.xyz * r0.xxx;
  r0.x = dot(r3.xyz, float3(1,1,1));
  r0.x = 0.800000012 * r0.x;
  r0.x = log2(r0.x);
  r0.x = saturate(0.693147182 * r0.x);
  r3.xyz = r3.xyz * r0.xxx;
  r2.xyz = r3.xyz * float3(1,0.100000001,0.100000001) + r2.xyz;
  r3.xy = r0.zw * float2(-0.40200001,-0.40200001) + float2(0.5,0.5);
  r3.xyzw = input_sampler.SampleLevel(input_sampler_s, r3.xy, r3.y).xyzw;
  r3.xyz = r3.xyz * r0.yyy;
  r0.x = dot(r3.xyz, float3(1,1,1));
  r0.x = 0.800000012 * r0.x;
  r0.x = log2(r0.x);
  r0.x = saturate(0.693147182 * r0.x);
  r3.xyz = r3.xyz * r0.xxx;
  r2.xyz = r3.xyz * float3(0.100000001,1,0.100000001) + r2.xyz;
  r0.xy = float2(-0.360000014,-0.360000014) * r0.zw;
  r0.zw = r0.zw * float2(-0.360000014,-0.360000014) + float2(0.5,0.5);
  r3.xyzw = input_sampler.SampleLevel(input_sampler_s, r0.zw, r0.w).xyzw;
  r0.x = dot(r0.xy, r0.xy);
  r0.x = sqrt(r0.x);
  r0.x = r0.x + r0.x;
  r0.x = min(1, r0.x);
  r0.x = 1 + -r0.x;
  r0.xyz = r0.xxx * r3.xyz;
  r0.w = dot(r0.xyz, float3(1,1,1));
  r0.w = 0.800000012 * r0.w;
  r0.w = log2(r0.w);
  r0.w = saturate(0.693147182 * r0.w);
  r0.xyz = r0.xyz * r0.www;
  r0.xyz = r0.xyz * float3(0,0,2) + r2.xyz;
  r0.xyz = float3(0.0299999993,0.0299999993,0.0299999993) * r0.xyz;
  // Lens Flare slider: the ghosts alone (1: the game's). Drawn in the scene's own linear light: nothing to clamp.
  o0.xyz = r1.xyz * float3(0.100000001,0.100000001,0.100000001) + r0.xyz * SI.lensflare;
  o0.w = 1;
  return;
}
