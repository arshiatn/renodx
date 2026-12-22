// ---- Created with 3Dmigoto v1.3.16 on Tue Dec 22 14:07:23 2026
//
// dx11_enable_shadows_shadows_hardware_fetch4_sm_3_0_vfx_library_blood_stab_v1_generated.hlsl_ps_ps30_main.fxc: bloodsplash00's slider on another blood effect (stab), in another build of the game's.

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
SamplerState s_diffuse6_s : register(s5);
SamplerState s_diffuse7_s : register(s6);
SamplerState s_normal1_s : register(s7);
SamplerState s_normal2_s : register(s8);
SamplerState s_normal3_s : register(s9);
SamplerState s_normal4_s : register(s10);
SamplerState s_normal5_s : register(s11);
SamplerState s_normal6_s : register(s12);
SamplerState s_normal7_s : register(s13);
Texture2D<float4> s_diffuse1 : register(t0);
Texture2D<float4> s_diffuse2 : register(t1);
Texture2D<float4> s_diffuse3 : register(t2);
Texture2D<float4> s_diffuse4 : register(t3);
Texture2D<float4> s_diffuse5 : register(t4);
Texture2D<float4> s_diffuse6 : register(t5);
Texture2D<float4> s_diffuse7 : register(t6);
Texture2D<float4> s_normal1 : register(t7);
Texture2D<float4> s_normal2 : register(t8);
Texture2D<float4> s_normal3 : register(t9);
Texture2D<float4> s_normal4 : register(t10);
Texture2D<float4> s_normal5 : register(t11);
Texture2D<float4> s_normal6 : register(t12);
Texture2D<float4> s_normal7 : register(t13);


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
  float4 r0,r1,r2,r3,r4,r5;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xyz = float3(0.100000001,0.100000001,0.100000001) + v6.xyz;
  r0.xyz = floor(r0.xyz);
  r0.x = (int)r0.x;
  r1.xyzw = cmp((int4)r0.xxxx == int4(7,6,5,4));
  r2.xyzw = cmp((int4)r0.xxxx == int4(3,2,1,0));
  r0.w = (int)r2.z | (int)r2.w;
  r2.w = (int)r2.y | (int)r0.w;
  r2.w = (int)r2.x | (int)r2.w;
  r2.w = (int)r1.w | (int)r2.w;
  r2.w = (int)r1.z | (int)r2.w;
  r2.w = (int)r1.y | (int)r2.w;
  r2.w = (int)r1.x | (int)r2.w;
  if (r2.w != 0) {
    r0.y = (int)r0.y;
    if (r0.y == 0) {
      r3.xyzw = s_diffuse1.Sample(s_diffuse1_s, v2.xy).xyzw;
    } else {
      r4.x = cmp((int)r0.y == 1);
      if (r4.x != 0) {
        r3.xyzw = s_diffuse2.Sample(s_diffuse2_s, v2.xy).xyzw;
      } else {
        r4.x = cmp((int)r0.y == 2);
        if (r4.x != 0) {
          r3.xyzw = s_diffuse3.Sample(s_diffuse3_s, v2.xy).xyzw;
        } else {
          r4.x = cmp((int)r0.y == 3);
          if (r4.x != 0) {
            r3.xyzw = s_diffuse4.Sample(s_diffuse4_s, v2.xy).xyzw;
          } else {
            r4.x = cmp((int)r0.y == 4);
            if (r4.x != 0) {
              r3.xyzw = s_diffuse5.Sample(s_diffuse5_s, v2.xy).xyzw;
            } else {
              r0.y = cmp((int)r0.y == 5);
              if (r0.y != 0) {
                r3.xyzw = s_diffuse6.Sample(s_diffuse6_s, v2.xy).xyzw;
              } else {
                r3.xyzw = s_diffuse7.Sample(s_diffuse7_s, v2.xy).xyzw;
              }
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
  r0.y = (int)r1.w | (int)r0.w;
  r0.y = (int)r1.z | (int)r0.y;
  r0.y = (int)r1.y | (int)r0.y;
  if (r0.y != 0) {
    r0.y = (int)r0.z;
    if (r0.y == 0) {
      r4.xyzw = s_normal1.Sample(s_normal1_s, v2.xy).xyzw;
    } else {
      r0.z = cmp((int)r0.y == 1);
      if (r0.z != 0) {
        r4.xyzw = s_normal2.Sample(s_normal2_s, v2.xy).xyzw;
      } else {
        r0.z = cmp((int)r0.y == 2);
        if (r0.z != 0) {
          r4.xyzw = s_normal3.Sample(s_normal3_s, v2.xy).xyzw;
        } else {
          r0.z = cmp((int)r0.y == 3);
          if (r0.z != 0) {
            r4.xyzw = s_normal4.Sample(s_normal4_s, v2.xy).xyzw;
          } else {
            r0.z = cmp((int)r0.y == 4);
            if (r0.z != 0) {
              r4.xyzw = s_normal5.Sample(s_normal5_s, v2.xy).xyzw;
            } else {
              r0.y = cmp((int)r0.y == 5);
              if (r0.y != 0) {
                r4.xyzw = s_normal6.Sample(s_normal6_s, v2.xy).xyzw;
              } else {
                r4.xyzw = s_normal7.Sample(s_normal7_s, v2.xy).xyzw;
              }
            }
          }
        }
      }
    }
    r0.yzw = r4.yxz * float3(2,2,2) + float3(-1,-1,-1);
  } else {
    r0.yzw = float3(0,0,1);
  }
  r4.xy = r0.xx ? float2(0,0) : float2(0.5,1);
  r5.xyzw = r2.zzyx ? float4(1,0.5,0.5,0.5) : 0;
  r4.xy = r5.yx + r4.xy;
  r0.x = r4.x + r5.z;
  r0.x = r0.x + r5.w;
  r5.xyzw = r1.wwzz ? float4(1,0.5,1,0.5) : 0;
  r0.x = r5.y + r0.x;
  r0.x = r0.x + r5.w;
  r1.xyz = r1.yyx ? float3(1,0.5,0.5) : 0;
  r0.x = r1.y + r0.x;
  r0.x = r0.x + r1.z;
  r1.yw = r2.yx ? float2(0.699999988,0.699999988) : 0;
  r1.y = r4.y + r1.y;
  r1.y = r1.y + r1.w;
  r1.y = r1.y + r5.x;
  r1.y = r1.y + r5.z;
  r1.x = r1.y + r1.x;
  r1.x = r1.x + r1.z;
  r1.yz = v5.zw * -r0.yy;
  r0.yz = r0.zz * v5.xy + r1.yz;
  r1.yzw = g_camera_aligned_y_axis.xyz * r0.zzz;
  r1.yzw = -r0.yyy * g_camera_aligned_x_axis.xyz + r1.yzw;
  r0.yzw = -r0.www * g_camera_aligned_z_axis.xyz + r1.yzw;
  r1.y = dot(-sun_direction.xyz, -sun_direction.xyz);
  r1.y = rsqrt(r1.y);
  r1.yzw = -sun_direction.xyz * r1.yyy;
  r0.y = dot(r1.yzw, r0.yzw);
  r0.y = max(0, r0.y);
  r0.y = -1 + r0.y;
  r0.x = r0.x * r0.y;
  r0.x = v4.w * r0.x + 1;
  r0.yzw = r3.xyz * r1.xxx;
  r1.xyz = r0.yzw * r0.xxx;
  r1.xyz = sun_colour.xyz * r1.xyz;
  r0.x = cmp(0 < g_hdr_on);
  r2.xy = r0.xx ? float2(0.00400000019,360) : float2(1,1);
  r4.xyz = ambient_cube_tb[0].xyz * r2.yyy;
  r0.xyz = r4.xyz * r0.yzw;
  r0.xyz = r0.xyz * r2.xxx;
  r0.xyz = r1.xyz * r2.xxx + r0.xyz;
  r0.xyz = v4.zzz * r0.xyz;
  r0.w = r3.w;
  o0.xyzw = r2.wwww ? r0.xyzw : r3.xyzw;
  o0.rgb *= VfxBloodSplashBrightness;
  o0.w = saturate(o0.w);
  return;
}
