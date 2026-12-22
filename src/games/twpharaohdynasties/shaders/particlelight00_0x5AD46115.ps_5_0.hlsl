// particle_vfx_main ps_main_deferred_dynamic_light (the particles' lights: burning buildings and fires), the game's
// 5AD46115 (3Dmigoto decompile) in fire02's form: x the light's traced visibility (Fire Shadows from Particle Lights:
// twattila/rt_scene.hpp InstallPointLights with LightInstances::stream_shader, behind its own row; nothing bound: 1) at
// its position (TEXCOORD4.xyz, the particle's), its NDC over the draw's share below 100% (view_share's division of the
// game's bytes). The game's result with nothing bound, at 100% and (against view_share's patch) at 50%: WARP
// tools\tw\pharaoh\fires.
#include "../shared.h"
#include "../../twattila/rt_local_lights.hlsli"
#include "../../twattila/render_scale.hlsli"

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
  float3 g_frustum_points[8] : packoffset(c39);
  float g_orthographic : packoffset(c46.w);
  float g_overlay_lerp : packoffset(c47);
  float g_overlay_text_lerp : packoffset(c47.y);
  float g_overlay_parchment_lerp : packoffset(c47.z);
  float g_overlay_palette_alpha : packoffset(c47.w);
  float4 g_overlay_outline_colour : packoffset(c48);
  float g_overlay_outline_border_width : packoffset(c49);
  float g_ui_overlay_brightness : packoffset(c49.y);
  float g_debug_tonemapping : packoffset(c49.z);
  float4 g_blood_remap : packoffset(c50);
  int g_editor_mode : packoffset(c51);
  float4 g_spec_gloss_tweaker : packoffset(c52);
}

cbuffer lighting_VS_PS : register(b1)
{
  bool g_apply_environment_specular : packoffset(c0);
  bool g_contact_shadows : packoffset(c0.y);
  float3 sun_direction : packoffset(c1);
  float3 sun_disk_direction : packoffset(c2);
  float3 sun_colour : packoffset(c3);
  float3 sun_colour_unscaled : packoffset(c4);
  float2 sun_angular_radius : packoffset(c5);
  float sky_colour_scale : packoffset(c5.z);
  float3 ambient_cube_lr[2] : packoffset(c6);
  float3 ambient_cube_tb[2] : packoffset(c8);
  float3 ambient_cube_fb[2] : packoffset(c10);
  float3 g_deep_water_colour : packoffset(c12);
  float3 g_shallow_water_colour : packoffset(c13);
  float3 g_sea_bed_light_scatter : packoffset(c14);
  int g_ssr_enabled : packoffset(c14.w);
  float2 g_cloud_shadow_position : packoffset(c15);
  float g_cloud_shadow_scale : packoffset(c15.z);
  float2 g_cloud_shadow_lerp : packoffset(c16);
  float3 g_cloud_shadow_tiling_params : packoffset(c17);
  float2 g_noise_uv_shift : packoffset(c18);
  float2 g_skin_curvature_scale_bias : packoffset(c18.z);
  float2 g_skin_translucency_scale_bias : packoffset(c19);
  float3 g_skin_blood_colour : packoffset(c20);
  float4 g_world_bounds : packoffset(c21);
  float4 g_water_plane_bounds : packoffset(c22);
  float4 g_playable_area_bounds : packoffset(c23);
  float g_vegetation_wrap_lighting_bias : packoffset(c24);
  float g_spherical_harmonic_terms : packoffset(c24.y);
  float g_spherical_harmonic_fadeout : packoffset(c24.z);
  float g_debug_puddle_map : packoffset(c24.w);
  float g_debug_white_diffuse : packoffset(c25);
  float g_debug_light_diffuse_coef : packoffset(c25.y);
  float g_debug_light_ambient_coef : packoffset(c25.z);
  float g_debug_light_specular_coef : packoffset(c25.w);
  float g_debug_light_shadow_coef : packoffset(c26);
  float g_light_vegetation_backscattering_coef : packoffset(c26.y);
  float g_debug_light_bs_coef2 : packoffset(c26.z);
  float g_borders_colour_scale : packoffset(c26.w);
  float g_water_caustics_scale : packoffset(c27);
  float g_water_specular_scale : packoffset(c27.y);
  float g_campaign_water_attrition_strength : packoffset(c27.z);
  float g_water_light_scattering : packoffset(c27.w);
  float g_water_light_scattering_battle_rivers : packoffset(c28);
  float g_dynamic_light_scale : packoffset(c28.y);
  float4 g_skybox_cylinder_params : packoffset(c29);
  float4 g_fog_cell_shading : packoffset(c30);
  float2 g_aristeia_pos : packoffset(c31);
  float4 g_aristeia_effect : packoffset(c32);
  float g_campaign_flat_map : packoffset(c33);
  bool g_interactive_water_enabled : packoffset(c33.y);
  float4 g_interactive_water_bounds : packoffset(c34);
  float4 g_rain_camera_position : packoffset(c35);
  float4 g_rain_camera_mat_col1 : packoffset(c36);
  float4 g_rain_camera_mat_col2 : packoffset(c37);
  float4 g_rain_camera_mat_col3 : packoffset(c38);
  float4 g_rain_direction : packoffset(c39);
  float4 g_rain_color : packoffset(c40);
  float4 g_rain_lightning : packoffset(c41);
  float4 g_rain_puddles_params : packoffset(c42);
  float4 g_sky_correction_colour : packoffset(c43);
  float g_sky_correction_contrast : packoffset(c44);
  float g_sky_correction_brightness : packoffset(c44.y);
  float4 g_nile_colour : packoffset(c45);
  float g_nile_flow_speed : packoffset(c46);
  float4 g_puddle_map_bounds : packoffset(c47);
  int g_high_quality_puddle_sampling : packoffset(c48);
  float2 g_world_height_bounds : packoffset(c48.y);
  float4 g_screen_space_shadows_parameters : packoffset(c49);
  float g_generating_light_probe : packoffset(c50);
  int g_screen_space_shadows_step_count : packoffset(c50.y);
  int g_screen_space_environment_occlusion_quality : packoffset(c50.z);
  int g_screen_space_environment_occlusion_step_count : packoffset(c50.w);
  float g_screen_space_environment_occlusion_max_trace_distance : packoffset(c51);
  float2 g_screen_space_environment_smoothness_bounds : packoffset(c51.y);
  float2 g_nile_map_offset : packoffset(c52);
}

