// ROME II godrays00 - hdr_god_rays: the sky's light around the sun, into a half-size target; A5618BAA and 7B3141C7 blur it into
// display-size ones for hdr_to_screen (god_rays_sampler). The game's math; only below 100% render scale is it another shader.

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

cbuffer hdr_god_rays_PS : register(b1)
{
  float3 sun_position : packoffset(c0);  // its place in the view, 0 - 1
}

SamplerState depth_sampler_s : register(s0);
Texture2D<float4> depth_sampler : register(t0);

#include "../../twattila/render_scale.hlsli"

void main(
  float4 v0 : SV_Position0,
  float2 v1 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  // The pixel's place in the view: this draw's viewport covers DrawRenderShare() of the target. The blurs and hdr_to_screen read
  // the same part of theirs, so the rays stay where the draw puts them. One division, as the game's: at 100 % its last bits.
  const float2 view_uv = (v0.xy + g_vpos_texel_offset) / (g_screen_size.xy * float2(0.5f, 0.5f) * DrawRenderShare());
  float2 to_pixel = view_uv - sun_position.xy;
  const float distance_to_sun = sqrt(dot(to_pixel, to_pixel));
  to_pixel = to_pixel * min(distance_to_sun, 0.100000001f) / distance_to_sun;
  float falloff = 1.f - min(distance_to_sun * 1.70000005f, 1.f);
  falloff *= falloff;

  // Lit where the sky shows (depth 1) beside the sun, up to a tenth of the view toward the pixel.
  float2 depth_size;
  depth_sampler.GetDimensions(depth_size.x, depth_size.y);
  const float depth = depth_sampler.Sample(depth_sampler_s, RenderShareUv(to_pixel + sun_position.xy, depth_size)).x;
  o0 = (min(depth, 0.999989986f) < 0.999989986f) ? 0.f : falloff;
}
