#ifndef SRC_TWATTILA_DOF_COC_PS_HLSLI_
#define SRC_TWATTILA_DOF_COC_PS_HLSLI_

// depth_of_field.hlsl pixel_dof_coc (the blur's amount per pixel, in the picture's alpha), the game's math: WARHAMMER II (C337D8E3, 91B4F89A),
// Troy (81AE4089, 4D9258C7), Pharaoh (29031FC3, 9EEBCDD2), WARHAMMER (E8AECA99, 75006C8F). Include after the game's shared.h (SI.dof,
// SI.uvdistort), with these set:
// DOF_COC_DISTORTION: the build that bends the picture first; DOF_COC_MULTISAMPLED: Pharaoh's, whose depth can be the MSAA one's sample 0;
// DOF_COC_FOCUS_LIMIT: WARHAMMER's and WARHAMMER II's, 500 m at most; DOF_COC_SAMPLED: WARHAMMER's, the depth through a sampler.
#include "./render_scale.hlsli"

cbuffer camera : register(b0)
{
  float4x4 inv_projection : packoffset(c17);
  float4 g_screen_size : packoffset(c27);
  float g_vpos_texel_offset : packoffset(c28);
  int g_num_of_samples : packoffset(c36.w);
}

cbuffer depth_of_field_coc_PS : register(b1)
{
  float g_focus_distance : packoffset(c0);
  float g_focal_length : packoffset(c0.y);
  float g_coc_blur_kernel_scale : packoffset(c0.z);
}

#ifdef DOF_COC_SAMPLED
SamplerState gbuffer_channel_4_sampler_s : register(s0);
SamplerState input_sampler_s : register(s1);
SamplerState distortion_sampler_s : register(s2);
#else
SamplerState input_sampler_s : register(s0);
SamplerState distortion_sampler_s : register(s1);
#endif
#ifdef DOF_COC_MULTISAMPLED
Texture2DMS<float4> gbuffer_channel_4_texture_ms : register(t0);
Texture2D<float4> gbuffer_channel_4_texture : register(t1);
Texture2D<float4> input_texture : register(t2);
Texture2D<float4> distortion_texture : register(t3);
#else
Texture2D<float4> gbuffer_channel_4_texture : register(t0);
Texture2D<float4> input_texture : register(t1);
Texture2D<float4> distortion_texture : register(t2);
#endif

float4 DofCoc(float4 position)
{
  const float2 share = PassRenderShare();
  float2 uv = g_screen_size.zw * (g_vpos_texel_offset + position.xy);
#ifdef DOF_COC_DISTORTION
  const float3 distortion = distortion_texture.SampleLevel(distortion_sampler_s, uv * share, 0).xyz;
  // RenoDX: the heat haze x the Distortion slider, and as wide on the screen when the pass is drawn into the render size's corner.
  uv = ((float2(-0.5, -0.5) + distortion.xy) * distortion.zz) * (float2(0.0199999996, 0.0199999996) * SI.uvdistort * DrawRenderShare()) + uv;
#endif
  uint2 size;
  uint levels;
#ifdef DOF_COC_MULTISAMPLED
  uint samples;
  if (1 < g_num_of_samples) {
    gbuffer_channel_4_texture_ms.GetDimensions(size.x, size.y, samples);
  } else {
    gbuffer_channel_4_texture.GetDimensions(0, size.x, size.y, levels);
  }
#else
  gbuffer_channel_4_texture.GetDimensions(0, size.x, size.y, levels);
#endif
  // RenoDX: the depth in the corner the 3D drew.
  float depth;
#ifdef DOF_COC_SAMPLED
  // Held on the corner's last texel, as the game's clamp holds it on the texture's.
  const float2 depth_uv = (all(share >= 1.f) ? uv : min(uv * share, share - (0.5f / (float2)size)));
  depth = gbuffer_channel_4_texture.SampleLevel(gbuffer_channel_4_sampler_s, depth_uv, 0).x;
#else
  const int2 texel = min(max(int2(0, 0), (int2)floor(uv * (float2)size)), (int2)size + int2(-1, -1));
  const int2 depth_texel = int2(texel * share);
#ifdef DOF_COC_MULTISAMPLED
  if (1 < g_num_of_samples) {
    depth = gbuffer_channel_4_texture_ms.Load(depth_texel, 0).x;
  } else {
    depth = gbuffer_channel_4_texture.Load(int3(depth_texel, 0)).x;
  }
#else
  depth = gbuffer_channel_4_texture.Load(int3(depth_texel, 0)).x;
#endif
#endif
  const float4 clip = float4(uv * float2(2, -2) + float2(-1, 1), depth, 1);
  float view_depth = dot(clip, inv_projection._m02_m12_m22_m32) / dot(clip, inv_projection._m03_m13_m23_m33);
  view_depth = (0 >= view_depth) ? 1 : view_depth;
#ifdef DOF_COC_FOCUS_LIMIT
  const float focus_distance = min(500, g_focus_distance);
#else
  const float focus_distance = g_focus_distance;
#endif
  const float from_focus = view_depth + -focus_distance;
  const float sharp = exp2(-1.44269502 * ((from_focus * from_focus) / dot(g_focal_length.xx, g_focal_length.xx)));
  float kernel_scale = 0.600000024 * g_coc_blur_kernel_scale;
  // RenoDX: Depth of Field on the blur's scale. Ours, a select in place of precise (fxc spread it to the game's uv
  // mad, which NVIDIA fuses: R-617 / R-638); the select also keeps fxc from moving the 0.6 past the rest: at 1 the game's
  // mul_sat.
  kernel_scale = (SI.dof == 1.f) ? kernel_scale : (kernel_scale * SI.dof);
  return float4(input_texture.SampleLevel(input_sampler_s, uv, 0).xyz, saturate(kernel_scale * (1 + -sharp)));
}

#endif  // SRC_TWATTILA_DOF_COC_PS_HLSLI_
