// gobospotlight slm (EA9E3CF4), VS F0C3E3A1: a light an instance, POSITION1 its place, POSITION2 its range and cone,
// POSITION4 its colour; TEXCOORD1 its place: the game's (3Dmigoto), its light on the surface x the light's traced
// visibility, its light shaft (TEXCOORD6.z) as the game's (Torch and Fire Shadows: twattila/rt_scene.hpp InstallPointLights
// with SPOT_LIGHTS, twattila/rt_local_lights.hlsli). Drawn for the builds of its other shader models too (D1DDCC16,
// 399204BA: the same code). Runs only with the rays' mask bound (addon.cpp RaysShader); otherwise the game's own bytes do.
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

SamplerState s_lightshaft_noise_s : register(s0);
SamplerState gbuffer_channel_1_sampler_s : register(s1);
SamplerState gbuffer_channel_2_sampler_s : register(s2);
SamplerState gbuffer_channel_3_sampler_s : register(s3);
SamplerState gbuffer_channel_4_sampler_s : register(s4);
SamplerState s_gobo_s : register(s5);
Texture2D<float4> t_lightshaft_noise : register(t0);
Texture2D<float4> gbuffer_channel_1_texture : register(t1);
Texture2D<float4> gbuffer_channel_2_texture : register(t2);
Texture2D<float4> gbuffer_channel_3_texture : register(t3);
Texture2D<float4> gbuffer_channel_4_texture : register(t4);
Texture2D<float4> t_gobo : register(t5);


// 3Dmigoto declarations
#define cmp -


