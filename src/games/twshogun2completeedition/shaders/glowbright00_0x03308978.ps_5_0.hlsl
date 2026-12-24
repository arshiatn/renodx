// high_pass.hlsl ps30_main: the glow's bright pass at half the size, 16 taps of the scene (before the exposure), each cut at 4
// in each colour against fireflies, their mean x its own luminance (at most 1) x 0.5. That cut turned an orange fire yellow
// before the blurs, so an HDR picture limits each tap as NVIDIA does: a luminance above the limit scales the whole colour down
// to it, the hue stays (dx12_forest_ray_tracing 86e32b7, Apache-2.0, shaders/postprocess/compositing.comp.hlsl:669-677; its
// limit bloomMaxLuminance is 4 too, src/renderer/renderer.hpp:962).
#include "../shared.h"

cbuffer camera_VS_PS : register(b0)
{
  float g_texel_offset : packoffset(c35.z);
  float4 screen_size : packoffset(c37);
}

cbuffer high_pass_PS : register(b1)
{
  float2 input_texel_offset : packoffset(c0);
  float4 sample_offsets[16] : packoffset(c1);
}

SamplerState input_sampler_s : register(s0);
Texture2D<float4> input_sampler : register(t0);

// The game's sc_luma.
static const float3 LUMA = float3(0.2126f, 0.7152f, 0.0722f);

void main(
  float4 v0 : SV_Position0,
  out float4 o0 : SV_Target0)
{
  const float2 tc = (v0.xy + g_texel_offset) / (screen_size.xy * 0.5f);
  float3 average = 0.f;
  [unroll]
  for (int i = 0; i < 16; ++i) {
    // The game's tex2Dlod(sampler, uv.xyyy): its mip is uv.y. Kept.
    const float2 uv = tc + 2.f * sample_offsets[i].xy;
    float3 tap = input_sampler.SampleLevel(input_sampler_s, uv, uv.y).rgb;
    if (SHOGUN_HDR_PICTURE) {
      // A half float's largest value: an infinity or NaN of the scene would spread over the whole glow (the game's cut took both).
      tap = min(tap, 65504.f);
      const float luminance = dot(tap, LUMA);
      if (luminance > 4.f) tap *= 4.f / luminance;
    } else {
      tap = min(tap, 4.f);
    }
    average += tap;
  }
  average /= 16.f;
  o0 = float4(average * saturate(dot(average, LUMA)) * 0.5f, 1.f);
}
