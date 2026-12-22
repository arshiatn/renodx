// ---- Created with 3Dmigoto v1.3.16 (RenoDX pack dump, 2026-10-20)

// hdr_to_screen.hlsl ps50_main_high_ms (enable_distortion_enable_depth_of_field): t01's SDR / HDR ends

cbuffer colorimetry_VS_PS : register(b0)
{
  float g_brightness : packoffset(c0);
  float g_gamma_output : packoffset(c0.y);
  float g_inv_gamma_output : packoffset(c0.z);
}

cbuffer camera : register(b1)
{
  float3 camera_position : packoffset(c0);
  float4x4 view : packoffset(c1);
  float4x4 projection : packoffset(c5);
  float4x4 view_projection : packoffset(c9);
  float4x4 inv_view : packoffset(c13);
  float4x4 inv_projection : packoffset(c17);
  float4x4 inv_view_projection : packoffset(c21);
  float4 camera_near_far : packoffset(c25);
  float time_in_sec : packoffset(c26);
  float2 g_inverse_focal_length : packoffset(c26.y);
  float g_vertical_fov : packoffset(c26.w);
  float4 g_screen_size : packoffset(c27);
  float g_vpos_texel_offset : packoffset(c28);
  float4 g_viewport_dimensions : packoffset(c29);
  float2 g_viewport_origin : packoffset(c30);
  float4 g_render_target_dimensions : packoffset(c31);
  float4 g_camera_temp0 : packoffset(c32);
  float4 g_camera_temp1 : packoffset(c33);
  float4 g_camera_temp2 : packoffset(c34);
  float4 g_clip_rect : packoffset(c35);
  float3 g_vr_head_rotation : packoffset(c36);
  int g_num_of_samples : packoffset(c36.w);
  float g_supersampling : packoffset(c37);
  float4 g_mouse_position : packoffset(c38);
  float3 g_frustum_points[8] : packoffset(c39);
  float g_orthographic : packoffset(c46.w);
  float g_overlay_lerp : packoffset(c47);
  float g_overlay_parchment_lerp : packoffset(c47.y);
}

cbuffer shared_fog_of_war_PS : register(b2)
{
  float g_fog_of_war_blend : packoffset(c0);
  float g_fog_of_war_outfield_blend : packoffset(c0.y);
}

cbuffer hdr_to_screen_PS : register(b3)
{
  float radial_blur_strength : packoffset(c0);
  float2 radial_blur_position : packoffset(c0.y);
  float focus_distance : packoffset(c0.w);
  float focal_length : packoffset(c1);
  float blur_kernel_scale : packoffset(c1.y);
  float4x4 colour_matrix : packoffset(c2);
  float4 pos_transform : packoffset(c6);
  float4 sample_data_9x9[81] : packoffset(c7);
  float4 sample_data_5x5[25] : packoffset(c88);
  float4 sample_data_3x3[9] : packoffset(c113);
  float lut_weights[3] : packoffset(c122);
  float overscan : packoffset(c124.y);
}

SamplerState s_fog_of_war_mask_s : register(s0);
SamplerState frame_sampler_s : register(s1);
SamplerState distortion_sampler_s : register(s2);
SamplerState lut_sampler_1_s : register(s3);
SamplerState lut_sampler_2_s : register(s4);
SamplerState lut_sampler_3_s : register(s5);
Texture2DMS<float4> gbuffer_channel_4_texture_ms : register(t0);
Texture2D<float4> t_fog_of_war_mask : register(t1);
Texture2D<float4> frame_texture : register(t2);
Texture2D<float4> distortion_texture : register(t3);
Texture3D<float4> lut_texture_1 : register(t4);
Texture3D<float4> lut_texture_2 : register(t5);
Texture3D<float4> lut_texture_3 : register(t6);


// 3Dmigoto declarations
#define cmp -
#include "../hdr_to_screen.hlsli"
#include "../../twattila/render_scale.hlsli"


