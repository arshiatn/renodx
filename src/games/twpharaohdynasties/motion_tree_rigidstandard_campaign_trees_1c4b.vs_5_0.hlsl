// Attila wind motion (anti_aliasing.hpp): the game's 0x1C4B8681 with its wind at this frame's and last frame's time; outputs SV_Position as the game's, this frame's
// and last frame's clip positions without the jitter.
// Made by tools\tw\attila_motion\make_wind_motion_vs.py.
// Translated from the disassembly by tools\tw\attila_motion\asm_to_hlsl.py --bits (3Dmigoto's decompiler crashed on it).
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

cbuffer cb_environment : register(b1)
{
  float2 g_wind_direction : packoffset(c0);
  float2 g_wind_vector : packoffset(c0.z);
  float2 g_wind_vector_main : packoffset(c1);
  float g_wind_gust_start_time : packoffset(c1.z);
  float g_wind_vegetation_multiplier : packoffset(c1.w);
  float g_wind_vegetation_hstrength : packoffset(c2);
  float g_wind_vegetation_vstrength : packoffset(c2.y);
  float2 g_wind_vegetation_tremble : packoffset(c2.z);
  float2 g_wind_vegetation_weaviness : packoffset(c3);
  float g_wind_vegetation_trunk_movement : packoffset(c3.z);
  float g_wind_vegetation_lerp : packoffset(c3.w);
  float2 g_wind_offset : packoffset(c4);
  float g_snowing_intensity : packoffset(c4.z);
  int g_weather_type : packoffset(c4.w);
  int g_season_type : packoffset(c5);
  float g_snow_mask : packoffset(c5.y);
  float g_creep_intensity : packoffset(c5.z);
  float g_cubemap_sun_colour_scale : packoffset(c5.w);
  float g_campaign_vegetation_tint_scale : packoffset(c6);
}

cbuffer rigid_config_PS : register(b2)
{
  float g_unlit : packoffset(c0);
  float g_untextured : packoffset(c0.y);
  float g_snow : packoffset(c0.z);
  float g_rain : packoffset(c0.w);
  float g_tesselation_factor : packoffset(c1);
  float g_tesselation_displacement_scale : packoffset(c1.y);
  float2 g_uv2_tile_interval : packoffset(c1.z);
  float2 g_texel_density_uv_scale : packoffset(c2);
  float4 g_decal_uv_rect_coords : packoffset(c3);
  float g_force_snow_shader : packoffset(c4);
  float g_is_second_class_object : packoffset(c4.y);
  int g_pixel_selection_active : packoffset(c4.z);
  int g_pixel_selection_start_pixel_index : packoffset(c4.w);
  float g_amount_blendshapes[128] : packoffset(c5);
}

Texture2D<uint4> t_pixel_selection_object_id_texture : register(t0);

uint Ubfe(uint width, uint offset, uint value)
{
  width &= 31u;
  offset &= 31u;
  if (width == 0u) return 0u;
  return (width + offset < 32u) ? (value << (32u - width - offset)) >> (32u - width) : value >> offset;
}

int Ibfe(uint width, uint offset, int value)
{
  width &= 31u;
  offset &= 31u;
  if (width == 0u) return 0;
  return (width + offset < 32u) ? (value << (32u - width - offset)) >> (32u - width) : value >> offset;
}

#include "./motion.hlsli"

static float motion_time;
static float4 motion_rows[4];

