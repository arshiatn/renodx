// reflections_blur.hlsl ps40_main_blur_y_half_res (sm_4_0): the second blur of the half-size reflections, 9 taps along u over the
// first's result (t4), at full size, x the Fresnel worked out here, the pass's occlusion (t5.y) and the specular colour (t2),
// added to the light. From the 3Dmigoto decompile; the first four reads' mip (uv.y) is the game's own.
// RenoDX: where the rays' own light stands (rt_reflection_blur.hlsli) it is taken instead of the taps, x the same factor with
// no occlusion: t5 is read between half-size texels, so a neighbour's (the sky's 0) would darken the outlines. Water keeps the
// taps under t5's occlusion, a river only as much of them as RtRiverLight says.
// NVIDIA's screen-space reflections, or AMD's, (ssr_nvidia.hlsli) are laid over the blurred environment, without the pass's occlusion.
// Under them land takes no tap: it reads the sky filtered by its roughness here, at its own pixel [NV: DeferredLightingCombine.hlsl:81-91].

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
SamplerState gbuffer_channel_2_sampler_s : register(s1);
SamplerState gbuffer_channel_3_sampler_s : register(s2);
SamplerState gbuffer_channel_4_sampler_s : register(s3);
SamplerState s_reflection_buffer_s : register(s4);
SamplerState s_blur_parameters_buffer_s : register(s5);
Texture2D<float4> gbuffer_channel_1_sampler : register(t0);
Texture2D<float4> gbuffer_channel_2_sampler : register(t1);
Texture2D<float4> gbuffer_channel_3_sampler : register(t2);
Texture2D<float4> gbuffer_channel_4_sampler : register(t3);
Texture2D<float4> s_reflection_buffer : register(t4);
Texture2D<float4> s_blur_parameters_buffer : register(t5);

#ifndef SI
#include "../shared.h"
#endif
#include "../rt_reflection_blur.hlsli"
#ifdef RENODX_ATTILA_REFLECT
#include "../reflection_pixel.hlsli"
#include "../ssr_nvidia.hlsli"
#define SSR_ENVIRONMENT_SLOTS
#define s_linear_clamp s_ssr_chain
#include "../ssr_environment.hlsli"
Texture2D<uint4> t_ssr_stencil : register(t50);  // the pass's: 1 what it draws

// The pass's occlusion at a pixel: of the four half-size texels round `place` (SV_Position), as near as each is, those as far from the eye
// within 5 %; none: the first of the four [NV: RTXPT IntroSample/AOTemporalUpscale.hlsl:51-89]. They stop where the pass's own part of its texture does (:67-68):
// below 100 % render size the rest is not drawn, and its viewport is rounded down (anti_aliasing.hpp ScaledLength). What the pass did not draw (the sky; skin, which has a
// depth) holds 0, which the sampler's read would lay over every outline: the stencil leaves it out, there too [OURS OP-671: the first one drawn;
// hers takes the sky's 1, which left single pixels without occlusion where the far floor ends].
float DrawnOcclusion(float2 place)
{
  const int2 last = int2(g_viewport_dimensions.xy * 0.5f) - 1;
  const float2 texels = place * 0.5f - 0.5f;
  const float2 part = frac(texels);
  // 1 / z times the projection's own number: her near / z, but for a factor.
  const float depth = abs(gbuffer_channel_4_sampler.Load(int3(place, 0)).x - projection._m22);
  float2 sum = 0.f;
  float first = 1.f;
  bool any_drawn = false;
  for (int index = 0; index < 4; ++index) {
    const int2 offset = int2(index & 1, index >> 1);
    const int2 texel = clamp(int2(floor(texels)) + offset, 0, last);
    const float2 nearness = float2(offset) * part + (1.f - float2(offset)) * (1.f - part);
    const int3 pixel = int3(ReflectionPixel(uint2(texel), 0.5f, g_viewport_dimensions.xy), 0);
    if ((t_ssr_stencil.Load(pixel).y & 15u) != 1u) continue;
    const float occlusion = s_blur_parameters_buffer.Load(int3(texel, 0)).y;
    if (!any_drawn) first = occlusion;
    any_drawn = true;
    if (abs(abs(gbuffer_channel_4_sampler.Load(pixel).x - projection._m22) - depth) < depth * 0.05f) {
      sum += float2(occlusion, 1.f) * (nearness.x * nearness.y);
    }
  }
  return (sum.y > 0.f) ? sum.x / sum.y : first;
}
#endif


