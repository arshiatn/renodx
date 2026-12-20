// ---- Created with 3Dmigoto v1.3.16 (RenoDX pack dump, 2026-10-20)

// hdr_tone_mapper.hlsl ps_high_pass_luminance_cutoff_constant_tone_map (the bloom source; fixed cutoff)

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

cbuffer constant_tone_mapping_buffer : register(b1)
{
  float g_luma_black_point : packoffset(c0);
  float g_luma_white_point : packoffset(c0.y);
  float g_luma_high_pass_threshold : packoffset(c0.z);
}

cbuffer render_target_dims_buffer : register(b2)
{
  float2 g_render_target_recip_size : packoffset(c0);
}

SamplerState g_hdr_rgb_texture_sampler_s : register(s0);
Texture2D<float4> g_hdr_rgb_texture_sampler : register(t0);


// 3Dmigoto declarations
#define cmp -
#include "../bloom.hlsli"


void main(
  float4 v0 : SV_Position0,
  float2 v1 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1;
  uint4 bitmask, uiDest;
  float4 fDest;

  // Rendering Mode SDR: the game's one tap of the source per bloom texel (its sampler, as its tone mapper's bloom tap);
  // the HDR modes: bloom_filter.hlsli, every source pixel there, averaged.
  if (HDR < 1.f) {
    o0 = BloomHighPassTap(g_hdr_rgb_texture_sampler.SampleLevel(
                              g_hdr_rgb_texture_sampler_s, (g_vpos_texel_offset + v0.xy) * g_render_target_recip_size.xy, 0),
                          g_luma_high_pass_threshold);
    return;
  }
  o0 = BloomHighPassAveraged(g_hdr_rgb_texture_sampler, g_vpos_texel_offset + v0.xy, g_render_target_recip_size.xy,
                             g_luma_high_pass_threshold);
  return;
}