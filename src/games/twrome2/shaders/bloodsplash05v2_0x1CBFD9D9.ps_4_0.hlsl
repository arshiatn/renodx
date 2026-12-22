// ---- Created with 3Dmigoto v1.3.16 on Tue Dec 22 14:07:24 2026
//
// dx11_enable_shadows_shadows_hardware_fetch4_sm_3_0_vfx_library_blood_wounds_generated.hlsl_ps_ps30_main.fxc: bloodsplash00's slider on another blood effect (wounds), in another build of the game's.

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
SamplerState s_diffuse2_s : register(s1);
SamplerState s_diffuse3_s : register(s2);
SamplerState s_diffuse4_s : register(s3);
SamplerState s_diffuse5_s : register(s4);
SamplerState s_normal1_s : register(s5);
SamplerState s_normal2_s : register(s6);
SamplerState s_normal3_s : register(s7);
SamplerState s_normal4_s : register(s8);
SamplerState s_normal5_s : register(s9);
Texture2D<float4> s_diffuse1 : register(t0);
Texture2D<float4> s_diffuse2 : register(t1);
Texture2D<float4> s_diffuse3 : register(t2);
Texture2D<float4> s_diffuse4 : register(t3);
Texture2D<float4> s_diffuse5 : register(t4);
Texture2D<float4> s_normal1 : register(t5);
Texture2D<float4> s_normal2 : register(t6);
Texture2D<float4> s_normal3 : register(t7);
Texture2D<float4> s_normal4 : register(t8);
Texture2D<float4> s_normal5 : register(t9);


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
  float4 r0,r1,r2,r3,r4;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xyz = float3(0.100000001,0.100000001,0.100000001) + v6.xyz;
  r0.xyz = floor(r0.xyz);
  r0.x = (int)r0.x;
  r1.xyzw = cmp((int4)r0.xxxx == int4(4,3,2,1));
  r0.w = cmp((int)r0.x == 0);
  r0.w = (int)r1.w | (int)r0.w;
  r2.xy = (int2)r1.zy | (int2)r0.ww;
  r2.xy = (int2)r1.yx | (int2)r2.xy;
  r0.w = (int)r1.x | (int)r2.x;
  if (r0.w != 0) {
    r0.y = (int)r0.y;
    if (r0.y == 0) {
      r3.xyzw = s_diffuse1.Sample(s_diffuse1_s, v2.xy).xyzw;
    } else {
      r2.x = cmp((int)r0.y == 1);
      if (r2.x != 0) {
        r3.xyzw = s_diffuse2.Sample(s_diffuse2_s, v2.xy).xyzw;
      } else {
        r2.x = cmp((int)r0.y == 2);
        if (r2.x != 0) {
          r3.xyzw = s_diffuse3.Sample(s_diffuse3_s, v2.xy).xyzw;
        } else {
          r2.x = cmp((int)r0.y == 3);
          if (r2.x != 0) {
            r3.xyzw = s_diffuse4.Sample(s_diffuse4_s, v2.xy).xyzw;
          } else {
            r0.y = cmp((int)r0.y == 4);
            if (r0.y != 0) {
              r3.xyzw = s_diffuse5.Sample(s_diffuse5_s, v2.xy).xyzw;
            } else {
              r3.xyzw = float4(0,0,0,0);
            }
          }
        }
      }
    }
    r3.xyzw = v1.xyzw * r3.xyzw;
    r3.xyz = v1.www * r3.xyz;
  } else {
    r3.xyzw = v1.xyzw;
  }
  if (r2.y != 0) {
    r0.y = (int)r0.z;
    if (r0.y == 0) {
      r2.xyzw = s_normal1.Sample(s_normal1_s, v2.xy).xyzw;
    } else {
      r0.z = cmp((int)r0.y == 1);
      if (r0.z != 0) {
        r2.xyzw = s_normal2.Sample(s_normal2_s, v2.xy).xyzw;
      } else {
        r0.z = cmp((int)r0.y == 2);
        if (r0.z != 0) {
          r2.xyzw = s_normal3.Sample(s_normal3_s, v2.xy).xyzw;
        } else {
          r0.z = cmp((int)r0.y == 3);
          if (r0.z != 0) {
            r2.xyzw = s_normal4.Sample(s_normal4_s, v2.xy).xyzw;
          } else {
            r0.y = cmp((int)r0.y == 4);
            if (r0.y != 0) {
              r2.xyzw = s_normal5.Sample(s_normal5_s, v2.xy).xyzw;
            } else {
              r2.xyz = float3(0,0,0);
            }
          }
        }
      }
    }
    r2.xyz = r2.yxz * float3(2,2,2) + float3(-1,-1,-1);
  } else {
    r2.xyz = float3(0,0,1);
  }
  r0.xy = r0.xx ? float2(0,0) : float2(0.5,1);
  r4.xyz = r1.wwz ? float3(1,0.5,0.5) : 0;
  r0.xy = r4.yx + r0.xy;
  r0.xy = r0.xy + r4.zz;
  r1.xyzw = r1.yyxx ? float4(1,0.5,1,0.5) : 0;
  r0.xy = r1.yx + r0.xy;
  r0.xy = r0.xy + r1.wz;
  r1.xy = v5.zw * -r2.xx;
  r1.xy = r2.yy * v5.xy + r1.xy;
  r1.yzw = g_camera_aligned_y_axis.xyz * r1.yyy;
  r1.xyz = -r1.xxx * g_camera_aligned_x_axis.xyz + r1.yzw;
  r1.xyz = -r2.zzz * g_camera_aligned_z_axis.xyz + r1.xyz;
  r0.z = dot(-sun_direction.xyz, -sun_direction.xyz);
  r0.z = rsqrt(r0.z);
  r2.xyz = -sun_direction.xyz * r0.zzz;
  r0.z = dot(r2.xyz, r1.xyz);
  r0.z = max(0, r0.z);
  r0.z = -1 + r0.z;
  r0.x = r0.x * r0.z;
  r0.x = v4.w * r0.x + 1;
  r1.xyz = r3.xyz * r0.yyy;
  r0.xyz = r1.xyz * r0.xxx;
  r0.xyz = sun_colour.xyz * r0.xyz;
  r1.w = cmp(0 < g_hdr_on);
  r2.xy = r1.ww ? float2(0.00400000019,360) : float2(1,1);
  r2.yzw = ambient_cube_tb[0].xyz * r2.yyy;
  r1.xyz = r2.yzw * r1.xyz;
  r1.xyz = r1.xyz * r2.xxx;
  r0.xyz = r0.xyz * r2.xxx + r1.xyz;
  r1.xyz = v4.zzz * r0.xyz;
  r1.w = r3.w;
  o0.xyzw = r0.wwww ? r1.xyzw : r3.xyzw;
  o0.rgb *= VfxBloodSplashBrightness;
  o0.w = saturate(o0.w);
  return;
}
