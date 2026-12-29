// reflections_blur.hlsl ps40_main_blur_y (sm_4_0): the second blur, 9 taps along u over the first's result (t2), x the
// factor the full-size reflection pass wrote (t3.y: Fresnel x occlusion) and the specular colour (t1), added to the light.
// From the 3Dmigoto decompile; the first two reads' mip (uv.y) is the game's own.
// RenoDX: where the rays' own light stands (rt_reflection_blur.hlsli) it is taken instead of the taps, x the same factor;
// on water RtRiverLight says how much of the taps stays.
// NVIDIA's screen-space reflections (ssr_nvidia.hlsli) are laid over the blurred environment, without the pass's occlusion.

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
SamplerState gbuffer_channel_3_sampler_s : register(s1);
SamplerState s_reflection_buffer_s : register(s2);
SamplerState s_blur_parameters_buffer_s : register(s3);
Texture2D<float4> gbuffer_channel_1_sampler : register(t0);
Texture2D<float4> gbuffer_channel_3_sampler : register(t1);
Texture2D<float4> s_reflection_buffer : register(t2);
Texture2D<float4> s_blur_parameters_buffer : register(t3);

#ifndef SI
#include "../shared.h"
#endif
#include "../rt_reflection_blur.hlsli"
#ifdef RENODX_ATTILA_REFLECT
#include "../ssr_nvidia.hlsli"
Texture2D<float2> t_ssr_mark : register(t50);  // the pass's: its factor without occlusion, 1 where the chain counts; RtNvidiaShine: n.v, the reflectance
#endif


void main(
  float4 v0 : SV_Position0,
  out float3 o0 : SV_Target0)
{
  static const float weights[9] = {0.05f, 0.09f, 0.12f, 0.15f, 0.16f, 0.15f, 0.12f, 0.09f, 0.05f};
  float4 r0,r1,r2,r3,r4,r5,r6,r7;

  r0.xy = g_vpos_texel_offset + v0.xy;
  r0.xy = g_screen_size.zw * r0.xy;
  r1.xyz = gbuffer_channel_1_sampler.SampleLevel(gbuffer_channel_1_sampler_s, r0.xy, r0.y).xyz;
  r2.xyzw = gbuffer_channel_3_sampler.SampleLevel(gbuffer_channel_3_sampler_s, r0.xy, r0.y).xyzw;
#ifdef RENODX_ATTILA_REFLECT
  const uint rt_blur = RtBlur(v0.xy, r2.w, g_flags);
#endif
  r1.xyz = r1.xyz * float3(2,2,2) + float3(-1,-1,-1);
  r0.z = dot(r1.xyz, r1.xyz);
  r0.z = rsqrt(r0.z);
  r1.xyz = r1.xyz * r0.zzz;
  r0.z = (g_flags & 8) ? 1 : 0;
  r3.xyz = float3(1,1,1) + -r2.xyz;
  r2.xyz = r0.zzz * r3.xyz + r2.xyz;
  r3.xy = s_blur_parameters_buffer.SampleLevel(s_blur_parameters_buffer_s, r0.xy, 0).xy;
#ifdef RENODX_ATTILA_REFLECT
  [branch]
  if (rt_blur == RT_BLUR_MATERIAL) {
    o0.xyz = t_rt_reflection.Load(int3(v0.xy, 0)).rgb;
    return;
  }
  [branch]
  if (rt_blur == RT_BLUR_NONE) {
    o0.xyz = t_rt_reflection.Load(int3(v0.xy, 0)).rgb * (r3.yyy * r2.xyz);
    return;
  }
#endif
  r0.z = r3.x * 1.89999998 + 0.100000001;
  r0.zw = g_screen_size.zw * r0.zz;
  r3.xz = float2(0.5,0.5) * g_screen_size.zw;
  r0.zw = float2(1,0) * r0.zw;
  r1.w = 1 + -g_min_normal_dot;
  r1.w = 1 / r1.w;
  r4.xyz = float3(0,0,0);
  r2.w = 0;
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
    r5.zw = r0.zw * (float)(tap - 4) + r0.xy;
    r5.xz = r3.xz * (float)min(1, max(-1, tap - 4)) + r5.zw;
    r6.xyz = gbuffer_channel_1_sampler.SampleLevel(gbuffer_channel_1_sampler_s, r5.xz, 0).xyz;
    r6.xyz = r6.xyz * float3(2,2,2) + float3(-1,-1,-1);
    r4.w = dot(r6.xyz, r6.xyz);
    r4.w = rsqrt(r4.w);
    r6.xyz = r6.xyz * r4.www;
    r7.xyz = s_reflection_buffer.SampleLevel(s_reflection_buffer_s, r5.xz, 0).xyz;
#ifdef RENODX_ATTILA_REFLECT
    float rt_lit = 1.f;
    [branch]
    if (rt_blur == RT_BLUR_LIT) RtLitTap(s_reflection_buffer, r5.xz, r7.xyz, rt_lit);
#endif
    r5.x = dot(r6.xyz, r1.xyz);
    r5.x = -g_min_normal_dot + r5.x;
    r5.x = saturate(r5.x * r1.w);
    r5.z = r5.x * -2 + 3;
    r5.x = r5.x * r5.x;
    r5.x = r5.z * r5.x;
    r4.w = (tap == 4) ? 1 : r5.x;
#ifdef RENODX_ATTILA_REFLECT
    r4.w *= rt_lit;
#endif
    r5.x = weights[tap] * r4.w;
    r4.xyz = r7.xyz * r5.xxx + r4.xyz;
    r2.w = weights[tap] * r4.w + r2.w;
  }
  r0.xyz = r4.xyz / r2.www;
#ifdef RENODX_ATTILA_REFLECT
  if (rt_blur == RT_BLUR_LIT) r0.xyz = RtRiverLight(v0.xy, r0.xyz, g_min_normal_dot);
#endif
  r1.xyz = r3.yyy * r2.xyz;
  o0.xyz = r1.xyz * r0.xyz;
#ifdef RENODX_ATTILA_REFLECT
  [branch]
  if (SsrNvidiaBound()) {
    const int3 pixel = int3(v0.xy, 0);
    const float material = gbuffer_channel_3_sampler.Load(pixel).w;
    const float roughness = SsrNvidiaRoughness(gbuffer_channel_1_sampler.Load(pixel).w, material);
    const float4 chain = SsrNvidiaChain(v0.xy * g_viewport_dimensions.zw, roughness, rt_reflection_flags.w, false);
    const float2 mark = t_ssr_mark.Load(pixel);
    [branch]
    if (RtNvidiaShine((uint)floor(material * 255.f + 0.5f), g_flags)) {
      // The sky under its occlusion, then what the ray met, then the strength of both [NV: DeferredLightingCombine.hlsl:86-95].
      o0.xyz = lerp(r0.xyz * r3.yyy, chain.rgb, chain.a) * SsrNvidiaShine(t_shine_table, s_ssr_chain, mark.y * r2.xyz, mark.x, roughness);
    } else {
      o0.xyz = lerp(o0.xyz, chain.rgb * (mark.x * r2.xyz), chain.a * mark.y);
    }
  }
#endif
  return;
}
