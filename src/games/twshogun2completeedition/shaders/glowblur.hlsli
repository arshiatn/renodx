// blur.hlsl ps30_main_blur_y / _x: the glow (the bright pass at a quarter of the size) blurred down, then across, each time
// brightened x 2. The game cuts both results at 1 in each colour, so a big fire's orange glow turned yellow, then white,
// and stayed at 0.1 of the scene's white (g_bloom_amount). An HDR picture keeps what is above 1 (a luminance of at most
// 8: the bright pass gives at most 2); the floor 0 stays, the game's cut took the scene's stray negatives and NaNs too.
#include "../shared.h"

cbuffer camera_VS_PS : register(b0)
{
  float g_texel_offset : packoffset(c35.z);
  float4 screen_size : packoffset(c37);
}

cbuffer blur_PS : register(b1)
{
  float2 texel_size : packoffset(c0);
}

SamplerState input_sampler_s : register(s0);
Texture2D<float4> input_sampler : register(t0);

static const float FILTER[7] = {1.f / 64.f, 6.f / 64.f, 15.f / 64.f, 20.f / 64.f, 15.f / 64.f, 6.f / 64.f, 1.f / 64.f};

// `scale`: the game's, texels between two taps.
float4 GlowBlur(float2 position, float2 scale)
{
  const float2 tc = (position + g_texel_offset) / (0.25f * screen_size.xy);
  float3 output = 0.f;
  [unroll]
  for (int i = 0; i < 7; ++i) {
    // The game's tex2Dlod(sampler, uv.xyyy): its mip is uv.y. Kept.
    const float2 uv = tc + (i - 3) * texel_size * scale;
    output += input_sampler.SampleLevel(input_sampler_s, uv, uv.y).rgb * FILTER[i] * 2.f;
  }
  return float4(SHOGUN_HDR_PICTURE ? max(output, 0.f) : saturate(output), 1.f);
}
