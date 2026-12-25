// lenseflare.hlsl vs40_camera: the lens streaks around the sun, their light by the part of the sun that is seen, counted at the
// render size below 100% (twattila/lensflare_vertex.hlsli).
#include "../../twattila/render_scale.hlsli"

cbuffer lense_flare_VS : register(b0) {
  float sun_occlusion : packoffset(c0);
}

void main(
    float2 v0 : POSITION0,
    float2 v1 : TEXCOORD0,
    float2 v2 : POSITION1,
    float2 v3 : COLOR0,
    out float4 o0 : SV_Position0,
    out float2 o1 : TEXCOORD0,
    out float o2 : COLOR0,
    out float o3 : COLOR1) {
  o0 = float4(v0 * v3.y + v2, 0.f, 1.f);
  o1 = v1;
  o2 = v3.x * min(1.f, sun_occlusion / (FrameRenderShare().x * FrameRenderShare().y));
  o3 = v2.y + v2.x;
}
