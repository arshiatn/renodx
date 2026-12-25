// pointlightsmoothfalloff skin (5B4DA225), VS B5B5BFA4: a light an instance, POSITION1 its colour, POSITION2 its place and
// reach: the game's (3Dmigoto), x the light's traced visibility (Torch and Fire Shadows: twattila/rt_scene.hpp
// InstallPointLights, twattila/rt_local_lights.hlsli); with POINT_LIGHT_LINEAR 2BD69947: the falloff not squared, their
// only difference. Drawn for the builds of its other shader models too (AC6AE0BB, 3FEC7C41: the same code) and with the
// game's torch shadow maps on (F6F9F51D, 3DEC920F: the same light x their map, which the rays replace). Runs only with the
// rays' mask bound (addon.cpp RaysShader); otherwise the game's own bytes do.
#include "../../twattila/render_scale.hlsli"
#include "../../twattila/rt_local_lights.hlsli"

cbuffer camera : register(b0)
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
}

cbuffer colorimetry_VS_PS : register(b1)
{
  float g_brightness : packoffset(c0);
  float g_gamma_output : packoffset(c0.y);
  float g_inv_gamma_output : packoffset(c0.z);
}

cbuffer lighting_VS_PS : register(b2)
{
  bool g_apply_environment_specular : packoffset(c0);
  float3 sun_direction : packoffset(c0.y);
  float3 sun_colour : packoffset(c1);
  float3 ambient_cube_lr[2] : packoffset(c2);
  float3 ambient_cube_tb[2] : packoffset(c4);
  float3 ambient_cube_fb[2] : packoffset(c6);
  float3 g_deep_water_colour : packoffset(c8);
  float3 g_shallow_water_colour : packoffset(c9);
  float3 g_sea_bed_light_scatter : packoffset(c10);
  float g_refraction_light_scatter : packoffset(c10.w);
  float g_hdr_on : packoffset(c11);
  int g_ssr_enabled : packoffset(c11.y);
  int g_use_spherical_harmonics : packoffset(c11.z);
  float2 g_cloud_shadow_direction : packoffset(c12);
  float g_cloud_shadow_speed : packoffset(c12.z);
  float g_cloud_shadow_scale : packoffset(c12.w);
  float g_cloud_shadow_lerp : packoffset(c13);
  float2 g_noise_uv_shift : packoffset(c13.y);
  float2 g_skin_curvature_scale_bias : packoffset(c14);
  float2 g_skin_translucency_scale_bias : packoffset(c14.z);
  float3 g_skin_blood_colour : packoffset(c15);
  float4 g_world_bounds : packoffset(c16);
  float4 g_playable_area_bounds : packoffset(c17);
}

cbuffer dynamic_light_PS : register(b3)
{
  float4 g_viewport_offset_scale : packoffset(c0);
}

SamplerState gbuffer_channel_1_sampler_s : register(s0);
SamplerState gbuffer_channel_2_sampler_s : register(s1);
SamplerState gbuffer_channel_3_sampler_s : register(s2);
SamplerState gbuffer_channel_4_sampler_s : register(s3);
Texture2D<float4> gbuffer_channel_1_texture : register(t0);
Texture2D<float4> gbuffer_channel_2_texture : register(t1);
Texture2D<float4> gbuffer_channel_3_texture : register(t2);
Texture2D<float4> gbuffer_channel_4_texture : register(t3);


// 3Dmigoto declarations
#define cmp -