void GameMain(
  float4 v0,
  float4 v1,
  float4 v2,
  float4 v3,
  float4 v4,
  float4 v5,
  float4 v6,
  float4 v7,
  float4 v8,
  float4 v9,
  float4 v10,
  float4 v11,
  float4 v12,
  uint v13,
  inout float4 o0,
  inout float4 o1,
  inout float4 o2,
  inout float4 o3,
  inout float4 o4,
  inout float4 o5,
  inout float4 o6,
  inout float4 o7,
  inout float4 o8,
  inout float4 o9,
  inout float4 o10,
  inout float4 o11,
  inout float4 o12,
  inout uint4 o13,
  inout float4 p13)
{
  uint4 r0, r1, r2, r3;
  o0 = 0;
  o1 = 0;
  o2 = 0;
  o3 = 0;
  o4 = 0;
  o5 = 0;
  o6 = 0;
  o7 = 0;
  o8 = 0;
  o9 = 0;
  o10 = 0;
  o11 = 0;
  o12 = 0;
  o13 = 0;
  p13 = 0;
  r0.xyz = uint3(asuint(v0.x), asuint(v0.y), asuint(v0.z));
  r0.w = 1065353216u;
  r1.x = asuint(dot(asfloat(r0.xyzw), v6.xyzw));
  r2.y = asuint(dot(asfloat(r0.xyzw), v7.xyzw));
  r1.z = asuint(dot(asfloat(r0.xyzw), v8.xyzw));
  r0.x = asuint(saturate((v5.w + -0.20000000298023224)));
  r0.x = asuint((asfloat(r0.x) * 1.25));
  r0.x = asuint((asfloat(r0.x) * asfloat(r0.x)));
  r0.x = asuint((asfloat(r0.x) * g_wind_vegetation_multiplier));
  r0.x = asuint((asfloat(r0.x) * 0.019999999552965164));
  r0.y = asuint((motion_time * 0.125));
  r0.y = asuint(frac(asfloat(r0.y)));
  r0.z = asuint((motion_time * 0.125 + -(asfloat(r0.y))));
  r0.z = (uint)asfloat(r0.z);
  r0.w = asuint((asint(r0.z) * 131313131));
  r0.w = Ubfe(10u, 13u, r0.w);
  r0.z = asuint((asint(r0.z) * 131313131 + 131313131));
  r0.z = Ubfe(10u, 13u, r0.z);
  r0.zw = uint2(asuint((float)r0.z), asuint((float)r0.w));
  r1.y = asuint((asfloat(r0.y) * asfloat(r0.y)));
  r0.y = asuint((-(asfloat(r0.y)) * 2.0 + 3.0));
  r0.y = asuint((asfloat(r0.y) * asfloat(r1.y)));
  r0.z = asuint((-(asfloat(r0.w)) + asfloat(r0.z)));
  r0.y = asuint((asfloat(r0.z) * asfloat(r0.y) + asfloat(r0.w)));
  r0.y = asuint((asfloat(r0.y) * 0.007819999940693378 + motion_time));
  r0.zw = uint2(asuint((asfloat(r1.x) + asfloat(r1.x))), asuint((asfloat(r1.z) + asfloat(r1.z))));
  r0.zw = uint2(asuint((asfloat(r0.y) * 2.0 + asfloat(r0.z))), asuint((asfloat(r0.y) * 2.0 + asfloat(r0.w))));
  r1.yw = uint2(asuint(frac(asfloat(r0.z))), asuint(frac(asfloat(r0.w))));
  r0.zw = uint2(asuint((asfloat(r0.z) + -(asfloat(r1.y)))), asuint((asfloat(r0.w) + -(asfloat(r1.w)))));
  r0.zw = uint2((uint)asfloat(r0.z), (uint)asfloat(r0.w));
  r3.xy = uint2(asuint((asint(r0.z) * 131313131)), asuint((asint(r0.w) * 131313131)));
  r3.xy = uint2(Ubfe(10u, 13u, r3.x), Ubfe(10u, 13u, r3.y));
  r3.xy = uint2(asuint((float)r3.x), asuint((float)r3.y));
  r0.zw = uint2(asuint((asint(r0.z) * 131313131 + 131313131)), asuint((asint(r0.w) * 131313131 + 131313131)));
  r0.zw = uint2(Ubfe(10u, 13u, r0.z), Ubfe(10u, 13u, r0.w));
  r0.zw = uint2(asuint((float)r0.z), asuint((float)r0.w));
  r3.zw = uint2(asuint((asfloat(r1.y) * asfloat(r1.y))), asuint((asfloat(r1.w) * asfloat(r1.w))));
  r1.yw = uint2(asuint((-(asfloat(r1.y)) * 2.0 + 3.0)), asuint((-(asfloat(r1.w)) * 2.0 + 3.0)));
  r1.yw = uint2(asuint((asfloat(r1.y) * asfloat(r3.z))), asuint((asfloat(r1.w) * asfloat(r3.w))));
  r0.zw = uint2(asuint((-(asfloat(r3.x)) + asfloat(r0.z))), asuint((-(asfloat(r3.y)) + asfloat(r0.w))));
  r0.zw = uint2(asuint((asfloat(r0.z) * asfloat(r1.y) + asfloat(r3.x))), asuint((asfloat(r0.w) * asfloat(r1.w) + asfloat(r3.y))));
  r0.zw = uint2(asuint((asfloat(r0.z) * 0.0019549999851733446 + -1.0)), asuint((asfloat(r0.w) * 0.0019549999851733446 + -1.0)));
  r0.zw = uint2(asuint((asfloat(r0.z) * asfloat(r0.x) + asfloat(r1.x))), asuint((asfloat(r0.w) * asfloat(r0.x) + asfloat(r1.z))));
  r1.xy = uint2(asuint((asfloat(r1.x) * 0.15000000596046448)), asuint((asfloat(r1.z) * 0.15000000596046448)));
  r1.xy = uint2(asuint((asfloat(r0.y) * 0.5 + asfloat(r1.x))), asuint((asfloat(r0.y) * 0.5 + asfloat(r1.y))));
  r1.zw = uint2(asuint(frac(asfloat(r1.x))), asuint(frac(asfloat(r1.y))));
  r1.xy = uint2(asuint((-(asfloat(r1.z)) + asfloat(r1.x))), asuint((-(asfloat(r1.w)) + asfloat(r1.y))));
  r1.xy = uint2((uint)asfloat(r1.x), (uint)asfloat(r1.y));
  r3.xy = uint2(asuint((asint(r1.x) * 131313131)), asuint((asint(r1.y) * 131313131)));
  r3.xy = uint2(Ubfe(10u, 13u, r3.x), Ubfe(10u, 13u, r3.y));
  r3.xy = uint2(asuint((float)r3.x), asuint((float)r3.y));
  r1.xy = uint2(asuint((asint(r1.x) * 131313131 + 131313131)), asuint((asint(r1.y) * 131313131 + 131313131)));
  r1.xy = uint2(Ubfe(10u, 13u, r1.x), Ubfe(10u, 13u, r1.y));
  r1.xy = uint2(asuint((float)r1.x), asuint((float)r1.y));
  r3.zw = uint2(asuint((asfloat(r1.z) * asfloat(r1.z))), asuint((asfloat(r1.w) * asfloat(r1.w))));
  r1.zw = uint2(asuint((-(asfloat(r1.z)) * 2.0 + 3.0)), asuint((-(asfloat(r1.w)) * 2.0 + 3.0)));
  r1.zw = uint2(asuint((asfloat(r1.z) * asfloat(r3.z))), asuint((asfloat(r1.w) * asfloat(r3.w))));
  r1.xy = uint2(asuint((-(asfloat(r3.x)) + asfloat(r1.x))), asuint((-(asfloat(r3.y)) + asfloat(r1.y))));
  r1.xy = uint2(asuint((asfloat(r1.x) * asfloat(r1.z) + asfloat(r3.x))), asuint((asfloat(r1.y) * asfloat(r1.w) + asfloat(r3.y))));
  r1.xy = uint2(asuint((asfloat(r1.x) * 0.0019549999851733446 + -1.0)), asuint((asfloat(r1.y) * 0.0019549999851733446 + -1.0)));
  r0.xy = uint2(asuint((asfloat(r0.x) * asfloat(r1.x))), asuint((asfloat(r0.x) * asfloat(r1.y))));
  r2.xz = uint2(asuint((asfloat(r0.x) * 5.0 + asfloat(r0.z))), asuint((asfloat(r0.y) * 5.0 + asfloat(r0.w))));
  r0.xyz = uint3(asuint((v2.x * 2.0 + -1.0)), asuint((v2.y * 2.0 + -1.0)), asuint((v2.z * 2.0 + -1.0)));
  r0.w = asuint(dot(asfloat(r0.xyz), asfloat(r0.xyz)));
  r0.w = asuint(rsqrt(asfloat(r0.w)));
  r0.xyz = uint3(asuint((asfloat(r0.w) * asfloat(r0.x))), asuint((asfloat(r0.w) * asfloat(r0.y))), asuint((asfloat(r0.w) * asfloat(r0.z))));
  r1.x = asuint(dot(asfloat(r0.xyz), v6.xyz));
  r1.y = asuint(dot(asfloat(r0.xyz), v7.xyz));
  r1.z = asuint(dot(asfloat(r0.xyz), v8.xyz));
  r0.x = asuint(dot(asfloat(r1.xyz), asfloat(r1.xyz)));
  r0.x = asuint(rsqrt(asfloat(r0.x)));
  o3.xyz = float3((asfloat(r0.x) * asfloat(r1.x)), (asfloat(r0.x) * asfloat(r1.y)), (asfloat(r0.x) * asfloat(r1.z)));
  r0.xyz = uint3(asuint((v3.x * 2.0 + -1.0)), asuint((v3.y * 2.0 + -1.0)), asuint((v3.z * 2.0 + -1.0)));
  r0.w = asuint(dot(asfloat(r0.xyz), asfloat(r0.xyz)));
  r0.w = asuint(rsqrt(asfloat(r0.w)));
  r0.xyz = uint3(asuint((asfloat(r0.w) * asfloat(r0.x))), asuint((asfloat(r0.w) * asfloat(r0.y))), asuint((asfloat(r0.w) * asfloat(r0.z))));
  r1.x = asuint(dot(asfloat(r0.xyz), v6.xyz));
  r1.y = asuint(dot(asfloat(r0.xyz), v7.xyz));
  r1.z = asuint(dot(asfloat(r0.xyz), v8.xyz));
  r0.x = asuint(dot(asfloat(r1.xyz), asfloat(r1.xyz)));
  r0.x = asuint(rsqrt(asfloat(r0.x)));
  o4.xyz = float3((asfloat(r0.x) * asfloat(r1.x)), (asfloat(r0.x) * asfloat(r1.y)), (asfloat(r0.x) * asfloat(r1.z)));
  r0.xyz = uint3(asuint((v4.x * 2.0 + -1.0)), asuint((v4.y * 2.0 + -1.0)), asuint((v4.z * 2.0 + -1.0)));
  r0.w = asuint(dot(asfloat(r0.xyz), asfloat(r0.xyz)));
  r0.w = asuint(rsqrt(asfloat(r0.w)));
  r0.xyz = uint3(asuint((asfloat(r0.w) * asfloat(r0.x))), asuint((asfloat(r0.w) * asfloat(r0.y))), asuint((asfloat(r0.w) * asfloat(r0.z))));
  r1.x = asuint(dot(asfloat(r0.xyz), v6.xyz));
  r1.y = asuint(dot(asfloat(r0.xyz), v7.xyz));
  r1.z = asuint(dot(asfloat(r0.xyz), v8.xyz));
  r0.x = asuint(dot(asfloat(r1.xyz), asfloat(r1.xyz)));
  r0.x = asuint(rsqrt(asfloat(r0.x)));
  o5.xyz = float3((asfloat(r0.x) * asfloat(r1.x)), (asfloat(r0.x) * asfloat(r1.y)), (asfloat(r0.x) * asfloat(r1.z)));
  r0.x = asuint(v3.w);
  r0.y = asuint(v4.w);
  r0.z = asuint(v2.w);
  o9.xyz = float3((asfloat(r0.x) * 2.0 + -1.0), (asfloat(r0.y) * 2.0 + -1.0), (asfloat(r0.z) * 2.0 + -1.0));
  if (g_pixel_selection_active != 0) {
    r0.x = asuint((asint(v13) + g_pixel_selection_start_pixel_index));
    r0.yzw = uint3(0u, 0u, 0u);
    r0.x = t_pixel_selection_object_id_texture.Load(int3(asint(r0.x), asint(r0.y), asint(r0.w))).x;
  }
  o13 = ((g_pixel_selection_active != 0) ? r0.x : 4294967295u);
  r2.w = 1065353216u;
  r0.x = asuint(dot(asfloat(r2.xyzw), motion_rows[0]));
  r0.y = asuint(dot(asfloat(r2.xyzw), motion_rows[1]));
  o0.z = dot(asfloat(r2.xyzw), motion_rows[2]);
  r0.w = asuint(dot(asfloat(r2.xyzw), motion_rows[3]));
  r0.z = ((0.0 != v9.z) ? 0xffffffffu : 0u);
  if (asint(r0.z) != 0) {
    r1.xyz = uint3(asuint((-(asfloat(r2.x)) + camera_position.x)), asuint((-(asfloat(r2.y)) + camera_position.y)), asuint((-(asfloat(r2.z)) + camera_position.z)));
    r0.z = asuint(dot(asfloat(r1.xyz), asfloat(r1.xyz)));
    r0.z = asuint(sqrt(asfloat(r0.z)));
    r0.z = asuint((-(asfloat(r0.z)) + 80.0));
    r1.x = asuint(saturate((asfloat(r0.z) * 0.02500000037252903)));
  } else {
    r1.x = 0u;
  }
  o0.xyw = float3(asfloat(r0.x), asfloat(r0.y), asfloat(r0.w));
  o1.xyzw = float4(asfloat(r2.x), asfloat(r2.y), asfloat(r2.z), asfloat(r2.w));
  o2.xyzw = float4(asfloat(asuint(v1.x)), asfloat(asuint(v1.y)), asfloat(asuint(v1.z)), asfloat(asuint(v1.w)));
  o3.w = asfloat(asuint(g_wind_direction.x));
  o4.w = asfloat(asuint(g_wind_direction.y));
  r1.yzw = uint3(asuint(v9.x), asuint(v9.y), asuint(v9.w));
  o6.xyzw = float4(asfloat(r1.y), asfloat(r1.z), asfloat(r1.x), asfloat(r1.w));
  o7.xyzw = float4(asfloat(asuint(v10.x)), asfloat(asuint(v10.y)), asfloat(asuint(v10.z)), asfloat(asuint(v10.w)));
  o8.xyzw = float4(asfloat(asuint(v11.x)), asfloat(asuint(v11.y)), asfloat(asuint(v11.z)), asfloat(asuint(v11.w)));
  o10.xyz = float3(asfloat(r0.x), asfloat(r0.y), asfloat(r0.w));
  o10.w = asfloat(asuint(v9.y));
  o11.xyzw = float4(asfloat(asuint(v5.x)), asfloat(asuint(v5.y)), asfloat(asuint(v5.z)), asfloat(asuint(v5.w)));
  o12.xyzw = float4(asfloat(asuint(v12.x)), asfloat(asuint(v12.y)), asfloat(asuint(v12.z)), asfloat(asuint(v12.w)));
  p13.x = asfloat(asuint(v6.w));
  p13.y = asfloat(asuint(v7.w));
  p13.z = asfloat(asuint(v8.w));
  return;
}