cbuffer cb_vfx : register(b2)
{
  int4 g_draw_flags : packoffset(c0);
  float4 g_viewport_offset_scale : packoffset(c1);
}

SamplerState s_sheen_lut_s : register(s0);
Texture2D<float4> gbuffer_channel_1_texture : register(t0);
Texture2D<float4> gbuffer_channel_2_texture : register(t1);
Texture2D<float4> gbuffer_channel_3_texture : register(t2);
Texture2D<float4> gbuffer_channel_4_texture : register(t3);
Texture2D<float4> t_sheen_lut : register(t4);


// 3Dmigoto declarations
#define cmp -


void main(
  float4 v0 : SV_POSITION0,
  float4 v1 : COLOR0,
  uint4 v2 : TEXCOORD0,
  float4 v3 : TEXCOORD1,
  float4 v4 : TEXCOORD2,
  float3 v5 : TEXCOORD3,
  float4 v6 : TEXCOORD4,
  float4 v7 : TEXCOORD5,
  float4 v8 : TEXCOORD6,
  float4 v9 : TEXCOORD7,
  float3 v10 : TEXCOORD8,
  out float4 o0 : SV_Target0)
{
  float4 r0,r1,r2,r3,r4,r5,r6,r7,r8,r9,r10;
  uint4 bitmask, uiDest;
  float4 fDest;

  r0.xy = g_vpos_texel_offset + v0.xy;
  r0.zw = g_screen_size.zw * r0.xy;
  gbuffer_channel_1_texture.GetDimensions(0, uiDest.x, uiDest.y, uiDest.z);
  r1.xy = uiDest.xy;
  r1.zw = (uint2)r1.xy;
  r0.zw = r1.zw * r0.zw;
  r0.zw = floor(r0.zw);
  r0.zw = (int2)r0.zw;
  r1.xy = (int2)r1.xy + int2(-1,-1);
  r0.zw = max(int2(0,0), (int2)r0.zw);
  r1.xy = min((int2)r0.zw, (int2)r1.xy);
  r1.zw = float2(0,0);
  r2.xyz = gbuffer_channel_1_texture.Load(r1.xyw).xyz;
  r3.xyz = gbuffer_channel_2_texture.Load(r1.xyw).xyz;
  r4.xyzw = gbuffer_channel_3_texture.Load(r1.xyw).zwxy;
  r1.z = gbuffer_channel_4_texture.Load(r1.xyz).x;
  r0.zw = r2.xy * float2(2,2) + float2(-1,-1);
  r2.x = dot(r0.zw, r0.zw);
  r2.x = 1 + -r2.x;
  r2.x = max(0, r2.x);
  r5.y = r2.x * 2 + -1;
  r0.zw = r0.zw + r0.zw;
  r2.x = sqrt(r2.x);
  r5.xz = r2.xx * r0.zw;
  r0.z = 255 * r4.y;
  r0.z = round(r0.z);
  r0.z = (uint)r0.z;
  r6.xyzw = (int4)r0.zzzz & int4(128,2,10,32);
  r2.x = r4.x;
  r2.y = 0;
  r4.xy = r6.xx ? r4.zx : r2.xy;
  r2.xyw = v1.xyz * v1.www;
  r7.xyz = float3(2500,2500,2500) * r2.xyw;
  r0.xy = r0.xy * g_screen_size.zw + -g_viewport_offset_scale.xy;
  r0.xy = r0.xy / g_viewport_offset_scale.zw;
  r1.xy = (r0.xy / DrawRenderShare()) * float2(2,-2) + float2(-1,1);
  r1.w = 1;
  r0.x = dot(r1.xyzw, inv_view_projection._m00_m10_m20_m30);
  r0.y = dot(r1.xyzw, inv_view_projection._m01_m11_m21_m31);
  r0.z = dot(r1.xyzw, inv_view_projection._m02_m12_m22_m32);
  r0.w = dot(r1.xyzw, inv_view_projection._m03_m13_m23_m33);
  r0.xyz = r0.xyz / r0.www;
  r1.xyz = -camera_position.xyz + r0.xyz;
  r0.w = dot(r1.xyz, r1.xyz);
  r1.w = rsqrt(r0.w);
  r1.xyz = r1.xyz * r1.www;
  r8.xyz = v6.xyz + -r0.xyz;
  r0.y = dot(r8.xyz, r8.xyz);
  r1.w = rsqrt(r0.y);
  r9.xyz = r8.xyz * r1.www;
  r0.y = sqrt(r0.y);
  r0.y = saturate(r0.y / v4.x);
  r0.y = 1 + -r0.y;
  r6.xy = cmp((int2)r6.yz != int2(0,10));
  r3.w = r6.y ? r6.x : 0;
  r5.w = dot(r5.xyz, r9.xyz);
  r6.xyz = r5.xyz * r5.www + -r9.xyz;
  r5.w = dot(r6.xyz, r6.xyz);
  r5.w = rsqrt(r5.w);
  r6.xyz = r6.xyz * r5.www;
  r5.xyz = r3.www ? r6.xyz : r5.xyz;
  r3.w = dot(r5.xyz, r9.xyz);
  r5.w = max(0, r3.w);
  r6.x = cmp(r3.w >= 0);
  if (r6.x != 0) {
    r6.x = dot(r1.xyz, r5.xyz);
    r6.y = r6.x + r6.x;
    r10.xyz = r5.xyz * -r6.yyy + r1.xyz;
    r2.z = 1 + -r2.z;
    r6.y = r2.z * r2.z;
    r6.z = r6.y * r2.z;
    r7.w = r6.z * r2.z;
    r8.w = r7.w * r2.z;
    r7.w = 64.5780029 * r7.w;
    r7.w = r8.w * 28.0900002 + -r7.w;
    r6.z = r6.z * 48.6290016 + r7.w;
    r6.y = -r6.y * 12.6590004 + r6.z;
    r2.z = saturate(r2.z * 1.54589999 + r6.y);
    r2.z = 1 + -r2.z;
    r6.y = dot(r9.xyz, r10.xyz);
    r6.y = max(-1, r6.y);
    r6.y = min(1, r6.y);
    r6.z = 1 + -abs(r6.y);
    r6.z = sqrt(r6.z);
    r7.w = abs(r6.y) * -0.0187292993 + 0.0742610022;
    r7.w = r7.w * abs(r6.y) + -0.212114394;
    r7.w = r7.w * abs(r6.y) + 1.57072878;
    r8.w = r7.w * r6.z;
    r8.w = r8.w * -2 + 3.14159274;
    r6.y = cmp(r6.y < -r6.y);
    r6.y = r6.y ? r8.w : 0;
    r6.y = r7.w * r6.z + r6.y;
    r6.z = r2.z * -1.12524891 + 1.12839997;
    r9.xyz = float3(-0.00872664619,0.00872664619,0.00872664619) + r6.yyy;
    r6.y = 1 / r6.z;
    r9.xyz = r9.xyz * r6.yyy;
    r9.yw = float2(0.707106769,0.707106769) * r9.xy;
    r6.z = abs(r9.y) * abs(r9.y);
    r7.w = r6.z * abs(r9.y);
    r8.w = r7.w * abs(r9.y);
    r9.y = abs(r9.y) * 0.278393 + 1;
    r6.z = r6.z * 0.230388999 + r9.y;
    r6.z = r7.w * 0.000972000009 + r6.z;
    r6.z = r8.w * 0.0781079978 + r6.z;
    r6.z = r6.z * r6.z;
    r6.z = r6.z * r6.z;
    r6.z = 1 / r6.z;
    r6.z = 1 + -r6.z;
    r7.w = cmp(0 < r9.x);
    r8.w = cmp(r9.x < 0);
    r7.w = (int)-r7.w + (int)r8.w;
    r7.w = (int)r7.w;
    r6.z = r7.w * r6.z + 1;
    r6.z = 0.5 * r6.z;
    r7.w = r9.w * r9.w;
    r8.w = r7.w * r9.w;
    r9.x = r8.w * r9.w;
    r9.y = r9.z * 0.196853578 + 1;
    r7.w = r7.w * 0.230388999 + r9.y;
    r7.w = r8.w * 0.000972000009 + r7.w;
    r7.w = r9.x * 0.0781079978 + r7.w;
    r7.w = r7.w * r7.w;
    r7.w = r7.w * r7.w;
    r7.w = 1 / r7.w;
    r7.w = 2 + -r7.w;
    r6.z = r7.w * 0.5 + -r6.z;
    r9.xy = float2(-1.11072075,1.11072075) * r6.yy;
    r9.zw = r9.xy * r9.xy;
    r7.w = r9.z * -r9.x;
    r8.w = r7.w * -r9.x;
    r6.y = r6.y * 0.309216887 + 1;
    r9.xz = r9.zw * float2(0.230388999,0.230388999) + r6.yy;
    r6.y = r7.w * 0.000972000009 + r9.x;
    r6.y = r8.w * 0.0781079978 + r6.y;
    r6.y = r6.y * r6.y;
    r6.y = r6.y * r6.y;
    r6.y = 1 / r6.y;
    r6.y = 1 + -r6.y;
    r6.y = 1 + -r6.y;
    r6.y = 0.5 * r6.y;
    r7.w = r9.w * r9.y;
    r8.w = r7.w * r9.y;
    r7.w = r7.w * 0.000972000009 + r9.z;
    r7.w = r8.w * 0.0781079978 + r7.w;
    r7.w = r7.w * r7.w;
    r7.w = r7.w * r7.w;
    r7.w = 1 / r7.w;
    r7.w = 2 + -r7.w;
    r6.y = r7.w * 0.5 + -r6.y;
    r6.y = abs(r6.z) / r6.y;
    r6.y = min(1, r6.y);
    r6.y = r6.y * r6.y;
    r6.y = 0.785398185 * r6.y;
    r2.z = 1 + -r2.z;
    r6.z = min(1, r5.w);
    r7.w = 1.57079637 * r2.z;
    r7.w = sin(r7.w);
    r8.w = -1 + r6.z;
    r7.w = r7.w * r8.w + 1;
    r6.x = saturate(r6.x);
    r2.z = r2.z * r2.z;
    r8.w = 0.5 * r2.z;
    r2.z = -r2.z * 0.5 + 1;
    r6.z = r6.z * r2.z + r8.w;
    r6.z = 1 / r6.z;
    r2.z = r6.x * r2.z + r8.w;
    r2.z = 1 / r2.z;
    r2.z = r6.z * r2.z;
    r2.z = 0.25 * r2.z;
    r2.z = min(1, r2.z);
    r2.z = r2.z * r7.w;
    r8.xyz = r8.xyz * r1.www + -r1.xyz;
    r1.w = dot(r8.xyz, r8.xyz);
    r1.w = rsqrt(r1.w);
    r8.xyz = r8.xyz * r1.www;
    r1.w = saturate(dot(-r1.xyz, r8.xyz));
    r6.x = r1.w * -5.55472994 + -6.98316002;
    r1.w = r6.x * r1.w;
    r1.w = exp2(r1.w);
    r6.x = saturate(10 * r4.z);
    r1.w = r6.x * r1.w;
    r8.xyz = float3(1,1,1) + -r4.zwx;
    r8.xyz = r8.xyz * r1.www + r4.zwx;
    r1.w = r6.y * r2.z;
    r6.xyz = r1.www * r8.xyz;
  } else {
    r6.xyz = float3(0,0,0);
  }
  r8.xyz = r6.xyz * r7.xyz;
  r4.xzw = max(r6.xyz, r4.zwx);
  r4.xzw = float3(1,1,1) + -r4.xzw;
  r6.xyz = r7.xyz * r3.xyz;
  r4.xzw = r6.xyz * r4.xzw;
  if (r6.w != 0) {
    r6.xy = float2(-0.000144269507,0.00111111114) * r0.ww;
    r0.w = exp2(r6.x);
    r1.w = cmp(r5.z >= 0);
    r6.xz = r1.ww ? float2(1,-1) : float2(-1,1);
    r1.w = r6.x + r5.z;
    r1.w = -1 / r1.w;
    r7.xyz = r5.xxy * r5.yxy;
    r9.x = r7.x * r1.w;
    r2.z = r7.y * r6.x;
    r10.x = r2.z * r1.w + 1;
    r10.y = r9.x * r6.x;
    r10.z = r6.z * r5.x;
    r9.z = r7.z * r1.w + r6.x;
    r9.w = -r5.y;
    r7.z = dot(r10.xyz, -sun_direction.xyz);
    r7.x = dot(r9.xzw, -sun_direction.xyz);
    r7.y = dot(r5.xyz, -sun_direction.xyz);
    r1.w = dot(r10.xyz, -r1.xyz);
    r2.z = dot(r9.xzw, -r1.xyz);
    r1.x = dot(r5.xyz, -r1.xyz);
    r1.x = max(0, r1.x);
    r1.y = min(0.999999881, r1.x);
    r1.x = 0.800000012;
    r1.xyz = t_sheen_lut.SampleLevel(s_sheen_lut_s, r1.xy, 0).xyz;
    r1.xyz = r1.xyz * float3(0.879580379,0.183283925,0.749730527) + float3(0,-0.181325451,0);
    r5.x = min(abs(r2.z), abs(r1.w));
    r5.y = max(abs(r2.z), abs(r1.w));
    r5.y = 1 / r5.y;
    r5.x = r5.x * r5.y;
    r5.y = r5.x * r5.x;
    r5.z = r5.y * 0.0208350997 + -0.0851330012;
    r5.z = r5.y * r5.z + 0.180141002;
    r5.z = r5.y * r5.z + -0.330299497;
    r5.y = r5.y * r5.z + 0.999866009;
    r5.z = r5.x * r5.y;
    r6.x = cmp(abs(r1.w) < abs(r2.z));
    r5.z = r5.z * -2 + 1.57079637;
    r5.z = r6.x ? r5.z : 0;
    r5.x = r5.x * r5.y + r5.z;
    r5.y = cmp(r1.w < -r1.w);
    r5.y = r5.y ? -3.14159274 : 0;
    r5.x = r5.x + r5.y;
    r5.y = min(r2.z, r1.w);
    r1.w = max(r2.z, r1.w);
    r2.z = cmp(r5.y < -r5.y);
    r1.w = cmp(r1.w >= -r1.w);
    r1.w = r1.w ? r2.z : 0;
    r1.w = r1.w ? -r5.x : r5.x;
    r2.z = cmp(r1.w < 0);
    r5.x = 6.28318548 + r1.w;
    r1.w = r2.z ? r5.x : r1.w;
    sincos(-r1.w, r5.x, r6.x);
    r9.xyz = float3(0,0,1) * r7.yyy;
    r1.w = 1 + -r6.x;
    r9.xyz = r9.xyz * r1.www;
    r6.xzw = r7.zxy * r6.xxx + r9.xyz;
    r9.xyz = float3(1,0,0) * r7.xyz;
    r7.xzw = r7.yzx * float3(0,1,0) + -r9.xyz;
    r5.xyz = r5.xxx * r7.xzw + r6.xzw;
    r5.x = dot(r1.xy, r5.xz);
    r5.y = r5.y * r1.x;
    r1.y = dot(r5.xyz, r5.xyz);
    r1.w = sqrt(r1.y);
    r2.z = r5.z / r1.w;
    r1.xy = r1.xy * r1.xw;
    r1.x = r1.x / r1.y;
    r1.x = r1.x * r2.z;
    r1.x = r1.x * r1.z;
    r1.x = 0.318309873 * r1.x;
    r1.y = cmp(0 < r7.y);
    r1.x = r1.y ? r1.x : 0;
    r1.y = 0.25 + r3.w;
    r1.y = max(0, r1.y);
    r1.y = 0.800000012 * r1.y;
    r1.yzw = r4.xzw * r1.yyy;
    r2.z = max(0, -r3.w);
    r2.z = r2.z + r2.z;
    r5.xyz = r1.xxx * r4.xzw;
    r1.x = log2(r6.y);
    r1.x = 0.200000003 * r1.x;
    r1.x = exp2(r1.x);
    r1.x = min(1, r1.x);
    r5.xyz = r5.xyz * float3(0.00100000005,0.00100000005,0.00100000005) + -r2.zzz;
    r5.xyz = r1.xxx * r5.xyz + r2.zzz;
    r6.xyz = float3(1,1,1) + -r3.xyz;
    r3.xyz = r6.xyz * float3(0.200000003,0.200000003,0.100000001) + r3.xyz;
    r3.xyz = r5.xyz * r3.xyz;
    r3.xyz = r3.xyz * r0.www;
    r2.xyz = r3.xyz * r2.xyw;
    r2.xyz = r4.yyy * r2.xyz;
    r2.xyz = float3(0.19038105,0.19038105,0.19038105) * r2.xyz;
  } else {
    r1.yzw = r4.xzw * r5.www;
    r2.xyz = float3(0,0,0);
  }
  r1.xyz = g_debug_light_diffuse_coef * r1.yzw;
  r1.xyz = float3(7.61524207e-005,7.61524207e-005,7.61524207e-005) * r1.xyz;
  r0.w = saturate(1 + g_debug_light_shadow_coef);
  r1.w = g_aristeia_effect.x * g_aristeia_effect.x;
  r0.xz = -g_aristeia_pos.xy + r0.xz;
  r0.x = dot(r0.xz, r0.xz);
  r0.x = r0.x / r1.w;
  r0.x = min(1, r0.x);
  r0.z = g_aristeia_effect.w + -g_aristeia_effect.z;
  r0.x = r0.x * r0.z + g_aristeia_effect.z;
  r0.x = -1 + r0.x;
  r0.z = g_aristeia_effect.y * r0.x;
  r0.x = g_aristeia_effect.y * r0.x + 1;
  r0.z = saturate(1.5 * r0.z);
  r1.w = 1 + -r0.w;
  r0.z = r0.z * r1.w + r0.w;
  r0.x = r0.x * r0.z;
  r1.xyz = r8.xyz * g_debug_light_specular_coef + r1.xyz;
  r1.xyz = r2.xyz * g_light_vegetation_backscattering_coef + r1.xyz;
  r0.xzw = r1.xyz * r0.xxx;
  r0.xyz = r0.yyy * r0.xzw;
  o0.xyz = max(float3(0,0,0), r0.xyz);
  if (HDR >= 0.5f) o0.xyz *= VfxFireBrightness;
  o0.xyz *= RtLocalLightVisibility(int2(v0.xy), v6.xyz);
  o0.w = 1;
  return;
}