// waterrefraction.hlsl ps30_main_4_channel: the lit scene copied for the rivers, lakes and the sea, which bend and show it
// (its alpha the water's depth), and the ground's upward normal for their foam. The game cuts the copy at 1, so bright sand
// under clear shallow water was flat; an HDR picture keeps the light above 1, up to a half float's largest value
// (an infinity would turn into a NaN in the waters' mix). The depth stays cut: the waters read it as 0 to 1.
#include "../shared.h"

cbuffer camera_VS_PS : register(b0)
{
  float g_texel_offset : packoffset(c35.z);
  float4 screen_size : packoffset(c37);
}

SamplerState s_light_accumulation_buffer_s : register(s0);
Texture2D<float4> s_light_accumulation_buffer : register(t0);
Texture2D<float4> gbuffer_normal_texture : register(t1);
Texture2D<float4> gbuffer_colour_texture : register(t2);

void main(
  float4 v0 : SV_Position0,
  out float4 o0 : SV_Target0,
  out float o1 : SV_Target1)
{
  const float2 tc = (v0.xy + g_texel_offset) / screen_size.xy;
  // The game's tex2Dlod(sampler, tc.xyyy): its mip is tc.y. Kept.
  const float4 lit = s_light_accumulation_buffer.SampleLevel(s_light_accumulation_buffer_s, tc, tc.y);
  o0 = float4(SHOGUN_HDR_PICTURE ? min(max(lit.rgb, 0.f), 65504.f) : saturate(lit.rgb), saturate(lit.a));

  uint2 size;
  gbuffer_colour_texture.GetDimensions(size.x, size.y);
  const int2 pixel = min(int2(size) - 1, max(int2(floor(tc * size)), 0));
  o1 = max(sin(gbuffer_normal_texture.Load(int3(pixel, 0)).x * 3.14159274f - 1.57079637f), 0.f);
}
