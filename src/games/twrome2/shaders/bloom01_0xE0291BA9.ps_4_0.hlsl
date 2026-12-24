// hdr_tone_mapper.hlsl ps_high_pass_luminance_cutoff (the bloom source; cutoff from the auto exposure)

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
  float4 g_camera_temp0 : packoffset(c30);
  float4 g_camera_temp1 : packoffset(c31);
  float4 g_camera_temp2 : packoffset(c32);
  float4 g_clip_rect : packoffset(c33);
  float g_hide_foliage : packoffset(c34);
}

cbuffer render_target_dims_buffer : register(b1)
{
  float2 g_render_target_recip_size : packoffset(c0);
}

SamplerState g_hdr_rgb_texture_sampler_s : register(s0);
SamplerState g_black_and_white_points_sampler_s : register(s1);
Texture2D<float4> g_black_and_white_points_sampler : register(t0);
Texture2D<float4> g_hdr_rgb_texture_sampler : register(t1);


// 3Dmigoto declarations
#define cmp -
#include "../bloom.hlsli"


void main(
  float4 v0 : SV_Position0,
  float2 v1 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2,r3;
  uint4 bitmask, uiDest;
  float4 fDest;

  r2.xyzw = g_black_and_white_points_sampler.SampleLevel(g_black_and_white_points_sampler_s, float2(0.5,0.5), 0).xyzw;
  // Rendering Mode SDR: the game's one tap of the source per bloom texel (its sampler); the HDR modes: bloom_filter.hlsli,
  // every source pixel there, averaged.
  if (HDR < 1.f) {
    o0 = BloomHighPassTap(g_hdr_rgb_texture_sampler.SampleLevel(
                              g_hdr_rgb_texture_sampler_s, (g_vpos_texel_offset + v0.xy) * g_render_target_recip_size.xy, 0),
                          r2.w);
    return;
  }
  o0 = BloomHighPassAveraged(g_hdr_rgb_texture_sampler, g_vpos_texel_offset + v0.xy, g_render_target_recip_size.xy,
                             r2.w);
  return;
}