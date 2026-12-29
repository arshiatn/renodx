// ---- Created with 3Dmigoto v1.3.16 (RenoDX pack dump, 2026-10-20)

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
  float4 g_render_target_dimensions : packoffset(c30);
  float4 g_camera_temp0 : packoffset(c31);
  float4 g_camera_temp1 : packoffset(c32);
  float4 g_camera_temp2 : packoffset(c33);
  float4 g_clip_rect : packoffset(c34);
  int g_num_of_samples : packoffset(c35);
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
#ifdef BLOOM_EVERY_PIXEL
#include "../render_scale.hlsli"
// The lit scene (bloom_every_pixel.hpp; null: none).
Texture2D<float4> t_scene : register(t2);
#endif


void main(
  float4 v0 : SV_Position0,
  float2 v1 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xyzw = g_black_and_white_points_sampler.SampleLevel(g_black_and_white_points_sampler_s, float2(0.5,0.5), 0).xyzw;
  r0.x = r0.y + -r0.x;
  r0.x = r0.x * -0.340000004 + r0.y;
  // Rendering Mode SDR: the game's one tap of the source per bloom texel (its sampler, as its tone mapper's bloom tap);
  // the HDR modes: bloom_filter.hlsli, every source pixel there, averaged.
  if (HDR < 1.f) {
    o0 = BloomHighPassTap(g_hdr_rgb_texture_sampler.SampleLevel(
                              g_hdr_rgb_texture_sampler_s, (g_vpos_texel_offset + v0.xy) * g_render_target_recip_size.xy, 0),
                          r0.x);
    return;
  }
#ifdef BLOOM_EVERY_PIXEL
  uint2 scene_size;
  t_scene.GetDimensions(scene_size.x, scene_size.y);
  if (scene_size.x != 0u) {
    // Every pixel of the block this texel covers: its bright part and its cap, then their mean [NV: dx12_forest_ray_tracing
    // shaders/postprocess/compositing.comp.hlsl:629-690]. Hers are whole blocks; at 4K one here is 15 x 8.4375 pixels, so an edge
    // pixel counts by its covered part [NV: Guthe and Heckbert, Non-Power-of-Two Mipmap Creation, TR-01838-001, page 2]. As hers no
    // limit on the block: all texels together read the picture about once (an edge row twice).
    const float2 drawn_size = round(float2(scene_size) * FrameRenderShare());
    const float2 block = drawn_size * g_render_target_recip_size.xy;
    const float2 low = clamp((g_vpos_texel_offset + v0.xy - 0.5f) * block, 0.f, drawn_size - block);
    const float2 high = low + block;
    const int2 past = int2(ceil(high));
    float4 sum = 0.f;
    [loop]
    for (int y = int(low.y); y < past.y; ++y) {
      [loop]
      for (int x = int(low.x); x < past.x; ++x) {
        // The scene has no luminance in its alpha (the game's shrink writes that), and its twin can hold less than no light. 65504,
        // RGBA16F's largest number: the bright part of an infinite pixel is not a number. [OURS OP-659: NVIDIA's forest has no guard]
        const float3 color = clamp(t_scene.Load(int3(x, y, 0)).rgb, 0.f, 65504.f);
        const float2 covered = min(float2(x, y) + 1.f, high) - max(float2(x, y), low);
        sum += covered.x * covered.y * BloomHighPassTap(float4(color, dot(color, float3(0.2126f, 0.7152f, 0.0722f))), r0.x);
      }
    }
    o0 = sum / (block.x * block.y);
    return;
  }
#endif
  o0 = BloomHighPassAveraged(g_hdr_rgb_texture_sampler, g_vpos_texel_offset + v0.xy, g_render_target_recip_size.xy,
                             r0.x);
  return;
}