void main(
  float4 v0 : SV_Position0,
  float2 v1 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2,r3,r4;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xy = g_vpos_texel_offset + v0.xy;
  r0.xy = g_screen_size.zw * r0.xy;
  r0.xy = overscan * r0.xy;
  r0.zw = distortion_texture.SampleLevel(distortion_sampler_s, (r0.xy) * FrameRenderShare(), 0).xy;
  r0.zw = float2(-0.501960814,-0.501960814) + r0.zw;
  r0.xy = r0.zw * (float2(0.0199999996,0.0199999996) * SI.uvdistort) + r0.xy;  // 0 off, 1 stock, 2 double (as t01)
  r0.zw = overscan * v0.xy;
  r1.xy = (int2)r0.zw;
  r1.zw = float2(0,0);
  r2.z = gbuffer_channel_4_texture_ms.Load(RenderShareTexel(r1.xy), 0).x;
  r2.xy = r0.xy * float2(2,-2) + float2(-1,1);
  r2.w = 1;
  r0.z = dot(r2.xyzw, inv_projection._m02_m12_m22_m32);
  r0.w = dot(r2.xyzw, inv_projection._m03_m13_m23_m33);
  r0.z = r0.z / r0.w;
  r0.z = 1 / r0.z;
  r0.w = cmp(1 < g_num_of_samples);
  if (r0.w != 0) {
    r3.z = gbuffer_channel_4_texture_ms.Load(RenderShareTexel(r1.xy), 1).x;
    r3.xyw = r2.xyw;
    r0.w = dot(r3.xyzw, inv_projection._m02_m12_m22_m32);
    r3.x = dot(r3.xyzw, inv_projection._m03_m13_m23_m33);
    r0.w = r0.w / r3.x;
    r0.w = 1 / r0.w;
    r0.z = r0.z + r0.w;
    r0.w = 2;
  } else {
    r0.w = 1;
  }
  r3.x = cmp((int)r0.w < g_num_of_samples);
  if (r3.x != 0) {
    r4.z = gbuffer_channel_4_texture_ms.Load(RenderShareTexel(r1.xy), 2).x;
    r4.xyw = r2.xyw;
    r3.y = dot(r4.xyzw, inv_projection._m02_m12_m22_m32);
    r3.z = dot(r4.xyzw, inv_projection._m03_m13_m23_m33);
    r3.y = r3.y / r3.z;
    r3.y = 1 / r3.y;
    r0.z = r3.y + r0.z;
    r0.w = 3;
  }
  r3.y = cmp((int)r0.w < g_num_of_samples);
  r3.x = r3.y ? r3.x : 0;
  if (r3.x != 0) {
    r4.z = gbuffer_channel_4_texture_ms.Load(RenderShareTexel(r1.xy), 3).x;
    r4.xyw = r2.xyw;
    r3.y = dot(r4.xyzw, inv_projection._m02_m12_m22_m32);
    r3.z = dot(r4.xyzw, inv_projection._m03_m13_m23_m33);
    r3.y = r3.y / r3.z;
    r3.y = 1 / r3.y;
    r0.z = r3.y + r0.z;
    r0.w = 4;
  }
  r3.y = cmp((int)r0.w < g_num_of_samples);
  r3.x = r3.y ? r3.x : 0;
  if (r3.x != 0) {
    r4.z = gbuffer_channel_4_texture_ms.Load(RenderShareTexel(r1.xy), 4).x;
    r4.xyw = r2.xyw;
    r3.y = dot(r4.xyzw, inv_projection._m02_m12_m22_m32);
    r3.z = dot(r4.xyzw, inv_projection._m03_m13_m23_m33);
    r3.y = r3.y / r3.z;
    r3.y = 1 / r3.y;
    r0.z = r3.y + r0.z;
    r0.w = 5;
  }
  r3.y = cmp((int)r0.w < g_num_of_samples);
  r3.x = r3.y ? r3.x : 0;
  if (r3.x != 0) {
    r4.z = gbuffer_channel_4_texture_ms.Load(RenderShareTexel(r1.xy), 5).x;
    r4.xyw = r2.xyw;
    r3.y = dot(r4.xyzw, inv_projection._m02_m12_m22_m32);
    r3.z = dot(r4.xyzw, inv_projection._m03_m13_m23_m33);
    r3.y = r3.y / r3.z;
    r3.y = 1 / r3.y;
    r0.z = r3.y + r0.z;
    r0.w = 6;
  }
  r3.y = cmp((int)r0.w < g_num_of_samples);
  r3.x = r3.y ? r3.x : 0;
  if (r3.x != 0) {
    r4.z = gbuffer_channel_4_texture_ms.Load(RenderShareTexel(r1.xy), 6).x;
    r4.xyw = r2.xyw;
    r3.y = dot(r4.xyzw, inv_projection._m02_m12_m22_m32);
    r3.z = dot(r4.xyzw, inv_projection._m03_m13_m23_m33);
    r3.y = r3.y / r3.z;
    r3.y = 1 / r3.y;
    r0.z = r3.y + r0.z;
    r0.w = 7;
  }
  r0.w = cmp((int)r0.w < g_num_of_samples);
  r0.w = r0.w ? r3.x : 0;
  if (r0.w != 0) {
    r1.z = gbuffer_channel_4_texture_ms.Load(RenderShareTexel(r1.xy), 7).x;
    r1.xyw = r2.xyw;
    r0.w = dot(r1.xyzw, inv_projection._m02_m12_m22_m32);
    r1.x = dot(r1.xyzw, inv_projection._m03_m13_m23_m33);
    r0.w = r0.w / r1.x;
    r0.w = 1 / r0.w;
    r0.z = r0.z + r0.w;
  }
  r0.w = g_num_of_samples;
  r0.z = r0.z / r0.w;
  r0.z = 1 / r0.z;
  r0.w = cmp(0 >= r0.z);
  r0.z = r0.w ? 1 : r0.z;
  r0.w = min(10000, focus_distance);
  r0.z = r0.z + -r0.w;
  r0.z = r0.z * r0.z;
  r0.w = dot(focal_length.xx, focal_length.xx);
  r0.z = r0.z / r0.w;
  r0.z = -1.44269502 * r0.z;
  r0.z = exp2(r0.z);
  r0.z = 1 + -r0.z;
  r0.z *= SI.dof;  // Depth of Field: the blur size x the row (1: the game's)
  r1.xyzw = float4(0,0,0,0);
  r0.w = 0;
  r3.x = 0;
  while (true) {
    r3.y = cmp((int)r3.x >= 25);
    if (r3.y != 0) break;
    r3.yz = -sample_data_5x5[r3.x].xy * r0.zz + r0.xy;
    r4.xyzw = frame_texture.SampleLevel(frame_sampler_s, r3.yz, 0).xyzw;
    r1.xyzw = r4.xyzw * sample_data_5x5[r3.x].zzzz + r1.xyzw;
    r0.w = sample_data_5x5[r3.x].z + r0.w;
    r3.x = (int)r3.x + 1;
  }
  r3.xyzw = frame_texture.SampleLevel(frame_sampler_s, r0.xy, 0).xyzw;
  r0.xyzw = r1.xyzw / r0.wwww;
  r1.x = saturate(blur_kernel_scale);
  r0.xyzw = r0.xyzw + -r3.xyzw;
  r0.xyzw = r1.xxxx * r0.xyzw + r3.xyzw;
  r1.x = dot(r2.xyzw, inv_view_projection._m00_m10_m20_m30);
  r1.w = dot(r2.xyzw, inv_view_projection._m02_m12_m22_m32);
  r1.y = dot(r2.xyzw, inv_view_projection._m03_m13_m23_m33);
  r1.xy = r1.xw / r1.yy;
  r1.xw = r1.xy * float2(0.00048828125,0.00048828125) + float2(0.5,0.5);
  r2.x = 1 + -r1.w;
  r2.y = cmp(r1.x < 0);
  r2.z = cmp(1 < r1.x);
  r2.y = (int)r2.z | (int)r2.y;
  r2.z = cmp(r2.x < 0);
  r2.y = (int)r2.z | (int)r2.y;
  r2.x = cmp(1 < r2.x);
  r2.x = (int)r2.x | (int)r2.y;
  if (r2.x == 0) {
    r1.yz = float2(1,1) + -r1.xw;
    r2.x = t_fog_of_war_mask.SampleLevel(s_fog_of_war_mask_s, r1.xz, 0).x;
    r2.y = cmp(g_fog_of_war_outfield_blend < 1);
    r1.xyzw = float4(50,50,50,50) * r1.xyzw;
    r1.xyzw = min(float4(1,1,1,1), r1.xyzw);
    r1.xy = min(r1.xz, r1.yw);
    r1.x = min(r1.x, r1.y);
    r1.x = 1 + -r1.x;
    r1.x = max(r2.x, r1.x);
    r1.x = r2.y ? r1.x : r2.x;
    r1.y = 1 + -g_fog_of_war_blend;
    r1.x = max(r1.x, r1.y);
  } else {
    r1.x = -g_fog_of_war_outfield_blend * g_fog_of_war_blend + 1;
  }
  r1.y = dot(r0.xyz, float3(0.270000011,0.670000017,0.0599999987));
  r2.xyz = float3(0.25,0.25,0.25) * r1.yyy;
  r2.w = r0.w;
  r0.xyzw = -r2.zzzw + r0.xyzw;
  r0.xyzw = r1.xxxx * r0.xyzw + r2.xyzw;
  if (HDR < 0.5f) {
    r0.xyz = saturate(g_brightness * r0.xyz);
    r0.xyz = log2(r0.xyz);
    r0.xyz = g_inv_gamma_output * r0.xyz;
    r1.xyz = exp2(r0.xyz);
    r1.w = 1;
    r0.x = dot(r1.xyzw, colour_matrix._m00_m10_m20_m30);
    r0.y = dot(r1.xyzw, colour_matrix._m01_m11_m21_m31);
    r0.z = dot(r1.xyzw, colour_matrix._m02_m12_m22_m32);
    r1.xyz = lut_texture_1.SampleLevel(lut_sampler_1_s, r0.xyz, 0).xyz;
    r2.xyz = lut_texture_2.SampleLevel(lut_sampler_2_s, r0.xyz, 0).xyz;
    r2.xyz = lut_weights[1] * r2.xyz;
    r1.xyz = r1.xyz * lut_weights[0] + r2.xyz;
    r0.xyz = lut_texture_3.SampleLevel(lut_sampler_3_s, r0.xyz, 0).xyz;
    o0.xyz = r0.xyz * lut_weights[2] + r1.xyz;
    o0.w = r0.w;
    o0 = SdrToScreenOutput(o0);
    return;
  }
  o0 = HdrToScreenOutput(r0.xyz, r0.w);
  return;
}
