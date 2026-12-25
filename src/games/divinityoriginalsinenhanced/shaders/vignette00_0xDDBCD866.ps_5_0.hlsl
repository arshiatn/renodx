// The game's vignette: the picture toward VignetteColor at the edges; the Vignette row.
#include "../shared.h"

cbuffer Globals : register(b0) {
  float3 VignetteColor : packoffset(c0);
  float2 VignetteParams : packoffset(c1);
}

Texture2D<float4> Base : register(t0);

float4 main(float4 position : SV_Position, float2 unused_uv : TexCoord0, float2 uv : TexCoord1) : SV_Target0 {
  const float amount = saturate(length(pow(abs(uv * 2.f - 1.f), VignetteParams.y)) * VignetteParams.x);
  const float3 color = Base.Load(int3(position.xy, 0)).rgb;
  return float4(lerp(color, VignetteColor, saturate(amount * SI.vignette)), 1.f);
}
