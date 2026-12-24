// The game's bloom added to the scene: the mean of four texels of the bloom picture on top of the pixel; the Bloom row.
#include "../shared.h"

cbuffer PerView : register(b12) {
  float4 global_ViewInfo : packoffset(c13);
}

SamplerState LinearClampSampler : register(s0);
Texture2D<float4> Base : register(t0);
Texture2D<float4> Base2 : register(t1);

float4 main(float4 position : SV_Position, float2 uv : TexCoord0) : SV_Target0 {
  const float2 texel = 1.f / global_ViewInfo.zw;
  const float4 bloom = Base2.SampleLevel(LinearClampSampler, uv + texel * float2(-1.f, 1.f), 0.f)
                       + Base2.SampleLevel(LinearClampSampler, uv - texel, 0.f)
                       + Base2.SampleLevel(LinearClampSampler, uv + texel * float2(1.f, -1.f), 0.f)
                       + Base2.SampleLevel(LinearClampSampler, uv + texel, 0.f);
  return bloom * 0.25f * float4(SI.bloom.xxx, 1.f) + Base.Load(int3(position.xy, 0));
}
