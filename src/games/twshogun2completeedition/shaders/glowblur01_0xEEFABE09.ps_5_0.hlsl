#include "./glowblur.hlsli"

// blur.hlsl ps30_main_blur_x: the glow's second blur, across.
void main(
  float4 v0 : SV_Position0,
  out float4 o0 : SV_Target0)
{
  o0 = GlowBlur(v0.xy, float2(4.f, 0.f));
}
