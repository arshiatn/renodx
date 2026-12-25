// reflections_blur.hlsl ps40_main_blur_x (sm_4_0): the first of the reflections' two blurs: 9 taps along v (its name says x)
// over the reflection pass's colour (t1), with its blur step (t2.x); neighbours count by how alike their normals are.
// From the 3Dmigoto decompile.
// RenoDX: where the rays' own light stands (rt_reflection_blur.hlsli) it is taken as it is, one tap, but on water.

cbuffer camera_VS_PS : register(b0)
{
  float3 camera_position : packoffset(c0);
  float4x4 view : packoffset(c1);
  float4x4 projection : packoffset(c5);
  float4x4 view_projection : packoffset(c9);
  float4x4 inv_view : packoffset(c13);
  float4x4 inv_projection : packoffset(c17);
  float4x4 inv_view_projection : packoffset(c21);
  float4 camera_near_far : packoffset(c25);
  float time_in_sec : packoffset(c26);
  float2 g_inverse_focal_length : packoffset(c26.y);
  float g_vertical_fov : packoffset(c26.w);
  float4 g_screen_size : packoffset(c27);
  float g_vpos_texel_offset : packoffset(c28);
  float4 g_viewport_dimensions : packoffset(c29);
  float4 g_render_target_dimensions : packoffset(c30);
  float4 g_camera_temp0 : packoffset(c31);
  float4 g_camera_temp1 : packoffset(c32);
  float4 g_camera_temp2 : packoffset(c33);
  float4 g_clip_rect : packoffset(c34);
  int g_num_of_samples : packoffset(c35);
}

cbuffer parameters : register(b1)
{
  int g_flags : packoffset(c0);
  float g_min_normal_dot : packoffset(c0.y);
  float g_min_depth : packoffset(c0.z);
  float g_buffers_scale : packoffset(c0.w);
}

SamplerState gbuffer_channel_1_sampler_s : register(s0);
SamplerState s_reflection_buffer_s : register(s1);
SamplerState s_blur_parameters_buffer_s : register(s2);
Texture2D<float4> gbuffer_channel_1_sampler : register(t0);
Texture2D<float4> s_reflection_buffer : register(t1);
Texture2D<float4> s_blur_parameters_buffer : register(t2);

#ifndef SI
#include "../shared.h"
#endif
#include "../rt_reflection_blur.hlsli"

#ifdef RENODX_ATTILA_REFLECT
#include "../reflection_pixel.hlsli"
Texture2D<float4> t_rt_material : register(t48);  // the reflection pass's t2: the G-buffer's third target, material flags in w
#endif


void main(
  float4 v0 : SV_Position0,
  out float3 o0 : SV_Target0)
{
  static const float weights[9] = {0.05f, 0.09f, 0.12f, 0.15f, 0.16f, 0.15f, 0.12f, 0.09f, 0.05f};
  float4 r0,r1,r2,r3,r4,r5,r6;

#ifdef RENODX_ATTILA_REFLECT
  const float2 rt_pixel = ReflectionPixel(uint2(v0.xy), g_buffers_scale, g_viewport_dimensions.xy);  // the reflection pass's own
  const uint rt_blur = RtBlur(rt_pixel, t_rt_material.Load(int3(rt_pixel, 0)).w, g_flags);
  // The second blur takes this light from t47 itself: no light here for the taps of the water beside it (RtReflection).
  if (rt_blur == RT_BLUR_MATERIAL) {
    o0.xyz = 0.f;
    return;
  }
  [branch]
  if (rt_blur == RT_BLUR_NONE) {
    o0.xyz = t_rt_reflection.Load(int3(rt_pixel, 0)).rgb;
    return;
  }
#endif
  r0.xy = g_vpos_texel_offset + v0.xy;
  r0.xy = g_screen_size.zw * r0.xy;
  r0.z = 1 / g_buffers_scale;
  r1.xy = r0.xy * r0.zz;
  r2.xyz = gbuffer_channel_1_sampler.SampleLevel(gbuffer_channel_1_sampler_s, r1.xy, 0).xyz;
  r2.xyz = r2.xyz * float3(2,2,2) + float3(-1,-1,-1);
  r0.w = dot(r2.xyz, r2.xyz);
  r0.w = rsqrt(r0.w);
  r2.xyz = r2.xyz * r0.www;
  r1.x = s_blur_parameters_buffer.SampleLevel(s_blur_parameters_buffer_s, r1.xy, 0).x;
  r0.w = r1.x * 1.89999998 + 0.100000001;
  r1.xy = g_screen_size.zw * r0.ww;
  r1.zw = float2(0.5,0.5) * g_screen_size.zw;
  r1.xy = float2(0,1) * r1.xy;
  r0.w = 1 + -g_min_normal_dot;
  r0.w = 1 / r0.w;
  r2.w = 0;
  r3.xyz = float3(0,0,0);
#ifdef RENODX_ATTILA_REFLECT
  if (rt_blur == RT_BLUR_LIT) r2.w = 1e-20f;  // no lit texel under any tap: 0
#endif
#ifdef RENODX_ATTILA_REFLECT
  const int first_tap = (rt_blur == RT_BLUR_CENTRE) ? 4 : 0;
  const int taps = (rt_blur == RT_BLUR_CENTRE) ? 5 : 9;
#else
  static const int first_tap = 0;
  static const int taps = 9;
#endif
  [loop]
  for (int tap = first_tap; tap < taps; ++tap) {
    r4.zw = r1.xy * (float)(tap - 4) + r0.xy;
    r4.xz = r1.zw * (float)min(1, max(-1, tap - 4)) + r4.zw;
    r4.xz = r4.xz * r0.zz;
    r5.xyz = gbuffer_channel_1_sampler.SampleLevel(gbuffer_channel_1_sampler_s, r4.xz, 0).xyz;
    r5.xyz = r5.xyz * float3(2,2,2) + float3(-1,-1,-1);
    r4.w = dot(r5.xyz, r5.xyz);
    r4.w = rsqrt(r4.w);
    r5.xyz = r5.xyz * r4.www;
    r6.xyz = s_reflection_buffer.SampleLevel(s_reflection_buffer_s, r4.xz, 0).xyz;
#ifdef RENODX_ATTILA_REFLECT
    float rt_lit = 1.f;
    [branch]
    if (rt_blur == RT_BLUR_LIT) RtLitTap(s_reflection_buffer, r4.xz, r6.xyz, rt_lit);
#endif
    r4.z = dot(r5.xyz, r2.xyz);
    r4.z = -g_min_normal_dot + r4.z;
    r4.z = saturate(r4.z * r0.w);
    r4.w = r4.z * -2 + 3;
    r4.z = r4.z * r4.z;
    r4.z = r4.w * r4.z;
    r4.x = (tap == 4) ? 1 : r4.z;
#ifdef RENODX_ATTILA_REFLECT
    r4.x *= rt_lit;
#endif
    r4.z = weights[tap] * r4.x;
    r3.xyz = r6.xyz * r4.zzz + r3.xyz;
    r2.w = weights[tap] * r4.x + r2.w;
  }
  o0.xyz = r3.xyz / r2.www;
  return;
}
