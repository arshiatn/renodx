// The game's depth of field, its last pass: the sharp picture, a small, a middle and a large blur by the pixel's blur amount
// (far from the depth, near from the blurred picture's alpha); the Depth of Field row scales that amount.
#include "../shared.h"

cbuffer Globals : register(b0) {
  float4 dofLerpScale : packoffset(c0);
  float4 dofLerpBias : packoffset(c1);
  float3 dofEqFar : packoffset(c2);
}
cbuffer PerView : register(b12) {
  float4 global_ViewInfo : packoffset(c13);
}

SamplerState LinearClampSampler : register(s0);
Texture2D<float4> Scene : register(t0);
Texture2D<float4> Middle : register(t1);
Texture2D<float4> Large : register(t2);
Texture2D<float4> LinearDepth : register(t3);

float4 main(float4 position : SV_Position, float2 uv : TexCoord0) : SV_Target0 {
  const float2 texel = 1.f / global_ViewInfo.zw;
  const float3 small_blur = (Scene.Sample(LinearClampSampler, uv + texel * float2(0.5f, -1.5f)).rgb
                             + Scene.Sample(LinearClampSampler, uv + texel * float2(-1.5f, -0.5f)).rgb
                             + Scene.Sample(LinearClampSampler, uv + texel * float2(-0.5f, 1.5f)).rgb
                             + Scene.Sample(LinearClampSampler, uv + texel * float2(1.5f, 0.5f)).rgb)
                            * (4.f / 17.f);
  const int3 pixel = int3(position.xy, 0);
  const float3 sharp = Scene.Load(pixel).rgb;
  const float4 middle = Middle.Sample(LinearClampSampler, uv);
  const float far_amount = saturate(dofEqFar.x * LinearDepth.Load(pixel).x + dofEqFar.y) * dofEqFar.z;
  const float amount = max(far_amount, middle.a) * SI.depth_of_field;

  // x sharp, y small, z middle, w large.
  const float4 weights = saturate(amount * dofLerpScale + dofLerpBias);
  const float small_weight = min(weights.y, 1.f - weights.x);
  const float middle_weight = min(weights.z, 1.f - weights.y);
  const float3 blurred = small_weight * small_blur + middle_weight * middle.rgb + weights.w * Large.Sample(LinearClampSampler, uv).rgb;
  const float sharp_weight = 1.f - (small_weight * (16.f / 17.f) + middle_weight + weights.w);
  return float4(sharp * sharp_weight + blurred, 1.f);
}