void main(
  float4 v0 : SV_Position0,
  float4 v1 : TEXCOORD0,
  float4 v2 : POSITION1,
  float4 v3 : POSITION2,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2,r3,r4,r5;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xy = g_vpos_texel_offset + v0.xy;
  r0.zw = g_screen_size.zw * r0.xy;
  r1.xyzw = gbuffer_channel_1_texture.SampleLevel(gbuffer_channel_1_sampler_s, r0.zw, 0).xyzw;
  r2.xyzw = gbuffer_channel_2_texture.SampleLevel(gbuffer_channel_2_sampler_s, r0.zw, 0).xyzw;
  r3.xyzw = gbuffer_channel_3_texture.SampleLevel(gbuffer_channel_3_sampler_s, r0.zw, 0).xyzw;
  r4.xyzw = gbuffer_channel_4_texture.SampleLevel(gbuffer_channel_4_sampler_s, r0.zw, 0).yzxw;
  r0.zw = float2(1023,1023) * r1.xy;
  r0.zw = round(r0.zw);
  r0.zw = (uint2)r0.zw;
  r0.zw = (uint2)r0.zw >> 2;
  r0.zw = (uint2)r0.zw;
  r0.zw = r0.zw * float2(0.0123199718,0.0246399436) + float2(-1.57079637,-3.14159274);
  sincos(r0.zw, r1.xy, r3.xy);
  r5.x = r3.y;
  r5.yz = r1.xy;
  r5.xz = r5.xz * r3.xx;
  r0.xy = r0.xy * g_screen_size.zw + -g_viewport_offset_scale.xy;
  r0.xy = r0.xy / g_viewport_offset_scale.zw;
  // Below 100% the view fills its share of the target (Attila's; view_share.hpp patches the game's own).
  r4.xy = (r0.xy / DrawRenderShare()) * float2(2,-2) + float2(-1,1);
  r4.w = 1;
  r0.x = dot(r4.xyzw, inv_view_projection._m00_m10_m20_m30);
  r0.y = dot(r4.xyzw, inv_view_projection._m01_m11_m21_m31);
  r0.z = dot(r4.xyzw, inv_view_projection._m02_m12_m22_m32);
  r0.w = dot(r4.xyzw, inv_view_projection._m03_m13_m23_m33);
  r0.xyz = r0.xyz / r0.www;
  r3.xyw = -v3.xyz + r0.xyz;
  r0.w = dot(r3.xyw, r3.xyw);
  r1.y = rsqrt(r0.w);
  r3.xyw = r3.xyw * r1.yyy;
  r0.w = sqrt(r0.w);
  r0.w = saturate(r0.w / v3.w);
  r0.w = 1 + -r0.w;
#ifndef POINT_LIGHT_LINEAR
  r0.w = r0.w * r0.w;
#endif
  r1.x = dot(r5.xyz, -r3.xyw);
  r1.y = max(0, r1.x);
  r1.x = cmp(0 < r1.x);
  if (r1.x != 0) {
    r1.x = 1023 * r1.z;
    r1.x = round(r1.x);
    r1.x = (uint)r1.x;
    r1.x = (uint)r1.x >> 2;
    r1.x = (uint)r1.x;
    r1.x = 0.00392156886 * r1.x;
    r0.xyz = -camera_position.xyz + r0.xyz;
    r1.z = dot(r0.xyz, r0.xyz);
    r1.z = rsqrt(r1.z);
    r0.xyz = r1.zzz * r0.xyz;
    r1.z = dot(r0.xyz, r5.xyz);
    r1.z = r1.z + r1.z;
    r4.xyz = r5.xyz * -r1.zzz + r0.xyz;
    r1.x = min(1, r1.x);
    r1.x = log2(r1.x);
    r1.x = g_gamma_output * r1.x;
    r1.x = exp2(r1.x);
    r1.z = r1.x * r1.x;
    r1.w = dot(-r3.xyw, r4.xyz);
    r1.w = max(-1, r1.w);
    r1.w = min(1, r1.w);
    r2.w = 1 + -abs(r1.w);
    r2.w = sqrt(r2.w);
    r4.x = abs(r1.w) * -0.0187292993 + 0.0742610022;
    r4.x = r4.x * abs(r1.w) + -0.212114394;
    r4.x = r4.x * abs(r1.w) + 1.57072878;
    r4.y = r4.x * r2.w;
    r4.y = r4.y * -2 + 3.14159274;
    r1.w = cmp(r1.w < -r1.w);
    r1.w = r1.w ? r4.y : 0;
    r1.w = r4.x * r2.w + r1.w;
    r2.w = cmp(0 < g_hdr_on);
    r1.z = r1.z * r1.z;
    r4.xy = r2.ww ? float2(0.00999999978,0.989899993) : float2(1,-0.000100016594);
    r1.z = r1.z * r4.y + r4.x;
    r1.z = r1.z * 0.5 + 0.5;
    r1.z = r1.z * 2 + -1;
    r2.w = -r1.z * r1.z + 1;
    r2.w = max(0.00100000005, r2.w);
    r2.w = log2(r2.w);
    r4.x = 4.95061684 * r2.w;
    r2.w = r2.w * 0.346573591 + 4.54688501;
    r4.y = cmp(0 < r1.z);
    r1.z = cmp(r1.z < 0);
    r1.z = (int)-r4.y + (int)r1.z;
    r1.z = (int)r1.z;
    r4.x = r2.w * r2.w + -r4.x;
    r4.x = sqrt(r4.x);
    r2.w = r4.x + -r2.w;
    r2.w = max(0, r2.w);
    r2.w = sqrt(r2.w);
    r1.z = r2.w * r1.z;
    r1.z = 1.41421354 * r1.z;
    r1.z = 0.00872664619 / r1.z;
    r1.z = max(9.99999975e-005, r1.z);
    r4.xy = float2(-0.00872664619,0.00872664619) + r1.ww;
    r1.z = 1 / r1.z;
    r1.zw = r4.xy * r1.zz;
    r4.xy = float2(0.707106769,0.707106769) * r1.zw;
    r4.xy = r4.xy * r4.xy;
    r5.xyzw = r4.xxyy * float4(0.140012279,0.140012279,0.140012279,0.140012279) + float4(1.27323949,1,1.27323949,1);
    r4.zw = r5.xz / r5.yw;
    r4.xy = -r4.xy * r4.zw;
    r4.zw = cmp(float2(0,0) < r1.zw);
    r1.z = cmp(r1.z < 0);
    r1.z = (int)-r4.z + (int)r1.z;
    r1.z = (int)r1.z;
    r4.xy = float2(1.44269502,1.44269502) * r4.xy;
    r4.xy = exp2(r4.xy);
    r4.xy = float2(1,1) + -r4.xy;
    r4.xy = sqrt(r4.xy);
    r1.z = r1.z * r4.x + 1;
    r1.z = 0.5 * r1.z;
    r1.w = (int)-r4.w;
    r1.w = r1.w * r4.y + 1;
    r1.z = r1.w * 0.5 + -r1.z;
    r1.x = -r1.x * r1.x + 1;
    r1.w = min(1, r1.y);
    r4.xy = float2(1.57079637,1.53938043) * r1.xx;
    r1.x = sin(r4.x);
    r1.w = -1 + r1.w;
    r1.x = r1.x * r1.w + 1;
    r0.x = dot(-r3.xyw, r0.xyz);
    r0.x = max(0, r0.x);
    r0.x = log2(r0.x);
    r0.x = 10 * r0.x;
    r0.x = exp2(r0.x);
    r0.y = cos(r4.y);
    r0.y = max(0, r0.y);
    r0.y = rsqrt(r0.y);
    r0.y = 1 / r0.y;
    r0.z = saturate(60 * r3.z);
    r0.x = r0.x * r0.y;
    r0.y = r0.z + -r3.z;
    r0.x = r0.x * r0.y + r3.z;
    r0.y = abs(r1.z) * r1.x;
    r0.xyz = r0.yyy * r0.xxx;
  } else {
    r0.xyz = float3(0,0,0);
  }
  r1.xzw = max(r0.xyz, r3.zzz);
  r1.xzw = float3(1,1,1) + -r1.xzw;
  r2.xyz = r2.xyz * r1.yyy;
  r2.xyz = v2.xyz * r2.xyz;
  r1.xyz = r2.xyz * r1.xzw;
  r1.xyz = float3(0.318309873,0.318309873,0.318309873) * r1.xyz;
  r1.w = cmp(0 < g_hdr_on);
  r1.w = r1.w ? 0.00999999978 : 1;
  r1.xyz = r1.xyz * r1.www;
  r0.xyz = r0.xyz * v2.xyz + r1.xyz;
  r0.xyz = r0.www * r0.xyz;
  o0.xyz = max(float3(0,0,0), r0.xyz);
  o0.xyz *= RtLocalLightVisibility(int2(v0.xy), v3.xyz);
  o0.w = 1;
  return;
}
