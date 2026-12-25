// The mask of the outline around a hovered object, by hand (the game's own arithmetic): EoCOutlineBlurH / V widen it, outlines01
// draws its edge over the finished picture. The game draws it with an upscaler's jittered camera too, so over the steady
// picture the edge would tremble by up to half a pixel: dlaa.hpp's OnOutlineMask then moves the viewport back by the
// jitter, and the scene's depth, drawn with it, is read from the texels around the pixel. Without a jitter: the game's draw.
#include "../shared.h"

cbuffer _Globals : register(b0) {
  float FloatParameter_OutlineUseXRay : packoffset(c0);
  float _OpacityFade : packoffset(c0.y);
  float4 Vector4Parameter_OutlineColor : packoffset(c1);
}

cbuffer PerView : register(b12) {
  float4 global_ViewInfo : packoffset(c13);  // far, near, width, height
}

cbuffer PerFrame : register(b13) {
  float4x3 global_FogPropertyMatrix : packoffset(c4);
  float4 global_Data : packoffset(c7);
}

SamplerState _DefaultWrapSampler : register(s0);
SamplerState _PointMirrorSampler : register(s1);
Texture2D<float4> Texture2DParameter_DMA_DefaultWrapSampler : register(t0);
Texture2D<float4> _sceneDepth : register(t1);

void main(
    float4 position : SV_Position0,
    float2 uv : TEXCOORD0,
    float view_z : TEXCOORD1,
    float color_share : TEXCOORD2,
    float fog_share : TEXCOORD3,
    out float4 output : SV_Target0) {
  const float opacity = Texture2DParameter_DMA_DefaultWrapSampler.Sample(_DefaultWrapSampler, uv).w;
  clip(opacity - 0.5f);

  float scene_depth;
  const int2 toward = int2(sign(float2(SI.outline_jitter_x, SI.outline_jitter_y)));
  if (any(toward != 0)) {
    // The scene's depth has this pixel's surface at the pixel + the jitter, so between the texels here and one toward the
    // jitter: the farthest of those 2 x 2 (dlaa.hpp cites the form), so a nearer part of the object beside it (an arm before
    // the body) leaves no hole. An occluder one pixel thin (a wire) doesn't cut the mask any more.
    const int3 texel = int3(position.xy, 0);
    scene_depth = max(max(_sceneDepth.Load(texel).x, _sceneDepth.Load(texel + int3(toward.x, 0, 0)).x),
                      max(_sceneDepth.Load(texel + int3(0, toward.y, 0)).x, _sceneDepth.Load(texel + int3(toward, 0)).x));
  } else {
    scene_depth = _sceneDepth.Sample(_PointMirrorSampler, position.xy / global_ViewInfo.zw).x;
  }
  const float visible = (((scene_depth * global_ViewInfo.x) - view_z >= -0.01f) ? 1.f : 0.f);
  // The game's EQUAL depth test, off for the moved mask: what the scene hides isn't drawn.
  if (SI.outline_visible_only != 0.f && visible == 0.f) discard;

  const float x_ray = FloatParameter_OutlineUseXRay * 0.3f;
  const float alpha = ((visible * (1.f - x_ray)) + x_ray) * opacity * _OpacityFade;
  float3 color = ((global_Data.y != 0.f) ? float3(0.f, 0.f, 0.f) : Vector4Parameter_OutlineColor.xyz);
  color = lerp(global_FogPropertyMatrix[1], color, color_share);
  color = lerp(global_FogPropertyMatrix[0], color, fog_share);
  output = max(float4(color, alpha), 0.f);
}
