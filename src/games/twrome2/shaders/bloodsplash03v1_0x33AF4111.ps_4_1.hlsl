// ---- Created with 3Dmigoto v1.3.16 on Tue Dec 22 14:07:24 2026
//
// dx11_enable_shadows_shadows_hardware_gather_4_1_sm_4_1_vfx_library_blood_punch_v1_generated.hlsl_ps_ps30_main.fxc: bloodsplash00's slider on another blood effect (punch), in another build of the game's.

cbuffer lighting_VS_PS : register(b0)
{
  float3 sun_direction : packoffset(c0);
  float3 sun_colour : packoffset(c1);
  float3 ambient_cube_lr[2] : packoffset(c2);
  float3 ambient_cube_tb[2] : packoffset(c4);
  float3 ambient_cube_fb[2] : packoffset(c6);
  float3 g_deep_water_colour : packoffset(c8);
  float3 g_shallow_water_colour : packoffset(c9);
  float3 g_sea_bed_light_scatter : packoffset(c10);
  float g_refraction_light_scatter : packoffset(c10.w);
  float g_hdr_on : packoffset(c11);
}

cbuffer cb_vfx : register(b1)
{
  float3 g_camera_aligned_x_axis : packoffset(c0);
  float3 g_camera_aligned_y_axis : packoffset(c1);
  float3 g_camera_aligned_z_axis : packoffset(c2);
  float4 g_viewport_offset_scale : packoffset(c3);
  float2 g_screen_scale : packoffset(c4);
  float4 g_variables[200] : packoffset(c5);
}

SamplerState s_diffuse1_s : register(s0);
SamplerState s_normal1_s : register(s1);
Texture2D<float4> s_diffuse1 : register(t0);
Texture2D<float4> s_normal1 : register(t1);


#include "../shared.h"

// 3Dmigoto declarations
#define cmp -


void main(
  float4 v0 : SV_Position0,
  float4 v1 : COLOR0,
  float2 v2 : TEXCOORD0,
  float2 w2 : TEXCOORD5,
  float4 v3 : TEXCOORD1,
  float4 v4 : TEXCOORD2,
  float4 v5 : TEXCOORD3,
  float4 v6 : TEXCOORD4,
  float4 v7 : TEXCOORD6,
  float3 v8 : TEXCOORD7,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xyz = float3(0.100000001,0.100000001,0.100000001) + v6.xyz;
  r0.xyz = floor(r0.xyz);
  r0.x = (int)r0.x;
  if (r0.x == 0) {
    r0.y = (int)r0.y;
    if (r0.y == 0) {
      r1.xyzw = s_diffuse1.Sample(s_diffuse1_s, v2.xy).xyzw;
    } else {
      r1.xyzw = float4(0,0,0,0);
    }
    r1.xyzw = v1.xyzw * r1.xyzw;
    r1.xyz = v1.www * r1.xyz;
  } else {
    r1.xyzw = v1.xyzw;
  }
  if (r0.x == 0) {
    r0.y = (int)r0.z;
    if (r0.y == 0) {
      r0.yzw = s_normal1.Sample(s_normal1_s, v2.xy).xyz;
    } else {
      r0.yzw = float3(0,0,0);
    }
    r0.yzw = r0.zyw * float3(2,2,2) + float3(-1,-1,-1);
  } else {
    r0.w = 1;
    r0.yz = float2(0,0);
  }
  r2.xy = v5.zw * -r0.yy;
  r0.yz = r0.zz * v5.xy + r2.xy;
  r2.xyz = g_camera_aligned_y_axis.xyz * r0.zzz;
  r2.xyz = -r0.yyy * g_camera_aligned_x_axis.xyz + r2.xyz;
  r0.yzw = -r0.www * g_camera_aligned_z_axis.xyz + r2.xyz;
  r2.x = dot(-sun_direction.xyz, -sun_direction.xyz);
  r2.x = rsqrt(r2.x);
  r2.xyz = -sun_direction.xyz * r2.xxx;
  r0.y = dot(r2.xyz, r0.yzw);
  r0.y = max(0, r0.y);
  r0.y = -1 + r0.y;
  r0.y = v4.w * r0.y;
  r0.y = r0.y * 0.5 + 1;
  r0.yzw = r1.xyz * r0.yyy;
  r0.yzw = sun_colour.xyz * r0.yzw;
  r2.x = cmp(0 < g_hdr_on);
  r2.xy = r2.xx ? float2(0.00400000019,360) : float2(1,1);
  r2.yzw = ambient_cube_tb[0].xyz * r2.yyy;
  r2.yzw = r2.yzw * r1.xyz;
  r2.yzw = r2.yzw * r2.xxx;
  r0.yzw = r0.yzw * r2.xxx + r2.yzw;
  r2.xyz = v4.zzz * r0.yzw;
  r2.w = r1.w;
  o0.xyzw = r0.xxxx ? r1.xyzw : r2.xyzw;
  o0.rgb *= VfxBloodSplashBrightness;
  o0.w = saturate(o0.w);
  return;
}