void main(
  float4 v0 : SV_Position0,
  float4 v1 : TEXCOORD0,
  float4 v2 : TEXCOORD1,
  float4 v3 : TEXCOORD2,
  float4 v4 : TEXCOORD3,
  float4 v5 : TEXCOORD4,
  float4 v6 : TEXCOORD5,
  float4 v7 : TEXCOORD6,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2,r3,r4,r5,r6,r7,r8,r9,r10;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xy = g_vpos_texel_offset + v0.xy;
  r0.zw = g_screen_size.zw * r0.xy;
  r1.xyzw = gbuffer_channel_1_texture.SampleLevel(gbuffer_channel_1_sampler_s, r0.zw, 0).zxyw;
  r2.xyzw = gbuffer_channel_2_texture.SampleLevel(gbuffer_channel_2_sampler_s, r0.zw, 0).xyzw;
  r3.xyzw = gbuffer_channel_3_texture.SampleLevel(gbuffer_channel_3_sampler_s, r0.zw, 0).xyzw;
  r4.xyzw = gbuffer_channel_4_texture.SampleLevel(gbuffer_channel_4_sampler_s, r0.zw, 0).yzxw;
  r0.zw = r1.yz * float2(3.14159274,6.28318548) + float2(-1.57079637,-3.14159274);
  sincos(r0.zw, r5.xy, r6.xy);
  r7.x = r6.y;
  r7.z = r5.y;
  r6.xz = r7.xz * r6.xx;
  r0.z = 255 * r3.w;
  r0.z = round(r0.z);
  r0.z = (uint)r0.z;
  r0.xy = r0.xy * g_screen_size.zw + -g_viewport_offset_scale.xy;
  r0.xy = r0.xy / g_viewport_offset_scale.zw;
  // Below 100% the view fills its share of the target (Attila's; view_share.hpp patches the game's own).
  r4.xy = (r0.xy / DrawRenderShare()) * float2(2,-2) + float2(-1,1);
  r4.w = 1;
  r7.x = dot(r4.xyzw, inv_view_projection._m00_m10_m20_m30);
  r7.y = dot(r4.xyzw, inv_view_projection._m01_m11_m21_m31);
  r7.z = dot(r4.xyzw, inv_view_projection._m02_m12_m22_m32);
  r0.x = dot(r4.xyzw, inv_view_projection._m03_m13_m23_m33);
  r0.xyw = r7.xyz / r0.xxx;
  r1.yzw = -camera_position.xyz + r0.xyw;
  r2.w = dot(r1.yzw, r1.yzw);
  r3.w = rsqrt(r2.w);
  r1.yzw = r3.www * r1.yzw;
  r0.xyw = -v2.xyz + r0.xyw;
  r3.w = -v3.z * r0.y;
  r3.w = r0.x * v3.w + r3.w;
  r3.w = -r0.w * -v3.y + r3.w;
  r4.x = dot(r0.xy, v3.zw);
  r4.x = r0.w * -v3.x + r4.x;
  r4.yz = -v3.xy * r0.yy;
  r4.y = r0.x * -v3.y + -r4.y;
  r4.y = r0.w * v3.w + r4.y;
  r4.z = r0.x * v3.x + -r4.z;
  r4.z = -r0.w * -v3.z + r4.z;
  r4.w = v3.x * r4.z;
  r4.w = v3.w * r3.w + r4.w;
  r5.yz = v3.xw * r4.yy;
  r4.y = v3.y * r4.y + r4.w;
  r4.y = -v3.z * r4.x + r4.y;
  r4.w = v3.w * r4.x + -r5.y;
  r4.w = v3.y * r4.z + r4.w;
  r7.y = v3.z * r3.w + r4.w;
  r4.x = v3.x * r4.x + r5.z;
  r3.w = -v3.y * r3.w + r4.x;
  r7.x = v3.z * r4.z + r3.w;
  r3.w = saturate(r4.y / v5.x);
  r3.w = v5.y * r3.w;
  r4.xy = r7.xy / r3.ww;
  r4.xy = r4.xy * float2(0.5,0.5) + float2(0.5,0.5);
  r4.xy = float2(1,1) + -r4.xy;
  r4.xyzw = t_gobo.Sample(s_gobo_s, r4.xy).xyzw;
  r3.w = cmp(0.5 < v7.z);
  r4.w = dot(r0.xyw, r0.xyw);
  r4.w = sqrt(r4.w);
  r0.xyw = r0.xyw / r4.www;
  r5.y = dot(r0.xyw, v4.xyz);
  r4.w = r5.y * r4.w;
  r5.z = v5.z + -v5.w;
  r5.y = -v5.w + r5.y;
  r5.z = 1 / r5.z;
  r5.y = saturate(r5.y * r5.z);
  r5.w = r5.y * -2 + 3;
  r5.y = r5.y * r5.y;
  r5.y = r5.w * r5.y;
  r5.y = min(1, r5.y);
  r5.y = log2(r5.y);
  r5.y = v6.w * r5.y;
  r5.y = exp2(r5.y);
  r4.w = r4.w / v5.x;
  r4.w = saturate(1 + -r4.w);
  r4.w = r5.y * r4.w;
  r5.yw = (int2)r0.zz & int2(2,128);
  r6.y = r5.x;
  r0.z = dot(r6.xyz, r0.xyw);
  r7.xyz = r6.xyz * r0.zzz + -r0.xyw;
  r0.z = dot(r7.xyz, r7.xyz);
  r0.z = rsqrt(r0.z);
  r7.xyz = r7.xyz * r0.zzz;
  r6.xyz = r5.yyy ? r7.xyz : r6.xyz;
  r0.z = dot(r6.xyz, -r0.xyw);
  r5.xy = max(float2(0,0.100000001), r0.zz);
  r6.w = cmp(0 < r0.z);
  if (r6.w != 0) {
    r6.w = dot(r1.yzw, r6.xyz);
    r6.w = r6.w + r6.w;
    r7.xyz = r6.xyz * -r6.www + r1.yzw;
    r1.x = saturate(r1.x);
    r1.x = log2(r1.x);
    r1.x = g_gamma_output * r1.x;
    r1.x = exp2(r1.x);
    r6.w = r1.x * r1.x;
    r7.x = dot(-r0.xyw, r7.xyz);
    r7.x = max(-1, r7.x);
    r7.x = min(1, r7.x);
    r7.y = 1 + -abs(r7.x);
    r7.y = sqrt(r7.y);
    r7.z = abs(r7.x) * -0.0187292993 + 0.0742610022;
    r7.z = r7.z * abs(r7.x) + -0.212114394;
    r7.z = r7.z * abs(r7.x) + 1.57072878;
    r7.w = r7.z * r7.y;
    r7.w = r7.w * -2 + 3.14159274;
    r7.x = cmp(r7.x < -r7.x);
    r7.x = r7.x ? r7.w : 0;
    r7.x = r7.z * r7.y + r7.x;
    r7.y = cmp(0 < g_hdr_on);
    r6.w = r6.w * r6.w;
    r7.yz = r7.yy ? float2(0.00999999978,0.989899993) : float2(1,-0.000100016594);
    r6.w = r6.w * r7.z + r7.y;
    r6.w = r6.w * 0.5 + 0.5;
    r6.w = r6.w * 2 + -1;
    r7.y = -r6.w * r6.w + 1;
    r7.y = max(0.00100000005, r7.y);
    r7.y = log2(r7.y);
    r7.z = 4.95061684 * r7.y;
    r7.y = r7.y * 0.346573591 + 4.54688501;
    r7.w = cmp(0 < r6.w);
    r6.w = cmp(r6.w < 0);
    r6.w = (int)-r7.w + (int)r6.w;
    r6.w = (int)r6.w;
    r7.z = r7.y * r7.y + -r7.z;
    r7.z = sqrt(r7.z);
    r7.y = r7.z + -r7.y;
    r7.y = max(0, r7.y);
    r7.y = sqrt(r7.y);
    r6.w = r7.y * r6.w;
    r6.w = 1.41421354 * r6.w;
    r6.w = 0.00872664619 / r6.w;
    r6.w = max(9.99999975e-005, r6.w);
    r7.xy = float2(-0.00872664619,0.00872664619) + r7.xx;
    r6.w = 1 / r6.w;
    r7.xy = r7.xy * r6.ww;
    r7.zw = float2(0.707106769,0.707106769) * r7.xy;
    r7.zw = r7.zw * r7.zw;
    r8.xyzw = r7.zzww * float4(0.140012279,0.140012279,0.140012279,0.140012279) + float4(1.27323949,1,1.27323949,1);
    r8.xy = r8.xz / r8.yw;
    r7.zw = r8.xy * -r7.zw;
    r8.xy = cmp(float2(0,0) < r7.xy);
    r6.w = cmp(r7.x < 0);
    r6.w = (int)-r8.x + (int)r6.w;
    r6.w = (int)r6.w;
    r7.xy = float2(1.44269502,1.44269502) * r7.zw;
    r7.xy = exp2(r7.xy);
    r7.xy = float2(1,1) + -r7.xy;
    r7.xy = sqrt(r7.xy);
    r6.w = r6.w * r7.x + 1;
    r6.w = 0.5 * r6.w;
    r7.x = (int)-r8.y;
    r7.x = r7.x * r7.y + 1;
    r6.w = r7.x * 0.5 + -r6.w;
    r1.x = -r1.x * r1.x + 1;
    r7.x = min(1, r5.x);
    r7.yz = float2(1.57079637,1.53938043) * r1.xx;
    r1.x = sin(r7.y);
    r7.x = -1 + r7.x;
    r1.x = r1.x * r7.x + 1;
    r7.x = dot(-r0.xyw, r1.yzw);
    r7.x = max(0, r7.x);
    r7.x = log2(r7.x);
    r7.x = 10 * r7.x;
    r7.x = exp2(r7.x);
    r7.y = cos(r7.z);
    r7.y = max(0, r7.y);
    r7.y = rsqrt(r7.y);
    r7.y = 1 / r7.y;
    r8.xyz = saturate(float3(60,60,60) * r3.xyz);
    r7.x = r7.x * r7.y;
    r7.yzw = r8.xyz + -r3.xyz;
    r7.xyz = r7.xxx * r7.yzw + r3.xyz;
    r1.x = abs(r6.w) * r1.x;
    r7.xyz = r1.xxx * r7.xyz;
  } else {
    r7.xyz = float3(0,0,0);
  }
  r3.xyz = max(r7.xyz, r3.xyz);
  r3.xyz = float3(1,1,1) + -r3.xyz;
  r8.xyz = r5.xxx * r2.xyz;
  r8.xyz = v6.xyz * r8.xyz;
  r3.xyz = r8.xyz * r3.xyz;
  r3.xyz = float3(0.318309873,0.318309873,0.318309873) * r3.xyz;
  r1.x = cmp(0 < g_hdr_on);
  r1.x = r1.x ? 0.00999999978 : 1;
  r3.xyz = r3.xyz * r1.xxx;
  r5.x = dot(r0.xyw, -r1.yzw);
  r5.y = 0.00100000005 / r5.y;
  r0.z = cmp(r0.z < 0);
  r0.z = r0.z ? 1.000000 : 0;
  r0.z = r5.y * r0.z;
  r8.xyz = float3(0.800000012,0.899999976,0.800000012) + -r2.xyz;
  r8.xyz = r8.xyz * float3(0.100000001,0.100000001,0.100000001) + r2.xyz;
  r8.xyz = float3(150,150,150) * r8.xyz;
  r0.x = dot(r0.xyw, r6.xyz);
  r0.x = max(0, r0.x);
  r0.yzw = -r8.xyz * r0.zzz;
  r0.yzw = float3(1.44269502,1.44269502,1.44269502) * r0.yzw;
  r0.yzw = exp2(r0.yzw);
  r6.xyz = r0.xxx * r0.yzw;
  r6.xyz = float3(0.318309873,0.318309873,0.318309873) * r6.xyz;
  r8.xyz = float3(1,1,1) + -r2.xyz;
  r0.x = r5.x * -0.958400011 + 1;
  r0.x = r0.x * r0.x;
  r0.x = 12.566371 * r0.x;
  r0.x = 0.0814694166 / r0.x;
  r0.yzw = float3(1,1,1) + -r0.yzw;
  r0.xyz = r0.xxx * r0.yzw;
  r9.xyz = v6.xyz * r1.xxx;
  r2.xyz = r9.xyz * r2.xyz;
  r0.xyz = r6.xyz * r8.xyz + r0.xyz;
  r0.xyz = r2.xyz * r0.xyz;
  r0.xyz = r5.www ? r0.xyz : float3(0,0,0);
  r2.xyz = r7.xyz * v6.xyz + r3.xyz;
  r0.xyz = r2.xyz + r0.xyz;
  r0.xyz = r4.www * r0.xyz;
  r0.xyz = r0.xyz * r4.xyz;
  r0.xyz *= RtLocalLightVisibility(int2(v0.xy), v2.xyz);
  if (r3.w != 0) {
    r0.w = sqrt(r2.w);
    r2.z = v5.w * v5.w;
    r3.xyz = v4.xyz * v4.xxx;
    r4.xyz = v4.xyz * v4.yyy;
    r5.xyw = v4.xyz * v4.zzz;
    r2.xy = float2(0,0);
    r6.x = r3.x;
    r6.y = r4.x;
    r6.z = r5.x;
    r6.xyz = r6.xyz + -r2.zyy;
    r7.x = r3.y;
    r7.y = r4.y;
    r7.z = r5.y;
    r3.xyw = r7.xyz + -r2.xzy;
    r5.x = r3.z;
    r5.y = r4.z;
    r2.xyz = r5.xyw + -r2.xyz;
    r4.xyz = camera_position.xyz + -v2.xyz;
    r7.x = dot(r1.yzw, r6.xyz);
    r7.y = dot(r1.yzw, r3.xyw);
    r7.z = dot(r1.yzw, r2.xyz);
    r1.x = dot(r7.xyz, r1.yzw);
    r2.w = dot(r7.xyz, r4.xyz);
    r6.x = dot(r4.xyz, r6.xyz);
    r6.y = dot(r4.xyz, r3.xyw);
    r6.z = dot(r4.xyz, r2.xyz);
    r2.x = dot(r6.xyz, r4.xyz);
    r2.x = r2.x * r1.x;
    r2.x = r2.w * r2.w + -r2.x;
    r2.x = sqrt(r2.x);
    r2.y = -r2.w + r2.x;
    r2.y = r2.y / r1.x;
    r2.x = -r2.w + -r2.x;
    r1.x = r2.x / r1.x;
    r2.x = dot(r1.yzw, v4.xyz);
    r2.z = cmp(0 < r2.x);
    r2.w = cmp(r2.x < 0);
    r2.z = (int)-r2.z + (int)r2.w;
    r2.z = (int)r2.z;
    r3.xyz = -camera_position.xyz + v2.xyz;
    r2.w = dot(r3.xyz, r1.yzw);
    r2.w = r2.w * r2.z;
    r2.w = max(0, r2.w);
    r2.z = r2.z * r1.x;
    r2.z = cmp(r2.z < r2.w);
    r1.x = r2.z ? camera_near_far.y : r1.x;
    r2.y = min(r2.y, r0.w);
    r0.w = min(r1.x, r0.w);
    r1.x = min(r2.y, r0.w);
    r0.w = max(r2.y, r0.w);
    r2.y = max(r1.x, r0.w);
    r5.xyw = r2.yyy * r1.yzw;
    r2.yzw = r1.yzw * r2.yyy + camera_position.xyz;
    r3.w = min(r1.x, r0.w);
    r6.xyz = r3.www * r1.yzw;
    r7.xyz = r1.yzw * r3.www + camera_position.xyz;
    r0.w = r1.x + -r0.w;
    r1.x = dot(v4.xyz, v4.xyz);
    r1.x = rsqrt(r1.x);
    r8.xyz = v4.xyz * r1.xxx;
    r1.x = dot(-r8.xyz, r1.yzw);
    r0.w = -0.000721347576 * abs(r0.w);
    r0.w = exp2(r0.w);
    r1.x = r1.x * r1.x + 1;
    r1.x = 0.0596831031 * r1.x;
    r0.w = 1 + -r0.w;
    r0.w = r1.x * r0.w;
    r8.xyz = v6.xyz * r0.www;
    r9.xy = -v2.zx + r7.zx;
    r0.w = min(abs(r9.x), abs(r9.y));
    r1.x = max(abs(r9.x), abs(r9.y));
    r1.x = 1 / r1.x;
    r0.w = r1.x * r0.w;
    r1.x = r0.w * r0.w;
    r3.w = r1.x * 0.0208350997 + -0.0851330012;
    r3.w = r1.x * r3.w + 0.180141002;
    r3.w = r1.x * r3.w + -0.330299497;
    r1.x = r1.x * r3.w + 0.999866009;
    r3.w = r1.x * r0.w;
    r4.w = cmp(abs(r9.y) < abs(r9.x));
    r3.w = r3.w * -2 + 1.57079637;
    r3.w = r4.w ? r3.w : 0;
    r0.w = r0.w * r1.x + r3.w;
    r1.x = cmp(r9.y < -r9.y);
    r1.x = r1.x ? -3.14159274 : 0;
    r0.w = r1.x + r0.w;
    r1.x = min(r9.x, r9.y);
    r3.w = max(r9.x, r9.y);
    r1.x = cmp(r1.x < -r1.x);
    r3.w = cmp(r3.w >= -r3.w);
    r1.x = r1.x ? r3.w : 0;
    r0.w = r1.x ? -r0.w : r0.w;
    r9.xyz = -v2.xyz + r7.xyz;
    r1.x = dot(v4.xyz, r9.xyz);
    r9.y = r1.x / v5.x;
    r1.x = 0.100000001 * g_noise_uv_shift.x;
    r0.w = r0.w * 0.159154937 + r1.x;
    r10.x = inv_view._m00;
    r10.y = inv_view._m01;
    r10.z = inv_view._m02;
    r1.x = dot(r10.xyz, r4.xyz);
    r9.x = -r1.x * 0.00499999989 + r0.w;
    r4.xyz = float3(1,3.20000005,0.5) * r9.xyy;
    r10.xyzw = t_lightshaft_noise.Sample(s_lightshaft_noise_s, r4.xy).xyzw;
    r4.xyw = float3(1,1,1) + -r10.xyz;
    r4.xyw = r4.xyw * float3(0.699999988,0.699999988,0.699999988) + r10.xyz;
    r0.w = r1.x * 0.00499999989 + r4.z;
    r9.z = -time_in_sec * 0.00999999978 + r0.w;
    r9.xy = float2(1,0.300000012) * r9.xz;
    r9.xyzw = t_lightshaft_noise.Sample(s_lightshaft_noise_s, r9.xy).xyzw;
    r10.xyz = float3(1,1,1) + -r9.xyz;
    r9.xyz = r10.xyz * float3(0.200000003,0.200000003,0.200000003) + r9.xyz;
    r4.xyz = r9.xyz * r4.xyw;
    r4.xyz = r4.xyz + r4.xyz;
    r1.xyz = -r2.xxx * v4.xyz + r1.yzw;
    r0.w = dot(r1.xyz, r1.xyz);
    r0.w = rsqrt(r0.w);
    r1.xyz = r1.xyz * r0.www;
    r0.w = dot(r1.xyz, r6.xyz);
    r1.w = dot(r1.xyz, r3.xyz);
    r1.x = dot(r1.xyz, r5.xyw);
    r1.y = r1.w + -r0.w;
    r0.w = r1.x + -r0.w;
    r0.w = saturate(r1.y / r0.w);
    r1.x = -0.949999988 + abs(r2.x);
    r1.x = saturate(19.9999962 * r1.x);
    r1.y = r1.x * -2 + 3;
    r1.x = r1.x * r1.x;
    r1.x = r1.y * r1.x;
    r1.y = 0.5 + -r0.w;
    r0.w = r1.x * r1.y + r0.w;
    r1.xyz = -r7.xyz + r2.yzw;
    r1.xyz = r0.www * r1.xyz + r7.xyz;
    r1.xyz = -v2.xyz + r1.xyz;
    r0.w = dot(r1.xyz, r1.xyz);
    r0.w = sqrt(r0.w);
    r1.xyz = r1.xyz / r0.www;
    r1.x = dot(r1.xyz, v4.xyz);
    r0.w = r1.x * r0.w;
    r1.x = -v5.w + r1.x;
    r1.x = saturate(r1.x * r5.z);
    r1.y = r1.x * -2 + 3;
    r1.x = r1.x * r1.x;
    r1.x = r1.y * r1.x;
    r1.x = min(1, r1.x);
    r1.x = log2(r1.x);
    r1.x = v6.w * r1.x;
    r1.x = exp2(r1.x);
    r0.w = r0.w / v5.x;
    r0.w = saturate(1 + -r0.w);
    r0.w = r1.x * r0.w;
    r1.xyz = r8.xyz * r0.www;
    r0.xyz = r1.xyz * r4.xyz + r0.xyz;
  }
  o0.xyz = r0.xyz;
  o0.w = 1;
  return;
}