void main(
  float4 v0 : POSITION0,
  float4 v1 : TEXCOORD0,
  float4 v2 : NORMAL0,
  float4 v3 : NORMAL1,
  float4 v4 : NORMAL2,
  float4 v5 : COLOR0,
  float4 v6 : POSITION1,
  float4 v7 : POSITION2,
  float4 v8 : POSITION3,
  float4 v9 : POSITION4,
  float4 v10 : POSITION5,
  float4 v11 : POSITION6,
  float4 v12 : POSITION7,
  uint v13 : SV_InstanceID0,
  out float4 motion_position : SV_Position0,
  out float4 motion_clip : TEXCOORD0,
  out float4 motion_previous_clip : TEXCOORD1)
{
  float4 o0 = 0;
  float4 o1 = 0;
  float4 o2 = 0;
  float4 o3 = 0;
  float4 o4 = 0;
  float4 o5 = 0;
  float4 o6 = 0;
  float4 o7 = 0;
  float4 o8 = 0;
  float4 o9 = 0;
  float4 o10 = 0;
  float4 o11 = 0;
  float4 o12 = 0;
  uint4 o13 = 0;
  float4 p13 = 0;
  // Identity rows: the world position comes out as the clip position.
  motion_rows[0] = float4(1, 0, 0, 0);
  motion_rows[1] = float4(0, 1, 0, 0);
  motion_rows[2] = float4(0, 0, 1, 0);
  motion_rows[3] = float4(0, 0, 0, 1);
  motion_time = time_in_sec;
  GameMain(v0, v1, v2, v3, v4, v5, v6, v7, v8, v9, v10, v11, v12, v13, o0, o1, o2, o3, o4, o5, o6, o7, o8, o9, o10, o11, o12, o13, p13);
  const float4 world = o0;
  motion_time = motion_times.x;
  GameMain(v0, v1, v2, v3, v4, v5, v6, v7, v8, v9, v10, v11, v12, v13, o0, o1, o2, o3, o4, o5, o6, o7, o8, o9, o10, o11, o12, o13, p13);
  const float4 previous_world = o0;
  motion_position = float4(dot(world, view_projection._m00_m10_m20_m30), dot(world, view_projection._m01_m11_m21_m31),
                           dot(world, view_projection._m02_m12_m22_m32), dot(world, view_projection._m03_m13_m23_m33));
#ifdef MOTION_PAST
  motion_clip = MotionClip(motion_current, MotionFromEye(world));
  motion_previous_clip = MotionClip(motion_previous, MotionFromEye(previous_world));
#else
  motion_clip = float4(dot(world, motion_current[0]), dot(world, motion_current[1]), dot(world, motion_current[2]),
                       dot(world, motion_current[3]));
  motion_previous_clip = float4(dot(previous_world, motion_previous[0]), dot(previous_world, motion_previous[1]),
                                dot(previous_world, motion_previous[2]), dot(previous_world, motion_previous[3]));
#endif
  MOTION_WORD(motion_clip);
}
