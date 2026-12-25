// gobospotlight skin (D852EC35), VS F0C3E3A1: a light an instance, POSITION1 its place, POSITION2 its range and cone,
// POSITION4 its colour; TEXCOORD1 its place: the game's (3Dmigoto), its light on the surface x the light's traced
// visibility, its light shaft (TEXCOORD6.z) as the game's (Torch and Fire Shadows: twattila/rt_scene.hpp InstallPointLights
// with SPOT_LIGHTS, twattila/rt_local_lights.hlsli). Drawn for the builds of its other shader models too (85798227,
// 4252B3FF: the same code). Runs only with the rays' mask bound (addon.cpp RaysShader); otherwise the game's own bytes do.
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
  float4 r0,r1,r2,r3,r4,r5,r6,r7,r8,r9,r10,r11;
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
  r3.xyw = -camera_position.xyz + r0.xyz;
  r0.w = dot(r3.xyw, r3.xyw);
  r1.y = rsqrt(r0.w);
  r3.xyw = r3.xyw * r1.yyy;
  r0.xyz = -v2.xyz + r0.xyz;
  r1.y = -v3.z * r0.y;
  r1.y = r0.x * v3.w + r1.y;
  r1.y = -r0.z * -v3.y + r1.y;
  r1.w = dot(r0.xy, v3.zw);
  r1.w = r0.z * -v3.x + r1.w;
  r4.xy = -v3.xy * r0.yy;
  r2.w = r0.x * -v3.y + -r4.x;
  r2.w = r0.z * v3.w + r2.w;
  r4.x = r0.x * v3.x + -r4.y;
  r4.x = -r0.z * -v3.z + r4.x;
  r4.y = v3.x * r4.x;
  r4.y = v3.w * r1.y + r4.y;
  r4.zw = v3.xw * r2.ww;
  r2.w = v3.y * r2.w + r4.y;
  r2.w = -v3.z * r1.w + r2.w;
  r4.y = v3.w * r1.w + -r4.z;
  r4.y = v3.y * r4.x + r4.y;
  r6.y = v3.z * r1.y + r4.y;
  r1.w = v3.x * r1.w + r4.w;
  r1.y = -v3.y * r1.y + r1.w;
  r6.x = v3.z * r4.x + r1.y;
  r1.y = saturate(r2.w / v5.x);
  r1.y = v5.y * r1.y;
  r1.yw = r6.xy / r1.yy;
  r1.yw = r1.yw * float2(0.5,0.5) + float2(0.5,0.5);
  r1.yw = float2(1,1) + -r1.yw;
  r4.xyzw = t_gobo.Sample(s_gobo_s, r1.yw).xyzw;
  r1.y = cmp(0.5 < v7.z);
  r1.w = dot(r0.xyz, r0.xyz);
  r1.w = sqrt(r1.w);
  r0.xyz = r0.xyz / r1.www;
  r2.w = dot(r0.xyz, v4.xyz);
  r1.w = r2.w * r1.w;
  r4.w = v5.z + -v5.w;
  r2.w = -v5.w + r2.w;
  r4.w = 1 / r4.w;
  r2.w = saturate(r4.w * r2.w);
  r5.w = r2.w * -2 + 3;
  r2.w = r2.w * r2.w;
  r2.w = r5.w * r2.w;
  r2.w = min(1, r2.w);
  r2.w = log2(r2.w);
  r2.w = v6.w * r2.w;
  r2.w = exp2(r2.w);
  r1.w = r1.w / v5.x;
  r1.w = saturate(1 + -r1.w);
  r1.w = r2.w * r1.w;
  r1.x = dot(r5.xyz, -r0.xyz);
  r2.w = max(0, r1.x);
  r1.x = cmp(0 < r1.x);
  if (r1.x != 0) {
    r1.x = 1023 * r1.z;
    r1.x = round(r1.x);
    r1.x = (uint)r1.x;
    r1.x = (uint)r1.x >> 2;
    r1.x = (uint)r1.x;
    r1.x = 0.00392156886 * r1.x;
    r1.z = dot(r3.xyw, r5.xyz);
    r1.z = r1.z + r1.z;
    r5.xyz = r5.xyz * -r1.zzz + r3.xyw;
    r1.x = min(1, r1.x);
    r1.x = log2(r1.x);
    r1.x = g_gamma_output * r1.x;
    r1.x = exp2(r1.x);
    r1.z = r1.x * r1.x;
    r5.x = dot(-r0.xyz, r5.xyz);
    r5.x = max(-1, r5.x);
    r5.x = min(1, r5.x);
    r5.y = 1 + -abs(r5.x);
    r5.y = sqrt(r5.y);
    r5.z = abs(r5.x) * -0.0187292993 + 0.0742610022;
    r5.z = r5.z * abs(r5.x) + -0.212114394;
    r5.z = r5.z * abs(r5.x) + 1.57072878;
    r5.w = r5.z * r5.y;
    r5.w = r5.w * -2 + 3.14159274;
    r5.x = cmp(r5.x < -r5.x);
    r5.x = r5.x ? r5.w : 0;
    r5.x = r5.z * r5.y + r5.x;
    r5.y = cmp(0 < g_hdr_on);
    r1.z = r1.z * r1.z;
    r5.yz = r5.yy ? float2(0.00999999978,0.989899993) : float2(1,-0.000100016594);
    r1.z = r1.z * r5.z + r5.y;
    r1.z = r1.z * 0.5 + 0.5;
    r1.z = r1.z * 2 + -1;
    r5.y = -r1.z * r1.z + 1;
    r5.y = max(0.00100000005, r5.y);
    r5.y = log2(r5.y);
    r5.z = 4.95061684 * r5.y;
    r5.y = r5.y * 0.346573591 + 4.54688501;
    r5.w = cmp(0 < r1.z);
    r1.z = cmp(r1.z < 0);
    r1.z = (int)-r5.w + (int)r1.z;
    r1.z = (int)r1.z;
    r5.z = r5.y * r5.y + -r5.z;
    r5.z = sqrt(r5.z);
    r5.y = r5.z + -r5.y;
    r5.y = max(0, r5.y);
    r5.y = sqrt(r5.y);
    r1.z = r5.y * r1.z;
    r1.z = 1.41421354 * r1.z;
    r1.z = 0.00872664619 / r1.z;
    r1.z = max(9.99999975e-005, r1.z);
    r5.xy = float2(-0.00872664619,0.00872664619) + r5.xx;
    r1.z = 1 / r1.z;
    r5.xy = r5.xy * r1.zz;
    r5.zw = float2(0.707106769,0.707106769) * r5.xy;
    r5.zw = r5.zw * r5.zw;
    r6.xyzw = r5.zzww * float4(0.140012279,0.140012279,0.140012279,0.140012279) + float4(1.27323949,1,1.27323949,1);
    r6.xy = r6.xz / r6.yw;
    r5.zw = r6.xy * -r5.zw;
    r6.xy = cmp(float2(0,0) < r5.xy);
    r1.z = cmp(r5.x < 0);
    r1.z = (int)-r6.x + (int)r1.z;
    r1.z = (int)r1.z;
    r5.xy = float2(1.44269502,1.44269502) * r5.zw;
    r5.xy = exp2(r5.xy);
    r5.xy = float2(1,1) + -r5.xy;
    r5.xy = sqrt(r5.xy);
    r1.z = r1.z * r5.x + 1;
    r1.z = 0.5 * r1.z;
    r5.x = (int)-r6.y;
    r5.x = r5.x * r5.y + 1;
    r1.z = r5.x * 0.5 + -r1.z;
    r1.x = -r1.x * r1.x + 1;
    r5.x = min(1, r2.w);
    r5.yz = float2(1.57079637,1.53938043) * r1.xx;
    r1.x = sin(r5.y);
    r5.x = -1 + r5.x;
    r1.x = r1.x * r5.x + 1;
    r0.x = dot(-r0.xyz, r3.xyw);
    r0.x = max(0, r0.x);
    r0.x = log2(r0.x);
    r0.x = 10 * r0.x;
    r0.x = exp2(r0.x);
    r0.y = cos(r5.z);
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
  r5.xyz = max(r0.xyz, r3.zzz);
  r5.xyz = float3(1,1,1) + -r5.xyz;
  r2.xyz = r2.xyz * r2.www;
  r2.xyz = v6.xyz * r2.xyz;
  r2.xyz = r2.xyz * r5.xyz;
  r2.xyz = float3(0.318309873,0.318309873,0.318309873) * r2.xyz;
  r1.x = cmp(0 < g_hdr_on);
  r1.x = r1.x ? 0.00999999978 : 1;
  r2.xyz = r2.xyz * r1.xxx;
  r0.xyz = r0.xyz * v6.xyz + r2.xyz;
  r0.xyz = r1.www * r0.xyz;
  r0.xyz = r0.xyz * r4.xyz;
  r0.xyz *= RtLocalLightVisibility(int2(v0.xy), v2.xyz);
  if (r1.y != 0) {
    r0.w = sqrt(r0.w);
    r1.z = v5.w * v5.w;
    r2.xyz = v4.xyz * v4.xxx;
    r4.xyz = v4.xyz * v4.yyy;
    r5.xyz = v4.xyz * v4.zzz;
    r1.xy = float2(0,0);
    r6.x = r2.x;
    r6.y = r4.x;
    r6.z = r5.x;
    r6.xyz = r6.xyz + -r1.zyy;
    r7.x = r2.y;
    r7.y = r4.y;
    r7.z = r5.y;
    r2.xyw = r7.xyz + -r1.xzy;
    r5.x = r2.z;
    r5.y = r4.z;
    r1.xyz = r5.xyz + -r1.xyz;
    r4.xyz = camera_position.xyz + -v2.xyz;
    r5.x = dot(r3.xyw, r6.xyz);
    r5.y = dot(r3.xyw, r2.xyw);
    r5.z = dot(r3.xyw, r1.xyz);
    r1.w = dot(r5.xyz, r3.xyw);
    r2.z = dot(r5.xyz, r4.xyz);
    r5.x = dot(r4.xyz, r6.xyz);
    r5.y = dot(r4.xyz, r2.xyw);
    r5.z = dot(r4.xyz, r1.xyz);
    r1.x = dot(r5.xyz, r4.xyz);
    r1.x = r1.x * r1.w;
    r1.x = r2.z * r2.z + -r1.x;
    r1.x = sqrt(r1.x);
    r1.y = -r2.z + r1.x;
    r1.x = -r2.z + -r1.x;
    r1.xy = r1.xy / r1.ww;
    r1.z = dot(r3.xyw, v4.xyz);
    r1.w = cmp(0 < r1.z);
    r2.x = cmp(r1.z < 0);
    r1.w = (int)-r1.w + (int)r2.x;
    r1.w = (int)r1.w;
    r2.xyz = -camera_position.xyz + v2.xyz;
    r2.w = dot(r2.xyz, r3.xyw);
    r2.w = r2.w * r1.w;
    r2.w = max(0, r2.w);
    r1.w = r1.x * r1.w;
    r1.w = cmp(r1.w < r2.w);
    r1.x = r1.w ? camera_near_far.y : r1.x;
    r1.y = min(r1.y, r0.w);
    r0.w = min(r1.x, r0.w);
    r1.x = min(r1.y, r0.w);
    r0.w = max(r1.y, r0.w);
    r1.y = max(r1.x, r0.w);
    r5.xyz = r3.xyw * r1.yyy;
    r6.xyz = r3.xyw * r1.yyy + camera_position.xyz;
    r1.y = min(r1.x, r0.w);
    r7.xyz = r3.xyw * r1.yyy;
    r8.xyz = r3.xyw * r1.yyy + camera_position.xyz;
    r0.w = r1.x + -r0.w;
    r1.x = dot(v4.xyz, v4.xyz);
    r1.x = rsqrt(r1.x);
    r1.xyw = v4.xyz * r1.xxx;
    r1.x = dot(-r1.xyw, r3.xyw);
    r0.w = -0.000721347576 * abs(r0.w);
    r0.w = exp2(r0.w);
    r1.x = r1.x * r1.x + 1;
    r1.x = 0.0596831031 * r1.x;
    r0.w = 1 + -r0.w;
    r0.w = r1.x * r0.w;
    r1.xyw = v6.xyz * r0.www;
    r9.xy = -v2.zx + r8.zx;
    r0.w = min(abs(r9.x), abs(r9.y));
    r2.w = max(abs(r9.x), abs(r9.y));
    r2.w = 1 / r2.w;
    r0.w = r2.w * r0.w;
    r2.w = r0.w * r0.w;
    r3.z = r2.w * 0.0208350997 + -0.0851330012;
    r3.z = r2.w * r3.z + 0.180141002;
    r3.z = r2.w * r3.z + -0.330299497;
    r2.w = r2.w * r3.z + 0.999866009;
    r3.z = r2.w * r0.w;
    r5.w = cmp(abs(r9.y) < abs(r9.x));
    r3.z = r3.z * -2 + 1.57079637;
    r3.z = r5.w ? r3.z : 0;
    r0.w = r0.w * r2.w + r3.z;
    r2.w = cmp(r9.y < -r9.y);
    r2.w = r2.w ? -3.14159274 : 0;
    r0.w = r2.w + r0.w;
    r2.w = min(r9.x, r9.y);
    r3.z = max(r9.x, r9.y);
    r2.w = cmp(r2.w < -r2.w);
    r3.z = cmp(r3.z >= -r3.z);
    r2.w = r2.w ? r3.z : 0;
    r0.w = r2.w ? -r0.w : r0.w;
    r9.xyz = -v2.xyz + r8.xyz;
    r2.w = dot(v4.xyz, r9.xyz);
    r9.y = r2.w / v5.x;
    r2.w = 0.100000001 * g_noise_uv_shift.x;
    r0.w = r0.w * 0.159154937 + r2.w;
    r10.x = inv_view._m00;
    r10.y = inv_view._m01;
    r10.z = inv_view._m02;
    r2.w = dot(r10.xyz, r4.xyz);
    r9.x = -r2.w * 0.00499999989 + r0.w;
    r4.xyz = float3(1,3.20000005,0.5) * r9.xyy;
    r10.xyzw = t_lightshaft_noise.Sample(s_lightshaft_noise_s, r4.xy).xyzw;
    r11.xyz = float3(1,1,1) + -r10.xyz;
    r10.xyz = r11.xyz * float3(0.699999988,0.699999988,0.699999988) + r10.xyz;
    r0.w = r2.w * 0.00499999989 + r4.z;
    r9.z = -time_in_sec * 0.00999999978 + r0.w;
    r4.xy = float2(1,0.300000012) * r9.xz;
    r9.xyzw = t_lightshaft_noise.Sample(s_lightshaft_noise_s, r4.xy).xyzw;
    r4.xyz = float3(1,1,1) + -r9.xyz;
    r4.xyz = r4.xyz * float3(0.200000003,0.200000003,0.200000003) + r9.xyz;
    r4.xyz = r10.xyz * r4.xyz;
    r4.xyz = r4.xyz + r4.xyz;
    r3.xyz = -r1.zzz * v4.xyz + r3.xyw;
    r0.w = dot(r3.xyz, r3.xyz);
    r0.w = rsqrt(r0.w);
    r3.xyz = r3.xyz * r0.www;
    r0.w = dot(r3.xyz, r7.xyz);
    r2.x = dot(r3.xyz, r2.xyz);
    r2.y = dot(r3.xyz, r5.xyz);
    r2.x = r2.x + -r0.w;
    r0.w = r2.y + -r0.w;
    r0.w = saturate(r2.x / r0.w);
    r1.z = -0.949999988 + abs(r1.z);
    r1.z = saturate(19.9999962 * r1.z);
    r2.x = r1.z * -2 + 3;
    r1.z = r1.z * r1.z;
    r1.z = r2.x * r1.z;
    r2.x = 0.5 + -r0.w;
    r0.w = r1.z * r2.x + r0.w;
    r2.xyz = -r8.xyz + r6.xyz;
    r2.xyz = r0.www * r2.xyz + r8.xyz;
    r2.xyz = -v2.xyz + r2.xyz;
    r0.w = dot(r2.xyz, r2.xyz);
    r0.w = sqrt(r0.w);
    r2.xyz = r2.xyz / r0.www;
    r1.z = dot(r2.xyz, v4.xyz);
    r0.w = r1.z * r0.w;
    r1.z = -v5.w + r1.z;
    r1.z = saturate(r1.z * r4.w);
    r2.x = r1.z * -2 + 3;
    r1.z = r1.z * r1.z;
    r1.z = r2.x * r1.z;
    r1.z = min(1, r1.z);
    r1.z = log2(r1.z);
    r1.z = v6.w * r1.z;
    r1.z = exp2(r1.z);
    r0.w = r0.w / v5.x;
    r0.w = saturate(1 + -r0.w);
    r0.w = r1.z * r0.w;
    r1.xyz = r1.xyw * r0.www;
    r0.xyz = r1.xyz * r4.xyz + r0.xyz;
  }
  o0.xyz = r0.xyz;
  o0.w = 1;
  return;
}