void main(
  float4 v0 : SV_Position0,
  out float3 o0 : SV_Target0)
{
  static const float weights[9] = {0.05f, 0.09f, 0.12f, 0.15f, 0.16f, 0.15f, 0.12f, 0.09f, 0.05f};
  float4 r0,r1,r2,r3,r4,r5,r6,r7,r8,r9;

  r0.xy = g_vpos_texel_offset + v0.xy;
  r0.zw = g_screen_size.zw * r0.xy;
  r1.xyzw = gbuffer_channel_1_sampler.SampleLevel(gbuffer_channel_1_sampler_s, r0.zw, r0.w).xyzw;
  r2.w = gbuffer_channel_2_sampler.SampleLevel(gbuffer_channel_2_sampler_s, r0.zw, r0.w).w;
  r3.xyzw = gbuffer_channel_3_sampler.SampleLevel(gbuffer_channel_3_sampler_s, r0.zw, r0.w).xyzw;
#ifdef RENODX_ATTILA_REFLECT
  const uint rt_blur = RtBlur(v0.xy, r3.w, g_flags);
  const float material = gbuffer_channel_3_sampler.Load(int3(v0.xy, 0)).w;
  const bool drawn = (t_ssr_stencil.Load(int3(v0.xy, 0)).y & 15u) == 1u;
  const bool filtered_sky = rt_blur == RT_BLUR_CENTRE && RtFilteredSky((uint)floor(material * 255.f + 0.5f), g_flags);
  // Where the sunlit map shows this pixel's place, by a read of the depth of its own: with a second use of the game's the driver rounds its
  // way to the eye otherwise, on water too. Out here for its step to the next pixel: the map's level, as the pass's own Sample takes it.
  const float2 clip = g_viewport_dimensions.zw * r0.xy * float2(2.f, -2.f) + float2(-1.f, 1.f);
  const float4 place = mul(float4(clip, gbuffer_channel_4_sampler.Load(int3(v0.xy, 0)).x, 1.f), inv_view_projection);
  const float2 map_place = MapPlace(place.xyz / place.w);
  const float2 map_across = ddx(map_place);
  const float2 map_down = ddy(map_place);
  [branch]
  if (rt_blur == RT_BLUR_MATERIAL) {
    o0.xyz = t_rt_reflection.Load(int3(v0.xy, 0)).rgb;
    return;
  }
#endif
  r4.z = gbuffer_channel_4_sampler.SampleLevel(gbuffer_channel_4_sampler_s, r0.zw, r0.w).x;
  r1.xyz = r1.xyz * float3(2,2,2) + float3(-1,-1,-1);
  r2.x = dot(r1.xyz, r1.xyz);
  r2.x = rsqrt(r2.x);
  r1.xyz = r2.xxx * r1.xyz;
  r2.x = (g_flags & 8) ? 1 : 0;
  r5.xyz = float3(1,1,1) + -r3.xyz;
  r2.xyz = r2.xxx * r5.xyz + r3.xyz;
  r3.xy = s_blur_parameters_buffer.SampleLevel(s_blur_parameters_buffer_s, r0.zw, 0).xy;
  r3.x = r3.x * 1.89999998 + 0.100000001;
  r3.xz = g_screen_size.zw * r3.xx;
  r5.xy = float2(0.5,0.5) * g_screen_size.zw;
  r3.xz = float2(1,0) * r3.xz;
  r3.w = 1 + -g_min_normal_dot;
  r3.w = 1 / r3.w;
  r6.xyz = float3(0,0,0);
  r5.z = 0;
#ifdef RENODX_ATTILA_REFLECT
  if (rt_blur == RT_BLUR_LIT) r5.z = 1e-20f;  // no lit texel under any tap: 0
#endif
#ifdef RENODX_ATTILA_REFLECT
  const int first_tap = (rt_blur == RT_BLUR_CENTRE) ? 4 : 0;
  const int taps = (rt_blur == RT_BLUR_NONE || filtered_sky) ? 0 : ((rt_blur == RT_BLUR_CENTRE) ? 5 : 9);
#else
  static const int first_tap = 0;
  static const int taps = 9;
#endif
  [loop]
  for (int tap = first_tap; tap < taps; ++tap) {
    r7.zw = r3.xz * (float)(tap - 4) + r0.zw;
    r7.xz = r5.xy * (float)min(1, max(-1, tap - 4)) + r7.zw;
    r8.xyz = gbuffer_channel_1_sampler.SampleLevel(gbuffer_channel_1_sampler_s, r7.xz, 0).xyz;
    r8.xyz = r8.xyz * float3(2,2,2) + float3(-1,-1,-1);
    r6.w = dot(r8.xyz, r8.xyz);
    r6.w = rsqrt(r6.w);
    r8.xyz = r8.xyz * r6.www;
    r9.xyz = s_reflection_buffer.SampleLevel(s_reflection_buffer_s, r7.xz, 0).xyz;
#ifdef RENODX_ATTILA_REFLECT
    float rt_lit = 1.f;
    [branch]
    if (rt_blur == RT_BLUR_LIT) RtLitTap(s_reflection_buffer, r7.xz, r9.xyz, rt_lit);
#endif
    r7.x = dot(r8.xyz, r1.xyz);
    r7.x = -g_min_normal_dot + r7.x;
    r7.x = saturate(r7.x * r3.w);
    r7.z = r7.x * -2 + 3;
    r7.x = r7.x * r7.x;
    r7.x = r7.z * r7.x;
    r6.w = (tap == 4) ? 1 : r7.x;
#ifdef RENODX_ATTILA_REFLECT
    r6.w *= rt_lit;
#endif
    r7.x = weights[tap] * r6.w;
    r6.xyz = r9.xyz * r7.xxx + r6.xyz;
    r5.z = weights[tap] * r6.w + r5.z;
  }
  r3.xzw = r6.xyz / r5.zzz;
#ifdef RENODX_ATTILA_REFLECT
  if (rt_blur == RT_BLUR_NONE) {
    r3.xzw = t_rt_reflection.Load(int3(v0.xy, 0)).rgb;
    r3.y = 1.f;
  }
  if (rt_blur == RT_BLUR_LIT && RtRiverWaves(v0.xy).x != 0u) {
    // The pass's occlusion on the blur's share alone: the rays' light takes none.
    r3 = float4(RtRiverLight(v0.xy, r3.xzw * r3.y, g_min_normal_dot), 1.f).xwyz;
  }
#endif
  r0.xy = g_viewport_dimensions.zw * r0.xy;
  r4.xy = r0.xy * float2(2,-2) + float2(-1,1);
  r4.w = 1;
  r0.x = dot(r4.xyzw, inv_view_projection._m00_m10_m20_m30);
  r0.y = dot(r4.xyzw, inv_view_projection._m01_m11_m21_m31);
  r0.z = dot(r4.xyzw, inv_view_projection._m02_m12_m22_m32);
  r0.w = dot(r4.xyzw, inv_view_projection._m03_m13_m23_m33);
  r0.xyz = r0.xyz / r0.www;
  r0.xyz = camera_position.xyz + -r0.xyz;
  r0.w = dot(r0.xyz, r0.xyz);
  r0.w = rsqrt(r0.w);
  r0.xyz = r0.xyz * r0.www;
#ifdef RENODX_ATTILA_REFLECT
  const float3 to_eye = r0.xyz;
#endif
  r0.w = dot(-r0.xyz, r1.xyz);
  r0.w = r0.w + r0.w;
  r1.xyz = r1.xyz * -r0.www + -r0.xyz;
#ifdef RENODX_ATTILA_REFLECT
  [branch]
  if (filtered_sky) {
    // Nothing where the pass draws nothing, as its own texel has at full size.
    r3 = 0.f;
    [branch]
    if (drawn) {
      const float3 map = t_terrain.SampleGrad(s_linear_clamp, map_place, map_across, map_down).rgb;
      r3 = float4(EnvironmentOverMap(r1.xyz, map, SsrNvidiaRoughness(r1.w, material)), DrawnOcclusion(v0.xy)).xwyz;
    }
  }
#endif
  r0.w = 1 + -r1.w;
  r0.x = dot(r1.xyz, -r0.xyz);
  r0.x = max(0, r0.x);
  r0.x = log2(r0.x);
  r0.xy = float2(10,1.53938043) * r0.xw;
  r0.x = exp2(r0.x);
  r0.y = cos(r0.y);
  r0.y = rsqrt(r0.y);
  r0.y = 1 / r0.y;
  r0.z = saturate(60 * r2.w);
  r0.x = r0.x * r0.y;
  r0.y = r0.z + -r2.w;
  r0.x = r0.x * r0.y + r2.w;
#ifdef RENODX_ATTILA_REFLECT
  if (rt_blur == RT_BLUR_NONE || rt_blur == RT_BLUR_LIT) r0.x = RtWaterAmount(v0.xy, to_eye, r2.w, 1.f - r1.w, r0.x);
  const float fresnel = r0.x;
#endif
  r0.x = r3.y * r0.x;
  r0.xyz = r0.xxx * r2.xyz;
  o0.xyz = r3.xzw * r0.xyz;
#ifdef RENODX_ATTILA_REFLECT
  // Not where the rays reflect, nor on what the pass leaves out (the sky), by this pixel itself: the half-size pass's texel
  // is one of its four, and the chain's further levels reach over outlines.
  [branch]
  if (SsrNvidiaBound() && drawn
      && !(RtReflectionsBound() && (!SsrNvidiaWater(material) || RtWaterReflections()) && !RtWholeBarred(g_flags))) {
    const float roughness = SsrNvidiaRoughness(gbuffer_channel_1_sampler.Load(int3(v0.xy, 0)).w, material);
    float4 chain;
    [branch]
    if (rt_reflection_flags.w == 0u) {
      chain = SsrAmdHalfSize(v0.xy, roughness);
    } else {
      chain = SsrNvidiaChain(v0.xy * g_viewport_dimensions.zw, roughness, rt_reflection_flags.w, true);
    }
    o0.xyz = lerp(o0.xyz, chain.rgb * (fresnel * r2.xyz), chain.a);
  }
#endif
  return;
}
